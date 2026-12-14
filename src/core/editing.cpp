#include "editing.h"

#include "curvedwalls.h"

#include "annotations.h"
#include "stairs.h"

#include <algorithm>
#include <set>
#include <cmath>

namespace hewn {

namespace {
constexpr double kSame = 1.0;  // 1 mm: points this close are the same corner
double cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
}

Hit hitTest(const Project &project, Vec2 p, double tolerance)
{
    // A note's arrow tip and words sit on top of whatever they point at, so
    // they are picked first: an arrow on a wall drags the arrow, not the wall.
    for (auto it = project.annotations().rbegin(); it != project.annotations().rend(); ++it) {
        if (it->kind != AnnotationKind::Note || it->level != project.activeLevel() || !project.isLayerVisible(it->layer))
            continue;
        const bool onTip = it->leader && distance(p, it->end) <= tolerance + kNoteTextHeight * 0.6;
        const auto [lo, hi] = noteBox(*it);
        const bool onWords = p.x >= lo.x && p.x <= hi.x && p.y >= lo.y && p.y <= hi.y;
        if (onTip || onWords)
            return {HitKind::Annotation, it->id, {}};
    }
    for (const Wall &w : project.allWalls()) {
        if (!project.isLayerVisible(w.layer) || !project.onActiveLevel(w))
            continue;
        for (Vec2 e : {w.start, w.end})
            if (distance(p, e) <= tolerance + w.thickness / 2)
                return {HitKind::Corner, w.id, e};
    }
    for (const Deck &d : project.decks()) {
        if (d.level != project.activeLevel() || !project.isLayerVisible(d.layer))
            continue;
        for (Vec2 v : d.boundary)
            if (distance(p, v) <= tolerance * 1.5)
                return {HitKind::Corner, d.id, v};
    }
    for (const Deck &d : project.decks()) {
        if (d.level != project.activeLevel() || !project.isLayerVisible(d.layer))
            continue;
        const size_t n = d.boundary.size();
        for (size_t i = 0; i < n; ++i) {
            const Vec2 a = d.boundary[i], b = d.boundary[(i + 1) % n];
            if (distance(p, closestPointOnSegment(p, a, b)) <= tolerance) {
                Hit h{HitKind::DeckEdge, d.id, (a + b) * 0.5};
                h.edge = int(i);
                return h;
            }
        }
    }
    for (const Opening &o : project.openings()) {
        const Wall *w = project.wall(o.wallId);
        if (!w || !project.isLayerVisible(o.layer) || !project.onActiveLevel(*w))
            continue;
        const Vec2 dir = (w->end - w->start).normalized();
        const double along = dot(p - w->start, dir);
        const double across = std::abs(dot(p - w->start, dir.perpendicular()));
        if (std::abs(along - o.offset) <= o.width / 2 && across <= w->thickness / 2 + tolerance) {
            // Near a jamb: edge 0 (the start side) or 1 (the end side), to drag it wider or narrower.
            Hit h{HitKind::Opening, o.id, {}};
            const double grip = std::min(tolerance, o.width / 4);
            if (std::abs(along - (o.offset - o.width / 2)) <= grip)
                h.edge = 0;
            else if (std::abs(along - (o.offset + o.width / 2)) <= grip)
                h.edge = 1;
            return h;
        }
    }
    for (auto it = project.annotations().rbegin(); it != project.annotations().rend(); ++it)
        if (it->level == project.activeLevel() && project.isLayerVisible(it->layer) && annotationHit(*it, p, tolerance))
            return {HitKind::Annotation, it->id, {}};
    for (auto it = project.fixtures().rbegin(); it != project.fixtures().rend(); ++it)  // topmost first
        if (it->level == project.activeLevel() && project.isLayerVisible(it->layer) && containsPoint(it->outline(), p))
                return {HitKind::Fixture, it->id, {}};
    if (project.isLayerVisible(project.stairLayer()))
        for (const Stair &s : project.stairs()) {
            if (s.level != project.activeLevel())
                continue;
            for (const StairStep &step : layoutStair(project, s).steps)
                if (containsPoint(step.footprint, p))
                    return {HitKind::Stair, s.id, {}};
        }
    for (const Wall &w : project.allWalls()) {
        if (!project.isLayerVisible(w.layer) || !project.onActiveLevel(w))
            continue;
        if (distance(p, closestPointOnSegment(p, w.start, w.end)) <= w.thickness / 2 + tolerance)
            return {HitKind::Wall, w.id, {}};
    }
    // Beams over this floor: a free end (on a post) stretches, the rest moves it.
    if (project.isLayerVisible(project.wallLayer()))
        for (auto it = project.floorBeams.rbegin(); it != project.floorBeams.rend(); ++it) {
            if (it->level != project.activeLevel())
                continue;
            for (int e = 0; e < 2; ++e)
                if (distance(p, e ? it->b : it->a) <= tolerance * 1.2) {
                    Hit h{HitKind::FloorBeamEnd, it->id, e ? it->b : it->a};
                    h.edge = e;
                    return h;
                }
            if (distance(p, closestPointOnSegment(p, it->a, it->b)) <= units::inches(3) + tolerance)
                return {HitKind::FloorBeam, it->id, {}};
        }
    for (auto it = project.decks().rbegin(); it != project.decks().rend(); ++it)
        if (it->level == project.activeLevel() && project.isLayerVisible(it->layer) && it->boundary.size() >= 3 &&
            containsPoint(it->boundary, p))
            return {HitKind::Deck, it->id, {}};
    return {};
}

void pushDeckEdge(Project &project, Id id, int edge, double dist)
{
    const Deck *found = project.deck(id);
    if (!found || edge < 0 || size_t(edge) >= found->boundary.size())
        return;
    Deck d = *found;
    const size_t n = d.boundary.size();
    const size_t i = size_t(edge), j = (i + 1) % n;
    const Vec2 a = d.boundary[i], b = d.boundary[j];
    Vec2 out = (b - a).normalized().perpendicular() * -1.0;  // right of a->b
    if (signedArea(d.boundary) < 0)
        out = out * -1.0;
    // Slide each end along its other side, so neighbouring sides keep their direction.
    auto slide = [&](size_t at, size_t other) {
        const Vec2 dir = (d.boundary[at] - d.boundary[other]).normalized();
        const double c = dot(dir, out);
        d.boundary[at] = d.boundary[at] + (std::abs(c) > 0.2 ? dir * (dist / c) : out * dist);
    };
    slide(i, (i + n - 1) % n);
    slide(j, (j + 1) % n);
    if (std::abs(area(d.boundary)) < 1e4)
        return;  // would fold up
    project.replaceDeck(d);
}

bool resizeDeckRect(Project &project, Id id, double width, double depth)
{
    const Deck *found = project.deck(id);
    if (!found || found->boundary.size() != 4 || width < 100 || depth < 100)
        return false;
    Deck d = *found;
    const Vec2 o = d.boundary[0];
    const Vec2 u = d.boundary[1] - o, v = d.boundary[3] - o;
    if (u.length() < 1 || v.length() < 1 || std::abs(dot(u.normalized(), v.normalized())) > 0.01)
        return false;
    const Vec2 uu = u.normalized() * width, vv = v.normalized() * depth;
    d.boundary = {o, o + uu, o + uu + vv, o + vv};
    project.replaceDeck(d);
    return true;
}

std::vector<WallEnd> wallEndsAt(const Project &project, Vec2 p, double tolerance)
{
    std::vector<WallEnd> ends;
    for (const Wall &w : project.allWalls()) {
        if (!project.onActiveLevel(w))
            continue;  // corners on other floors stay put
        if (distance(w.start, p) <= tolerance)
            ends.push_back({w.id, true});
        if (distance(w.end, p) <= tolerance)
            ends.push_back({w.id, false});
    }
    return ends;
}

void moveCorner(Project &project, Vec2 from, Vec2 to)
{
    // A curve's end keeps the curve's turn; a point part way along bends it (curvedwalls.h).
    moveCurvePoint(project, from, to);
    for (const WallEnd &e : wallEndsAt(project, from, kSame)) {
        Wall w = *project.wall(e.wall);
        if (w.curve)
            continue;
        (e.atStart ? w.start : w.end) = to;
        project.replaceWall(w);
    }
    for (Room r : project.rooms()) {
        if (!project.onActiveLevel(r))
            continue;
        bool changed = false;
        for (Vec2 &v : r.boundary)
            if (distance(v, from) <= kSame) {
                v = to;
                changed = true;
            }
        if (changed)
            project.replaceRoom(r);
    }
    for (Deck d : project.decks()) {
        if (d.level != project.activeLevel())
            continue;
        bool changed = false;
        for (Vec2 &v : d.boundary)
            if (distance(v, from) <= kSame) {
                v = to;
                changed = true;
            }
        if (changed)
            project.replaceDeck(d);
    }
}

void pushWall(Project &project, Id wallId, double dist)
{
    const Wall *w = project.wall(wallId);
    if (!w)
        return;
    if (w->curve) {
        pushCurve(project, wallId, dist);  // the curve bows out or in, its ends stay
        return;
    }
    const Vec2 shift = (w->end - w->start).normalized().perpendicular() * dist;
    const Vec2 a = w->start, b = w->end;
    moveCorner(project, a, a + shift);
    moveCorner(project, b, b + shift);
}


void setWallLength(Project &project, Id wallId, double length)
{
    stretchWallEnd(project, wallId, false, length);
}

void stretchWallEnd(Project &project, Id wallId, bool atStart, double length)
{
    const Wall *w = project.wall(wallId);
    if (!w || length <= 0.0 || w->curve)
        return;
    const Vec2 fixed = atStart ? w->end : w->start, end = atStart ? w->start : w->end;
    const Vec2 dir = (end - fixed).normalized();
    const double delta = length - w->length();

    std::vector<WallEnd> joined;
    for (const WallEnd &e : wallEndsAt(project, end, kSame))
        if (e.wall != wallId)
            joined.push_back(e);

    bool pushed = false;
    if (joined.size() == 1) {
        const Wall *other = project.wall(joined.front().wall);
        const Vec2 n = (other->end - other->start).normalized().perpendicular();
        const double along = dot(n, dir);
        if (!other->curve && std::abs(along) > 0.999) {  // square corner
            pushWall(project, other->id, delta / along);
            pushed = true;
        }
    }
    if (!pushed)
        moveCorner(project, end, fixed + dir * length);
    // Doors and windows measure from the wall's start: when the start moves,
    // they shift by as much so they stay put in the plan.
    if (atStart && delta != 0.0)
        for (Opening o : project.openings())
            if (o.wallId == wallId) {
                o.offset += delta;
                project.replaceOpening(o);
            }
}

double slideOffset(const Wall &wall, const Opening &opening, Vec2 p)
{
    const Vec2 dir = (wall.end - wall.start).normalized();
    double offset = dot(p - wall.start, dir);
    offset = std::round(offset / units::kMmPerInch) * units::kMmPerInch;
    const double len = wall.length();
    if (opening.width >= len)
        return len / 2;
    return std::clamp(offset, opening.width / 2, len - opening.width / 2);
}

void clampOpenings(Project &project)
{
    for (Opening o : project.openings()) {
        const Wall *w = project.wall(o.wallId);
        if (!w)
            continue;
        const double len = w->length();
        const double clamped = o.width >= len ? len / 2 : std::clamp(o.offset, o.width / 2, len - o.width / 2);
        if (clamped != o.offset) {
            o.offset = clamped;
            project.replaceOpening(o);
        }
    }
}

std::vector<std::pair<Vec2, Vec2>> uncoveredStretches(const Project &project, Vec2 a, Vec2 b)
{
    constexpr double tol = 1.0;  // mm
    const double len = distance(a, b);
    if (len < tol)
        return {};
    const Vec2 dir = (b - a) * (1.0 / len);
    const Vec2 n = dir.perpendicular();
    std::vector<std::pair<double, double>> covered;
    for (const Wall &w : project.allWalls()) {
        if (!project.onActiveLevel(w))
            continue;
        if (std::abs(dot(w.start - a, n)) > tol || std::abs(dot(w.end - a, n)) > tol)
            continue;  // not on this line
        double t0 = dot(w.start - a, dir), t1 = dot(w.end - a, dir);
        if (t0 > t1)
            std::swap(t0, t1);
        t0 = std::max(t0, 0.0);
        t1 = std::min(t1, len);
        if (t1 - t0 > tol)
            covered.push_back({t0, t1});
    }
    std::sort(covered.begin(), covered.end());
    std::vector<std::pair<Vec2, Vec2>> gaps;
    double at = 0;
    for (const auto &[t0, t1] : covered) {
        if (t0 - at > tol)
            gaps.push_back({a + dir * at, a + dir * t0});
        at = std::max(at, t1);
    }
    if (len - at > tol)
        gaps.push_back({a + dir * at, b});
    return gaps;
}

namespace {

// Where p sits on the polygon's outline: the edge index and p moved onto it.
std::optional<std::pair<size_t, Vec2>> onOutline(const Polygon &poly, Vec2 p, double tol)
{
    std::optional<std::pair<size_t, Vec2>> best;
    double bestDist = tol;
    for (size_t i = 0; i < poly.size(); ++i) {
        const Vec2 q = closestPointOnSegment(p, poly[i], poly[(i + 1) % poly.size()]);
        const double d = distance(p, q);
        if (d <= bestDist + 1e-9) {
            // A point at a corner belongs to the edge that starts there.
            if (best && std::abs(d - bestDist) < 1e-6 && distance(q, poly[i]) > kSame)
                continue;
            bestDist = d;
            best = {i, q};
        }
    }
    return best;
}

bool onBoundary(const Polygon &poly, Vec2 p)
{
    for (size_t i = 0; i < poly.size(); ++i)
        if (distance(p, closestPointOnSegment(p, poly[i], poly[(i + 1) % poly.size()])) < kSame)
            return true;
    return false;
}

void pushPoint(Polygon &poly, Vec2 p)
{
    if (poly.empty() || distance(poly.back(), p) > kSame)
        poly.push_back(p);
}

// The outline from `from` (on edge i) forward to `to` (on edge j).
Polygon walk(const Polygon &poly, size_t i, Vec2 from, size_t j, Vec2 to)
{
    Polygon out;
    pushPoint(out, from);
    size_t k = (i + 1) % poly.size();
    for (size_t n = 0; n < poly.size() && k != (j + 1) % poly.size(); ++n, k = (k + 1) % poly.size())
        pushPoint(out, poly[k]);
    pushPoint(out, to);
    if (out.size() > 1 && distance(out.front(), out.back()) < kSame)
        out.pop_back();
    return out;
}

} // namespace

int splitRoomsAlong(Project &project, Vec2 a, Vec2 b, double tolerance)
{
    constexpr double kMinArea = 0.25 * 304.8 * 304.8;  // a quarter square foot
    int splits = 0;
    const std::vector<Room> rooms = project.rooms();
    for (const Room &room : rooms) {
        if (room.level != project.activeLevel() || room.boundary.size() < 3)
            continue;
        const Polygon &poly = room.boundary;
        const auto sa = onOutline(poly, a, tolerance);
        const auto sb = onOutline(poly, b, tolerance);
        if (!sa || !sb || distance(sa->second, sb->second) < kSame)
            continue;
        // The cut has to run through the inside the whole way.
        bool inside = true;
        for (int s = 1; s < 20 && inside; ++s) {
            const Vec2 m = sa->second + (sb->second - sa->second) * (s / 20.0);
            inside = containsPoint(poly, m) && !onBoundary(poly, m);
        }
        if (!inside)
            continue;
        Polygon one = walk(poly, sa->first, sa->second, sb->first, sb->second);
        Polygon two = walk(poly, sb->first, sb->second, sa->first, sa->second);
        if (one.size() < 3 || two.size() < 3 || area(one) < kMinArea || area(two) < kMinArea)
            continue;
        if (area(one) < area(two))
            std::swap(one, two);
        Room kept = room;
        kept.boundary = one;
        project.replaceRoom(kept);
        Room added = project.makeRoom(two);
        added.layer = room.layer;
        added.level = room.level;
        // A name no other room has.
        for (int n = int(project.rooms().size()) + 1;; ++n) {
            const QString name = QStringLiteral("Room %1").arg(n);
            if (std::none_of(project.rooms().begin(), project.rooms().end(),
                             [&](const Room &r) { return r.name == name; })) {
                added.name = name;
                break;
            }
        }
        project.addRoom(added);
        ++splits;
    }
    return splits;
}

std::optional<Vec2> squaredClosingCorner(Vec2 prevStart, Vec2 prevEnd, Vec2 close, double maxSkewDegrees)
{
    const Vec2 run = prevEnd - prevStart;
    const double len = run.length();
    if (len < 1.0 || distance(prevEnd, close) < 1.0)
        return std::nullopt;
    const Vec2 dir = run * (1.0 / len);
    // Where the closing wall would leave the previous wall's line square.
    const Vec2 corner = prevStart + dir * dot(close - prevStart, dir);
    const double shift = distance(corner, prevEnd);
    if (shift < 0.5)
        return std::nullopt;  // already square
    const double closing = distance(corner, close);
    if (closing < 1.0 || dot(corner - prevStart, dir) < 1.0)
        return std::nullopt;
    const double skew = std::atan2(shift, closing) * 180.0 / 3.14159265358979;
    if (skew > maxSkewDegrees)
        return std::nullopt;
    return corner;
}

std::optional<Polygon> enclosedArea(const Project &p, Id level, Vec2 at)
{
    constexpr double tol = 5.0;
    std::vector<std::pair<Vec2, Vec2>> segs;
    for (const Wall &w : p.allWalls())
        if (w.level == level && distance(w.start, w.end) > tol)
            segs.push_back({w.start, w.end});
    if (segs.size() < 3)
        return std::nullopt;
    // Split every wall where another meets or crosses it.
    std::vector<Vec2> verts;
    auto vertex = [&](Vec2 v) {
        for (size_t i = 0; i < verts.size(); ++i)
            if (distance(verts[i], v) < tol)
                return i;
        verts.push_back(v);
        return verts.size() - 1;
    };
    std::vector<std::pair<size_t, size_t>> edges;
    for (size_t i = 0; i < segs.size(); ++i) {
        const auto [a, b] = segs[i];
        const Vec2 d = b - a;
        const double len2 = dot(d, d);
        std::vector<double> ts{0.0, 1.0};
        for (size_t j = 0; j < segs.size(); ++j) {
            if (j == i)
                continue;
            const auto [c, e] = segs[j];
            for (Vec2 q : {c, e}) {  // an end of the other wall on this one
                const double t = dot(q - a, d) / len2;
                if (t > 0 && t < 1 && distance(a + d * t, q) < tol)
                    ts.push_back(t);
            }
            const Vec2 f = e - c;
            const double den = d.x * f.y - d.y * f.x;
            if (std::abs(den) < 1e-9)
                continue;
            const double t = ((c.x - a.x) * f.y - (c.y - a.y) * f.x) / den;
            const double u = ((c.x - a.x) * d.y - (c.y - a.y) * d.x) / den;
            if (t > 0 && t < 1 && u >= -1e-9 && u <= 1 + 1e-9)
                ts.push_back(t);
        }
        std::sort(ts.begin(), ts.end());
        for (size_t k = 1; k < ts.size(); ++k) {
            const size_t va = vertex(a + d * ts[k - 1]), vb = vertex(a + d * ts[k]);
            if (va != vb && std::none_of(edges.begin(), edges.end(), [&](auto e) {
                    return (e.first == va && e.second == vb) || (e.first == vb && e.second == va);
                }))
                edges.push_back({va, vb});
        }
    }
    // Each vertex's neighbours by angle.
    std::vector<std::vector<size_t>> around(verts.size());
    for (auto [a, b] : edges) {
        around[a].push_back(b);
        around[b].push_back(a);
    }
    auto angle = [&](size_t from, size_t to) { return std::atan2(verts[to].y - verts[from].y, verts[to].x - verts[from].x); };
    for (size_t v = 0; v < verts.size(); ++v)
        std::sort(around[v].begin(), around[v].end(), [&](size_t x, size_t y) { return angle(v, x) < angle(v, y); });
    // Trace faces keeping to the left: each closed walk is one face.
    std::set<std::pair<size_t, size_t>> used;
    std::optional<Polygon> best;
    double bestArea = 1e300;
    for (auto [a0, b0] : edges)
        for (auto [s, t] : {std::pair{a0, b0}, std::pair{b0, a0}}) {
            if (used.count({s, t}))
                continue;
            Polygon face;
            size_t u = s, v = t;
            for (size_t guard = 0; guard < 4 * edges.size() + 8; ++guard) {
                used.insert({u, v});
                face.push_back(verts[u]);
                // At v, turn as far left as possible: the neighbour just clockwise of the way back.
                const auto &n = around[v];
                const size_t back = size_t(std::find(n.begin(), n.end(), u) - n.begin());
                const size_t next = n[(back + n.size() - 1) % n.size()];
                u = v;
                v = next;
                if (u == s && v == t)
                    break;
            }
            if (face.size() < 3 || signedArea(face) <= 1.0 || !containsPoint(face, at))
                continue;
            const double a = signedArea(face);
            if (a < bestArea) {
                bestArea = a;
                best = face;
            }
        }
    if (best) {
        // Drop points in the middle of straight runs.
        Polygon clean;
        const Polygon &f = *best;
        for (size_t i = 0; i < f.size(); ++i) {
            const Vec2 pr = f[(i + f.size() - 1) % f.size()], c = f[i], nx = f[(i + 1) % f.size()];
            const double cr = (c.x - pr.x) * (nx.y - c.y) - (c.y - pr.y) * (nx.x - c.x);
            if (std::abs(cr) > 1e-6 * distance(pr, c) * distance(c, nx) + 1e-9)
                clean.push_back(c);
        }
        if (clean.size() >= 3)
            return clean;
    }
    return best;
}

} // namespace hewn

namespace hewn {

std::vector<WallSpan> wallSpans(const Project &project, Id wallId)
{
    std::vector<WallSpan> spans;
    const Wall *s = project.wall(wallId);
    if (!s || s->length() < 1.0)
        return spans;
    const Vec2 ds = (s->end - s->start).normalized();
    auto distToSeg = [](Vec2 p, Vec2 a, Vec2 b) {
        const Vec2 ab = b - a;
        const double t = std::clamp(dot(p - a, ab) / std::max(1e-9, dot(ab, ab)), 0.0, 1.0);
        return distance(p, a + ab * t);
    };
    for (const Wall &w : project.walls()) {
        if (w.id == s->id || w.level != s->level || w.length() < 1.0)
            continue;
        const Vec2 dw = (w.end - w.start).normalized();
        if (std::abs(dot(dw, ds)) > 0.2)
            continue;  // only walls running across this one
        // Where the two centre lines cross: on both walls, give or take their thickness.
        const double den = dw.x * ds.y - dw.y * ds.x;
        const double tw = ((s->start.x - w.start.x) * ds.y - (s->start.y - w.start.y) * ds.x) / den;
        const Vec2 x = w.start + dw * tw;
        if (distToSeg(x, s->start, s->end) > s->thickness / 2 + 1.0 || distToSeg(x, w.start, w.end) > w.thickness / 2 + 1.0)
            continue;
        for (const Vec2 q : {w.start, w.end}) {
            const Vec2 p = x;
            if (distance(p, q) < s->thickness / 2 + 1.0)
                continue;
            const Vec2 dir = (q - p).normalized();
            Vec2 n = ds.perpendicular();
            if (dot(n, dir) < 0)
                n = n * -1.0;
            const Vec2 base = s->start + ds * dot(p - s->start, ds);  // on this wall's centre line
            const double len = distance(p, q);
            // The nearest parallel wall that the crossing wall reaches and, from an
            // outside wall, the outside wall across the building too.
            for (const bool outsideOnly : {false, true}) {
                if (outsideOnly && s->kind != WallKind::Exterior)
                    break;
                const Wall *best = nullptr;
                double bestDist = 0;
                for (const Wall &t : project.walls()) {
                    if (t.id == s->id || t.id == w.id || t.level != s->level || t.length() < 1.0)
                        continue;
                    if (outsideOnly && t.kind != WallKind::Exterior)
                        continue;
                    const Vec2 dt = (t.end - t.start).normalized();
                    if (std::abs(dt.x * ds.y - dt.y * ds.x) > 0.01)
                        continue;
                    const double d = dot(t.start - base, n);  // centre line to centre line
                    if (d < 1.0 || d > len + t.thickness / 2 + 1.0)
                        continue;
                    // The crossing wall's line must meet this wall's segment.
                    const Vec2 hit = p + dir * (d / std::max(1e-9, dot(dir, n)));
                    if (distToSeg(hit, t.start, t.end) > t.thickness / 2 + 1.0)
                        continue;
                    if (!best || d < bestDist)
                        best = &t, bestDist = d;
                }
                if (!best || std::any_of(spans.begin(), spans.end(), [&](const WallSpan &x) { return x.other == best->id; }))
                    continue;
                WallSpan span;
                span.across = w.id;
                span.other = best->id;
                span.from = base;
                span.to = base + n * bestDist;
                span.centre = bestDist;
                span.clear = bestDist - s->thickness / 2 - best->thickness / 2;
                span.overall = bestDist + s->thickness / 2 + best->thickness / 2;
                span.exterior = s->kind == WallKind::Exterior && best->kind == WallKind::Exterior;
                spans.push_back(span);
            }
        }
    }
    return spans;
}

void growWallSpan(Project &project, Id wallId, const WallSpan &span, double delta)
{
    const Wall *s = project.wall(wallId);
    if (!s || span.centre <= 0)
        return;
    const Vec2 toward = (span.to - span.from).normalized();
    const Vec2 perp = (s->end - s->start).normalized().perpendicular();
    pushWall(project, wallId, -delta * dot(toward, perp));
}

} // namespace hewn

namespace hewn {

namespace {
// Where other walls meet or cross `wall`: offsets along it, with the half thickness either side.
std::vector<std::pair<double, double>> wallMeetings(const Project &project, const Wall &wall)
{
    std::vector<std::pair<double, double>> at;
    const Vec2 dir = (wall.end - wall.start).normalized();
    const Vec2 n = dir.perpendicular();
    const double len = wall.length();
    for (const Wall &o : project.walls()) {
        if (o.id == wall.id || o.level != wall.level || o.length() < 1.0)
            continue;
        const Vec2 od = (o.end - o.start).normalized();
        const double across = dot(od, n);
        if (std::abs(across) < 0.2)
            continue;
        // Where o's centre line crosses this wall's centre line.
        const double t = -dot(o.start - wall.start, n) / across;
        const Vec2 x = o.start + od * t;
        if (t < -wall.thickness / 2 - 1.0 || t > o.length() + wall.thickness / 2 + 1.0)
            continue;
        const double along = dot(x - wall.start, dir);
        if (along < -o.thickness || along > len + o.thickness)
            continue;
        at.push_back({along, o.thickness / 2 / std::abs(across)});
    }
    std::sort(at.begin(), at.end());
    return at;
}
} // namespace

std::vector<double> wallCentres(const Project &project, const Wall &wall)
{
    const double len = wall.length();
    std::vector<double> out{len / 2};
    auto meet = wallMeetings(project, wall);
    // The wall's own ends bound the first and last stretch when nothing meets them.
    if (meet.empty() || meet.front().first > 1.0)
        meet.insert(meet.begin(), {0.0, 0.0});
    if (meet.back().first < len - 1.0)
        meet.push_back({len, 0.0});
    for (size_t i = 0; i + 1 < meet.size(); ++i) {
        const double a = meet[i].first + meet[i].second, b = meet[i + 1].first - meet[i + 1].second;
        if (b - a > 1.0)
            out.push_back((a + b) / 2);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end(), [](double x, double y) { return std::abs(x - y) < 1.0; }), out.end());
    return out;
}

double centreBetweenWalls(const Project &project, const Wall &wall, double offset)
{
    const double len = wall.length();
    double lo = 0, hi = len;
    for (const auto &[along, half] : wallMeetings(project, wall)) {
        if (along <= offset)
            lo = std::max(lo, along + half);
        else
            hi = std::min(hi, along - half);
    }
    return (lo + hi) / 2;
}

const Wall *wallBehind(const Project &project, const Fixture &f)
{
    const Vec2 back = f.position - f.facing * (f.depth / 2);
    for (const Wall &w : project.walls()) {
        if (w.level != f.level || w.length() < 1.0)
            continue;
        const Vec2 dir = (w.end - w.start).normalized();
        if (std::abs(dot(dir, f.facing)) > 0.01)
            continue;
        const double off = std::abs(dot(back - w.start, dir.perpendicular()));
        const double along = dot(back - w.start, dir);
        if (std::abs(off - w.thickness / 2) < units::inches(1) && along > -1.0 && along < w.length() + 1.0)
            return &w;
    }
    return nullptr;
}

bool centreBetweenWalls(Project &project, Id id)
{
    if (const Opening *o = project.opening(id)) {
        const Wall *w = project.wall(o->wallId);
        if (!w)
            return false;
        Opening moved = *o;
        moved.offset = std::clamp(centreBetweenWalls(project, *w, o->offset), o->width / 2, w->length() - o->width / 2);
        project.replaceOpening(moved);
        return true;
    }
    if (const Fixture *f = project.fixture(id)) {
        const Wall *w = wallBehind(project, *f);
        if (!w)
            return false;
        const Vec2 dir = (w->end - w->start).normalized();
        const double along = dot(f->position - w->start, dir);
        Fixture moved = *f;
        moved.position = f->position + dir * (centreBetweenWalls(project, *w, along) - along);
        project.replaceFixture(moved);
        return true;
    }
    return false;
}

void moveWalls(Project &project, const std::vector<Id> &wallIds, Vec2 shift)
{
    if (shift.length() < 1e-6)
        return;
    const std::set<Id> moving(wallIds.begin(), wallIds.end());
    // The distinct corners of the walls that move, worked out before anything
    // moves so a corner moved onto another is not picked up twice.
    std::vector<Vec2> corners;
    for (Id id : wallIds)
        if (const Wall *w = project.wall(id))
            for (Vec2 e : {w->start, w->end})
                if (std::none_of(corners.begin(), corners.end(), [&](Vec2 c) { return distance(c, e) <= kSame; }))
                    corners.push_back(e);

    struct EndMove {
        WallEnd end;
        Vec2 to;
    };
    std::vector<EndMove> ends;
    std::vector<std::pair<Vec2, Vec2>> carried;  // corners whose rooms and decks follow
    for (Vec2 c : corners) {
        const auto here = wallEndsAt(project, c, kSame);
        // A wall left behind that carries straight on from a moving wall here,
        // with the move square across both: let the ends part with a jog.
        bool jog = false;
        for (const WallEnd &m : here) {
            if (!moving.count(m.wall))
                continue;
            const Wall &mw = *project.wall(m.wall);
            const Vec2 md = (mw.end - mw.start).normalized();
            if (std::abs(dot(shift.normalized(), md)) > 1e-6)
                continue;
            for (const WallEnd &o : here) {
                if (moving.count(o.wall))
                    continue;
                const Wall &ow = *project.wall(o.wall);
                const Vec2 od = (ow.end - ow.start).normalized();
                if (std::abs(cross(md, od)) < 1e-6 && shift.length() < (mw.thickness + ow.thickness) / 2 - 1.0)
                    jog = true;
            }
        }
        for (const WallEnd &e : here)
            if (!jog || moving.count(e.wall))
                ends.push_back({e, c + shift});
        if (!jog)
            carried.push_back({c, c + shift});
    }
    for (const EndMove &m : ends) {
        Wall w = *project.wall(m.end.wall);
        (m.end.atStart ? w.start : w.end) = m.to;
        project.replaceWall(w);
    }
    auto follow = [&](Polygon &boundary) {
        bool changed = false;
        Polygon was = boundary;
        for (size_t i = 0; i < boundary.size(); ++i)
            for (const auto &[from, to] : carried)
                if (distance(was[i], from) <= kSame) {
                    boundary[i] = to;
                    changed = true;
                }
        return changed;
    };
    for (Room r : project.rooms())
        if (project.onActiveLevel(r) && follow(r.boundary))
            project.replaceRoom(r);
    for (Deck d : project.decks())
        if (d.level == project.activeLevel() && follow(d.boundary))
            project.replaceDeck(d);
}

void shiftWall(Project &project, Id wallId, double dist)
{
    const Wall *w = project.wall(wallId);
    if (!w || w->length() < 1e-6)
        return;
    moveWalls(project, {wallId}, (w->end - w->start).normalized().perpendicular() * dist);
}

void setWallThickness(Project &project, Id wallId, double thickness)
{
    const Wall *found = project.wall(wallId);
    if (!found || thickness <= 0)
        return;
    Wall w = *found;
    const double change = thickness - w.thickness;
    w.thickness = thickness;
    project.replaceWall(w);
    // Left face at centre + n t/2: keeping it means moving the centre by -change/2.
    if (w.hold == WallFace::Left)
        shiftWall(project, wallId, -change / 2);
    else if (w.hold == WallFace::Right)
        shiftWall(project, wallId, change / 2);
}

bool wallsParallel(const Project &project, const std::vector<Id> &wallIds)
{
    std::optional<Vec2> dir;
    for (Id id : wallIds) {
        const Wall *w = project.wall(id);
        if (!w || w->length() < 1e-6)
            return false;
        const Vec2 d = (w->end - w->start).normalized();
        if (!dir)
            dir = d;
        else if (std::abs(cross(*dir, d)) > 1e-4)
            return false;
    }
    return dir.has_value();
}

std::vector<FaceLineUp> faceLineUps(const Project &project, Id wallId, const std::vector<Id> &ignore, double near)
{
    std::vector<FaceLineUp> out;
    const Wall *w = project.wall(wallId);
    if (!w || w->length() < 1e-6)
        return out;
    const Vec2 dir = (w->end - w->start).normalized(), n = dir.perpendicular();
    const double len = w->length();
    for (const Wall &o : project.walls()) {
        if (o.id == wallId || o.level != w->level || o.length() < 1.0 ||
            std::find(ignore.begin(), ignore.end(), o.id) != ignore.end())
            continue;
        const Vec2 od = (o.end - o.start).normalized();
        if (std::abs(cross(dir, od)) > 1e-4)
            continue;
        // Only walls within reach along the wall: in line with it, or a room or so away.
        const double a = dot(o.start - w->start, dir), b = dot(o.end - w->start, dir);
        const double gap = std::max({0.0, std::min(a, b) - len, -std::max(a, b)});
        if (gap > units::feet(20))
            continue;
        const double c = dot(o.start - w->start, n);
        out.push_back({c, o.id, true});
        for (double of : {-o.thickness / 2, o.thickness / 2})
            for (double mine : {-w->thickness / 2, w->thickness / 2})
                out.push_back({c + of - mine, o.id, false});
    }
    std::sort(out.begin(), out.end(), [&](const FaceLineUp &x, const FaceLineUp &y) {
        const double dx = std::abs(x.distance - near), dy = std::abs(y.distance - near);
        if (std::abs(dx - dy) > 0.01)
            return dx < dy;
        return !x.centres && y.centres;  // faces first when they tie
    });
    return out;
}

std::optional<FaceAlignment> faceAlignment(const Project &project, Id a, Id b)
{
    const Wall *wa = project.wall(a), *wb = project.wall(b);
    if (!wa || !wb || a == b || wa->level != wb->level || !wallsParallel(project, {a, b}))
        return std::nullopt;
    auto movesFirst = [](const Wall &x, const Wall &y) {
        if (std::abs(x.thickness - y.thickness) > 0.5)
            return x.thickness < y.thickness;
        if (x.kind != y.kind)
            return x.kind == WallKind::Interior;
        return x.length() <= y.length();
    };
    const Wall &mv = movesFirst(*wa, *wb) ? *wa : *wb;
    const Wall &tg = &mv == wa ? *wb : *wa;
    const Vec2 n = (tg.end - tg.start).normalized().perpendicular();
    const double off = dot(mv.start - tg.start, n);  // moving centre, along target's left normal
    FaceAlignment f;
    f.moving = mv.id;
    f.target = tg.id;
    f.leftShift = (tg.thickness / 2 - mv.thickness / 2) - off;
    f.rightShift = (-tg.thickness / 2 + mv.thickness / 2) - off;
    f.centreShift = -off;
    return f;
}

std::optional<double> centreWallsShift(const Project &project, const std::vector<Id> &wallIds)
{
    if (wallIds.empty() || !wallsParallel(project, wallIds))
        return std::nullopt;
    const Wall &first = *project.wall(wallIds.front());
    const Vec2 dir = (first.end - first.start).normalized(), n = dir.perpendicular();
    // The group's outer faces across, and its reach along.
    double lo = 1e18, hi = -1e18, alo = 1e18, ahi = -1e18;
    for (Id id : wallIds) {
        const Wall &w = *project.wall(id);
        const double c = dot(w.start - first.start, n);
        lo = std::min(lo, c - w.thickness / 2);
        hi = std::max(hi, c + w.thickness / 2);
        for (Vec2 e : {w.start, w.end}) {
            alo = std::min(alo, dot(e - first.start, dir));
            ahi = std::max(ahi, dot(e - first.start, dir));
        }
    }
    // The nearest parallel wall's face on each side, among walls the group
    // faces across (their reach along overlaps the group's).
    std::optional<double> below, above;
    for (const Wall &o : project.walls()) {
        if (o.level != first.level || o.length() < 1.0 ||
            std::find(wallIds.begin(), wallIds.end(), o.id) != wallIds.end())
            continue;
        const Vec2 od = (o.end - o.start).normalized();
        if (std::abs(cross(dir, od)) > 1e-4)
            continue;
        const double a = dot(o.start - first.start, dir), b = dot(o.end - first.start, dir);
        if (std::min(std::max(a, b), ahi) - std::max(std::min(a, b), alo) < units::inches(6))
            continue;
        const double c = dot(o.start - first.start, n);
        if (c + o.thickness / 2 <= lo + 0.5) {
            if (!below || c + o.thickness / 2 > *below)
                below = c + o.thickness / 2;
        } else if (c - o.thickness / 2 >= hi - 0.5) {
            if (!above || c - o.thickness / 2 < *above)
                above = c - o.thickness / 2;
        }
    }
    if (!below || !above)
        return std::nullopt;
    return (*below + *above) / 2 - (lo + hi) / 2;
}

} // namespace hewn
