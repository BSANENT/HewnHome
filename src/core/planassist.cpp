#include "planassist.h"

#include "beams.h"

#include "editing.h"
#include "electrical.h"
#include "finishes.h"
#include "fixtures.h"
#include "framing.h"
#include "plandims.h"
#include "roof.h"
#include "spans.h"
#include "stairs.h"

#include <QObject>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>

namespace hewn {

namespace {

constexpr double kSame = 1.0;
constexpr double kInch = 25.4;
double in(double x) { return x * kInch; }
double ft(double x) { return x * 304.8; }
double cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
QString len(const Project &p, double mm) { return units::formatLength(mm, p.unitSystem); }

std::vector<const Wall *> wallsOn(const Project &p, Id level)
{
    std::vector<const Wall *> out;
    for (const Wall &w : p.walls())
        if (w.level == level)
            out.push_back(&w);
    return out;
}

Vec2 openingCentre(const Wall &w, const Opening &o) { return w.start + (w.end - w.start).normalized() * o.offset; }

// An exterior wall with the outdoors on one side. A wall the Room tool built
// along the first room keeps its exterior kind when a second room is drawn
// against it, so a wall with rooms on both sides counts as inside.
bool onOutside(const Project &p, const Wall &w)
{
    if (w.kind != WallKind::Exterior)
        return false;
    const Vec2 mid = (w.start + w.end) * 0.5, n = (w.end - w.start).normalized().perpendicular() * (w.thickness / 2 + 25.4 * 6);
    return !(roomAt(p, w.level, mid + n) && roomAt(p, w.level, mid - n));
}

double overlapArea(const Polygon &a, const Polygon &b)
{
    // Most pairs are far apart: skip the clipping when the bounding boxes miss.
    auto bounds = [](const Polygon &p) {
        double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
        for (Vec2 v : p)
            x0 = std::min(x0, v.x), y0 = std::min(y0, v.y), x1 = std::max(x1, v.x), y1 = std::max(y1, v.y);
        return std::array<double, 4>{x0, y0, x1, y1};
    };
    const auto A = bounds(a), B = bounds(b);
    if (A[2] <= B[0] || B[2] <= A[0] || A[3] <= B[1] || B[3] <= A[1])
        return 0;
    double rest = 0;
    for (const Polygon &piece : subtractConvex(a, b))
        rest += area(piece);
    return std::max(0.0, area(a) - rest);
}

// A room's outline as an axis-aligned box when it is (nearly) one.
struct Box {
    double x0, y0, x1, y1;
    double w() const { return x1 - x0; }
    double h() const { return y1 - y0; }
};
std::optional<Box> roomBox(const Room &r)
{
    if (r.boundary.size() < 4)
        return std::nullopt;
    Box b{1e18, 1e18, -1e18, -1e18};
    for (Vec2 v : r.boundary) {
        b.x0 = std::min(b.x0, v.x), b.y0 = std::min(b.y0, v.y);
        b.x1 = std::max(b.x1, v.x), b.y1 = std::max(b.y1, v.y);
    }
    if (std::abs(r.area() - b.w() * b.h()) > b.w() * b.h() * 0.03)
        return std::nullopt;
    return b;
}

PlanIssue issue(const QString &category, Id level, Vec2 at, std::vector<Id> ids, const QString &text, bool warning = false)
{
    PlanIssue i;
    i.category = category;
    i.level = level;
    i.at = at;
    i.ids = std::move(ids);
    i.text = text;
    i.warning = warning;
    return i;
}

enum CustomFix { FixSmokeAlarm = 1, FixPlumbingWall = 2, FixNameRoom = 3, FixShowLayer = 4, FixHeaderSpan = 5 };

} // namespace

// ------------------------------------------------------------ wall height by room

double usualWallHeight(const Project &project, Id level)
{
    if (const Level *l = project.level(level); l && l->height > project.defaults.floorStructure + in(60))
        return l->height - project.defaults.floorStructure;
    return project.defaults.wallHeight;
}

std::optional<Id> splitWallAt(Project &project, Id wallId, double along)
{
    const Wall *w = project.wall(wallId);
    if (!w || w->curve || along <= kSame || along >= w->length() - kSame)
        return std::nullopt;  // a curved wall's flat sections are laid out with the curve
    const Vec2 dir = (w->end - w->start).normalized();
    Wall first = *w, second = *w;
    second.id = project.nextId();
    const Vec2 cut = w->start + dir * along;
    first.end = cut;
    second.start = cut;
    std::vector<Opening> moved;
    for (const Opening &o : project.openings())
        if (o.wallId == wallId && o.offset > along) {
            Opening m = o;
            m.wallId = second.id;
            m.offset -= along;
            moved.push_back(m);
        }
    project.replaceWall(first);
    project.addWall(second);
    for (const Opening &m : moved)
        project.replaceOpening(m);
    return second.id;
}

int setRoomPlateHeight(Project &project, Id roomId, double height)
{
    const Room *r0 = project.room(roomId);
    if (!r0)
        return 0;
    Room room = *r0;
    room.plateHeight = std::max(0.0, height);
    project.replaceRoom(room);
    const Id level = room.level;
    const double usual = usualWallHeight(project, level);
    auto plateOf = [&](const Room &r) { return r.plateHeight > 0 ? r.plateHeight : usual; };

    // Walls along this room's sides; split where the room (or a neighbour) ends partway along.
    std::vector<Id> touched;
    for (const Wall *w : wallsOn(project, level)) {
        if (w->kneeWall || w->height < in(60))
            continue;
        const size_t n = room.boundary.size();
        for (size_t k = 0; k < n; ++k)
            if (stretchAlongWall(*w, room.boundary[k], room.boundary[(k + 1) % n], kSame)) {
                touched.push_back(w->id);
                break;
            }
    }
    int changed = 0;
    for (Id id : touched) {
        // Break points: where any room's side along this wall starts or ends.
        std::vector<double> cuts;
        {
            const Wall &w = *project.wall(id);
            for (const Room &r : project.rooms()) {
                if (r.level != level)
                    continue;
                const size_t n = r.boundary.size();
                for (size_t k = 0; k < n; ++k)
                    if (const auto part = stretchAlongWall(w, r.boundary[k], r.boundary[(k + 1) % n], kSame)) {
                        cuts.push_back(part->first);
                        cuts.push_back(part->second);
                    }
            }
        }
        std::sort(cuts.begin(), cuts.end(), std::greater<>());  // from the far end, so earlier offsets stay valid
        std::vector<Id> pieces{id};
        for (double c : cuts) {
            // Only split where the height on either side differs.
            const Wall &w = *project.wall(id);
            const Vec2 dir = (w.end - w.start).normalized(), nrm = dir.perpendicular();
            auto need = [&](double at) {
                double h = 0;
                for (double side : {1.0, -1.0}) {
                    const Vec2 probe = w.start + dir * at + nrm * (side * (w.thickness / 2 + in(6)));
                    if (const Room *r = roomAt(project, level, probe))
                        h = std::max(h, plateOf(*r));
                }
                return h;
            };
            if (std::abs(need(c - in(3)) - need(c + in(3))) < kSame)
                continue;
            if (const auto extra = splitWallAt(project, id, c))
                pieces.push_back(*extra);
        }
        for (Id pid : pieces) {
            Wall w = *project.wall(pid);
            const Vec2 dir = (w.end - w.start).normalized(), nrm = dir.perpendicular();
            const Vec2 mid = (w.start + w.end) * 0.5;
            double h = 0;
            for (double side : {1.0, -1.0})
                if (const Room *r = roomAt(project, level, mid + nrm * (side * (w.thickness / 2 + in(6)))))
                    h = std::max(h, plateOf(*r));
            if (h > 0 && std::abs(w.height - h) > kSame) {
                w.height = h;
                project.replaceWall(w);
                ++changed;
            }
        }
    }
    return changed;
}

// ------------------------------------------------------------ bearing walls

namespace {
std::vector<Id> bearingOn(const Project &p, Id level, int depth)
{
    std::vector<Id> out;
    const OverheadFraming f = overheadLayout(p, level);
    if (!f.valid)
        return out;
    const Level *lvl = p.level(level);
    const bool top = !lvl || p.levels().back().id == level;
    const bool trusses = top && (p.roof.enabled || !p.roofPlanes.empty()) && p.roof.framing == RoofFraming::Trusses;
    const Polygon outline = exteriorOutline(p, level);
    double lo = 1e18, hi = -1e18;
    for (Vec2 v : outline)
        lo = std::min(lo, dot(v, f.direction)), hi = std::max(hi, dot(v, f.direction));
    const double span = hi - lo;
    // Walls on the storey above that bear: whatever is right under them bears too.
    std::vector<const Wall *> above;
    if (depth < 4)
        for (size_t k = 0; k + 1 < p.levels().size(); ++k)
            if (p.levels()[k].id == level)
                for (Id id : bearingOn(p, p.levels()[k + 1].id, depth + 1))
                    above.push_back(p.wall(id));
    // Interior walls square to the members, as distances across the span; the line
    // nearest a target (a fraction of the span) is where the joists land.
    std::vector<double> lines;
    for (const Wall *w : wallsOn(p, level))
        if (!onOutside(p, *w) && w->height >= in(60) && w->length() >= ft(3) &&
            std::abs(dot((w->end - w->start).normalized(), f.direction)) < 0.26)
            lines.push_back(dot((w->start + w->end) * 0.5, f.direction) - lo);
    auto bestLine = [&](double target) {
        double best = -1e18;
        for (double x : lines)
            if (std::abs(x - target * span) < std::abs(best - target * span))
                best = x;
        return std::abs(best - target * span) < span * 0.25 ? best : -1e18;
    };
    for (const Wall *w : wallsOn(p, level)) {
        if (w->height < in(60) || w->length() < in(12))
            continue;
        const Vec2 wd = (w->end - w->start).normalized();
        bool bearing = false;
        if (std::abs(dot(wd, f.direction)) < 0.26) {  // square to the members: they land on it
            if (onOutside(p, *w))
                bearing = true;
            else if (!trusses && span > ft(14)) {
                // On a bearing line: the interior wall line nearest mid-span (or the thirds, past 32').
                const double t = (dot((w->start + w->end) * 0.5, f.direction) - lo) / span;
                for (double target : span > ft(32) ? std::vector<double>{1.0 / 3, 2.0 / 3} : std::vector<double>{0.5})
                    bearing = bearing || std::abs(t * span - bestLine(target)) < in(12);
            }
        }
        for (const Wall *a : above)
            if (!bearing && a && std::abs(cross(wd, (a->end - a->start).normalized())) < 0.05) {
                const auto part = stretchAlongWall(*w, a->start, a->end, in(6));
                bearing = part && part->second - part->first > in(24);
            }
        if (bearing)
            out.push_back(w->id);
    }
    return out;
}
} // namespace

std::vector<Id> bearingWalls(const Project &project, Id level) { return bearingOn(project, level, 0); }

bool isBearing(const Project &project, const Wall &wall)
{
    const auto ids = bearingWalls(project, wall.level);
    return std::find(ids.begin(), ids.end(), wall.id) != ids.end();
}

// ------------------------------------------------------------ bump-outs

std::optional<Id> bumpOut(Project &project, Id wallId, double centre, double width, double depth)
{
    const Wall *w0 = project.wall(wallId);
    if (!w0 || w0->curve || std::abs(depth) < kSame || width < in(12))
        return std::nullopt;
    const Wall orig = *w0;
    const double L = orig.length();
    const double a = std::max(orig.thickness, centre - width / 2), b = std::min(L - orig.thickness, centre + width / 2);
    if (b - a < in(12))
        return std::nullopt;
    const Vec2 d = (orig.end - orig.start).normalized();
    const Vec2 out = wallOutside(project, orig) * depth;  // negative depth points in
    const Vec2 A = orig.start + d * a, B = orig.start + d * b, A2 = A + out, B2 = B + out;

    // Rooms along the wall take the bump into their outline.
    for (const Room &r : std::vector<Room>(project.rooms())) {
        if (r.level != orig.level)
            continue;
        Polygon poly;
        bool changed = false;
        const size_t n = r.boundary.size();
        for (size_t k = 0; k < n; ++k) {
            const Vec2 P = r.boundary[k], Q = r.boundary[(k + 1) % n];
            poly.push_back(P);
            const auto part = stretchAlongWall(orig, P, Q, kSame);
            if (!part || part->first > a + kSame || part->second < b - kSame)
                continue;
            const bool forward = dot(Q - P, d) > 0;
            std::vector<Vec2> path = forward ? std::vector<Vec2>{A, A2, B2, B} : std::vector<Vec2>{B, B2, A2, A};
            for (Vec2 v : path)
                if (distance(v, P) > kSame && distance(v, Q) > kSame)
                    poly.push_back(v);
            changed = true;
        }
        if (changed) {
            Room m = r;
            m.boundary = poly;
            project.replaceRoom(m);
        }
    }
    // The wall: start..A, the bump, B..end.
    std::vector<Opening> onWall;
    for (const Opening &o : project.openings())
        if (o.wallId == wallId)
            onWall.push_back(o);
    Wall first = orig;
    first.end = A;
    auto piece = [&](Vec2 s, Vec2 e) {
        Wall w = orig;
        w.id = project.nextId();
        w.start = s;
        w.end = e;
        w.hideDimension = false;
        return w;
    };
    const Wall side1 = piece(A, A2), front = piece(A2, B2), side2 = piece(B2, B), last = piece(B, orig.end);
    project.replaceWall(first);
    for (const Wall &w : {side1, front, side2, last})
        project.addWall(w);
    for (Opening o : onWall) {
        if (o.offset > a && o.offset < b) {
            o.wallId = front.id;
            o.offset -= a;
        } else if (o.offset >= b) {
            o.wallId = last.id;
            o.offset -= b;
        }
        if (project.opening(o.id))
            project.replaceOpening(o);
        else
            project.addOpening(o);
    }
    // A wall with nothing left before the bump goes.
    if (first.length() < kSame)
        project.removeWall(first.id);
    clampOpenings(project);
    return front.id;
}

// ------------------------------------------------------------ plumbing walls

std::vector<Id> thinPlumbingWalls(const Project &project, Id level)
{
    std::set<Id> ids;
    for (const Fixture &f : project.fixtures()) {
        if (f.level != level)
            continue;
        const FixtureKind role = plumbingRole(f.kind);
        const bool wet = role == FixtureKind::Toilet || role == FixtureKind::Bathtub || role == FixtureKind::Shower ||
                         role == FixtureKind::Vanity || role == FixtureKind::DoubleVanity || f.kind == FixtureKind::SinkBase ||
                         f.kind == FixtureKind::Washer;
        if (!wet)
            continue;
        if (const Wall *w = wallBehind(project, f); w && !onOutside(project, *w) && w->thickness < kPlumbingWallThickness - kSame &&
                                                    w->height >= in(60))
            ids.insert(w->id);
    }
    return {ids.begin(), ids.end()};
}

int thickenPlumbingWalls(Project &project, Id level) { return thickenWalls(project, level, thinPlumbingWalls(project, level)); }

int thickenWalls(Project &project, Id level, const std::vector<Id> &walls)
{
    int n = 0;
    for (Id id : walls) {
        if (!project.wall(id))
            continue;
        Wall w = *project.wall(id);
        const double grow = (kPlumbingWallThickness - w.thickness) / 2;
        w.thickness = kPlumbingWallThickness;
        project.replaceWall(w);
        // Fixtures backed onto it move out by the extra thickness.
        for (const Fixture &f : std::vector<Fixture>(project.fixtures())) {
            if (f.level != level)
                continue;
            const Vec2 back = f.position - f.facing * (f.depth / 2);
            const Vec2 dir = (w.end - w.start).normalized();
            const double off = std::abs(dot(back - w.start, dir.perpendicular()));
            const double along = dot(back - w.start, dir);
            if (std::abs(dot(dir, f.facing)) < 0.01 && std::abs(off - (w.thickness / 2 - grow)) < in(1) && along > -kSame &&
                along < w.length() + kSame) {
                Fixture m = f;
                m.position = f.position + f.facing * grow;
                project.replaceFixture(m);
            }
        }
        ++n;
    }
    return n;
}

// ------------------------------------------------------------ windows by side

QString houseSideName(HouseSide side)
{
    switch (side) {
    case HouseSide::Front: return QObject::tr("Front");
    case HouseSide::Back: return QObject::tr("Back");
    case HouseSide::Left: return QObject::tr("Left side");
    case HouseSide::Right: return QObject::tr("Right side");
    }
    return {};
}

Vec2 houseSideFacing(const Project &project, HouseSide side)
{
    Vec2 front{0, -1};
    if (!project.site.placed) {
        // The side with the most exterior doors is the front.
        std::map<int, int> votes;
        const Vec2 dirs[4] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
        for (const Opening &o : project.openings()) {
            const Wall *w = project.wall(o.wallId);
            if (o.kind != OpeningKind::Door || !w || !onOutside(project, *w) || o.doorStyle == DoorStyle::Garage)
                continue;
            const Vec2 out = wallOutside(project, *w);
            for (int k = 0; k < 4; ++k)
                if (dot(out, dirs[k]) > 0.7)
                    ++votes[k];
        }
        int best = 0, bestVotes = 0;
        for (auto [k, v] : votes)
            if (v > bestVotes || (v == bestVotes && k == 0))
                best = k, bestVotes = v;
        front = dirs[best];
    }
    switch (side) {
    case HouseSide::Front: return front;
    case HouseSide::Back: return front * -1.0;
    case HouseSide::Left: return Vec2{front.y, -front.x} * -1.0;  // standing at the street, looking at the house
    case HouseSide::Right: return Vec2{front.y, -front.x};
    }
    return front;
}

std::vector<Id> windowsOnSide(const Project &project, HouseSide side)
{
    const Vec2 facing = houseSideFacing(project, side);
    std::vector<Id> out;
    for (const Opening &o : project.openings()) {
        const Wall *w = project.wall(o.wallId);
        if (o.kind != OpeningKind::Window || !w || !onOutside(project, *w))
            continue;
        if (dot(wallOutside(project, *w), facing) > 0.7)
            out.push_back(o.id);
    }
    return out;
}

int applyWindowsToSide(Project &project, HouseSide side, const Opening &like, bool resize)
{
    int n = 0;
    for (Id id : windowsOnSide(project, side)) {
        Opening o = *project.opening(id);
        const Wall *w = project.wall(o.wallId);
        const double head = o.sill + o.height;
        o.windowStyle = like.windowStyle;
        o.grids = like.grids;
        o.gridPattern = like.gridPattern;
        o.casing = like.casing;
        o.shutters = like.shutters;
        if (resize) {
            o.width = std::min(like.width, w->length());
            o.height = like.height;
            o.sill = std::max(0.0, head - like.height);
            o.offset = std::clamp(o.offset, o.width / 2, w->length() - o.width / 2);
        }
        project.replaceOpening(o);
        ++n;
    }
    return n;
}

// ------------------------------------------------------------ headers and bracing

namespace {
struct WallLine {
    std::vector<const Wall *> walls;
    Vec2 origin, dir;
    double lo = 0, hi = 0;
};

std::vector<WallLine> exteriorLines(const Project &p, Id level)
{
    std::vector<WallLine> lines;
    for (const Wall *w : wallsOn(p, level)) {
        if (!onOutside(p, *w) || w->length() < kSame || w->height < in(60))
            continue;
        const Vec2 d = (w->end - w->start).normalized();
        bool placed = false;
        for (WallLine &l : lines)
            if (std::abs(cross(l.dir, d)) < 0.01 && std::abs(dot(w->start - l.origin, l.dir.perpendicular())) < in(2)) {
                l.walls.push_back(w);
                placed = true;
                break;
            }
        if (!placed)
            lines.push_back({{w}, w->start, d, 0, 0});
    }
    for (WallLine &l : lines) {
        l.lo = 1e18, l.hi = -1e18;
        for (const Wall *w : l.walls)
            for (Vec2 v : {w->start, w->end})
                l.lo = std::min(l.lo, dot(v - l.origin, l.dir)), l.hi = std::max(l.hi, dot(v - l.origin, l.dir));
    }
    return lines;
}
} // namespace

std::vector<BracingProblem> bracingCheck(const Project &project, Id level)
{
    std::vector<BracingProblem> out;
    for (const WallLine &l : exteriorLines(project, level)) {
        if (l.hi - l.lo < ft(8))
            continue;
        // Openings along the line, as intervals; full-height panels are what's left.
        std::vector<std::pair<double, double>> holes;
        std::vector<std::pair<Id, std::pair<double, double>>> openings;
        for (const Wall *w : l.walls)
            for (const Opening &o : project.openings())
                if (o.wallId == w->id) {
                    const double c = dot(openingCentre(*w, o) - l.origin, l.dir);
                    holes.push_back({c - o.width / 2 - in(1.5), c + o.width / 2 + in(1.5)});
                    openings.push_back({o.id, {c - o.width / 2, c + o.width / 2}});
                }
        std::sort(holes.begin(), holes.end());
        std::vector<std::pair<double, double>> panels;
        double at = l.lo;
        for (const auto &[s, e] : holes) {
            if (s - at >= in(48))
                panels.push_back({at, s});
            at = std::max(at, e);
        }
        if (l.hi - at >= in(48))
            panels.push_back({at, l.hi});
        // Gaps: line start to the first panel, between panels, the last panel to the end.
        std::vector<std::pair<double, double>> bad;
        if (panels.empty()) {
            bad.push_back({l.lo, l.hi});
        } else {
            if (panels.front().first - l.lo > ft(10))
                bad.push_back({l.lo, panels.front().first});
            for (size_t k = 0; k + 1 < panels.size(); ++k)
                if (panels[k + 1].first - panels[k].second > ft(20))
                    bad.push_back({panels[k].second, panels[k + 1].first});
            if (l.hi - panels.back().second > ft(10))
                bad.push_back({panels.back().second, l.hi});
        }
        for (const auto &[s, e] : bad) {
            BracingProblem b;
            for (const Wall *w : l.walls)
                b.walls.push_back(w->id);
            b.at = l.origin + l.dir * ((s + e) / 2);
            const bool end = s <= l.lo + kSame || e >= l.hi - kSame;
            b.text = panels.empty() ? QObject::tr("A %1 wall has no full-height panel 4' long for bracing").arg(len(project, l.hi - l.lo))
                     : end ? QObject::tr("No 4' braced panel within 10' of the end of a wall line (%1 to the first)").arg(len(project, e - s))
                           : QObject::tr("%1 between braced panels; the limit is 20'").arg(len(project, e - s));
            for (const auto &[id, span] : openings)
                if (span.second > s - kSame && span.first < e + kSame)
                    b.openings.push_back(id);
            out.push_back(b);
        }
    }
    return out;
}

std::vector<HeaderTag> headerTags(const Project &project, Id level)
{
    std::vector<HeaderTag> out;
    const auto bearing = bearingWalls(project, level);
    std::set<Id> needsPortal;
    for (const BracingProblem &b : bracingCheck(project, level))
        needsPortal.insert(b.openings.begin(), b.openings.end());
    for (const Opening &o : project.openings()) {
        const Wall *w = project.wall(o.wallId);
        if (!w || w->level != level)
            continue;
        HeaderTag t;
        t.opening = o.id;
        t.bearing = std::find(bearing.begin(), bearing.end(), w->id) != bearing.end();
        if (!onOutside(project, *w) && !t.bearing && o.header.isEmpty())
            continue;  // a flat 2x4 in a partition: not worth a tag
        t.text = headerFor(project, o);
        t.bracing = needsPortal.count(o.id) > 0;
        if (t.bracing)
            t.text += QObject::tr(" PF");  // portal frame
        t.at = openingCentre(*w, o) - wallOutside(project, *w) * (w->thickness / 2 + in(8));  // inside, clear of the window tags
        out.push_back(t);
    }
    return out;
}

// ------------------------------------------------------------ door swings, stacking, stairs

Polygon doorSwing(const Wall &w, const Opening &o)
{
    if (o.kind != OpeningKind::Door || !isSwingDoor(o.doorStyle))
        return {};
    const Vec2 dir = (w.end - w.start).normalized(), n = dir.perpendicular();
    const Vec2 out = o.swingFlipped ? n * -1.0 : n;
    const Vec2 c = w.start + dir * o.offset;
    const double leafW = doorLeafWidth(o);
    Polygon fan;
    auto leaf = [&](Vec2 hinge, Vec2 along, double r) {
        const Vec2 h = hinge + out * (w.thickness / 2);
        fan.push_back(h);
        for (int k = 0; k <= 6; ++k) {
            const double t = k / 6.0 * M_PI / 2;
            fan.push_back(h + along * (r * std::cos(t)) + out * (r * std::sin(t)));
        }
    };
    if (o.doorStyle == DoorStyle::Double) {
        leaf(c - dir * (o.width / 2), dir, o.width / 2);  // one leaf is enough to catch most conflicts
        Polygon second;
        std::swap(second, fan);
        leaf(c + dir * (o.width / 2), dir * -1.0, o.width / 2);
        // Both leaves together as one outline (still convex: hinge, arcs, hinge).
        Polygon both{second.front()};
        both.insert(both.end(), second.begin() + 1, second.end());
        both.insert(both.end(), fan.rbegin(), fan.rend() - 1);
        both.push_back(fan.front());
        return both;
    }
    if (o.hingeAtEnd)
        leaf(c + dir * (leafW / 2), dir * -1.0, leafW);
    else
        leaf(c - dir * (leafW / 2), dir, leafW);
    return fan;
}

std::vector<PlanIssue> doorSwingConflicts(const Project &project, Id level)
{
    std::vector<PlanIssue> out;
    const QString cat = QObject::tr("Doors and windows");
    struct Swing {
        const Opening *o;
        Polygon fan;
        Vec2 at;
    };
    std::vector<Swing> swings;
    for (const Opening &o : project.openings()) {
        const Wall *w = project.wall(o.wallId);
        if (!w || w->level != level)
            continue;
        Polygon fan = doorSwing(*w, o);
        if (!fan.empty())
            swings.push_back({&o, fan, openingCentre(*w, o)});
    }
    // Convex pieces for overlap tests: the fan is convex for a single leaf.
    auto hits = [](const Polygon &a, const Polygon &b) {
        Polygon ca = a, cb = b;
        if (signedArea(ca) < 0)
            std::reverse(ca.begin(), ca.end());
        if (signedArea(cb) < 0)
            std::reverse(cb.begin(), cb.end());
        return overlapArea(ca, cb) > in(4) * in(4);
    };
    for (size_t i = 0; i < swings.size(); ++i) {
        for (size_t j = i + 1; j < swings.size(); ++j)
            if (hits(swings[i].fan, swings[j].fan))
                out.push_back(issue(cat, level, (swings[i].at + swings[j].at) * 0.5, {swings[i].o->id, swings[j].o->id},
                                    QObject::tr("Two doors swing into each other"), true));
        for (const Fixture &f : project.fixtures()) {
            if (f.level != level || isElectrical(f.kind) || f.elevation >= swings[i].o->height)
                continue;
            if (hits(swings[i].fan, f.outline())) {
                out.push_back(issue(cat, level, swings[i].at, {swings[i].o->id, f.id},
                                    QObject::tr("A door swings into the %1").arg(fixtureSpec(f.kind).name.toLower()), true));
                break;
            }
        }
        for (const Stair &s : project.stairs()) {
            if (s.level != level)
                continue;
            bool clash = false;
            for (const StairStep &st : layoutStair(project, s).steps)
                clash = clash || hits(swings[i].fan, st.footprint);
            if (clash)
                out.push_back(issue(cat, level, swings[i].at, {swings[i].o->id, s.id}, QObject::tr("A door swings over the stairs"), true));
        }
    }
    return out;
}

std::vector<PlanIssue> stackCheck(const Project &project, Id level)
{
    std::vector<PlanIssue> out;
    const Level *below = project.levelBelow(level);
    if (!below)
        return out;
    const QString cat = QObject::tr("Structure");
    const auto lower = wallsOn(project, below->id);
    auto supported = [&](Vec2 a, Vec2 b) {
        // How much of a-b has a wall (any) right under it, within 6".
        const double total = distance(a, b);
        std::vector<std::pair<double, double>> cover;
        const Vec2 d = (b - a) * (1.0 / std::max(total, 1e-9));
        for (const Wall *w : lower) {
            if (std::abs(cross(d, (w->end - w->start).normalized())) > 0.05)
                continue;
            if (std::abs(dot(w->start - a, d.perpendicular())) > in(6))
                continue;
            double s = dot(w->start - a, d), e = dot(w->end - a, d);
            if (s > e)
                std::swap(s, e);
            cover.push_back({std::max(0.0, s), std::min(total, e)});
        }
        for (const FloorBeam &b : project.floorBeams) {
            if (b.level != below->id || distance(b.a, b.b) < 1 || std::abs(cross(d, (b.b - b.a).normalized())) > 0.05)
                continue;
            if (std::abs(dot(b.a - a, d.perpendicular())) > in(6))
                continue;
            double s = dot(b.a - a, d), e = dot(b.b - a, d);
            if (s > e)
                std::swap(s, e);
            cover.push_back({std::max(0.0, s), std::min(total, e)});
        }
        std::sort(cover.begin(), cover.end());
        double got = 0, at = 0;
        for (auto [s, e] : cover)
            if (e > at) {
                got += e - std::max(s, at);
                at = e;
            }
        return got;
    };
    for (Id id : bearingWalls(project, level)) {
        const Wall *w = project.wall(id);
        const double missing = w->length() - supported(w->start, w->end);
        if (missing > in(12))
            out.push_back(issue(cat, level, (w->start + w->end) * 0.5, {id},
                                QObject::tr("A bearing wall has nothing under it for %1 on the floor below: add a wall or a beam")
                                    .arg(len(project, missing)),
                                true));
        // The ends of wide headers bring point loads down: something has to be under them.
        for (const Opening &o : project.openings()) {
            if (o.wallId != id || o.width < ft(6))
                continue;
            const Vec2 c = openingCentre(*w, o), dir = (w->end - w->start).normalized();
            for (Vec2 jamb : {c - dir * (o.width / 2 + in(3)), c + dir * (o.width / 2 + in(3))}) {
                bool held = false;
                for (const Wall *lw : lower)
                    held = held || distance(jamb, closestPointOnSegment(jamb, lw->start, lw->end)) < lw->thickness / 2 + in(3);
                for (const FloorBeam &b : project.floorBeams)
                    held = held || (b.level == below->id && distance(jamb, closestPointOnSegment(jamb, b.a, b.b)) < in(6));
                if (!held) {
                    out.push_back(issue(cat, level, jamb, {o.id},
                                        QObject::tr("The end of a %1 header lands on nothing on the floor below: add a post or wall under it")
                                            .arg(len(project, o.width)),
                                        true));
                    break;
                }
            }
        }
    }
    return out;
}

std::vector<PlanIssue> stairChecks(const Project &project)
{
    std::vector<PlanIssue> out;
    const QString cat = QObject::tr("Stairs");
    for (const Stair &s : project.stairs()) {
        if (!levelAbove(project, s.level)) {
            out.push_back(issue(cat, s.level, s.start, {s.id}, QObject::tr("These stairs are on the top floor: add a floor above for them to reach")));
            continue;
        }
        const StairOpening hole = stairOpening(project, s);
        for (const Wall &w : project.walls()) {
            if (w.level != hole.level)
                continue;
            for (const Polygon &piece : hole.pieces) {
                Polygon a = w.outline(), b = piece;
                if (signedArea(a) < 0)
                    std::reverse(a.begin(), a.end());
                if (signedArea(b) < 0)
                    std::reverse(b.begin(), b.end());
                if (overlapArea(a, b) > in(6) * in(6)) {
                    out.push_back(issue(cat, w.level, (w.start + w.end) * 0.5, {w.id},
                                        QObject::tr("A wall on the floor above crosses the stair opening: there won't be 6' 8\" of headroom")));
                    break;
                }
            }
        }
    }
    return out;
}

// ------------------------------------------------------------ kitchen and bath layouts

QString kitchenShapeName(KitchenShape s)
{
    switch (s) {
    case KitchenShape::OneWall: return QObject::tr("One wall");
    case KitchenShape::Galley: return QObject::tr("Galley");
    case KitchenShape::LShape: return QObject::tr("L-shaped");
    case KitchenShape::UShape: return QObject::tr("U-shaped");
    }
    return {};
}

namespace {

// One side of a rectangular room, as seen from inside: from `a` to `b` along the
// wall's inside face, `in` pointing into the room.
struct Side {
    Vec2 a, b, inward;
    double length() const { return distance(a, b); }
    Vec2 dir() const { return (b - a).normalized(); }
    std::vector<std::pair<double, double>> blocked;  // door openings (and low windows) along it
    std::vector<std::pair<double, double>> windows;  // window spans along it
};

// The four sides of a box room, counter-clockwise, on the walls' inside faces.
std::vector<Side> boxSides(const Project &p, const Room &room, const Box &box)
{
    auto halfAt = [&](Vec2 a, Vec2 b) {
        for (const Wall *w : wallsOn(p, room.level))
            if (stretchAlongWall(*w, a, b, kSame))
                return w->thickness / 2;
        return 0.0;
    };
    const Vec2 c[4] = {{box.x0, box.y0}, {box.x1, box.y0}, {box.x1, box.y1}, {box.x0, box.y1}};
    double half[4];
    for (int k = 0; k < 4; ++k)
        half[k] = halfAt(c[k], c[(k + 1) % 4]);
    // Inside face corners.
    const Box inner{box.x0 + half[3], box.y0 + half[0], box.x1 - half[1], box.y1 - half[2]};
    const Vec2 ic[4] = {{inner.x0, inner.y0}, {inner.x1, inner.y0}, {inner.x1, inner.y1}, {inner.x0, inner.y1}};
    std::vector<Side> sides;
    for (int k = 0; k < 4; ++k) {
        Side s{ic[k], ic[(k + 1) % 4], (ic[(k + 1) % 4] - ic[k]).normalized().perpendicular(), {}, {}};
        // Doors and windows in the wall along this side.
        for (const Opening &o : p.openings()) {
            const Wall *w = p.wall(o.wallId);
            if (!w || w->level != room.level || !stretchAlongWall(*w, c[k], c[(k + 1) % 4], kSame))
                continue;
            const double at = dot(openingCentre(*w, o) - s.a, s.dir());
            if (at < -o.width / 2 || at > s.length() + o.width / 2)
                continue;
            const std::pair<double, double> span{at - o.width / 2 - in(3), at + o.width / 2 + in(3)};
            if (o.kind == OpeningKind::Door || o.sill < in(36))
                s.blocked.push_back(span);
            else
                s.windows.push_back(span);
        }
        sides.push_back(s);
    }
    return sides;
}

// The longest stretch of a side clear of doors, from `from` to `to` along it.
std::pair<double, double> clearRun(const Side &s, double from, double to)
{
    std::vector<std::pair<double, double>> b = s.blocked;
    std::sort(b.begin(), b.end());
    std::pair<double, double> best{from, from};
    double at = from;
    for (auto [x0, x1] : b) {
        if (x1 < from || x0 > to)
            continue;
        if (x0 - at > best.second - best.first)
            best = {at, x0};
        at = std::max(at, x1);
    }
    if (to - at > best.second - best.first)
        best = {at, to};
    return best;
}

Fixture placeOn(Project &p, Id level, const Side &s, FixtureKind kind, double u, double width)
{
    Fixture f = p.makeFixture(kind, {0, 0}, s.inward);
    f.level = level;
    if (width > 0)
        f.width = width;
    f.position = s.a + s.dir() * (u + f.width / 2) + s.inward * (f.depth / 2);
    p.addFixture(f);
    return f;
}

bool isKitchenFixture(FixtureKind k)
{
    switch (k) {
    case FixtureKind::BaseCabinet: case FixtureKind::SinkBase: case FixtureKind::WallCabinet: case FixtureKind::TallCabinet:
    case FixtureKind::Island: case FixtureKind::Refrigerator: case FixtureKind::Range: case FixtureKind::Dishwasher:
    case FixtureKind::DrawerBase: case FixtureKind::BlindCornerBase: case FixtureKind::LazySusanBase: case FixtureKind::WallBlindCorner:
    case FixtureKind::WallCorner: case FixtureKind::WallOverFridge: case FixtureKind::OvenCabinet: case FixtureKind::RangeHood:
    case FixtureKind::Microwave: case FixtureKind::BaseFiller: case FixtureKind::WallFiller: case FixtureKind::TallFiller:
        return true;
    default:
        return false;
    }
}

bool isBathFixture(FixtureKind k)
{
    switch (k) {
    case FixtureKind::Toilet: case FixtureKind::Vanity: case FixtureKind::DoubleVanity: case FixtureKind::Bathtub: case FixtureKind::Shower:
    case FixtureKind::FreestandingTub: case FixtureKind::TubShower: case FixtureKind::WalkInShower: case FixtureKind::NeoAngleShower:
    case FixtureKind::PedestalSink: case FixtureKind::WallSink: case FixtureKind::WallHungToilet: case FixtureKind::Bidet:
    case FixtureKind::VanityDrawers: case FixtureKind::MedicineCabinet:
        return true;
    default:
        return false;
    }
}

void clearRoom(Project &p, const Room &room, bool (*which)(FixtureKind))
{
    std::vector<Id> gone;
    for (const Fixture &f : p.fixtures())
        if (f.level == room.level && which(f.kind) && containsPoint(room.boundary, f.position))
            gone.push_back(f.id);
    for (Id id : gone)
        p.removeFixture(id);
}

// Fills [from, to) along a side with base cabinets in stock widths (and wall cabinets over them).
void fillBases(Project &p, Id level, const Side &s, double from, double to, std::vector<Id> &ids, bool uppers)
{
    static const double widths[] = {36, 33, 30, 27, 24, 21, 18, 15, 12, 9};
    double at = from;
    while (to - at >= in(9) - 0.01) {
        double w = 0;
        for (double c : widths)
            if (in(c) <= to - at + 0.01) {
                w = in(c);
                break;
            }
        const Fixture f = placeOn(p, level, s, FixtureKind::BaseCabinet, at, w);
        ids.push_back(f.id);
        if (uppers) {
            // Not over a window.
            bool underWindow = false;
            for (auto [w0, w1] : s.windows)
                underWindow = underWindow || (at < w1 && at + w > w0);
            if (!underWindow)
                ids.push_back(placeOn(p, level, s, FixtureKind::WallCabinet, at, w).id);
        }
        at += w;
    }
    if (to - at > in(0.5))
        ids.push_back(placeOn(p, level, s, FixtureKind::BaseFiller, at, to - at).id);
}

} // namespace

LayoutResult generateKitchen(Project &project, Id roomId, KitchenShape shape, bool island)
{
    LayoutResult r;
    const Room *room0 = project.room(roomId);
    if (!room0)
        return r;
    const Room room = *room0;
    const auto box = roomBox(room);
    if (!box) {
        r.notes << QObject::tr("The kitchen generator needs a rectangular room.");
        return r;
    }
    clearRoom(project, room, isKitchenFixture);
    std::vector<Side> sides = boxSides(project, room, *box);
    // The main run: the side with the longest stretch clear of doors (a window over the sink is a plus).
    int main = 0;
    double bestLen = -1;
    for (int k = 0; k < 4; ++k) {
        const auto run = clearRun(sides[size_t(k)], 0, sides[size_t(k)].length());
        const double score = run.second - run.first + (sides[size_t(k)].windows.empty() ? 0 : in(12));
        if (score > bestLen)
            bestLen = score, main = k;
    }
    const double depth = in(24);
    const Side &m = sides[size_t(main)];
    const Side &opposite = sides[size_t((main + 2) % 4)];
    const Side &right = sides[size_t((main + 1) % 4)];  // turns left out of the main run's far end
    const Side &left = sides[size_t((main + 3) % 4)];
    const double across = distance(m.a, opposite.b);  // inside depth of the room, square to the main run
    const Id level = room.level;

    // Main run: refrigerator at the end nearest a door, sink under a window (or in the middle), dishwasher beside it.
    double start = 0, end = m.length();
    const bool useLeft = shape == KitchenShape::UShape;
    const bool useRight = shape == KitchenShape::LShape || shape == KitchenShape::UShape;
    auto [runFrom, runTo] = clearRun(m, start, end);
    if (runTo - runFrom < in(72)) {
        r.notes << QObject::tr("The longest wall clear of doors is only %1: too short for a kitchen run.").arg(len(project, runTo - runFrom));
        return r;
    }
    // Fridge at the start of the run.
    const Fixture fridge = placeOn(project, level, m, FixtureKind::Refrigerator, runFrom, in(36));
    r.ids.push_back(fridge.id);
    double cursor = runFrom + fridge.width;
    // Sink centred on a window if there's one in the run.
    double sinkAt = (cursor + runTo) / 2 - in(18);
    for (auto [w0, w1] : m.windows) {
        const double c = (w0 + w1) / 2;
        if (c - in(18) >= cursor && c + in(18) <= runTo) {
            sinkAt = c - in(18);
            break;
        }
    }
    // Range on the right leg, or on the main run past the sink (which then needs
    // room after it: sink, dishwasher, 15" of counter, the range and a filler).
    const bool rangeOnMain = !useRight;
    sinkAt = std::round(sinkAt / in(3)) * in(3);
    const double sinkLo = cursor + in(15);
    sinkAt = std::clamp(sinkAt, sinkLo, std::max(sinkLo, runTo - (rangeOnMain ? in(36 + 24 + 15 + 30 + 12) : in(36 + 24))));
    fillBases(project, level, m, cursor, sinkAt, r.ids, true);
    r.ids.push_back(placeOn(project, level, m, FixtureKind::SinkBase, sinkAt, in(36)).id);
    r.ids.push_back(placeOn(project, level, m, FixtureKind::Dishwasher, sinkAt + in(36), in(24)).id);
    cursor = sinkAt + in(60);
    if (rangeOnMain && runTo - cursor >= in(30 + 15 + 12) - 1) {
        const double rangeAt = std::round(((cursor + runTo) / 2 - in(15)) / in(3)) * in(3);
        fillBases(project, level, m, cursor, rangeAt, r.ids, true);
        r.ids.push_back(placeOn(project, level, m, FixtureKind::Range, rangeAt, in(30)).id);
        r.ids.push_back(placeOn(project, level, m, FixtureKind::RangeHood, rangeAt, in(30)).id);
        fillBases(project, level, m, rangeAt + in(30), runTo, r.ids, true);
    } else {
        fillBases(project, level, m, cursor, runTo, r.ids, true);
    }
    // Legs: start past the main run's counter depth.
    auto leg = [&](const Side &s, bool atStart, bool range) {
        // The right leg begins at the main run's far end (its own start); the left leg ends at the main run's start.
        // The left leg also stays clear of the refrigerator, which is deeper than the counters.
        double from = atStart ? depth : 0, to = atStart ? s.length() : s.length() - std::max(depth, fridge.depth);
        auto [a, b] = clearRun(s, from, to);
        // Keep 42" clear in front of the opposite counter for U shapes.
        const double maxLen = std::max(0.0, across - depth - in(42) - (useLeft && useRight ? 0 : 0));
        if (atStart)
            b = std::min(b, a + std::max(maxLen, in(24)));
        else
            a = std::max(a, b - std::max(maxLen, in(24)));
        if (b - a < in(24)) {
            r.notes << QObject::tr("No room for a counter along one side (a door is in the way).");
            return;
        }
        if (range && b - a >= in(30 + 12)) {
            const double rangeAt = std::round(((a + b) / 2 - in(15)) / in(3)) * in(3);
            fillBases(project, level, s, a, rangeAt, r.ids, true);
            r.ids.push_back(placeOn(project, level, s, FixtureKind::Range, rangeAt, in(30)).id);
            r.ids.push_back(placeOn(project, level, s, FixtureKind::RangeHood, rangeAt, in(30)).id);
            fillBases(project, level, s, rangeAt + in(30), b, r.ids, true);
        } else {
            fillBases(project, level, s, a, b, r.ids, true);
        }
    };
    if (useRight)
        leg(right, true, true);
    if (useLeft)
        leg(left, false, false);
    if (shape == KitchenShape::Galley) {
        const double aisle = across - 2 * depth;
        if (aisle < in(36))
            r.notes << QObject::tr("The room is too narrow for a galley: the aisle would be %1 (42\" is best).").arg(len(project, aisle));
        else {
            const auto [a, b] = clearRun(opposite, 0, opposite.length());
            if (b - a >= in(30 + 24)) {
                const double rangeAt = std::round(((a + b) / 2 - in(15)) / in(3)) * in(3);
                fillBases(project, level, opposite, a, rangeAt, r.ids, true);
                r.ids.push_back(placeOn(project, level, opposite, FixtureKind::Range, rangeAt, in(30)).id);
                r.ids.push_back(placeOn(project, level, opposite, FixtureKind::RangeHood, rangeAt, in(30)).id);
                fillBases(project, level, opposite, rangeAt + in(30), b, r.ids, true);
            }
            r.notes << QObject::tr("Galley aisle: %1 (NKBA: 42\" for one cook, 48\" for two).").arg(len(project, aisle));
        }
    }
    // Island: 42" aisles all round.
    if (island) {
        const double islandDepth = in(36);
        const double back = depth + in(42);
        const double frontRoom = across - back - (shape == KitchenShape::Galley ? depth : 0);
        const double sideStart = (useLeft ? depth : 0) + in(42), sideEnd = m.length() - (useRight ? depth : 0) - in(42);
        const double width = std::floor(std::min(in(96), sideEnd - sideStart) / in(6)) * in(6);
        if (frontRoom - islandDepth < in(36) || width < in(36)) {
            r.notes << QObject::tr("No island: it needs about %1 more depth for 42\" aisles.")
                           .arg(len(project, std::max(in(36) - (frontRoom - islandDepth), in(36) - width)));
        } else {
            Fixture f = project.makeFixture(FixtureKind::Island, {0, 0}, m.inward * -1.0);
            f.level = level;
            f.width = width;
            f.depth = islandDepth;
            f.position = m.a + m.dir() * ((sideStart + sideEnd) / 2) + m.inward * (back + islandDepth / 2);
            project.addFixture(f);
            r.ids.push_back(f.id);
            r.notes << QObject::tr("Island %1 x %2 with a 42\" work aisle to the counter.").arg(len(project, width), len(project, islandDepth));
        }
    }
    r.ok = true;
    r.notes.prepend(QObject::tr("%1 kitchen: %n cabinet(s) and appliance(s).", nullptr, int(r.ids.size())).arg(kitchenShapeName(shape)));
    return r;
}

QString bathLayoutName(const Project &project, Id roomId)
{
    const Room *room = project.room(roomId);
    const auto box = room ? roomBox(*room) : std::nullopt;
    if (!box)
        return QObject::tr("Needs a rectangular room");
    const double a = std::min(box->w(), box->h()), b = std::max(box->w(), box->h());
    const QString size = QStringLiteral("%1 x %2").arg(std::round(a / 304.8 * 2) / 2).arg(std::round(b / 304.8 * 2) / 2);
    if (a < in(60) || b < in(78))
        return QObject::tr("%1' half bath: toilet and sink").arg(size);
    if (a < in(90))
        return QObject::tr("%1' full bath: tub across the end, toilet and vanity").arg(size);
    return QObject::tr("%1' primary bath: shower, double vanity and toilet%2")
        .arg(size, a * b >= ft(10) * ft(11) ? QObject::tr(", freestanding tub") : QString());
}

LayoutResult generateBath(Project &project, Id roomId)
{
    LayoutResult r;
    const Room *room0 = project.room(roomId);
    if (!room0)
        return r;
    const Room room = *room0;
    const auto box = roomBox(room);
    if (!box) {
        r.notes << QObject::tr("The bath generator needs a rectangular room.");
        return r;
    }
    clearRoom(project, room, isBathFixture);
    std::vector<Side> sides = boxSides(project, room, *box);
    const Id level = room.level;
    // Ends are the short sides; use the end with no door for the tub or shower.
    const bool wide = sides[0].length() > sides[1].length();
    int endA = wide ? 1 : 0, endB = endA + 2;
    if (!sides[size_t(endA)].blocked.empty() && sides[size_t(endB)].blocked.empty())
        std::swap(endA, endB);
    const Side &end = sides[size_t(endA)];
    // The long side to the end's left (its start meets the end's end) and the other.
    const Side &longA = sides[size_t((endA + 1) % 4)], &longB = sides[size_t((endA + 3) % 4)];
    const double shortIn = end.length(), longIn = longA.length();
    if (shortIn < in(60) || longIn < in(78)) {
        // Half bath: toilet and a small vanity or pedestal sink on the longer side.
        const Side &s = longA.blocked.size() <= longB.blocked.size() ? longA : longB;
        const auto [a, b] = clearRun(s, 0, s.length());
        if (b - a < in(30 + 20)) {
            r.notes << QObject::tr("Not enough clear wall for a toilet and sink (needs about 50\").");
            return r;
        }
        r.ids.push_back(placeOn(project, level, s, FixtureKind::Toilet, a + in(15) - fixtureSpec(FixtureKind::Toilet).width / 2, 0).id);
        const bool pedestal = b - a < in(30 + 24);
        const Fixture sink = placeOn(project, level, s, pedestal ? FixtureKind::PedestalSink : FixtureKind::Vanity,
                                     a + in(30) + in(3), pedestal ? 0 : std::min(in(30), std::floor((b - a - in(33)) / in(6)) * in(6)));
        r.ids.push_back(sink.id);
        r.notes << QObject::tr("Toilet centred 15\" from the side wall, 21\" clear in front (IRC R307).");
    } else if (shortIn < in(90)) {
        // 5x8 style: tub across the far end, toilet then vanity along the long side.
        const Fixture tub = placeOn(project, level, end, FixtureKind::TubShower, 0, std::min(in(60), shortIn));
        r.ids.push_back(tub.id);
        const Side &s = longA.blocked.size() <= longB.blocked.size() ? longA : longB;
        // That side starts at the tub end when it is longA (its start meets the end side's end).
        const bool fromStart = &s == &longA;
        const double tubDepth = tub.depth;
        const auto [a, b] = clearRun(s, fromStart ? tubDepth : 0, fromStart ? s.length() : s.length() - tubDepth);
        const double toiletW = fixtureSpec(FixtureKind::Toilet).width;
        const double toiletAt = fromStart ? a + in(15) - toiletW / 2 + in(1) : b - in(15) - toiletW / 2 - in(1);
        r.ids.push_back(placeOn(project, level, s, FixtureKind::Toilet, toiletAt, 0).id);
        const double room4Vanity = fromStart ? b - (a + in(30)) : (b - in(30)) - a;
        const double vw = std::min(in(48), std::floor((room4Vanity - in(2)) / in(6)) * in(6));
        if (vw >= in(18))
            r.ids.push_back(placeOn(project, level, s, FixtureKind::Vanity, fromStart ? a + in(30) + in(2) : a, vw).id);
        else
            r.notes << QObject::tr("No room for a vanity beside the toilet: the door is in the way.");
        r.notes << QObject::tr("Tub across the end, toilet 15\" to centre from the tub, 21\" clear in front of each (IRC R307).");
    } else {
        // Larger bath: shower across the far end, double vanity and toilet along the long sides.
        const double showerW = std::min(in(60), shortIn);
        r.ids.push_back(placeOn(project, level, end, FixtureKind::WalkInShower, 0, showerW).id);
        const Side &s = longA.blocked.size() <= longB.blocked.size() ? longA : longB;
        const Side &other = &s == &longA ? longB : longA;
        const bool fromStart = &s == &longA;
        const double showerDepth = fixtureSpec(FixtureKind::WalkInShower).depth;
        const auto [a, b] = clearRun(s, fromStart ? showerDepth : 0, fromStart ? s.length() : s.length() - showerDepth);
        const double vw = std::min(in(72), std::floor((b - a - in(4)) / in(6)) * in(6));
        if (vw >= in(48))
            r.ids.push_back(placeOn(project, level, s, vw >= in(60) ? FixtureKind::DoubleVanity : FixtureKind::Vanity, fromStart ? b - vw : a, vw).id);
        const bool otherFromStart = &other == &longA;
        const auto [c, d] = clearRun(other, otherFromStart ? showerDepth : 0, otherFromStart ? other.length() : other.length() - showerDepth);
        const double toiletW = fixtureSpec(FixtureKind::Toilet).width;
        if (d - c >= in(30))
            r.ids.push_back(placeOn(project, level, other, FixtureKind::Toilet,
                                    otherFromStart ? c + in(15) - toiletW / 2 + in(1) : d - in(15) - toiletW / 2 - in(1), 0).id);
        if (shortIn * longIn >= ft(10) * ft(11) && d - c >= in(30 + 18 + 66)) {
            const Fixture tub = placeOn(project, level, other, FixtureKind::FreestandingTub,
                                        otherFromStart ? d - in(66) - in(6) : c + in(6), 0);
            r.ids.push_back(tub.id);
        }
        r.notes << QObject::tr("Shower across the end, 21\" clear in front of the vanity, toilet and shower (IRC R307), toilet 15\" to centre from the side.");
    }
    r.ok = true;
    r.notes.prepend(bathLayoutName(project, roomId));
    return r;
}

// ------------------------------------------------------------ clearance zones

namespace {
// Counter-run cabinets and appliances (base height, against a wall).
bool clearanceKind(FixtureKind k)
{
    switch (k) {
    case FixtureKind::BaseCabinet: case FixtureKind::SinkBase: case FixtureKind::Range: case FixtureKind::Refrigerator:
    case FixtureKind::Dishwasher: case FixtureKind::DrawerBase: case FixtureKind::BlindCornerBase: case FixtureKind::LazySusanBase:
    case FixtureKind::TallCabinet: case FixtureKind::OvenCabinet: case FixtureKind::BaseFiller: case FixtureKind::TallFiller:
        return true;
    default:
        return false;
    }
}
} // namespace

std::vector<ClearanceZone> clearanceZones(const Project &project, Id level)
{
    std::vector<ClearanceZone> out;
    std::vector<const Fixture *> fx;
    for (const Fixture &f : project.fixtures())
        if (f.level == level && !isElectrical(f.kind) && !isFurniture(f.kind))
            fx.push_back(&f);
    for (const Fixture *f : fx) {
        double front = 0, width = f->width;
        QString label;
        const FixtureKind role = plumbingRole(f->kind);
        switch (role) {
        case FixtureKind::Toilet:
            front = in(21), width = std::max(f->width, in(30)), label = QObject::tr("21\" clear, 30\" wide");
            break;
        case FixtureKind::Vanity: case FixtureKind::DoubleVanity: case FixtureKind::Bathtub: case FixtureKind::Shower:
            front = in(21), label = QObject::tr("21\" clear");
            break;
        case FixtureKind::BaseCabinet: case FixtureKind::SinkBase: case FixtureKind::Range: case FixtureKind::Refrigerator:
        case FixtureKind::Dishwasher: case FixtureKind::DrawerBase: case FixtureKind::BlindCornerBase: case FixtureKind::LazySusanBase:
        case FixtureKind::TallCabinet: case FixtureKind::OvenCabinet: case FixtureKind::Island:
            front = in(42), label = QObject::tr("42\" aisle");
            break;
        case FixtureKind::Washer: case FixtureKind::Dryer:
            front = in(36), label = QObject::tr("36\" to load");
            break;
        default:
            break;
        }
        if (front <= 0)
            continue;
        const Vec2 fd = f->facing.normalized(), side{fd.y, -fd.x};
        auto zoneIn = [&](Vec2 dir) {
            const Vec2 s{dir.y, -dir.x};
            const double w = std::abs(dot(dir, fd)) > 0.5 ? width : f->depth;
            const double reach = std::abs(dot(dir, fd)) > 0.5 ? f->depth / 2 : f->width / 2;
            const Vec2 c = f->position + dir * reach;
            return Polygon{c - s * (w / 2), c + s * (w / 2), c + s * (w / 2) + dir * front, c - s * (w / 2) + dir * front};
        };
        std::vector<Vec2> dirs{fd};
        if (f->kind == FixtureKind::Island)
            dirs = {fd, fd * -1.0};
        for (Vec2 dir : dirs) {
            ClearanceZone z;
            z.fixture = f->id;
            z.zone = zoneIn(dir);
            z.label = label;
            Polygon zz = z.zone;
            if (signedArea(zz) < 0)
                std::reverse(zz.begin(), zz.end());
            for (const Wall *w : wallsOn(project, level)) {
                Polygon wo = w->outline();
                if (signedArea(wo) < 0)
                    std::reverse(wo.begin(), wo.end());
                z.blocked = z.blocked || overlapArea(zz, wo) > in(2) * in(2);
            }
            const bool counterRun = front == in(42) && f->kind != FixtureKind::Island;
            for (const Fixture *g : fx) {
                if (g == f || g->elevation >= in(30))
                    continue;
                // At an inside corner the other leg's counter always sits in the aisle's
                // end: a run square to this one isn't in the way.
                if (counterRun && g->kind != FixtureKind::Island && std::abs(dot(g->facing.normalized(), fd)) < 0.1 &&
                    clearanceKind(g->kind))
                    continue;
                Polygon go = g->outline();
                if (signedArea(go) < 0)
                    std::reverse(go.begin(), go.end());
                z.blocked = z.blocked || overlapArea(zz, go) > in(2) * in(2);
            }
            out.push_back(z);
        }
    }
    return out;
}

// ------------------------------------------------------------ one-click annotate

QString AnnotateReport::summary() const
{
    QStringList parts;
    if (named)
        parts << QObject::tr("%n room(s) named", nullptr, named);
    if (labels)
        parts << QObject::tr("%n label(s) turned on", nullptr, labels);
    if (roomDims)
        parts << QObject::tr("%n room size dimension(s)", nullptr, roomDims);
    if (exteriorDims)
        parts << QObject::tr("%n outside dimension(s)", nullptr, exteriorDims);
    return parts.isEmpty() ? QObject::tr("Nothing to add") : parts.join(QStringLiteral(", "));
}

AnnotateReport annotatePlan(Project &project, Id level)
{
    AnnotateReport rep;
    // Room labels and names.
    std::map<RoomType, int> counts;
    for (const Room &r0 : std::vector<Room>(project.rooms())) {
        if (r0.level != level)
            continue;
        Room r = r0;
        bool changed = false;
        if (!r.showLabel) {
            r.showLabel = true;
            ++rep.labels;
            changed = true;
        }
        const bool generic = r.name.isEmpty() || r.name.startsWith(QLatin1String("Room "));
        if (generic && r.type != RoomType::Unset && r.type != RoomType::Other) {
            const int n = ++counts[r.type];
            r.name = roomTypeName(r.type) + (n > 1 ? QStringLiteral(" %1").arg(n) : QString());
            ++rep.named;
            changed = true;
        }
        if (changed)
            project.replaceRoom(r);
    }
    // Room sizes: width and depth inside face to face, replacing ones placed before.
    std::vector<Id> old;
    for (const Annotation &a : project.annotations())
        if (a.level == level && a.kind == AnnotationKind::Dimension && a.detail == QLatin1String("@room"))
            old.push_back(a.id);
    for (Id id : old)
        project.removeAnnotation(id);
    for (const Room &r : project.rooms()) {
        if (r.level != level)
            continue;
        const auto box = roomBox(r);
        if (!box || box->w() < ft(4) || box->h() < ft(4))
            continue;
        const auto sides = boxSides(project, r, *box);
        // Across the room a third of the way in, clear of the label in the middle.
        const Vec2 a = sides[3].b + (sides[3].a - sides[3].b) * 0.33, b = a + sides[3].inward * distance(sides[3].a, sides[1].b);
        Vec2 h0{sides[0].a.x, sides[0].a.y + box->h() * 0.3}, h1{sides[0].b.x, h0.y};
        Vec2 v0{sides[0].a.x + box->w() * 0.3, sides[0].a.y}, v1{v0.x, sides[2].a.y};
        Q_UNUSED(a);
        Q_UNUSED(b);
        for (auto [s, e] : {std::pair{h0, h1}, std::pair{v0, v1}}) {
            Annotation d = project.makeDimension(s, e, 0);
            d.level = level;
            d.detail = QStringLiteral("@room");
            project.addAnnotation(d);
            ++rep.roomDims;
        }
    }
    // Tags: the doors and windows layer on.
    project.setLayerVisible(project.openingLayer(), true);
    project.setLayerVisible(project.roomLayer(), true);
    project.setLayerVisible(project.dimensionLayer(), true);
    rep.exteriorDims = placeExteriorDimensions(project, level);
    return rep;
}

// ------------------------------------------------------------ the whole checker

double egressOpening(const Opening &w)
{
    if (w.kind != OpeningKind::Window)
        return 0;
    const double fw = w.width - in(4), fh = w.height - in(4);
    switch (w.windowStyle) {
    case WindowStyle::Fixed: return 0;
    case WindowStyle::Casement: return std::max(0.0, fw) * std::max(0.0, fh);
    case WindowStyle::DoubleHung:
    case WindowStyle::SingleHung: return std::max(0.0, fw) * std::max(0.0, (w.height - in(6)) / 2);
    // Awnings and hoppers open only as far as their arms let them: about a third.
    case WindowStyle::Awning:
    case WindowStyle::Hopper: return std::max(0.0, fw) * std::max(0.0, fh) / 3;
    case WindowStyle::ArchTop:
    case WindowStyle::Round: return 0;
    case WindowStyle::Sliding: return std::max(0.0, (w.width - in(6)) / 2) * std::max(0.0, fh);
    }
    return 0;
}

bool meetsEgress(const Opening &w)
{
    if (w.kind != OpeningKind::Window || egressOpening(w) <= 0 || w.sill > in(44) + kSame)
        return false;
    // Awnings and hoppers don't open wide enough to climb out of.
    if (w.windowStyle == WindowStyle::Awning || w.windowStyle == WindowStyle::Hopper)
        return false;
    double cw = w.width - in(4), ch = w.height - in(4);
    if (w.windowStyle == WindowStyle::DoubleHung || w.windowStyle == WindowStyle::SingleHung)
        ch = (w.height - in(6)) / 2;
    if (w.windowStyle == WindowStyle::Sliding)
        cw = (w.width - in(6)) / 2;
    return egressOpening(w) >= 5.7 * 144 * kInch * kInch - 1 && ch >= in(24) - kSame && cw >= in(20) - kSame;
}

std::vector<PlanIssue> printChecks(const Project &project)
{
    std::vector<PlanIssue> out;
    const QString cat = QObject::tr("Before you print");
    for (const Room &r : project.rooms()) {
        const RoomType t = roomTypeOf(r);
        if (r.name.isEmpty() || (r.name.startsWith(QLatin1String("Room ")) && r.type == RoomType::Unset)) {
            PlanIssue i = issue(cat, r.level, centroid(r.boundary), {r.id}, QObject::tr("%1 has no name or type").arg(r.name.isEmpty() ? QObject::tr("A room") : r.name), true);
            out.push_back(i);
        }
        if (t != RoomType::Bedroom)
            continue;
        bool egress = false, smoke = false;
        for (const Opening &o : project.openings()) {
            const Wall *w = project.wall(o.wallId);
            if (!w || w->level != r.level || !onOutside(project, *w) || o.kind != OpeningKind::Window)
                continue;
            const Vec2 c = openingCentre(*w, o), n = (w->end - w->start).normalized().perpendicular() * (w->thickness / 2 + in(6));
            if ((containsPoint(r.boundary, c + n) || containsPoint(r.boundary, c - n)) && meetsEgress(o))
                egress = true;
        }
        for (const Fixture &f : project.fixtures())
            smoke = smoke || (f.level == r.level && f.kind == FixtureKind::SmokeAlarm && containsPoint(r.boundary, f.position));
        if (!egress)
            out.push_back(issue(cat, r.level, centroid(r.boundary), {r.id},
                                QObject::tr("%1 has no egress window: it needs one with 5.7 sq ft clear, 24\" high, 20\" wide and a sill no higher than 44\" (IRC R310)")
                                    .arg(r.name)));
        if (!smoke) {
            PlanIssue i = issue(cat, r.level, centroid(r.boundary), {r.id}, QObject::tr("%1 has no smoke alarm (IRC R314)").arg(r.name));
            i.fix = IssueFix::Custom;
            i.customFix = FixSmokeAlarm;
            i.fixLabel = QObject::tr("Add a smoke alarm");
            out.push_back(i);
        }
    }
    // Dimensions deleted off exterior walls (where the floor's strings aren't placed by hand).
    for (const Wall &w : project.walls()) {
        const Level *l = project.level(w.level);
        if (w.kind == WallKind::Exterior && w.hideDimension && l && !l->placedExteriorDims)
            out.push_back(issue(cat, w.level, (w.start + w.end) * 0.5, {w.id}, QObject::tr("An outside wall's dimension was deleted"), true));
    }
    for (Id layer : {project.openingLayer(), project.roomLayer(), project.dimensionLayer()})
        if (!project.isLayerVisible(layer)) {
            PlanIssue i = issue(cat, project.activeLevel(), {}, {},
                                QObject::tr("The %1 layer is hidden, so it won't print").arg(project.layer(layer)->name.toLower()), true);
            i.fix = IssueFix::Custom;
            i.customFix = FixShowLayer;
            i.ids = {layer};
            i.fixLabel = QObject::tr("Show it");
            out.push_back(i);
        }
    bool door = false;
    for (const Opening &o : project.openings())
        if (const Wall *w = project.wall(o.wallId); w && o.kind == OpeningKind::Door && onOutside(project, *w) && o.doorStyle != DoorStyle::Garage)
            door = true;
    if (!project.walls().empty() && !door)
        out.push_back(issue(cat, project.levels().front().id, {}, {}, QObject::tr("The house has no outside door (other than a garage door)")));
    return out;
}

std::vector<PlanIssue> checkPlan(const Project &project)
{
    std::vector<PlanIssue> out = checkDrafting(project);
    for (const Level &l : project.levels()) {
        for (Id id : thinPlumbingWalls(project, l.id)) {
            const Wall *w = project.wall(id);
            PlanIssue i = issue(QObject::tr("Walls"), l.id, (w->start + w->end) * 0.5, {id},
                                QObject::tr("A 2x4 wall has plumbing on it: a 2x6 wall gives the drain and vent room"), true);
            i.fix = IssueFix::Custom;
            i.customFix = FixPlumbingWall;
            i.fixLabel = QObject::tr("Make it 2x6");
            out.push_back(i);
        }
        for (PlanIssue &i : doorSwingConflicts(project, l.id))
            out.push_back(i);
        for (const BracingProblem &b : bracingCheck(project, l.id))
            out.push_back(issue(QObject::tr("Structure"), l.id, b.at, b.walls, b.text + QObject::tr(": use a portal frame or move an opening"), true));
        for (PlanIssue &i : stackCheck(project, l.id))
            out.push_back(i);
        for (const ClearanceZone &z : clearanceZones(project, l.id))
            if (z.blocked) {
                const Fixture *f = project.fixture(z.fixture);
                out.push_back(issue(QObject::tr("Cabinets and fixtures"), l.id, centroid(z.zone), {z.fixture},
                                    QObject::tr("Not enough room in front of the %1 (%2)").arg(fixtureSpec(f->kind).name.toLower(), z.label), true));
            }
    }
    for (PlanIssue &i : stairChecks(project))
        out.push_back(i);
    for (PlanIssue &i : spanIssues(project)) {
        // A header that is too small: the fix puts in the one the load needs.
        if (!i.ids.empty() && project.opening(i.ids[0]) && i.text.contains(QObject::tr(": use "))) {
            i.fix = IssueFix::Custom;
            i.customFix = FixHeaderSpan;
            i.fixLabel = QObject::tr("Use the bigger header");
        }
        out.push_back(i);
    }
    for (PlanIssue &i : beamIssues(project))
        out.push_back(i);
    for (PlanIssue &i : printChecks(project))
        out.push_back(i);
    return out;
}

bool fixPlanIssue(Project &project, const PlanIssue &issue)
{
    if (issue.fix != IssueFix::Custom)
        return fixDraftingIssue(project, issue);
    switch (issue.customFix) {
    case FixSmokeAlarm: {
        const Room *r = issue.ids.empty() ? nullptr : project.room(issue.ids[0]);
        if (!r)
            return false;
        Fixture f = project.makeFixture(FixtureKind::SmokeAlarm, centroid(r->boundary), {0, -1});
        f.level = r->level;
        project.addFixture(f);
        return true;
    }
    case FixPlumbingWall: {
        const Wall *w = issue.ids.empty() ? nullptr : project.wall(issue.ids[0]);
        return w && thickenPlumbingWalls(project, w->level) > 0;
    }
    case FixHeaderSpan:
        return !issue.ids.empty() && fixHeaderSpan(project, issue.ids[0]);
    case FixShowLayer:
        return !issue.ids.empty() && project.setLayerVisible(issue.ids[0], true);
    case FixAddBeams:
    case FixSizeBeam:
    case FixBeamPosts:
        return fixBeamIssue(project, issue);
    default:
        return false;
    }
}

} // namespace hewn
