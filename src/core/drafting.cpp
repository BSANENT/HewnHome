#include "drafting.h"
#include "plandims.h"

#include "curvedwalls.h"

#include "editing.h"
#include "finishes.h"
#include "fixtures.h"
#include "framing.h"

#include <QObject>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>

namespace hewn {

namespace {

constexpr double kSame = 1.0;  // 1 mm: the same point
constexpr double kInch = 25.4;

double cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }

// Where the line p + t*d meets q + s*e; nothing if they are parallel.
std::optional<Vec2> lineIntersection(Vec2 p, Vec2 d, Vec2 q, Vec2 e)
{
    const double den = cross(d, e);
    if (std::abs(den) < 1e-9)
        return std::nullopt;
    const double t = cross(q - p, e) / den;
    return p + d * t;
}

// The part of segment a-b lying along a wall's centre line (within `tol` of
// it), as distances along the wall from its start. Nothing if they don't run together.
std::optional<std::pair<double, double>> alongWall(const Wall &w, Vec2 a, Vec2 b, double tol)
{
    const double len = w.length();
    if (len < kSame || distance(a, b) < kSame)
        return std::nullopt;
    const Vec2 dir = (w.end - w.start) * (1.0 / len);
    const Vec2 n = dir.perpendicular();
    if (std::abs(dot(a - w.start, n)) > tol || std::abs(dot(b - w.start, n)) > tol)
        return std::nullopt;
    double s = dot(a - w.start, dir), e = dot(b - w.start, dir);
    if (s > e)
        std::swap(s, e);
    s = std::max(s, 0.0);
    e = std::min(e, len);
    if (e - s < kSame)
        return std::nullopt;
    return std::pair{s, e};
}

std::vector<const Wall *> wallsOn(const Project &p, Id level)
{
    std::vector<const Wall *> out;
    for (const Wall &w : p.walls())
        if (w.level == level)
            out.push_back(&w);
    return out;
}

// The stretches of side a-b that no wall on `level` runs along, as fractions 0..1.
std::vector<std::pair<double, double>> uncovered(const Project &p, Id level, Vec2 a, Vec2 b, double tol)
{
    const double len = distance(a, b);
    std::vector<std::pair<double, double>> covered;
    const Vec2 dir = (b - a) * (1.0 / std::max(len, 1e-9));
    for (const Wall *w : wallsOn(p, level)) {
        const Vec2 wd = (w->end - w->start).normalized();
        if (std::abs(cross(wd, dir)) > 0.01)
            continue;
        if (std::abs(dot(w->start - a, dir.perpendicular())) > tol)
            continue;
        double s = dot(w->start - a, dir), e = dot(w->end - a, dir);
        if (s > e)
            std::swap(s, e);
        s = std::max(s, 0.0);
        e = std::min(e, len);
        if (e - s > kSame)
            covered.push_back({s, e});
    }
    std::sort(covered.begin(), covered.end());
    std::vector<std::pair<double, double>> gaps;
    double at = 0;
    for (const auto &[s, e] : covered) {
        if (s > at + kSame)
            gaps.push_back({at, s});
        at = std::max(at, e);
    }
    if (len > at + kSame)
        gaps.push_back({at, len});
    return gaps;
}

// Signs a room's outline: +1 counter-clockwise, -1 clockwise.
double windingSign(const Polygon &poly) { return signedArea(poly) >= 0 ? 1.0 : -1.0; }

// The room on `level` containing `p`, preferring the smallest.
const Room *roomContaining(const Project &p, Id level, Vec2 at)
{
    const Room *best = nullptr;
    for (const Room &r : p.rooms())
        if (r.level == level && r.boundary.size() >= 3 && containsPoint(r.boundary, at))
            if (!best || r.area() < best->area())
                best = &r;
    return best;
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

QString lengthText(const Project &p, double mm) { return units::formatLength(mm, p.unitSystem); }

QString roomLabel(const Room &r) { return r.name.isEmpty() ? QObject::tr("a room") : r.name; }

} // namespace

std::optional<std::pair<double, double>> stretchAlongWall(const Wall &w, Vec2 a, Vec2 b, double tol) { return alongWall(w, a, b, tol); }

Vec2 wallOutside(const Project &project, const Wall &w)
{
    const Vec2 dir = (w.end - w.start).normalized(), n = dir.perpendicular();
    const Vec2 mid = (w.start + w.end) * 0.5;
    const double probe = w.thickness / 2 + units::inches(6);
    const bool left = roomContaining(project, w.level, mid + n * probe) != nullptr;
    const bool right = roomContaining(project, w.level, mid - n * probe) != nullptr;
    if (left && !right)
        return n * -1.0;
    return n;
}

// ------------------------------------------------------------ outside faces

Polygon insetPolygon(const Polygon &poly, double inward)
{
    const size_t n = poly.size();
    if (n < 3 || inward == 0)
        return poly;
    const double sign = windingSign(poly);
    Polygon out;
    out.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        const Vec2 prev = poly[(i + n - 1) % n], cur = poly[i], next = poly[(i + 1) % n];
        const Vec2 d1 = (cur - prev).normalized(), d2 = (next - cur).normalized();
        const Vec2 n1 = d1.perpendicular() * (sign * inward), n2 = d2.perpendicular() * (sign * inward);
        if (const auto x = lineIntersection(prev + n1, d1, cur + n2, d2))
            out.push_back(*x);
        else
            out.push_back(cur + n2);
    }
    return out;
}

bool touchesWalls(const Project &project, Id level, const Polygon &poly, double tolerance)
{
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = poly[i], b = poly[(i + 1) % n];
        for (const Wall *w : wallsOn(project, level)) {
            // On the centre line, or anywhere within the wall's thickness (drawn to a face).
            const auto part = alongWall(*w, a, b, w->thickness / 2 + tolerance);
            if (part && part->second - part->first > tolerance)
                return true;
        }
    }
    return false;
}

Polygon roomOutlineForOutsideFaces(const Project &project, const Polygon &drawn)
{
    if (drawn.size() < 3 || touchesWalls(project, project.activeLevel(), drawn))
        return drawn;
    // In to the face the plan measures to: the outside of the studs for framing
    // dimensions, so a 36' x 36' box is framed 36' x 36'.
    Wall typical;
    typical.thickness = project.defaults.exteriorWallThickness;
    typical.kind = WallKind::Exterior;
    const double half = dimensionFaceOffset(project, typical);
    // Too small to take the walls inside it: leave it as drawn.
    const Polygon inset = insetPolygon(drawn, half);
    if (area(inset) < area(drawn) * 0.25 || windingSign(inset) != windingSign(drawn))
        return drawn;
    return inset;
}

bool insetClosedRun(Project &project, const std::vector<Id> &run)
{
    const size_t n = run.size();
    if (n < 3)
        return false;
    std::vector<Wall> walls;
    std::set<Id> ids(run.begin(), run.end());
    for (Id id : run) {
        const Wall *w = project.wall(id);
        if (!w || w->kind != WallKind::Exterior || w->length() < kSame)
            return false;
        walls.push_back(*w);
    }
    for (size_t i = 0; i < n; ++i)
        if (distance(walls[i].end, walls[(i + 1) % n].start) > kSame)
            return false;  // not a closed loop, end to start
    const Id level = walls.front().level;
    // Nothing else may touch the loop: it stands on its own.
    for (const Wall *o : wallsOn(project, level)) {
        if (ids.count(o->id))
            continue;
        for (const Wall &w : walls)
            for (Vec2 e : {o->start, o->end})
                if (distance(e, closestPointOnSegment(e, w.start, w.end)) < w.thickness / 2 + o->thickness / 2 + kSame)
                    return false;
    }
    Polygon corners;
    for (const Wall &w : walls)
        corners.push_back(w.start);
    const double sign = windingSign(corners);
    std::vector<Vec2> newCorners(n);
    for (size_t i = 0; i < n; ++i) {
        const Wall &prev = walls[(i + n - 1) % n], &cur = walls[i];
        const Vec2 d1 = (prev.end - prev.start).normalized(), d2 = (cur.end - cur.start).normalized();
        const Vec2 o1 = d1.perpendicular() * (sign * dimensionFaceOffset(project, prev)),
                   o2 = d2.perpendicular() * (sign * dimensionFaceOffset(project, cur));
        const auto x = lineIntersection(prev.start + o1, d1, cur.start + o2, d2);
        newCorners[i] = x ? *x : cur.start + o2;
    }
    // Doors and windows keep their place on the wall.
    std::vector<std::pair<Opening, Vec2>> keep;
    for (const Opening &o : project.openings())
        if (const Wall *w = project.wall(o.wallId); w && ids.count(w->id))
            keep.push_back({o, w->start + (w->end - w->start).normalized() * o.offset});
    for (size_t i = 0; i < n; ++i) {
        Wall w = walls[i];
        w.start = newCorners[i];
        w.end = newCorners[(i + 1) % n];
        project.replaceWall(w);
    }
    // Rooms drawn on the old centre lines follow.
    for (const Room &r : std::vector<Room>(project.rooms())) {
        if (r.level != level)
            continue;
        Room moved = r;
        bool changed = false;
        for (Vec2 &v : moved.boundary)
            for (size_t i = 0; i < n; ++i)
                if (distance(v, walls[i].start) < kSame) {
                    v = newCorners[i];
                    changed = true;
                    break;
                }
        if (changed)
            project.replaceRoom(moved);
    }
    for (auto &[o, at] : keep) {
        const Wall *w = project.wall(o.wallId);
        const double along = dot(at - w->start, (w->end - w->start).normalized());
        o.offset = std::clamp(along, o.width / 2, std::max(o.width / 2, w->length() - o.width / 2));
        project.replaceOpening(o);
    }
    // Curved walls in the run moved in to a smaller (or out to a larger) radius.
    std::set<Id> curves;
    for (const Wall &w : walls)
        if (w.curve)
            curves.insert(w.curve);
    for (Id c : curves)
        refitCurve(project, c);
    return true;
}

// ------------------------------------------------------------ closing and squaring

std::optional<ClosingSuggestion> suggestClosingWall(const Project &project, const std::vector<Id> &run)
{
    if (run.size() < 2)
        return std::nullopt;
    const Wall *first = project.wall(run.front());
    const Wall *last = project.wall(run.back());
    if (!first || !last || distance(last->end, first->start) < kSame)
        return std::nullopt;
    ClosingSuggestion s;
    s.to = first->start;
    s.from = last->end;
    if (const auto c = squaredClosingCorner(last->start, last->end, first->start)) {
        s.squaredCorner = *c;
        s.from = *c;
    }
    return s;
}

namespace {
// Degrees off the nearest multiple of `step`, and that multiple.
std::pair<double, double> skew(Vec2 d, double step)
{
    double deg = std::atan2(d.y, d.x) * 180.0 / M_PI;
    const double nearest = std::round(deg / step) * step;
    return {std::abs(deg - nearest), nearest};
}
} // namespace

std::vector<OffSquareWall> offSquareWalls(const Project &project, Id level, double maxSkewDegrees)
{
    std::vector<OffSquareWall> out;
    for (const Wall *w : wallsOn(project, level)) {
        if (w->length() < units::feet(1))
            continue;
        const auto [off, _] = skew(w->end - w->start, 45.0);
        if (off > 0.05 && off < maxSkewDegrees)
            out.push_back({w->id, off});
    }
    return out;
}

bool squareWall(Project &project, Id wallId)
{
    const Wall *w = project.wall(wallId);
    if (!w || w->length() < kSame)
        return false;
    const auto [off, nearest] = skew(w->end - w->start, 45.0);
    if (off < 1e-6)
        return false;
    // Turn about the end with more walls on it, so the rest of the plan stays put.
    const size_t atStart = wallEndsAt(project, w->start, kSame).size();
    const size_t atEnd = wallEndsAt(project, w->end, kSame).size();
    const double r = nearest * M_PI / 180.0;
    const Vec2 dir{std::cos(r), std::sin(r)};
    const double len = w->length();
    if (atEnd > atStart) {
        const Vec2 from = w->start, to = w->end - dir * len;
        moveCorner(project, from, to);
    } else {
        const Vec2 from = w->end, to = w->start + dir * len;
        moveCorner(project, from, to);
    }
    clampOpenings(project);
    return true;
}

// ------------------------------------------------------------ wall join cleanup

QString JoinReport::summary() const
{
    QStringList parts;
    if (gapsClosed)
        parts << QObject::tr("%n gap(s) closed", nullptr, gapsClosed);
    if (teesJoined)
        parts << QObject::tr("%n T or L join(s) fixed", nullptr, teesJoined);
    if (overlapsMerged)
        parts << QObject::tr("%n overlapping wall(s) merged", nullptr, overlapsMerged);
    if (tinyRemoved)
        parts << QObject::tr("%n tiny wall(s) removed", nullptr, tinyRemoved);
    return parts.isEmpty() ? QObject::tr("Wall joins are clean") : parts.join(QStringLiteral(", "));
}

namespace {

struct JoinEvent {
    int kind;  // 0 gap, 1 tee, 2 overlap, 3 tiny
    Vec2 at;
    std::vector<Id> walls;
};

// Moves one wall end only (not the other walls at that point).
void moveEnd(Project &p, Id wallId, bool atStart, Vec2 to)
{
    Wall w = *p.wall(wallId);
    const Vec2 from = atStart ? w.start : w.end;
    (atStart ? w.start : w.end) = to;
    p.replaceWall(w);
    // Room corners there follow.
    for (const Room &r : std::vector<Room>(p.rooms())) {
        if (r.level != w.level)
            continue;
        Room m = r;
        bool changed = false;
        for (Vec2 &v : m.boundary)
            if (distance(v, from) < kSame) {
                v = to;
                changed = true;
            }
        if (changed)
            p.replaceRoom(m);
    }
}

bool cleanupPass(Project &p, Id level, double gap, std::vector<JoinEvent> *log, JoinReport &rep)
{
    // Curved walls' flat sections are short on purpose and meet at angles: leave them be.
    std::vector<const Wall *> ws = wallsOn(p, level);
    std::erase_if(ws, [](const Wall *w) { return w->curve != 0; });
    // 1. Walls shorter than the gap: their ends become one corner and the wall goes.
    for (const Wall *w : ws) {
        if (w->length() < gap) {
            const Id id = w->id;
            const Vec2 s = w->start, e = w->end, mid = (s + e) * 0.5;
            if (log)
                log->push_back({3, mid, {id}});
            p.removeWall(id);
            moveCorner(p, s, mid);
            moveCorner(p, e, mid);
            ++rep.tinyRemoved;
            return true;
        }
    }
    // 2. Two wall ends a little apart: one corner.
    struct End {
        const Wall *w;
        bool atStart;
        Vec2 at;
    };
    std::vector<End> ends;
    for (const Wall *w : ws) {
        ends.push_back({w, true, w->start});
        ends.push_back({w, false, w->end});
    }
    // A thinner wall carrying straight on from a thicker one, stepped sideways
    // so one face runs flush (a 2x4 flush with the inside of a 2x6): its end
    // and the corner it steps from are meant to be apart.
    auto flushStep = [&](const End &e, const End &f) {
        if (e.w == f.w || std::abs(e.w->thickness - f.w->thickness) < kSame)
            return false;
        const Vec2 de = (e.w->end - e.w->start).normalized(), df = (f.w->end - f.w->start).normalized();
        if (std::abs(cross(de, df)) > 1e-4 || std::abs(dot(f.at - e.at, de)) > kSame)
            return false;
        return std::abs(std::abs(dot(f.at - e.at, de.perpendicular())) - std::abs(e.w->thickness - f.w->thickness) / 2) <= kSame;
    };
    auto stepped = [&](const End &a, const End &b) {
        for (const End &f : ends)
            if (flushStep(a, f) && (f.w == b.w || distance(f.at, b.at) <= kSame))
                return true;
        return false;
    };
    for (size_t i = 0; i < ends.size(); ++i)
        for (size_t j = i + 1; j < ends.size(); ++j) {
            const End &a = ends[i], &b = ends[j];
            if (a.w == b.w)
                continue;
            const double d = distance(a.at, b.at);
            if (d <= kSame || d >= gap)
                continue;
            if (stepped(a, b) || stepped(b, a))
                continue;
            // Already joined to each other through a third end at one of them? Only join free pairs.
            Vec2 target = (a.at + b.at) * 0.5;
            const Vec2 da = (a.w->end - a.w->start).normalized(), db = (b.w->end - b.w->start).normalized();
            if (std::abs(cross(da, db)) > 0.2)
                if (const auto x = lineIntersection(a.w->start, da, b.w->start, db))
                    if (distance(*x, a.at) < gap * 2 && distance(*x, b.at) < gap * 2)
                        target = *x;
            if (log)
                log->push_back({0, target, {a.w->id, b.w->id}});
            const Vec2 fa = a.at, fb = b.at;
            moveCorner(p, fa, target);
            moveCorner(p, fb, target);
            ++rep.gapsClosed;
            return true;
        }
    // 3. A wall end stopping short of, or poking through, another wall: onto its centre line.
    for (const End &e : ends) {
        // Ends that already meet another wall's end are corners, not tees.
        bool corner = false;
        for (const End &o : ends)
            if (o.w != e.w && distance(o.at, e.at) <= kSame)
                corner = true;
        if (corner)
            continue;
        const Vec2 ed = (e.w->end - e.w->start).normalized();
        for (const Wall *o : ws) {
            if (o == e.w || o->length() < kSame)
                continue;
            const Vec2 od = (o->end - o->start).normalized();
            if (std::abs(cross(ed, od)) < 0.34)  // within 20° of parallel: not a tee
                continue;
            const double along = dot(e.at - o->start, od);
            if (along < o->thickness / 2 || along > o->length() - o->thickness / 2)
                continue;  // near o's ends: the gap rule handles corners
            const double off = std::abs(dot(e.at - o->start, od.perpendicular()));
            if (off <= kSame || off > o->thickness / 2 + gap)
                continue;
            const auto x = lineIntersection(e.w->start, ed, o->start, od);
            if (!x || distance(*x, e.at) > o->thickness / 2 + gap)
                continue;
            // Keep the end's own wall from flipping around.
            const Vec2 other = e.atStart ? e.w->end : e.w->start;
            if (distance(other, *x) < gap)
                continue;
            if (log)
                log->push_back({1, *x, {e.w->id, o->id}});
            moveEnd(p, e.w->id, e.atStart, *x);
            ++rep.teesJoined;
            return true;
        }
    }
    // 4. Walls on the same line overlapping: one wall.
    for (size_t i = 0; i < ws.size(); ++i)
        for (size_t j = i + 1; j < ws.size(); ++j) {
            const Wall *a = ws[i], *b = ws[j];
            if (a->kind != b->kind || std::abs(a->thickness - b->thickness) > kSame)
                continue;
            const auto part = alongWall(*a, b->start, b->end, kSame);
            if (!part)
                continue;
            const Vec2 dir = (a->end - a->start).normalized();
            const double bs = dot(b->start - a->start, dir), be = dot(b->end - a->start, dir);
            const double lo = std::min({0.0, bs, be}), hi = std::max({a->length(), bs, be});
            Wall merged = *a;
            const Vec2 origin = a->start;
            merged.start = origin + dir * lo;
            merged.end = origin + dir * hi;
            merged.height = std::max(a->height, b->height);
            // Openings of both keep where they are.
            std::vector<Opening> moved;
            for (const Opening &o : p.openings())
                if (o.wallId == a->id || o.wallId == b->id) {
                    const Wall *host = o.wallId == a->id ? a : b;
                    const Vec2 at = host->start + (host->end - host->start).normalized() * o.offset;
                    Opening m = o;
                    m.wallId = merged.id;
                    m.offset = dot(at - merged.start, dir);
                    moved.push_back(m);
                }
            const Id bid = b->id;
            if (log)
                log->push_back({2, (merged.start + merged.end) * 0.5, {a->id, bid}});
            for (const Opening &o : p.openings())
                if (o.wallId == bid)
                    ;  // removed with the wall, re-added below
            p.removeWall(bid);
            p.replaceWall(merged);
            for (const Opening &m : moved) {
                if (p.opening(m.id))
                    p.replaceOpening(m);
                else
                    p.addOpening(m);
            }
            ++rep.overlapsMerged;
            return true;
        }
    return false;
}

JoinReport cleanup(Project &p, Id level, double gap, std::vector<JoinEvent> *log)
{
    JoinReport rep;
    for (int pass = 0; pass < 500 && cleanupPass(p, level, gap, log, rep); ++pass) {
    }
    clampOpenings(p);
    return rep;
}

} // namespace

JoinReport cleanupWallJoins(Project &project, Id level, double gap) { return cleanup(project, level, gap, nullptr); }

JoinReport findJoinProblems(const Project &project, Id level, double gap)
{
    Project copy = project;
    return cleanup(copy, level, gap, nullptr);
}

// ------------------------------------------------------------ rooms

int roomEdgeAt(const Room &room, Vec2 p, double tolerance)
{
    const size_t n = room.boundary.size();
    int best = -1;
    double bestD = tolerance;
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = room.boundary[i], b = room.boundary[(i + 1) % n];
        const double d = distance(p, closestPointOnSegment(p, a, b));
        if (d <= bestD) {
            bestD = d;
            best = int(i);
        }
    }
    return best;
}

void pushRoomEdge(Project &project, Id roomId, int edge, double dist)
{
    const Room *r = project.room(roomId);
    if (!r || edge < 0 || size_t(edge) >= r->boundary.size() || std::abs(dist) < 1e-6)
        return;
    const size_t n = r->boundary.size();
    const Vec2 a = r->boundary[size_t(edge)], b = r->boundary[(size_t(edge) + 1) % n];
    const Vec2 dir = (b - a).normalized();
    // Outward: to the right of a counter-clockwise outline.
    const Vec2 out = dir.perpendicular() * (-windingSign(r->boundary));
    const Vec2 shift = out * dist;
    // Every corner on this side's line within the stretch of the walls along it moves.
    std::vector<Vec2> points{a, b};
    double lo = 0, hi = distance(a, b);
    for (const Wall *w : wallsOn(project, r->level)) {
        const Vec2 wd = (w->end - w->start).normalized();
        if (std::abs(cross(wd, dir)) > 0.01 || std::abs(dot(w->start - a, dir.perpendicular())) > kSame)
            continue;
        const double s = dot(w->start - a, dir), e = dot(w->end - a, dir);
        if (std::max(s, e) < -kSame || std::min(s, e) > distance(a, b) + kSame)
            continue;  // on the line, but beyond this side
        lo = std::min({lo, s, e});
        hi = std::max({hi, s, e});
        points.push_back(w->start);
        points.push_back(w->end);
    }
    // Ends of other walls and room corners on that stretch go too (T joins and neighbours).
    auto onStretch = [&](Vec2 v) {
        const double along = dot(v - a, dir);
        return std::abs(dot(v - a, dir.perpendicular())) <= kSame && along >= lo - kSame && along <= hi + kSame;
    };
    for (const Wall *w : wallsOn(project, r->level))
        for (Vec2 e : {w->start, w->end})
            if (onStretch(e))
                points.push_back(e);
    for (const Room &o : project.rooms())
        if (o.level == r->level)
            for (Vec2 v : o.boundary)
                if (onStretch(v))
                    points.push_back(v);
    std::vector<Vec2> unique;
    for (Vec2 v : points)
        if (std::none_of(unique.begin(), unique.end(), [&](Vec2 u) { return distance(u, v) < kSame; }))
            unique.push_back(v);
    // A wall running along the side but past the room keeps its doors and windows in place.
    for (Vec2 v : unique)
        moveCorner(project, v, v + shift);
    clampOpenings(project);
}

std::optional<Id> splitRoomAt(Project &project, Id roomId, int edge, double dist)
{
    const Room *r = project.room(roomId);
    if (!r || edge < 0 || size_t(edge) >= r->boundary.size() || dist <= 0)
        return std::nullopt;
    const Polygon poly = r->boundary;
    const size_t n = poly.size();
    const Vec2 a = poly[size_t(edge)], b = poly[(size_t(edge) + 1) % n];
    const Vec2 dir = (b - a).normalized();
    const Vec2 in = dir.perpendicular() * windingSign(poly);
    const Vec2 p0 = a + in * dist;
    // Where that line crosses the room's outline.
    std::vector<double> ts;
    for (size_t i = 0; i < n; ++i) {
        const Vec2 q = poly[i], e = poly[(i + 1) % n] - poly[i];
        const double den = cross(dir, e);
        if (std::abs(den) < 1e-9)
            continue;
        const double t = cross(q - p0, e) / den;
        const double s = cross(q - p0, dir) / den;
        if (s >= -1e-9 && s <= 1 + 1e-9)
            ts.push_back(t);
    }
    std::sort(ts.begin(), ts.end());
    ts.erase(std::unique(ts.begin(), ts.end(), [](double x, double y) { return std::abs(x - y) < kSame; }), ts.end());
    const double mid = distance(a, b) / 2;
    std::optional<std::pair<double, double>> pick;
    for (size_t i = 0; i + 1 < ts.size(); ++i) {
        const Vec2 m = p0 + dir * ((ts[i] + ts[i + 1]) / 2);
        if (!containsPoint(poly, m))
            continue;
        if (!pick || (ts[i] <= mid && ts[i + 1] >= mid))
            pick = std::pair{ts[i], ts[i + 1]};
    }
    if (!pick)
        return std::nullopt;
    const Vec2 s = p0 + dir * pick->first, e = p0 + dir * pick->second;
    const Id was = project.activeLevel();
    project.setActiveLevel(r->level);
    Wall w = project.makeWall(s, e, WallKind::Interior);
    w.level = r->level;
    project.addWall(w);
    splitRoomsAlong(project, s, e, w.thickness / 2 + kSame);
    project.setActiveLevel(was);
    return w.id;
}

double sideMeasureOffset(const Project &project, Id roomId, int edge)
{
    const Room *r = project.room(roomId);
    if (!r || edge < 0 || size_t(edge) >= r->boundary.size())
        return 0;
    const Vec2 a = r->boundary[size_t(edge)], b = r->boundary[(size_t(edge) + 1) % r->boundary.size()];
    for (const Wall *w : wallsOn(project, r->level))
        if (w->kind == WallKind::Exterior)
            if (const auto part = alongWall(*w, a, b, kSame); part && part->second - part->first > distance(a, b) / 2)
                return w->thickness / 2;
    return 0;
}

std::optional<SharedWall> sharedWall(const Project &project, Id roomA, Id roomB)
{
    const Room *ra = project.room(roomA), *rb = project.room(roomB);
    if (!ra || !rb || ra->level != rb->level)
        return std::nullopt;
    std::optional<SharedWall> best;
    for (const Wall *w : wallsOn(project, ra->level)) {
        auto spans = [&](const Room &r) {
            std::vector<std::pair<double, double>> out;
            const size_t n = r.boundary.size();
            for (size_t i = 0; i < n; ++i)
                if (const auto part = alongWall(*w, r.boundary[i], r.boundary[(i + 1) % n], kSame))
                    out.push_back(*part);
            return out;
        };
        for (const auto &[as, ae] : spans(*ra))
            for (const auto &[bs, be] : spans(*rb)) {
                const double s = std::max(as, bs), e = std::min(ae, be);
                if (e - s > kSame && (!best || e - s > best->to - best->from))
                    best = SharedWall{w->id, s, e};
            }
    }
    return best;
}

namespace {
double doorWidthBetween(RoomType a, RoomType b)
{
    auto either = [&](RoomType t) { return a == t || b == t; };
    if (either(RoomType::Garage) || either(RoomType::Entry))
        return 36 * kInch;
    if (either(RoomType::Closet))
        return 24 * kInch;
    if (either(RoomType::Bathroom) || either(RoomType::Laundry) || either(RoomType::Utility))
        return 30 * kInch;
    return 32 * kInch;
}
} // namespace

std::optional<Id> addDoorBetween(Project &project, Id roomA, Id roomB)
{
    const auto shared = sharedWall(project, roomA, roomB);
    if (!shared)
        return std::nullopt;
    const Wall *w = project.wall(shared->wall);
    const double width = doorWidthBetween(roomTypeOf(*project.room(roomA)), roomTypeOf(*project.room(roomB)));
    // Clear of the walls meeting this one at the ends of the stretch.
    const double margin = units::inches(4) + project.defaults.interiorWallThickness / 2;
    double from = shared->from + (shared->from > kSame ? margin : margin);
    double to = shared->to - margin;
    if (to - from < width)
        return std::nullopt;
    // Not on top of a door or window already there.
    for (const Opening &o : project.openings())
        if (o.wallId == w->id && o.offset + o.width / 2 > from && o.offset - o.width / 2 < to)
            return std::nullopt;
    double centre = std::round((from + to) / 2 / kInch) * kInch;
    // Doors near a corner are easier to furnish around: put it toward the end
    // nearer the bigger room's other walls only when the stretch is long.
    Opening o = project.makeOpening(w->id, OpeningKind::Door, centre);
    o.width = width;
    o.doorStyle = DoorStyle::Hinged;
    project.addOpening(o);
    return o.id;
}

std::vector<RoomLink> roomLinks(const Project &project, Id level)
{
    std::vector<RoomLink> out;
    for (const Opening &o : project.openings()) {
        if (o.kind != OpeningKind::Door)
            continue;
        const Wall *w = project.wall(o.wallId);
        if (!w || w->level != level)
            continue;
        const Vec2 dir = (w->end - w->start).normalized();
        const Vec2 c = w->start + dir * o.offset, n = dir.perpendicular() * (w->thickness / 2 + units::inches(6));
        const Room *a = roomContaining(project, level, c + n), *b = roomContaining(project, level, c - n);
        if (a && b && a != b)
            out.push_back({a->id, b->id, o.id});
    }
    return out;
}

std::vector<std::pair<Id, Id>> unconnectedNeighbours(const Project &project, Id level)
{
    const auto links = roomLinks(project, level);
    std::vector<std::pair<Id, Id>> out;
    const auto &rooms = project.rooms();
    for (size_t i = 0; i < rooms.size(); ++i)
        for (size_t j = i + 1; j < rooms.size(); ++j) {
            if (rooms[i].level != level || rooms[j].level != level)
                continue;
            const Id a = rooms[i].id, b = rooms[j].id;
            if (std::any_of(links.begin(), links.end(), [&](const RoomLink &l) { return (l.a == a && l.b == b) || (l.a == b && l.b == a); }))
                continue;
            const auto s = sharedWall(project, a, b);
            if (s && s->to - s->from >= units::inches(30))
                out.push_back({a, b});
        }
    return out;
}

std::vector<AdjacencyHint> adjacencyHints(const Project &project, Id level)
{
    std::vector<AdjacencyHint> out;
    for (const RoomLink &l : roomLinks(project, level)) {
        const Room *ra = project.room(l.a), *rb = project.room(l.b);
        const RoomType a = roomTypeOf(*ra), b = roomTypeOf(*rb);
        auto pair = [&](RoomType x, RoomType y) { return (a == x && b == y) || (a == y && b == x); };
        const Room *first = ra, *second = rb;
        auto order = [&](RoomType x) {
            if (roomTypeOf(*rb) == x)
                std::swap(first, second);
        };
        QString text;
        if (pair(RoomType::Bathroom, RoomType::Kitchen)) {
            order(RoomType::Bathroom);
            text = QObject::tr("%1 opens to the kitchen (%2). Most codes and buyers want a hall or vestibule between.");
        } else if (pair(RoomType::Bathroom, RoomType::Dining)) {
            order(RoomType::Bathroom);
            text = QObject::tr("%1 opens to the dining room (%2).");
        } else if (pair(RoomType::Bathroom, RoomType::Living)) {
            order(RoomType::Bathroom);
            text = QObject::tr("%1 opens straight into the living room (%2). A short hall gives more privacy.");
        } else if (pair(RoomType::Garage, RoomType::Bedroom)) {
            order(RoomType::Garage);
            text = QObject::tr("%1 opens to a bedroom (%2). IRC R302.5.1 does not allow a door from a garage into a sleeping room.");
        } else if (pair(RoomType::Utility, RoomType::Bedroom)) {
            order(RoomType::Utility);
            text = QObject::tr("%1 opens to a bedroom (%2). Fuel-burning furnaces and water heaters can't be reached through a bedroom (IRC G2406).");
        } else if (pair(RoomType::Garage, RoomType::Kitchen)) {
            order(RoomType::Garage);
            text = QObject::tr("%1 opens right into the kitchen (%2). A mudroom or laundry in between keeps mess and fumes out.");
        } else if (pair(RoomType::Bedroom, RoomType::Kitchen)) {
            order(RoomType::Bedroom);
            text = QObject::tr("%1 opens to the kitchen (%2).");
        } else {
            continue;
        }
        out.push_back({first->id, second->id, l.door, text.arg(roomLabel(*first), roomLabel(*second))});
    }
    return out;
}

// ------------------------------------------------------------ placing things

std::vector<Readout> distanceReadouts(const Project &project, Id level, const Polygon &outline, const std::vector<Id> &ignore,
                                      double reach)
{
    std::vector<Readout> out;
    if (outline.empty())
        return out;
    double x0 = outline[0].x, x1 = x0, y0 = outline[0].y, y1 = y0;
    for (Vec2 v : outline) {
        x0 = std::min(x0, v.x), x1 = std::max(x1, v.x);
        y0 = std::min(y0, v.y), y1 = std::max(y1, v.y);
    }
    const Vec2 c{(x0 + x1) / 2, (y0 + y1) / 2};
    const Vec2 starts[4] = {{x1, c.y}, {c.x, y1}, {x0, c.y}, {c.x, y0}};
    const Vec2 dirs[4] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
    for (int k = 0; k < 4; ++k) {
        double best = reach;
        for (const Wall *w : wallsOn(project, level)) {
            if (std::find(ignore.begin(), ignore.end(), w->id) != ignore.end())
                continue;
            const Polygon o = w->outline();
            for (size_t i = 0; i < 4; ++i) {
                const Vec2 q = o[i], e = o[(i + 1) % 4] - o[i];
                const double den = cross(dirs[k], e);
                if (std::abs(den) < 1e-9)
                    continue;
                const double t = cross(q - starts[k], e) / den, s = cross(q - starts[k], dirs[k]) / den;
                if (s >= 0 && s <= 1 && t >= -0.5 && t < best)
                    best = std::max(t, 0.0);
            }
        }
        if (best < reach && best > 0.5)
            out.push_back({starts[k], starts[k] + dirs[k] * best});
    }
    return out;
}

std::optional<OpeningGuide> openingGuide(const Project &project, const Wall &wall, const Opening &opening, double offset,
                                         double tolerance)
{
    const Vec2 dir = (wall.end - wall.start).normalized();
    const bool alongX = std::abs(dir.x) >= std::abs(dir.y);
    const double k = alongX ? dir.x : dir.y;
    if (std::abs(k) < 0.5)
        return std::nullopt;
    const Vec2 here = wall.start + dir * offset;
    std::optional<OpeningGuide> best;
    for (const Opening &o : project.openings()) {
        if (o.id == opening.id || o.wallId == wall.id)
            continue;
        const Wall *w = project.wall(o.wallId);
        if (!w || w->level != wall.level)
            continue;
        const Vec2 there = w->start + (w->end - w->start).normalized() * o.offset;
        const double delta = alongX ? there.x - here.x : there.y - here.y;
        const double newOffset = offset + delta / k;
        if (std::abs(delta) > tolerance || newOffset < opening.width / 2 || newOffset > wall.length() - opening.width / 2)
            continue;
        if (best && std::abs(newOffset - offset) >= std::abs(best->offset - offset))
            continue;
        best = OpeningGuide{newOffset, there, wall.start + dir * newOffset, o.id};
    }
    return best;
}

std::optional<double> commonWindowHead(const Project &project, Id level, Id ignore)
{
    std::map<long, int> count;
    for (const Opening &o : project.openings()) {
        if (o.kind != OpeningKind::Window || o.id == ignore)
            continue;
        const Wall *w = project.wall(o.wallId);
        if (!w || w->level != level)
            continue;
        ++count[std::lround((o.sill + o.height) / (kInch / 2))];
    }
    if (count.empty())
        return std::nullopt;
    const auto it = std::max_element(count.begin(), count.end(), [](auto &a, auto &b) { return a.second < b.second; });
    return it->first * (kInch / 2);
}

std::vector<Id> spaceOpeningsEvenly(Project &project, Id wallId, int count, const Opening &like, bool replace)
{
    const Wall *w = project.wall(wallId);
    if (!w || count < 1)
        return {};
    if (replace) {
        std::vector<Id> gone;
        for (const Opening &o : project.openings())
            if (o.wallId == wallId && o.kind == like.kind)
                gone.push_back(o.id);
        for (Id id : gone)
            project.removeOpening(id);
    }
    w = project.wall(wallId);
    // The clear stretch: inside the walls meeting at its ends.
    double lo = 0, hi = w->length();
    for (const WallEnd &e : wallEndsAt(project, w->start, kSame))
        if (e.wall != wallId)
            lo = std::max(lo, project.wall(e.wall)->thickness / 2);
    for (const WallEnd &e : wallEndsAt(project, w->end, kSame))
        if (e.wall != wallId)
            hi = std::min(hi, w->length() - project.wall(e.wall)->thickness / 2);
    const double width = like.width;
    const double gap = (hi - lo - count * width) / (count + 1);
    if (gap < units::inches(3))
        return {};
    std::vector<Id> ids;
    for (int k = 0; k < count; ++k) {
        Opening o = like;
        o.id = project.nextId();
        o.wallId = wallId;
        o.layer = project.openingLayer();
        o.offset = std::round((lo + gap * (k + 1) + width * (k + 0.5)) / (kInch / 16)) * (kInch / 16);
        project.addOpening(o);
        ids.push_back(o.id);
    }
    return ids;
}

// ------------------------------------------------------------ plan checker

namespace {

// The header's depth plus a double top plate, for an opening.
double headerStack(const Project &p, const Opening &o)
{
    const HeaderOption *h = headerOption(headerFor(p, o));
    const double depth = h ? h->depthIn * kInch : 1.5 * kInch;
    return depth + 3 * kInch;
}

void checkLevel(const Project &p, Id level, std::vector<PlanIssue> &out)
{
    const QString walls = QObject::tr("Walls"), rooms = QObject::tr("Rooms"), openings = QObject::tr("Doors and windows"),
                  fixtures = QObject::tr("Cabinets and fixtures");
    // Joins: run the cleanup on a copy and report each thing it would fix.
    {
        Project copy = p;
        std::vector<JoinEvent> log;
        cleanup(copy, level, 3 * kInch, &log);
        for (const JoinEvent &e : log) {
            PlanIssue i;
            i.category = walls;
            i.level = level;
            i.at = e.at;
            i.ids = e.walls;
            i.fix = IssueFix::CleanupJoins;
            i.fixLabel = QObject::tr("Clean up wall joins");
            switch (e.kind) {
            case 0: i.text = QObject::tr("Two walls stop a little short of meeting"); break;
            case 1: i.text = QObject::tr("A wall stops short of (or pokes through) the wall it meets"); break;
            case 2: i.text = QObject::tr("Two walls overlap on the same line"); break;
            default: i.text = QObject::tr("A tiny wall, shorter than 3\""); break;
            }
            out.push_back(i);
        }
    }
    for (const OffSquareWall &s : offSquareWalls(p, level)) {
        const Wall *w = p.wall(s.wall);
        PlanIssue i;
        i.category = walls;
        i.level = level;
        i.at = (w->start + w->end) * 0.5;
        i.ids = {w->id};
        i.text = QObject::tr("A %1 wall is %2° off square").arg(lengthText(p, w->length())).arg(s.degrees, 0, 'f', 1);
        i.fix = IssueFix::SquareWall;
        i.fixLabel = QObject::tr("Square it");
        i.warning = true;
        out.push_back(i);
    }
    // Rooms not closed by walls.
    for (const Room &r : p.rooms()) {
        if (r.level != level || r.boundary.size() < 3)
            continue;
        const RoomType t = roomTypeOf(r);
        if (t == RoomType::Porch)
            continue;
        double open = 0, total = 0;
        Vec2 where = centroid(r.boundary);
        const size_t n = r.boundary.size();
        for (size_t k = 0; k < n; ++k) {
            const Vec2 a = r.boundary[k], b = r.boundary[(k + 1) % n];
            total += distance(a, b);
            for (const auto &[s, e] : uncovered(p, level, a, b, kSame)) {
                // Open to a room next door on purpose (an open plan) doesn't count.
                const Vec2 dir = (b - a).normalized();
                const Vec2 mid = a + dir * ((s + e) / 2);
                const Vec2 outside = mid + dir.perpendicular() * (-windingSign(r.boundary) * units::inches(6));
                const Room *next = roomContaining(p, level, outside);
                if (next && next->id != r.id)
                    continue;
                open += e - s;
                where = mid;
            }
        }
        if (open > units::inches(1) && open < total - kSame) {
            PlanIssue i;
            i.category = rooms;
            i.level = level;
            i.at = where;
            i.ids = {r.id};
            i.text = QObject::tr("%1 isn't closed in: %2 of its outline has no wall").arg(roomLabel(r), lengthText(p, open));
            i.fix = IssueFix::BuildRoomWalls;
            i.fixLabel = QObject::tr("Build the missing walls");
            out.push_back(i);
        }
    }
    // Doors and windows: headers, overlaps, too wide.
    std::map<Id, std::vector<const Opening *>> byWall;
    for (const Opening &o : p.openings()) {
        const Wall *w = p.wall(o.wallId);
        if (!w || w->level != level)
            continue;
        byWall[w->id].push_back(&o);
        const QString what = o.kind == OpeningKind::Door ? QObject::tr("door") : QObject::tr("window");
        const Vec2 at = w->start + (w->end - w->start).normalized() * o.offset;
        if (o.width > w->length() + kSame) {
            PlanIssue i;
            i.category = openings;
            i.level = level;
            i.at = at;
            i.ids = {o.id};
            i.text = QObject::tr("A %1 %2 is wider than its %3 wall").arg(lengthText(p, o.width), what, lengthText(p, w->length()));
            out.push_back(i);
        }
        const double top = o.sill + o.height;
        const double need = top + headerStack(p, o);
        if (need > w->height + kSame) {
            PlanIssue i;
            i.category = openings;
            i.level = level;
            i.at = at;
            i.ids = {o.id};
            const bool noRoom = top >= w->height - kSame;
            i.text = noRoom ? QObject::tr("A %1 is as tall as its wall: there is no room for a header").arg(what)
                            : QObject::tr("The header over a %1 won't fit: %2 needed, %3 under the plate")
                                  .arg(what, lengthText(p, headerStack(p, o) - 3 * kInch), lengthText(p, w->height - top - 3 * kInch));
            i.fix = IssueFix::LowerOpening;
            i.fixLabel = QObject::tr("Make it shorter to fit");
            out.push_back(i);
        }
    }
    for (auto &[wid, list] : byWall) {
        std::sort(list.begin(), list.end(), [](auto *a, auto *b) { return a->offset < b->offset; });
        for (size_t k = 0; k + 1 < list.size(); ++k) {
            const Opening *a = list[k], *b = list[k + 1];
            const double gap = (b->offset - b->width / 2) - (a->offset + a->width / 2);
            if (gap < units::inches(3) - 0.01) {
                const Wall *w = p.wall(wid);
                PlanIssue i;
                i.category = openings;
                i.level = level;
                i.at = w->start + (w->end - w->start).normalized() * ((a->offset + b->offset) / 2);
                i.ids = {a->id, b->id};
                i.text = gap < 0 ? QObject::tr("Two openings overlap in one wall")
                                 : QObject::tr("Two openings are %1 apart: no room for the studs between").arg(lengthText(p, gap));
                i.fix = IssueFix::SpaceOpenings;
                i.fixLabel = QObject::tr("Space them apart");
                out.push_back(i);
            }
            if (std::abs(a->offset - b->offset) < kSame && a->width == b->width && a->kind == b->kind) {
                PlanIssue i;
                i.category = openings;
                i.level = level;
                i.at = p.wall(wid)->start;
                i.ids = {b->id};
                i.text = QObject::tr("Two identical openings sit on top of each other");
                i.fix = IssueFix::RemoveDuplicate;
                i.fixLabel = QObject::tr("Remove the copy");
                out.push_back(i);
            }
        }
    }
    // Fixtures: into a wall, into each other.
    std::vector<const Fixture *> fx;
    for (const Fixture &f : p.fixtures())
        if (f.level == level && !isElectrical(f.kind))
            fx.push_back(&f);
    for (size_t a = 0; a < fx.size(); ++a) {
        const Fixture &f = *fx[a];
        const Polygon fo = f.outline();
        for (const Wall *w : wallsOn(p, level)) {
            if (f.elevation >= w->height)
                continue;
            if (overlapArea(fo, w->outline()) > 4 * kInch * kInch) {
                PlanIssue i;
                i.category = fixtures;
                i.level = level;
                i.at = f.position;
                i.ids = {f.id};
                i.text = QObject::tr("%1 runs into a wall").arg(fixtureSpec(f.kind).name);
                i.fix = IssueFix::MoveFixture;
                i.fixLabel = QObject::tr("Move it out of the wall");
                out.push_back(i);
                break;
            }
        }
        for (size_t b = a + 1; b < fx.size(); ++b) {
            const Fixture &g = *fx[b];
            // Different heights pass over each other (wall cabinets over counters, a hood over a range).
            if (f.elevation >= g.elevation + g.height - kSame || g.elevation >= f.elevation + f.height - kSame)
                continue;
            if (f.kind == g.kind && distance(f.position, g.position) < kSame) {
                PlanIssue i;
                i.category = fixtures;
                i.level = level;
                i.at = g.position;
                i.ids = {g.id};
                i.text = QObject::tr("Two identical %1 sit on top of each other").arg(fixtureSpec(g.kind).name.toLower());
                i.fix = IssueFix::RemoveDuplicate;
                i.fixLabel = QObject::tr("Remove the copy");
                out.push_back(i);
                continue;
            }
            if (overlapArea(fo, g.outline()) > 4 * kInch * kInch) {
                PlanIssue i;
                i.category = fixtures;
                i.level = level;
                i.at = (f.position + g.position) * 0.5;
                i.ids = {f.id, g.id};
                i.text = QObject::tr("%1 and %2 overlap").arg(fixtureSpec(f.kind).name, fixtureSpec(g.kind).name.toLower());
                i.fix = IssueFix::MoveFixture;
                i.fixLabel = QObject::tr("Slide them apart");
                out.push_back(i);
            }
        }
    }
    // Rooms with no way in.
    const auto links = roomLinks(p, level);
    std::set<Id> reachable;
    for (const RoomLink &l : links)
        reachable.insert(l.a), reachable.insert(l.b);
    for (const Opening &o : p.openings()) {  // outside doors
        if (o.kind != OpeningKind::Door)
            continue;
        const Wall *w = p.wall(o.wallId);
        if (!w || w->level != level)
            continue;
        const Vec2 dir = (w->end - w->start).normalized(), c = w->start + dir * o.offset;
        const Vec2 n = dir.perpendicular() * (w->thickness / 2 + units::inches(6));
        for (Vec2 side : {c + n, c - n})
            if (const Room *r = roomContaining(p, level, side))
                reachable.insert(r->id);
    }
    for (const Room &r : p.rooms()) {
        if (r.level != level || reachable.count(r.id) || r.boundary.size() < 3)
            continue;
        // Open to a neighbour where no wall stands: an open plan.
        bool open = false;
        const size_t n = r.boundary.size();
        for (size_t k = 0; k < n && !open; ++k) {
            const Vec2 a = r.boundary[k], b = r.boundary[(k + 1) % n];
            const Vec2 dir = (b - a).normalized();
            for (const auto &[s, e] : uncovered(p, level, a, b, kSame)) {
                if (e - s < units::inches(24))
                    continue;
                const Vec2 outside = a + dir * ((s + e) / 2) + dir.perpendicular() * (-windingSign(r.boundary) * units::inches(6));
                if (const Room *nb = roomContaining(p, level, outside); nb && nb->id != r.id)
                    open = true;
            }
        }
        if (open)
            continue;
        PlanIssue i;
        i.category = rooms;
        i.level = level;
        i.at = centroid(r.boundary);
        i.ids = {r.id};
        i.text = QObject::tr("%1 has no door").arg(roomLabel(r));
        // The best room to open it to: a hall, then living spaces, then anything.
        Id best = 0;
        int bestRank = 99;
        for (const auto &[a, b] : unconnectedNeighbours(p, level)) {
            const Id other = a == r.id ? b : b == r.id ? a : 0;
            if (!other)
                continue;
            const RoomType t = roomTypeOf(*p.room(other));
            const int rank = t == RoomType::Hallway ? 0 : t == RoomType::Entry ? 1 : t == RoomType::Living ? 2
                           : (t == RoomType::Bedroom && roomTypeOf(r) == RoomType::Closet) ? 0
                           : (t == RoomType::Bedroom && roomTypeOf(r) == RoomType::Bathroom) ? 3 : 5;
            if (rank < bestRank)
                bestRank = rank, best = other;
        }
        if (best) {
            i.ids.push_back(best);
            i.fix = IssueFix::AddDoor;
            i.fixLabel = QObject::tr("Add a door to %1").arg(roomLabel(*p.room(best)));
        }
        i.warning = true;
        out.push_back(i);
    }
    for (const AdjacencyHint &h : adjacencyHints(p, level)) {
        PlanIssue i;
        i.category = rooms;
        i.level = level;
        const Opening *o = p.opening(h.door);
        const Wall *w = o ? p.wall(o->wallId) : nullptr;
        i.at = w ? w->start + (w->end - w->start).normalized() * o->offset : Vec2{};
        i.ids = {h.door};
        i.text = h.text;
        i.warning = true;
        out.push_back(i);
    }
}

} // namespace

std::vector<PlanIssue> checkDrafting(const Project &project, Id level)
{
    std::vector<PlanIssue> out;
    for (const Level &l : project.levels())
        if (level == 0 || l.id == level)
            checkLevel(project, l.id, out);
    return out;
}

bool fixDraftingIssue(Project &project, const PlanIssue &issue)
{
    switch (issue.fix) {
    case IssueFix::None:
    case IssueFix::Custom:
        return false;
    case IssueFix::CleanupJoins:
        return cleanupWallJoins(project, issue.level).total() > 0;
    case IssueFix::SquareWall:
        return !issue.ids.empty() && squareWall(project, issue.ids[0]);
    case IssueFix::BuildRoomWalls: {
        const Room *r = issue.ids.empty() ? nullptr : project.room(issue.ids[0]);
        if (!r)
            return false;
        const Room room = *r;
        const size_t n = room.boundary.size();
        bool any = false;
        for (size_t k = 0; k < n; ++k) {
            const Vec2 a = room.boundary[k], b = room.boundary[(k + 1) % n];
            const Vec2 dir = (b - a).normalized();
            for (const auto &[s, e] : uncovered(project, room.level, a, b, kSame)) {
                const Vec2 mid = a + dir * ((s + e) / 2);
                const Vec2 outside = mid + dir.perpendicular() * (-windingSign(room.boundary) * units::inches(6));
                const Room *next = roomContaining(project, room.level, outside);
                if (next && next->id != room.id)
                    continue;
                // Facing the outdoors: an exterior wall.
                Wall w = project.makeWall(a + dir * s, a + dir * e, WallKind::Exterior);
                w.level = room.level;
                project.addWall(w);
                any = true;
            }
        }
        return any;
    }
    case IssueFix::LowerOpening: {
        const Opening *o = issue.ids.empty() ? nullptr : project.opening(issue.ids[0]);
        const Wall *w = o ? project.wall(o->wallId) : nullptr;
        if (!o || !w)
            return false;
        Opening m = *o;
        const double room = w->height - headerStack(project, m) - m.sill;
        if (room < units::inches(12))
            return false;
        m.height = std::floor(room / kInch) * kInch;
        return project.replaceOpening(m);
    }
    case IssueFix::SpaceOpenings: {
        if (issue.ids.size() < 2)
            return false;
        const Opening *a = project.opening(issue.ids[0]), *b = project.opening(issue.ids[1]);
        const Wall *w = a ? project.wall(a->wallId) : nullptr;
        if (!a || !b || !w)
            return false;
        Opening l = *a, r = *b;
        if (l.offset > r.offset)
            std::swap(l, r);
        const double need = units::inches(4) - ((r.offset - r.width / 2) - (l.offset + l.width / 2));
        l.offset -= need / 2;
        r.offset += need / 2;
        // Keep both on the wall; push the other way if one runs off an end.
        if (l.offset - l.width / 2 < 0) {
            const double d = l.width / 2 - l.offset;
            l.offset += d, r.offset += d;
        }
        if (r.offset + r.width / 2 > w->length()) {
            const double d = r.offset + r.width / 2 - w->length();
            l.offset -= d, r.offset -= d;
        }
        if (l.offset - l.width / 2 < -kSame)
            return false;  // they don't both fit
        project.replaceOpening(l);
        project.replaceOpening(r);
        return true;
    }
    case IssueFix::MoveFixture: {
        if (issue.ids.empty())
            return false;
        Fixture f = *project.fixture(issue.ids.back());
        if (issue.ids.size() == 1) {
            // Out of the wall: back it onto the face it overlaps.
            if (placeAgainstWall(project, f, f.position, f.depth))
                return project.replaceFixture(f);
            return false;
        }
        const Fixture *g = project.fixture(issue.ids[0]);
        if (!g)
            return false;
        // Slide f along its own width away from g by the overlap.
        const Vec2 side{f.facing.y, -f.facing.x};
        double fmin = 1e18, fmax = -1e18, gmin = 1e18, gmax = -1e18;
        for (Vec2 v : f.outline())
            fmin = std::min(fmin, dot(v, side)), fmax = std::max(fmax, dot(v, side));
        for (Vec2 v : g->outline())
            gmin = std::min(gmin, dot(v, side)), gmax = std::max(gmax, dot(v, side));
        const double right = gmax - fmin, left = fmax - gmin;  // push f right or left
        f.position = f.position + side * (right <= left ? right + 0.5 : -(left + 0.5));
        return project.replaceFixture(f);
    }
    case IssueFix::AddDoor:
        return issue.ids.size() >= 2 && addDoorBetween(project, issue.ids[0], issue.ids[1]).has_value();
    case IssueFix::RemoveDuplicate:
        if (issue.ids.empty())
            return false;
        return project.removeOpening(issue.ids[0]) || project.removeFixture(issue.ids[0]) || project.removeWall(issue.ids[0]);
    }
    return false;
}

PlanTotals planTotals(const Project &project)
{
    PlanTotals t;
    t.floorArea = project.roomAreaOnLevel(project.activeLevel());
    t.houseArea = project.totalRoomArea();
    for (const Room &r : project.rooms())
        if (r.level == project.activeLevel())
            ++t.rooms;
    return t;
}

} // namespace hewn
