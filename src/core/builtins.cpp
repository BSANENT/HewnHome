#include "builtins.h"

#include "editing.h"
#include "ceiling.h"
#include "fixtures.h"
#include "materials.h"
#include "roof.h"
#include "units.h"

#include <algorithm>
#include <map>
#include <cmath>

namespace hewn {

namespace {

double in(double v) { return units::inches(v); }
double crossZ(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }

// The wall running along a-b (its centre line on the segment's line, covering
// its middle), or null.
const Wall *wallAlong(const Project &p, Id level, Vec2 a, Vec2 b)
{
    const double len = distance(a, b);
    if (len < 1)
        return nullptr;
    const Vec2 d = (b - a) * (1.0 / len), mid = (a + b) * 0.5;
    const Wall *best = nullptr;
    double bestLen = 0;
    for (const Wall &w : p.walls()) {
        if (w.level != level || w.length() < 1)
            continue;
        const Vec2 wd = (w.end - w.start).normalized();
        if (std::abs(crossZ(wd, d)) > 0.02)
            continue;
        if (distance(closestPointOnSegment(mid, w.start, w.end), mid) > 2.0)
            continue;
        if (w.length() > bestLen) {
            bestLen = w.length();
            best = &w;
        }
    }
    return best;
}

Vec2 lineIntersect(Vec2 p, Vec2 d, Vec2 q, Vec2 e)
{
    const double den = crossZ(d, e);
    if (std::abs(den) < 1e-9)
        return q;  // parallel: keep the second line's start
    const double t = crossZ(q - p, e) / den;
    return p + d * t;
}

// A room's outline counter-clockwise, and each side moved in to the face of the
// wall along it.
struct Inside {
    Polygon outline;           // centre lines, counter-clockwise
    Polygon faces;             // inside faces, corner i between sides i-1 and i
    std::vector<Vec2> inward;  // per side
    std::vector<bool> door;    // a door or opening in the wall along this side
    std::vector<bool> exterior;
};

Inside insideOf(const Project &p, const Room &room)
{
    Inside in;
    in.outline = room.boundary;
    if (signedArea(in.outline) < 0)
        std::reverse(in.outline.begin(), in.outline.end());
    const size_t n = in.outline.size();
    std::vector<Vec2> lineP(n), lineD(n);
    in.inward.resize(n);
    in.door.assign(n, false);
    in.exterior.assign(n, false);
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = in.outline[i], b = in.outline[(i + 1) % n];
        const Vec2 d = (b - a).normalized(), nrm = d.perpendicular();
        const Wall *w = wallAlong(p, room.level, a, b);
        const double half = w ? w->thickness / 2 : 0.0;
        in.exterior[i] = w && w->kind == WallKind::Exterior;
        lineP[i] = a + nrm * half;
        lineD[i] = d;
        in.inward[i] = nrm;
        const double len = distance(a, b);
        for (const Opening &o : p.openings()) {
            if (o.kind != OpeningKind::Door)
                continue;
            const Wall *host = p.wall(o.wallId);
            if (!host || host->level != room.level)
                continue;
            const Vec2 c = host->start + (host->end - host->start).normalized() * o.offset;
            const double across = std::abs(dot(c - a, nrm)), along = dot(c - a, d);
            if (across < host->thickness && along > -o.width / 2 && along < len + o.width / 2)
                in.door[i] = true;
        }
    }
    in.faces.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const size_t prev = (i + n - 1) % n;
        in.faces[i] = lineIntersect(lineP[prev], lineD[prev], lineP[i], lineD[i]);
    }
    return in;
}

// How deep the room is across its narrowest way, inside the walls.
double narrowest(const Inside &in)
{
    const size_t n = in.faces.size();
    double best = 1e18;
    for (size_t i = 0; i < n; ++i) {
        double far = 0;
        for (Vec2 v : in.faces)
            far = std::max(far, dot(v - in.faces[i], in.inward[i]));
        best = std::min(best, far);
    }
    return best;
}

Fixture fitting(Project &p, const Room &room, FixtureKind kind, Vec2 a, Vec2 b, Vec2 inward)
{
    const Vec2 mid = (a + b) * 0.5;
    Fixture f = p.makeFixture(kind, mid, inward);
    f.level = room.level;
    f.layer = p.layerForFixture(kind);
    f.width = distance(a, b);
    f.position = mid + inward * (f.depth / 2);
    return f;
}

bool convex(const Polygon &poly)
{
    const size_t n = poly.size();
    int sign = 0;
    for (size_t i = 0; i < n; ++i) {
        const double c = crossZ(poly[(i + 1) % n] - poly[i], poly[(i + 2) % n] - poly[(i + 1) % n]);
        if (std::abs(c) < 1e-6)
            continue;
        const int s = c > 0 ? 1 : -1;
        if (sign && s != sign)
            return false;
        sign = s;
    }
    return true;
}

// One outline around pieces that tile a region edge to edge: every edge split
// where another piece's corner sits on it, the edges two pieces share dropped,
// and what is left chained into a loop. Empty when it doesn't come out as one loop.
Polygon mergePieces(const std::vector<Polygon> &pieces)
{
    std::vector<Vec2> corners;
    for (const Polygon &q : pieces)
        corners.insert(corners.end(), q.begin(), q.end());
    std::vector<std::pair<Vec2, Vec2>> edges;
    for (Polygon q : pieces) {
        if (signedArea(q) < 0)
            std::reverse(q.begin(), q.end());
        for (size_t i = 0; i < q.size(); ++i) {
            const Vec2 a = q[i], b = q[(i + 1) % q.size()];
            const double len = distance(a, b);
            if (len < 0.5)
                continue;
            const Vec2 d = (b - a) * (1.0 / len);
            std::vector<double> cuts{0, len};
            for (Vec2 c : corners) {
                const double t = dot(c - a, d);
                if (t > 0.5 && t < len - 0.5 && std::abs(crossZ(d, c - a)) < 0.5)
                    cuts.push_back(t);
            }
            std::sort(cuts.begin(), cuts.end());
            for (size_t k = 0; k + 1 < cuts.size(); ++k)
                if (cuts[k + 1] - cuts[k] > 0.5)
                    edges.push_back({a + d * cuts[k], a + d * cuts[k + 1]});
        }
    }
    auto same = [](Vec2 u, Vec2 v) { return distance(u, v) < 0.5; };
    std::vector<bool> gone(edges.size(), false);
    for (size_t i = 0; i < edges.size(); ++i)
        for (size_t j = i + 1; j < edges.size() && !gone[i]; ++j)
            if (!gone[j] && same(edges[i].first, edges[j].second) && same(edges[i].second, edges[j].first))
                gone[i] = gone[j] = true;
    std::vector<std::pair<Vec2, Vec2>> left;
    for (size_t i = 0; i < edges.size(); ++i)
        if (!gone[i])
            left.push_back(edges[i]);
    if (left.size() < 3)
        return {};
    Polygon loop{left.front().first};
    Vec2 at = left.front().second;
    std::vector<bool> used(left.size(), false);
    used[0] = true;
    for (size_t step = 1; step < left.size(); ++step) {
        size_t next = left.size();
        for (size_t i = 0; i < left.size(); ++i)
            if (!used[i] && same(left[i].first, at)) {
                next = i;
                break;
            }
        if (next == left.size())
            return {};
        used[next] = true;
        loop.push_back(left[next].first);
        at = left[next].second;
    }
    if (!same(at, loop.front()))
        return {};
    // Drop corners on a straight run.
    Polygon out;
    for (size_t i = 0; i < loop.size(); ++i) {
        const Vec2 p = loop[(i + loop.size() - 1) % loop.size()], c = loop[i], nx = loop[(i + 1) % loop.size()];
        if (std::abs(crossZ((c - p).normalized(), (nx - c).normalized())) > 1e-4)
            out.push_back(c);
    }
    return out;
}

// Takes the closet out of any room it was drawn inside, so floor areas don't count it twice.
void carveOut(Project &p, Id level, const Polygon &rect)
{
    const size_t n = rect.size();
    for (size_t i = 0; i < n; ++i)
        splitRoomsAlong(p, rect[i], rect[(i + 1) % n]);
    const Vec2 mid = centroid(rect);
    const double rectArea = std::abs(area(rect));
    const std::vector<Room> rooms = p.rooms();
    for (const Room &r : rooms) {
        if (r.level != level || r.boundary.size() < 3)
            continue;
        const double a = std::abs(area(r.boundary));
        if (containsPoint(rect, labelPoint(r.boundary)) && a <= rectArea * 1.05) {
            p.removeRoom(r.id);  // the piece split off where the closet goes
            continue;
        }
        if (!containsPoint(r.boundary, mid) || !convex(r.boundary))
            continue;
        const std::vector<Polygon> pieces = subtractConvex(r.boundary, rect);
        if (pieces.empty() || (pieces.size() == 1 && std::abs(area(pieces.front()) - a) < 1))
            continue;
        const Polygon merged = mergePieces(pieces);
        if (merged.size() >= 3) {
            Room cut = r;
            cut.boundary = merged;
            p.replaceRoom(cut);
        }
    }
}

} // namespace

ClosetParts closetParts(const Fixture &f)
{
    ClosetParts c;
    switch (f.kind) {
    case FixtureKind::ClosetShelfRod:
        c.shelves = {f.height};
        c.rods = {std::max(in(30), f.height - in(3))};
        break;
    case FixtureKind::ClosetDoubleRod:
        c.shelves = {f.height};
        c.rods = {std::min(closet::kHighRod, f.height - in(3)), closet::kLowRod};
        break;
    case FixtureKind::ClosetShelves:
        c.shelfDepth = f.depth;
        for (double z = closet::kTowerShelfStep; z < f.height - in(1); z += closet::kTowerShelfStep)
            c.shelves.push_back(z);
        c.shelves.push_back(f.height);
        break;
    default: break;
    }
    return c;
}

QString closetStyleName(ClosetStyle s)
{
    switch (s) {
    case ClosetStyle::Auto: return QStringLiteral("Sized to the space");
    case ClosetStyle::ReachIn: return QStringLiteral("Reach-in");
    case ClosetStyle::WalkIn: return QStringLiteral("Walk-in");
    }
    return {};
}

ClosetStyle closetStyleFor(const Project &p, const Room &room)
{
    if (room.boundary.size() < 3)
        return ClosetStyle::ReachIn;
    return narrowest(insideOf(p, room)) < in(54) ? ClosetStyle::ReachIn : ClosetStyle::WalkIn;
}

std::vector<Fixture> fitClosetShelving(Project &p, const Room &room, ClosetStyle style)
{
    std::vector<Fixture> out;
    if (room.boundary.size() < 3)
        return out;
    const Inside in = insideOf(p, room);
    const size_t n = in.faces.size();
    if (style == ClosetStyle::Auto)
        style = narrowest(in) < units::inches(54) ? ClosetStyle::ReachIn : ClosetStyle::WalkIn;
    auto side = [&](size_t i) { return std::pair{in.faces[i], in.faces[(i + 1) % n]}; };
    auto sideLen = [&](size_t i) { return distance(in.faces[i], in.faces[(i + 1) % n]); };
    // A side straight across from a door: the back wall.
    auto facesDoor = [&](size_t i) {
        for (size_t j = 0; j < n; ++j)
            if (j != i && in.door[j] && dot(in.inward[i], in.inward[j]) < -0.99)
                return true;
        return false;
    };
    const bool anyDoor = std::find(in.door.begin(), in.door.end(), true) != in.door.end();

    if (style == ClosetStyle::ReachIn) {
        size_t best = n;
        double bestScore = -1;
        for (size_t i = 0; i < n; ++i) {
            if (in.door[i] || sideLen(i) < units::inches(18))
                continue;
            const double score = sideLen(i) + (facesDoor(i) ? 1e7 : 0);
            if (score > bestScore) {
                bestScore = score;
                best = i;
            }
        }
        if (best < n) {
            const auto [a, b] = side(best);
            out.push_back(fitting(p, room, FixtureKind::ClosetShelfRod, a, b, in.inward[best]));
        }
        return out;
    }

    // Walk-in: every side without a door, long enough for hangers.
    std::vector<bool> use(n, false);
    for (size_t i = 0; i < n; ++i)
        use[i] = !in.door[i] && sideLen(i) >= closet::kHangDepth;
    if (!anyDoor) {
        // No door yet: leave the shortest side open for one.
        size_t shortest = n;
        for (size_t i = 0; i < n; ++i)
            if (use[i] && (shortest == n || sideLen(i) < sideLen(shortest) - 1))
                shortest = i;
        if (shortest < n)
            use[shortest] = false;
    }
    // Keep a 28" aisle: of two sides facing each other too closely, the shorter goes bare.
    const double aisle = 2 * closet::kHangDepth + units::inches(28);
    for (size_t i = 0; i < n; ++i)
        for (size_t j = i + 1; j < n; ++j)
            if (use[i] && use[j] && dot(in.inward[i], in.inward[j]) < -0.99 &&
                dot(in.faces[j] - in.faces[i], in.inward[i]) < aisle)
                use[sideLen(i) >= sideLen(j) - 1 ? j : i] = false;
    // The back wall: across from the door, or else the longest.
    size_t back = n;
    for (size_t i = 0; i < n; ++i)
        if (use[i] && (back == n || (facesDoor(i) && !facesDoor(back)) || (facesDoor(i) == facesDoor(back) && sideLen(i) > sideLen(back) + 1)))
            back = i;
    bool doubled = false;
    for (size_t i = 0; i < n; ++i) {
        if (!use[i])
            continue;
        auto [a, b] = side(i);
        const Vec2 d = (b - a).normalized();
        // Where two runs meet in a corner, the back wall (or the longer) runs into it.
        const size_t prev = (i + n - 1) % n, next = (i + 1) % n;
        auto keeps = [&](size_t me, size_t other) {
            if (!use[other])
                return true;
            if (me == back)
                return true;
            if (other == back)
                return false;
            return sideLen(me) > sideLen(other) + 1 || (std::abs(sideLen(me) - sideLen(other)) <= 1 && me < other);
        };
        if (!keeps(i, prev))
            a = a + d * closet::kHangDepth;
        if (!keeps(i, next))
            b = b - d * closet::kHangDepth;
        if (distance(a, b) < units::inches(18) || dot(b - a, d) <= 0)
            continue;
        FixtureKind kind = FixtureKind::ClosetShelfRod;
        if (i != back && !doubled) {
            kind = FixtureKind::ClosetDoubleRod;  // one side for shirts and pants
            doubled = true;
        }
        out.push_back(fitting(p, room, kind, a, b, in.inward[i]));
    }
    return out;
}

int refitClosetShelving(Project &p, Id roomId, ClosetStyle style)
{
    const Room *r = p.room(roomId);
    if (!r)
        return 0;
    const Room room = *r;
    std::vector<Id> old;
    for (const Fixture &f : p.fixtures())
        if (f.level == room.level && isClosetFitting(f.kind) && containsPoint(room.boundary, f.position))
            old.push_back(f.id);
    for (Id id : old)
        p.removeFixture(id);
    const std::vector<Fixture> fits = fitClosetShelving(p, room, style);
    for (const Fixture &f : fits)
        p.addFixture(f);
    return int(fits.size());
}

Id addCloset(Project &p, const Polygon &drawn, ClosetStyle style)
{
    if (drawn.size() < 3)
        return 0;
    Polygon rect = drawn;
    if (signedArea(rect) < 0)
        std::reverse(rect.begin(), rect.end());
    const size_t n = rect.size();
    for (size_t i = 0; i < n; ++i)
        if (distance(rect[i], rect[(i + 1) % n]) < units::feet(2) - 1)
            return 0;
    const Id level = p.activeLevel();
    // Walls first, where none run yet.
    for (size_t i = 0; i < n; ++i)
        for (const auto &[a, b] : uncoveredStretches(p, rect[i], rect[(i + 1) % n]))
            p.addWall(p.makeWall(a, b, WallKind::Interior));
    carveOut(p, level, rect);
    Room room = p.makeRoom(rect, QStringLiteral("Closet"));
    room.level = level;
    room.type = RoomType::Closet;
    if (style == ClosetStyle::Auto)
        style = closetStyleFor(p, room);
    if (style == ClosetStyle::WalkIn)
        room.name = QStringLiteral("Walk-in closet");
    room.floor = FloorFinish::Carpet;
    room.showLabel = true;

    // The door: on a side facing another room, not in an exterior wall. A
    // reach-in opens along its length, a walk-in on a short side.
    size_t doorSide = n;
    double bestScore = -1e18;
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = rect[i], b = rect[(i + 1) % n];
        const Wall *w = wallAlong(p, level, a, b);
        if (!w || w->kind == WallKind::Exterior)
            continue;
        const double len = distance(a, b);
        const Vec2 out = (b - a).normalized().perpendicular() * -1.0;
        const Vec2 probe = (a + b) * 0.5 + out * units::feet(2);
        bool roomBeyond = false;
        for (const Room &r : p.rooms())
            roomBeyond |= r.level == level && containsPoint(r.boundary, probe);
        const double score = (roomBeyond ? 1e7 : 0) + (style == ClosetStyle::ReachIn ? len : -len);
        if (score > bestScore) {
            bestScore = score;
            doorSide = i;
        }
    }
    if (doorSide < n) {
        const Vec2 a = rect[doorSide], b = rect[(doorSide + 1) % n];
        if (const Wall *w = wallAlong(p, level, a, b)) {
            const Vec2 mid = (a + b) * 0.5, wd = (w->end - w->start).normalized();
            const double clear = distance(a, b) - p.defaults.interiorWallThickness - units::inches(6);
            Opening o = p.makeOpening(w->id, OpeningKind::Door, dot(mid - w->start, wd));
            if (style == ClosetStyle::ReachIn) {
                o.doorStyle = DoorStyle::Bifold;
                double width = units::inches(24);
                for (double s : {24.0, 30.0, 36.0, 48.0, 60.0, 72.0})
                    if (units::inches(s) <= clear)
                        width = units::inches(s);
                o.width = width;
            } else {
                o.doorStyle = DoorStyle::Hinged;
                o.width = clear >= units::inches(30) ? units::inches(30) : units::inches(24);
            }
            if (o.width <= clear + units::inches(6))
                p.addOpening(o);
        }
    }
    p.addRoom(room);
    for (const Fixture &f : fitClosetShelving(p, room, style))
        p.addFixture(f);
    return room.id;
}

FireplaceParts fireplaceShape(const Fixture &f)
{
    FireplaceParts fp;
    if (!isFireplace(f.kind))
        return fp;
    const Vec2 fw = f.facing.normalized(), side{fw.y, -fw.x};
    const Vec2 frontMid = f.position + fw * (f.depth / 2);
    fp.openingWidth = std::clamp(f.width - in(18), in(24), in(48));
    fp.openingBottom = in(8);
    fp.openingTop = fp.openingBottom + in(26);
    fp.mantel = std::max(fp.openingTop + in(12), f.height);
    // IRC R1001.10: bigger openings need a deeper hearth that runs further past the sides.
    const bool big = fp.openingWidth * (fp.openingTop - fp.openingBottom) >= 6 * units::feet(1) * units::feet(1);
    const double depth = big ? in(20) : in(16), past = big ? in(12) : in(8);
    const double hw = std::min(f.width / 2 + in(2), fp.openingWidth / 2 + past);
    fp.hearth = {frontMid - side * hw, frontMid + side * hw, frontMid + side * hw + fw * depth, frontMid - side * hw + fw * depth};
    return fp;
}

FireplaceParts fireplaceParts(const Project &p, const Fixture &f, bool chaseHeight)
{
    FireplaceParts fp = fireplaceShape(f);
    if (!isFireplace(f.kind))
        return fp;
    const Vec2 fw = f.facing.normalized(), side{fw.y, -fw.x};
    const Vec2 backMid = f.position - fw * (f.depth / 2);
    // The wall behind.
    for (const Wall &w : p.walls()) {
        if (w.level != f.level || w.length() < 1)
            continue;
        const Vec2 c = closestPointOnSegment(backMid, w.start, w.end);
        if (distance(c, backMid) < w.thickness / 2 + in(2) && std::abs(crossZ((w.end - w.start).normalized(), side)) < 0.05) {
            fp.wallThickness = w.thickness;
            break;
        }
    }
    if (f.kind != FixtureKind::FireplaceChase)
        return fp;
    // The chase: 24" out from the wall's outside face, 2" wider than the surround each side.
    const double t = fp.wallThickness > 0 ? fp.wallThickness : p.defaults.exteriorWallThickness;
    const Vec2 face = backMid - fw * t, outer = face - fw * in(24);
    const double cw = f.width / 2 + in(2);
    fp.chase = {face - side * cw, face + side * cw, outer + side * cw, outer - side * cw};
    if (!chaseHeight)
        return fp;
    // Up past the roof: 2' over the highest roof above the chase.
    const Level *lvl = p.level(f.level);
    const double floorZ = lvl ? lvl->elevation : 0.0;
    double wallTop = p.defaults.wallHeight;
    for (const Wall &w : p.walls())
        if (w.level == f.level)
            wallTop = std::max(wallTop, w.height);
    double top = floorZ + wallTop + units::feet(3);
    if (p.roof.enabled) {
        const RoofModel roof = buildRoof(p);
        if (roof.valid()) {
            double highest = -1e18;
            for (Vec2 v : fp.chase) {
                double z = 0;
                if (roofHeightAt(roof, v, z))
                    highest = std::max(highest, z);
            }
            double z = 0;
            if (roofHeightAt(roof, backMid, z))
                highest = std::max(highest, z);
            if (highest > -1e17)
                top = std::max(top, highest + units::feet(2));
        }
    }
    fp.chaseTop = top - floorZ;
    return fp;
}

void addBuiltInMaterials(const Project &p, std::vector<MaterialLine> &lines)
{
    const QString closets = QStringLiteral("Closets and built-ins"), fire = QStringLiteral("Fireplaces");
    auto add = [&](const QString &cat, const QString &item, double q, const QString &unit, const QString &note = {}) {
        if (q > 0)
            lines.push_back({cat, item, q, unit, note});
    };
    auto inchesText = [](double mm) { return QStringLiteral("%1\"").arg(std::lround(mm / 25.4)); };
    const double ft = units::feet(1);
    double shelfFt = 0, rodFt = 0, cleatFt = 0;
    int brackets = 0, sockets = 0;
    std::map<QString, int> pieces;  // built-ins and towers by size
    double hearthSqFt = 0, surroundSqFt = 0;
    int studs = 0, chaseSheets = 0, caps = 0;
    double chaseSiding = 0;
    for (const Fixture &f : p.fixtures()) {
        if (f.phase != Phase::New)
            continue;
        if (f.kind == FixtureKind::ClosetShelfRod || f.kind == FixtureKind::ClosetDoubleRod) {
            const ClosetParts c = closetParts(f);
            shelfFt += f.width / ft * double(c.shelves.size());
            rodFt += f.width / ft * double(c.rods.size());
            cleatFt += (f.width + 2 * closet::kShelfDepth) / ft * double(c.shelves.size());
            const int mid = std::max(0, int(std::ceil(f.width / units::inches(32))) - 1);  // a bracket at least every 32"
            brackets += mid * int(c.rods.size());
            sockets += int(c.rods.size());
        } else if (f.kind == FixtureKind::ClosetShelves) {
            ++pieces[QStringLiteral("Closet shelf tower, %1 x %2").arg(inchesText(f.width), inchesText(f.height))];
        } else if (f.kind == FixtureKind::BuiltInBookcase) {
            ++pieces[QStringLiteral("Built-in bookcase, %1 wide x %2").arg(inchesText(f.width), inchesText(f.height))];
        } else if (f.kind == FixtureKind::BuiltInBench) {
            ++pieces[QStringLiteral("Built-in bench, %1 wide").arg(inchesText(f.width))];
            ++pieces[QStringLiteral("Bench cushion, %1").arg(inchesText(f.width))];
        } else if (isFireplace(f.kind)) {
            const FireplaceParts fp = fireplaceParts(p, f);
            add(fire, QStringLiteral("Direct-vent gas fireplace, %1 glass").arg(inchesText(fp.openingWidth)), 1, QStringLiteral("pcs"),
                QStringLiteral("Hearth and clearances to the maker's listing"));
            add(fire, QStringLiteral("Direct-vent pipe kit"), 1, QStringLiteral("pcs"),
                f.kind == FixtureKind::FireplaceChase ? QStringLiteral("Up the chase") : QStringLiteral("Through the wall behind"));
            add(fire, QStringLiteral("Mantel shelf, %1").arg(inchesText(f.width + units::inches(2))), 1, QStringLiteral("pcs"));
            hearthSqFt += std::abs(area(fp.hearth)) / (ft * ft);
            surroundSqFt += (f.width * (fp.mantel - units::inches(2)) - fp.openingWidth * (fp.openingTop - fp.openingBottom)) / (ft * ft);
            if (fp.chase.size() == 4) {
                const double w = distance(fp.chase[0], fp.chase[1]), d = distance(fp.chase[1], fp.chase[2]);
                const double perimeter = w + 2 * d, h = fp.chaseTop + units::inches(8);
                const double outside = perimeter * h / (ft * ft);
                studs += (int(std::ceil(perimeter / units::inches(16))) + 3) * int(std::ceil(h / units::feet(8)));
                chaseSheets += int(std::ceil(outside / 32.0));
                chaseSiding += outside;
                ++caps;
            }
        }
    }
    if (shelfFt > 0) {
        add(closets, QStringLiteral("Closet shelf, 12\" deep"), std::ceil(shelfFt * 1.1), QStringLiteral("lin ft"),
            QStringLiteral("Painted 1x12 or melamine, cut to fit"));
        add(closets, QStringLiteral("Closet rod, 1 5/16\" round"), std::ceil(rodFt * 1.1), QStringLiteral("lin ft"));
        add(closets, QStringLiteral("1x4 closet cleat"), std::ceil(cleatFt * 1.1), QStringLiteral("lin ft"), QStringLiteral("Along the back and ends, under each shelf"));
        add(closets, QStringLiteral("Shelf and rod brackets"), brackets, QStringLiteral("pcs"), QStringLiteral("At least every 32\""));
        add(closets, QStringLiteral("Rod sockets, pair"), sockets, QStringLiteral("pcs"));
    }
    for (const auto &[name, n] : pieces)
        add(closets, name, n, QStringLiteral("pcs"));
    if (hearthSqFt > 0) {
        add(fire, QStringLiteral("Hearth, stone or tile"), std::ceil(hearthSqFt * 1.1), QStringLiteral("sq ft"),
            QStringLiteral("16\" deep and 8\" past each side of the opening (IRC R1001.10)"));
        add(fire, QStringLiteral("Fireplace surround, stone or tile"), std::ceil(surroundSqFt * 1.1), QStringLiteral("sq ft"));
    }
    // Coffers and exposed beams under the ceilings (see ceiling.h).
    std::map<QString, double> beamFt;
    double cofferFt = 0;
    for (const Room &r : p.rooms()) {
        if (r.phase != Phase::New || (r.ceiling != CeilingKind::Coffered && r.beams == CeilingBeams::None))
            continue;
        const CeilingShape c = roomCeiling(p, r);
        cofferFt += ceilingBeamLength(c, true) / ft;
        if (const double lf = ceilingBeamLength(c, false); lf > 0)
            beamFt[QStringLiteral("Box beam, wood, %1 x %2").arg(inchesText(r.beamWidth), inchesText(r.beamDepth))] += lf / ft;
    }
    const QString trim = QStringLiteral("Trim");
    if (cofferFt > 0) {
        add(trim, QStringLiteral("Coffer beams, 2x4 framed and wrapped"), std::ceil(cofferFt * 1.1), QStringLiteral("lin ft"),
            QStringLiteral("Blocked to the ceiling joists, drywall or 1x wrap"));
        add(trim, QStringLiteral("Coffer crown molding"), std::ceil(cofferFt * 2 * 1.15), QStringLiteral("lin ft"), QStringLiteral("Both sides of each beam"));
    }
    for (const auto &[name, lf] : beamFt)
        add(trim, name, std::ceil(lf * 1.1), QStringLiteral("lin ft"), QStringLiteral("Hollow three-sided box, lagged to blocking"));
    if (caps > 0) {
        add(fire, QStringLiteral("Chase studs, 2x4 x 8'"), studs, QStringLiteral("pcs"), QStringLiteral("16\" on centre, with plates"));
        add(fire, QStringLiteral("Chase sheathing, 7/16\" OSB"), chaseSheets, QStringLiteral("sheets"));
        add(fire, QStringLiteral("Chase siding, to match the house"), std::ceil(chaseSiding * 1.1), QStringLiteral("sq ft"));
        add(fire, QStringLiteral("Chase cap, metal"), caps, QStringLiteral("pcs"), QStringLiteral("With a storm collar"));
    }
}

} // namespace hewn
