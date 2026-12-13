#include "newproject.h"
#include "plandims.h"

#include <algorithm>
#include <limits>

namespace hewn {

FoundationSettings NewHouseOptions::guidedFoundation(FoundationKind kind)
{
    FoundationSettings f;
    f.kind = kind;
    f.wallHeight = units::inches(48);   // top of footing to top of wall
    f.stemHeight = units::inches(6);    // showing above grade
    f.slabAboveGrade = units::inches(6);
    f.footingWidth = units::inches(24);
    f.footingDepth = units::inches(8);
    return f;
}

namespace {

// The footprint is to the outside of the walls, as builders read it and as the
// templates and the plan's dimensions measure it: the centre lines sit in by that much.
void outlineWalls(Project &p, double width, double depth)
{
    Wall typical;
    typical.kind = WallKind::Exterior;
    typical.thickness = p.defaults.exteriorWallThickness;
    const double h = dimensionFaceOffset(p, typical);
    const Vec2 c[4] = {{h, h}, {width - h, h}, {width - h, depth - h}, {h, depth - h}};
    for (int i = 0; i < 4; ++i)
        p.addWall(p.makeWall(c[i], c[(i + 1) % 4], WallKind::Exterior));
}

} // namespace

Project buildNewHouse(const NewHouseOptions &o, const HouseBrief &briefIn, QStringList *notes)
{
    Project p;
    switch (o.start) {
    case HouseStart::Blank: {
        p.defaults.wallHeight = std::max(o.wallHeight, units::feet(6));
        // The first floor was made with the stock wall height; give it the chosen one.
        Level first = p.levels().front();
        first.height = p.defaults.wallHeight + p.defaults.floorStructure;
        p.replaceLevel(first);
        const int stories = std::clamp(o.stories, 1, 3);
        const double width = std::max(o.width, units::feet(8)), depth = std::max(o.depth, units::feet(8));
        for (int i = 0; i < stories; ++i) {
            if (i > 0)
                p.setActiveLevel(p.addLevelAbove());
            if (o.drawOutline)
                outlineWalls(p, width, depth);
        }
        p.setActiveLevel(p.levels().front().id);
        break;
    }
    case HouseStart::Brief: {
        HouseBrief b = briefIn;
        b.width = o.width / units::feet(1);
        b.depth = o.depth / units::feet(1);
        b.stories = std::clamp(o.stories, 1, 2);
        if (o.stories > 2 && notes)
            notes->append(QStringLiteral("A plan from a brief has at most two floors."));
        p = buildHouse(b, notes);
        break;
    }
    case HouseStart::Template:
        p = buildTemplate(o.starter);
        break;
    }
    p.foundation = o.foundation;
    p.info.projectName = o.name.trimmed();
    return p;
}

TemplateSize templateSize(StarterTemplate kind)
{
    const Project p = buildTemplate(kind);
    TemplateSize s;
    s.stories = 0;
    for (const Level &l : p.levels())
        s.stories += l.elevation >= 0 && !l.attic ? 1 : 0;
    // To the outside of the walls, measured as the plan's dimensions are.
    double x0 = std::numeric_limits<double>::max(), y0 = x0, x1 = -x0, y1 = -x0;
    for (const Wall &w : p.walls()) {
        if (w.kind != WallKind::Exterior)
            continue;
        const double h = dimensionFaceOffset(p, w);
        for (const Vec2 &v : {w.start, w.end}) {
            x0 = std::min(x0, v.x - h);
            y0 = std::min(y0, v.y - h);
            x1 = std::max(x1, v.x + h);
            y1 = std::max(y1, v.y + h);
        }
    }
    if (x1 > x0) {
        s.width = x1 - x0;
        s.depth = y1 - y0;
    }
    return s;
}

namespace barn {

QString barnStartName(BarnStart s)
{
    switch (s) {
    case BarnStart::EmptyShell: return QStringLiteral("Empty shell");
    case BarnStart::Shop: return QStringLiteral("Shop or garage");
    case BarnStart::EquipmentShed: return QStringLiteral("Equipment shed with a lean-to");
    }
    return {};
}

QString barnStartDescription(BarnStart s)
{
    switch (s) {
    case BarnStart::EmptyShell: return QStringLiteral("Posts, girts, trusses and steel with no doors or windows yet. Place your own.");
    case BarnStart::Shop:
        return QStringLiteral("An overhead door on one endwall, a walk door near the front corner and a window on each side.");
    case BarnStart::EquipmentShed:
        return QStringLiteral("A wide sliding door on one endwall, a walk door, and an open 12' lean-to along the back.");
    }
    return {};
}

PoleBarn buildNewBarn(const NewBarnOptions &o)
{
    using units::feet;
    using units::inches;
    PoleBarn b;
    if (!o.name.trimmed().isEmpty())
        b.name = o.name.trimmed();
    b.width = std::max(o.width, feet(12));
    b.length = std::max(o.length, feet(12));
    b.eaveHeight = std::max(o.eaveHeight, feet(8));
    b.pitch = std::clamp(o.pitch, 1.0, 12.0);
    b.slab = o.slab;

    // A door as wide as the endwall comfortably takes, in whole feet, with 2' or more each side.
    const auto doorWidth = [&](double most) {
        return std::max(feet(8), std::min(most, std::floor((b.width - feet(4)) / feet(1)) * feet(1)));
    };
    // As tall as the eave allows, leaving 2' for the header and girts above.
    const double doorHeight = std::max(feet(7), std::min(feet(14), b.eaveHeight - feet(2)));
    const double walkAt = std::max(feet(2), b.length - feet(6));  // the walk door near the front right corner
    switch (o.start) {
    case BarnStart::EmptyShell:
        break;
    case BarnStart::Shop: {
        const double w = doorWidth(feet(12));
        b.openings.push_back({OpeningKind::Overhead, Wall::Right, (b.width - w) / 2, w, std::min(doorHeight, feet(10)), 0});
        b.openings.push_back({OpeningKind::WalkDoor, Wall::Front, walkAt, inches(36), inches(80), 0});
        b.openings.push_back({OpeningKind::Window, Wall::Front, std::min(feet(10), b.length / 3), inches(36), inches(36), inches(48)});
        b.openings.push_back({OpeningKind::Window, Wall::Back, b.length / 2 - inches(18), inches(36), inches(36), inches(48)});
        break;
    }
    case BarnStart::EquipmentShed: {
        const double w = doorWidth(feet(20));
        b.openings.push_back({OpeningKind::Sliding, Wall::Right, (b.width - w) / 2, w, doorHeight, 0});
        b.openings.push_back({OpeningKind::WalkDoor, Wall::Front, walkAt, inches(36), inches(80), 0});
        AddOn lean;
        lean.kind = AddOnKind::LeanTo;
        lean.wall = Wall::Back;
        lean.depth = feet(12);
        lean.enclosed = false;
        lean.slab = false;
        b.addOns.push_back(lean);
        break;
    }
    }
    return b;
}

} // namespace barn

} // namespace hewn
