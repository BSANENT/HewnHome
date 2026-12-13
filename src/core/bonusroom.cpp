#include "bonusroom.h"

#include "foundation.h"
#include "roof.h"

#include <algorithm>
#include <cmath>

namespace hewn {

namespace {
constexpr double kSheathing = 12.7;  // 1/2" roof sheathing
constexpr double kSubfloor = 19.05;  // 3/4" floor sheathing on the chords
}

Id bonusRoomLevel(const Project &p)
{
    for (const Level &l : p.levels())
        if (l.attic)
            return l.id;
    return 0;
}

BonusRoomLayout bonusRoomLayout(const Project &p)
{
    BonusRoomLayout L;
    const RoofSettings::BonusRoom &b = p.roof.bonus;
    if (!p.roof.enabled) {
        L.problem = QStringLiteral("Put a roof on the house first (Roof…).");
        return L;
    }
    if (p.roof.framing != RoofFraming::Trusses) {
        L.problem = QStringLiteral("Bonus room trusses need a truss roof. With rafters, frame the room with a vaulted ceiling instead.");
        return L;
    }
    if (!roofStyleHasGables(p.roof.style)) {
        L.problem = QStringLiteral("A bonus room in the trusses needs a gable roof: a hip roof leaves no room at the ends.");
        return L;
    }
    const RoofModel roof = buildRoof(p);
    if (!roof.valid()) {
        L.problem = QStringLiteral("The roof needs closed exterior walls.");
        return L;
    }
    // The main ridge: the longest one.
    const std::vector<RoofLineKind> kinds = roofLineKinds(roof);
    double best = 0;
    Vec2 ra, rb;
    for (size_t i = 0; i < roof.lines.size(); ++i)
        if (kinds[i] == RoofLineKind::Ridge && distance(roof.lines[i].first, roof.lines[i].second) > best) {
            best = distance(roof.lines[i].first, roof.lines[i].second);
            ra = roof.lines[i].first;
            rb = roof.lines[i].second;
        }
    if (best < units::feet(6)) {
        L.problem = QStringLiteral("The roof has no ridge long enough for a room.");
        return L;
    }
    L.along = (rb - ra).normalized();
    L.across = L.along.perpendicular();
    L.centre = dot(ra, L.across);
    L.pitch = p.roof.pitch;

    // Along the ridge: between the inside faces of the gable walls, then the chosen stretch.
    double lo = 1e18, hi = -1e18, thick = 0;
    for (const Wall &w : p.walls())
        if (w.level == roof.level && w.kind == WallKind::Exterior) {
            thick = std::max(thick, w.thickness);
            for (Vec2 v : {w.start, w.end}) {
                lo = std::min(lo, dot(v, L.along));
                hi = std::max(hi, dot(v, L.along));
            }
        }
    lo = std::max(lo, std::min(dot(ra, L.along), dot(rb, L.along))) + thick / 2;
    hi = std::min(hi, std::max(dot(ra, L.along), dot(rb, L.along))) - thick / 2;
    L.from = std::min(hi, lo + b.start);
    L.to = b.length > 0 ? std::min(hi, L.from + b.length) : hi;
    if (L.to - L.from < units::feet(6)) {
        L.problem = QStringLiteral("The room would be shorter than 6' along the ridge.");
        return L;
    }

    // Heights: the floor on the deep bottom chords, the ceiling under the top chords.
    L.width = b.width;
    L.floorZ = roof.wallTop + kAtticChordDepth + kSubfloor;
    const double chord = roof.memberDepth > 0 ? roof.memberDepth : units::inches(5.5);
    const Vec2 mid = L.along * ((L.from + L.to) / 2) + L.across * L.centre;
    auto underside = [&](double offset) {
        double z = 0;
        if (!roofHeightAt(roof, mid + L.across * offset, z))
            return -1e18;
        return z - kSheathing - chord / std::cos(std::atan(L.pitch / 12.0)) - L.floorZ;
    };
    const double peak = underside(0);
    L.kneeHeight = std::min(underside(L.width / 2), underside(-L.width / 2));
    if (L.kneeHeight < units::inches(24)) {
        const double rise = units::inches(24) - L.kneeHeight;
        L.problem = QStringLiteral("At %1 wide the knee walls would be under 2' tall. Make the room about %2 narrower, or the roof steeper.")
                        .arg(units::formatLength(L.width, p.unitSystem))
                        .arg(units::formatLength(2 * rise / (L.pitch / 12.0), p.unitSystem));
        return L;
    }
    L.ceiling = std::min(b.ceiling, peak - units::inches(6));
    if (L.ceiling < units::feet(6)) {
        L.problem = QStringLiteral("There is under 6' of headroom under the ridge: the roof is too low or flat for a bonus room. Try an 8 in 12 or steeper roof.");
        return L;
    }
    L.ceiling = std::max(L.ceiling, L.kneeHeight);
    const double slope = L.pitch / 12.0;
    L.flatWidth = std::max(0.0, L.width - 2 * (L.ceiling - L.kneeHeight) / slope);
    auto widthWith = [&](double h) {
        if (h <= L.kneeHeight)
            return L.width;
        if (h > L.ceiling)
            return 0.0;
        return std::max(0.0, L.width - 2 * (h - L.kneeHeight) / slope);
    };
    L.area = L.width * L.length();
    L.area5 = widthWith(units::feet(5)) * L.length();
    L.area7 = widthWith(units::feet(7)) * L.length();
    const double h = L.width / 2;
    L.floor = {L.along * L.from + L.across * (L.centre - h), L.along * L.to + L.across * (L.centre - h),
               L.along * L.to + L.across * (L.centre + h), L.along * L.from + L.across * (L.centre + h)};
    if (signedArea(L.floor) < 0)
        std::reverse(L.floor.begin(), L.floor.end());
    L.valid = true;
    return L;
}

bool applyBonusRoom(Project &p, QString *problem)
{
    const Id existing = bonusRoomLevel(p);
    if (!p.roof.bonus.enabled) {
        if (existing)
            p.removeLevel(existing);
        return true;
    }
    const BonusRoomLayout L = bonusRoomLayout(p);
    if (!L.valid) {
        if (problem)
            *problem = L.problem;
        return false;
    }
    Id levelId = existing;
    if (!levelId) {
        Level l;
        l.name = QStringLiteral("Bonus room");
        l.elevation = L.floorZ;
        l.height = L.ceiling + kAtticChordDepth;
        l.attic = true;
        levelId = p.addLevel(l);
    } else {
        Level l = *p.level(levelId);
        l.elevation = L.floorZ;
        l.height = L.ceiling + kAtticChordDepth;
        p.replaceLevel(l);
    }

    // Knee walls, rebuilt each time; anything else drawn on the floor stays.
    std::vector<Id> old;
    for (const Wall &w : p.walls())
        if (w.level == levelId && w.kneeWall)
            old.push_back(w.id);
    for (Id id : old)
        p.removeWall(id);
    const double off = L.width / 2 + kKneeWallThickness / 2;
    auto wall = [&](Vec2 a, Vec2 b, double height) {
        Wall w = p.makeWall(a, b, WallKind::Interior);
        w.level = levelId;
        w.thickness = kKneeWallThickness;
        w.height = height;
        w.kneeWall = true;
        p.addWall(w);
    };
    const Vec2 u = L.along, n = L.across;
    const double from = L.from - kKneeWallThickness, to = L.to + kKneeWallThickness;
    wall(u * from + n * (L.centre - off), u * to + n * (L.centre - off), L.kneeHeight);
    wall(u * to + n * (L.centre + off), u * from + n * (L.centre + off), L.kneeHeight);
    // Ends short of a gable get a wall across, up to the flat ceiling.
    double gLo = 1e18, gHi = -1e18;
    for (const Wall &w : p.walls())
        if (w.kind == WallKind::Exterior && w.level == roofLevel(p))
            for (Vec2 v : {w.start, w.end}) {
                gLo = std::min(gLo, dot(v, u));
                gHi = std::max(gHi, dot(v, u));
            }
    const double endOff = off + kKneeWallThickness / 2;
    if (L.from - gLo > units::inches(12))
        wall(u * (L.from - kKneeWallThickness / 2) + n * (L.centre + endOff), u * (L.from - kKneeWallThickness / 2) + n * (L.centre - endOff), L.ceiling);
    if (gHi - L.to > units::inches(12))
        wall(u * (L.to + kKneeWallThickness / 2) + n * (L.centre - endOff), u * (L.to + kKneeWallThickness / 2) + n * (L.centre + endOff), L.ceiling);

    // The room: kept (with its name and finishes) if there is one, its outline and ceiling updated.
    const Room *existingRoom = nullptr;
    for (const Room &r : p.rooms())
        if (r.level == levelId) {
            existingRoom = &r;
            break;
        }
    Room room = existingRoom ? *existingRoom : p.makeRoom(L.floor, QStringLiteral("Bonus room"));
    room.level = levelId;
    room.boundary = L.floor;
    room.ceiling = CeilingKind::Vaulted;
    room.vaultPitch = L.pitch;
    room.vaultTop = L.ceiling;
    room.vaultAlong = L.along;
    room.ceilingHeight = L.kneeHeight;
    room.floorKind = RoomFloor::House;
    if (existingRoom)
        p.replaceRoom(room);
    else
        p.addRoom(room);
    return true;
}

QStringList bonusRoomNotes(const Project &p, const BonusRoomLayout &L)
{
    QStringList notes;
    if (!L.valid)
        return {L.problem};
    auto len = [&](double mm) { return units::formatLength(mm, p.unitSystem); };
    auto sqft = [&](double mm2) { return units::formatArea(mm2, p.unitSystem); };
    notes << QStringLiteral("%1 x %2 room, %3 knee walls, sloped ceiling up to a %4 flat ceiling %5 wide.")
                 .arg(len(L.width), len(L.length()), len(L.kneeHeight), len(L.ceiling), len(L.flatWidth));
    notes << QStringLiteral("Floor area %1; %2 with 5' or more of headroom (what counts as floor area); %3 with 7' or more.")
                 .arg(sqft(L.area), sqft(L.area5), sqft(L.area7));
    const bool halfAt7 = L.area7 >= 0.5 * L.area5;
    notes << (halfAt7 ? QStringLiteral("Meets the code's ceiling rule: 7' or more over at least half the floor area.")
                      : QStringLiteral("Under the code's ceiling rule: 7' should cover at least half the floor area. Raise the ceiling, "
                                       "make the room narrower, or use a steeper roof."));
    notes << QStringLiteral("Room-in-attic trusses: 2x12 bottom chords as floor joists, posts at the knee walls, collar ties at the "
                            "ceiling. Order from the truss maker with this room size; they'll stamp the design.");
    notes << QStringLiteral("A habitable bonus room needs a stair (not a ladder), an egress window or door, heat and light.");
    return notes;
}

} // namespace hewn
