#include "curvedwalls.h"

#include "editing.h"
#include "units.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <set>

namespace hewn {

namespace {

constexpr double kSame = 1.0;            // mm: the same point
constexpr double kPi = std::numbers::pi;
constexpr double kMaxStep = kPi / 12;    // 15°: no facet turns more than this
constexpr int kMaxFacets = 96;
// Each side of a door or window on a curve: the flat section is this much
// wider than the unit, for the jambs and trim to sit on.
const double kFlatTrim = units::inches(2);

double cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }

// An angle in [0, 2π).
double wrap(double a)
{
    a = std::fmod(a, 2 * kPi);
    return a < 0 ? a + 2 * kPi : a;
}

std::optional<Vec2> circumcentre(Vec2 a, Vec2 b, Vec2 c)
{
    const double d = 2 * (a.x * (b.y - c.y) + b.x * (c.y - a.y) + c.x * (a.y - b.y));
    const double scale = std::max({distance(a, b), distance(b, c), distance(a, c)});
    if (std::abs(d) < 1e-9 * scale * scale)
        return std::nullopt;
    const double a2 = dot(a, a), b2 = dot(b, b), c2 = dot(c, c);
    return Vec2{(a2 * (b.y - c.y) + b2 * (c.y - a.y) + c2 * (a.y - b.y)) / d,
                (a2 * (c.x - b.x) + b2 * (a.x - c.x) + c2 * (b.x - a.x)) / d};
}

// The facets of a curve on the active storey whose end (or start) is at p.
bool sameCurveChain(const std::vector<const Wall *> &chain)
{
    for (size_t i = 0; i + 1 < chain.size(); ++i)
        if (distance(chain[i]->end, chain[i + 1]->start) > kSame)
            return false;
    return !chain.empty();
}

std::vector<Vec2> chainPoints(const std::vector<const Wall *> &chain)
{
    std::vector<Vec2> pts;
    if (chain.empty())
        return pts;
    pts.push_back(chain.front()->start);
    for (const Wall *w : chain)
        pts.push_back(w->end);
    return pts;
}

bool onChain(const std::vector<Vec2> &pts, Vec2 v)
{
    return std::any_of(pts.begin(), pts.end(), [&](Vec2 p) { return distance(p, v) <= kSame; });
}

// Rooms (and decks) on `level` whose outline runs along the old chain of points
// take the new chain instead. The run must start and end at the chain's ends.
template <typename Item>
std::optional<Polygon> followChain(const Item &item, const std::vector<Vec2> &oldPts, const std::vector<Vec2> &newPts)
{
    const Polygon &b = item.boundary;
    const int n = int(b.size());
    if (n < 3 || oldPts.size() < 2)
        return std::nullopt;
    const Vec2 first = oldPts.front(), last = oldPts.back();
    for (int i = 0; i < n; ++i) {
        if (distance(b[size_t(i)], first) > kSame)
            continue;
        for (int dir : {1, -1}) {
            // Walk from the chain's start while the outline stays on the chain.
            int j = i, steps = 0;
            bool reached = false;
            while (steps < n) {
                const int k = ((j + dir) % n + n) % n;
                if (!onChain(oldPts, b[size_t(k)]))
                    break;
                j = k;
                ++steps;
                if (distance(b[size_t(j)], last) <= kSame) {
                    reached = true;
                    break;
                }
            }
            if (!reached || steps < 1)
                continue;
            // The run i..j (in `dir`) becomes the new chain.
            Polygon out;
            std::vector<Vec2> chain = newPts;
            if (dir < 0)
                std::reverse(chain.begin(), chain.end());
            // Start just after the run, go round to just before it, then the chain.
            const int runStart = dir > 0 ? i : j, runEnd = dir > 0 ? j : i;
            for (int k = (runEnd + 1) % n; k != runStart; k = (k + 1) % n)
                out.push_back(b[size_t(k)]);
            for (Vec2 v : chain)
                out.push_back(v);
            if (out.size() >= 3)
                return out;
        }
    }
    return std::nullopt;
}

void followInRooms(Project &project, Id level, const std::vector<Vec2> &oldPts, const std::vector<Vec2> &newPts)
{
    for (Room r : std::vector<Room>(project.rooms())) {
        if (r.level != level)
            continue;
        if (auto poly = followChain(r, oldPts, newPts)) {
            r.boundary = *poly;
            project.replaceRoom(r);
        }
    }
}

struct Placed {
    Opening opening;
    double along = 0;  // its centre, along the arc
};

// Lays the facets out on `arc` with flat sections for `placed`, reusing the old
// facets' ids, and puts the openings on them.
void layOut(Project &project, Id curve, Wall like, const std::vector<Id> &oldIds, const Arc &arc, int segments,
            std::vector<Placed> placed)
{
    const double L = arc.length();
    const double r = arc.radius;
    // Each opening's flat section, as a stretch along the arc.
    std::vector<std::pair<double, double>> flats;
    for (Placed &pl : placed) {
        const double halfChord = pl.opening.width / 2 + kFlatTrim;
        const double half = halfChord >= r ? L / 2 : r * std::asin(halfChord / r);
        pl.along = std::clamp(pl.along, std::min(half, L / 2), std::max(L - half, L / 2));
        flats.push_back({std::max(0.0, pl.along - half), std::min(L, pl.along + half)});
    }
    const std::vector<Vec2> pts = facetPoints(arc, segments, flats);

    std::vector<Id> ids;
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        Wall w = like;
        w.id = i < oldIds.size() ? oldIds[i] : project.nextId();
        w.start = pts[i];
        w.end = pts[i + 1];
        w.curve = curve;
        w.curveCentre = arc.centre;
        w.curveRadius = arc.radius;
        w.curveSegments = std::max(0, segments);
        w.hideDimension = false;
        if (project.wall(w.id))
            project.replaceWall(w);
        else
            project.addWall(w);
        ids.push_back(w.id);
    }
    // Doors and windows onto the facet under their centre.
    for (Placed &pl : placed) {
        const Vec2 at = arc.at(L > 0 ? pl.along / L : 0.5);
        size_t best = 0;
        double bestD = 1e18;
        for (size_t i = 0; i < ids.size(); ++i) {
            const Wall *f = project.wall(ids[i]);
            const double d = distance(at, closestPointOnSegment(at, f->start, f->end));
            if (d < bestD) {
                bestD = d;
                best = i;
            }
        }
        const Wall *f = project.wall(ids[best]);
        Opening o = pl.opening;
        o.wallId = f->id;
        const double len = f->length();
        o.offset = o.width >= len ? len / 2 : std::clamp(dot(at - f->start, (f->end - f->start).normalized()), o.width / 2, len - o.width / 2);
        if (project.opening(o.id))
            project.replaceOpening(o);
        else
            project.addOpening(o);
    }
    // Facets no longer needed (their openings have moved off them).
    for (size_t i = ids.size(); i < oldIds.size(); ++i)
        project.removeWall(oldIds[i]);
}

std::vector<Placed> openingsOnCurve(const Project &project, const std::vector<const Wall *> &chain, const Arc &arc)
{
    std::vector<Placed> placed;
    for (const Wall *f : chain)
        for (const Opening &o : project.openings())
            if (o.wallId == f->id) {
                const Vec2 at = f->start + (f->end - f->start).normalized() * o.offset;
                placed.push_back({o, arc.along(at)});
            }
    return placed;
}

std::vector<Id> idsOf(const std::vector<const Wall *> &chain)
{
    std::vector<Id> ids;
    for (const Wall *w : chain)
        ids.push_back(w->id);
    return ids;
}

} // namespace

// ------------------------------------------------------------ arcs

Vec2 Arc::at(double t) const
{
    const double a = startAngle + sweep * t;
    return centre + Vec2{std::cos(a), std::sin(a)} * radius;
}

double Arc::along(Vec2 p) const
{
    if (radius <= 0 || sweep == 0)
        return 0;
    const double a = std::atan2(p.y - centre.y, p.x - centre.x);
    // How far round from the start, in the arc's direction.
    double turn = sweep > 0 ? wrap(a - startAngle) : wrap(startAngle - a);
    const double span = std::abs(sweep);
    if (turn > span) {
        // Past the end: whichever end is nearer round the circle.
        turn = (turn - span < 2 * kPi - turn) ? span : 0.0;
    }
    return turn * radius;
}

double Arc::bulge() const
{
    const Vec2 a = start(), b = end(), m = mid();
    const Vec2 left = (b - a).normalized().perpendicular();
    if (distance(a, b) < 1e-9)
        return 2 * radius;  // a full circle
    return dot(m - (a + b) * 0.5, left);
}

std::optional<Arc> arcThrough(Vec2 a, Vec2 through, Vec2 b)
{
    if (distance(a, b) < kSame || distance(a, through) < kSame || distance(b, through) < kSame)
        return std::nullopt;
    const auto c = circumcentre(a, through, b);
    if (!c)
        return std::nullopt;
    Arc arc;
    arc.centre = *c;
    arc.radius = distance(*c, a);
    arc.startAngle = std::atan2(a.y - c->y, a.x - c->x);
    const double toB = wrap(std::atan2(b.y - c->y, b.x - c->x) - arc.startAngle);
    const double toM = wrap(std::atan2(through.y - c->y, through.x - c->x) - arc.startAngle);
    arc.sweep = toM < toB ? toB : toB - 2 * kPi;
    return arc;
}

std::optional<Arc> arcWithBulge(Vec2 a, Vec2 b, double bulge)
{
    if (std::abs(bulge) < kSame || distance(a, b) < kSame)
        return std::nullopt;
    const Vec2 left = (b - a).normalized().perpendicular();
    return arcThrough(a, (a + b) * 0.5 + left * bulge, b);
}

std::optional<Arc> arcAround(Vec2 centre, Vec2 start, double sweepDegrees)
{
    const double r = distance(centre, start);
    if (r < kSame || std::abs(sweepDegrees) < 0.01 || std::abs(sweepDegrees) > 360)
        return std::nullopt;
    Arc arc;
    arc.centre = centre;
    arc.radius = r;
    arc.startAngle = std::atan2(start.y - centre.y, start.x - centre.x);
    arc.sweep = sweepDegrees * kPi / 180;
    return arc;
}

std::optional<Arc> arcWithSweep(Vec2 a, Vec2 b, double sweep)
{
    const double c = distance(a, b);
    if (c < kSame || std::abs(sweep) < 1e-6 || std::abs(sweep) >= 2 * kPi - 1e-6)
        return std::nullopt;
    const double r = c / (2 * std::sin(std::abs(sweep) / 2));
    // A counter-clockwise arc bulges to the right of its chord.
    const double sag = r * (1 - std::cos(std::abs(sweep) / 2));
    return arcWithBulge(a, b, sweep > 0 ? -sag : sag);
}

std::vector<Vec2> facetPoints(const Arc &arc, int segments, const std::vector<std::pair<double, double>> &flatsIn, double tolerance)
{
    const double L = arc.length();
    std::vector<Vec2> pts;
    if (L < kSame)
        return {arc.start(), arc.end()};
    if (segments > 0) {
        segments = std::min(segments, kMaxFacets);
        for (int i = 0; i <= segments; ++i)
            pts.push_back(arc.at(double(i) / segments));
        return pts;
    }
    // The largest turn per facet that keeps it within `tolerance` of the curve.
    const double r = arc.radius;
    double step = kMaxStep;
    if (tolerance < r)
        step = std::min(step, 2 * std::acos(1 - tolerance / r));
    step = std::max(step, std::abs(arc.sweep) / kMaxFacets);

    // Flat sections, sorted and merged where they overlap.
    std::vector<std::pair<double, double>> flats = flatsIn;
    std::sort(flats.begin(), flats.end());
    std::vector<std::pair<double, double>> merged;
    for (auto f : flats) {
        f.first = std::clamp(f.first, 0.0, L);
        f.second = std::clamp(f.second, 0.0, L);
        if (f.second - f.first < kSame)
            continue;
        if (!merged.empty() && f.first <= merged.back().second + units::inches(1))
            merged.back().second = std::max(merged.back().second, f.second);
        else
            merged.push_back(f);
    }
    // A sliver left at an end of the curve joins the flat beside it.
    if (!merged.empty() && merged.front().first < units::inches(3))
        merged.front().first = 0;
    if (!merged.empty() && L - merged.back().second < units::inches(3))
        merged.back().second = L;

    std::vector<double> marks{0.0};
    auto curvedRun = [&](double from, double to) {
        const double turn = (to - from) / r;
        const int n = std::max(1, int(std::ceil(turn / step - 1e-9)));
        for (int i = 1; i <= n; ++i)
            marks.push_back(from + (to - from) * i / n);
    };
    double at = 0;
    for (auto [a, b] : merged) {
        if (a - at > kSame)
            curvedRun(at, a);
        else if (!marks.empty())
            marks.back() = a;  // touching the last flat (or the start)
        marks.push_back(b);
        at = b;
    }
    if (L - at > kSame)
        curvedRun(at, L);
    else
        marks.back() = L;
    for (double s : marks)
        pts.push_back(arc.at(s / L));
    // Exactly on the ends.
    pts.front() = arc.start();
    pts.back() = arc.end();
    return pts;
}

// ------------------------------------------------------------ curves in a project

std::vector<const Wall *> curveFacets(const Project &project, Id curve)
{
    std::vector<const Wall *> facets;
    if (!curve)
        return facets;
    for (const Wall &w : project.walls())
        if (w.curve == curve)
            facets.push_back(&w);
    if (facets.size() < 2)
        return facets;
    // The first: its start is no other facet's end.
    const Wall *first = facets.front();
    for (const Wall *w : facets)
        if (std::none_of(facets.begin(), facets.end(), [&](const Wall *o) { return o != w && distance(o->end, w->start) <= kSame; })) {
            first = w;
            break;
        }
    std::vector<const Wall *> chain{first};
    std::set<const Wall *> used{first};
    while (chain.size() < facets.size()) {
        const Wall *next = nullptr;
        for (const Wall *w : facets)
            if (!used.count(w) && distance(chain.back()->end, w->start) <= kSame) {
                next = w;
                break;
            }
        if (!next)
            break;
        chain.push_back(next);
        used.insert(next);
    }
    // Anything that didn't chain (a damaged curve) goes at the end, so nothing is lost.
    for (const Wall *w : facets)
        if (!used.count(w))
            chain.push_back(w);
    return chain;
}

std::optional<Arc> curveArc(const Project &project, Id curve)
{
    const auto chain = curveFacets(project, curve);
    if (chain.empty())
        return std::nullopt;
    const Wall &f = *chain.front();
    Arc arc;
    arc.centre = f.curveCentre;
    arc.radius = f.curveRadius;
    if (arc.radius <= 0)
        return std::nullopt;
    arc.startAngle = std::atan2(f.start.y - arc.centre.y, f.start.x - arc.centre.x);
    // Add up each facet's turn, in the first facet's direction.
    const double sign = cross(f.start - arc.centre, f.end - arc.centre) >= 0 ? 1.0 : -1.0;
    double sweep = 0;
    for (const Wall *w : chain) {
        const double a0 = std::atan2(w->start.y - arc.centre.y, w->start.x - arc.centre.x);
        const double a1 = std::atan2(w->end.y - arc.centre.y, w->end.x - arc.centre.x);
        sweep += sign > 0 ? wrap(a1 - a0) : -wrap(a0 - a1);
    }
    arc.sweep = sweep;
    return arc;
}

std::vector<Id> curvesOn(const Project &project, Id level)
{
    std::vector<Id> ids;
    for (const Wall &w : project.walls())
        if (w.curve && w.level == level && std::find(ids.begin(), ids.end(), w.curve) == ids.end())
            ids.push_back(w.curve);
    return ids;
}

bool isCurveJoint(const Project &project, Id level, Vec2 p, double tolerance)
{
    for (const Wall &a : project.walls()) {
        if (!a.curve || a.level != level || distance(a.end, p) > tolerance)
            continue;
        for (const Wall &b : project.walls())
            if (b.curve == a.curve && b.id != a.id && distance(b.start, p) <= tolerance)
                return true;
    }
    return false;
}

std::vector<Id> addCurvedWall(Project &project, const Arc &arc, const Wall &like, int segments, Id *curveOut)
{
    const Id curve = project.nextId();
    if (curveOut)
        *curveOut = curve;
    Wall w = like;
    w.level = like.level ? like.level : project.activeLevel();
    layOut(project, curve, w, {}, arc, segments, {});
    std::vector<Id> ids;
    for (const Wall *f : curveFacets(project, curve))
        ids.push_back(f->id);
    return ids;
}

bool rebuildCurve(Project &project, Id curve, const Arc &arc, int segments)
{
    const auto chain = curveFacets(project, curve);
    const auto old = curveArc(project, curve);
    if (chain.empty() || !old || !sameCurveChain(chain) || arc.radius < kSame || arc.length() < kSame)
        return false;
    const Wall like = *chain.front();
    const Id level = like.level;
    if (segments < 0)
        segments = like.curveSegments;
    const std::vector<Vec2> oldPts = chainPoints(chain);
    const std::vector<Id> oldIds = idsOf(chain);
    // Openings keep their share of the length.
    std::vector<Placed> placed = openingsOnCurve(project, chain, *old);
    const double oldL = old->length(), newL = arc.length();
    for (Placed &pl : placed)
        pl.along = oldL > 0 ? pl.along / oldL * newL : newL / 2;

    // Walls joined to the curve's ends move with them.
    const Vec2 oldStart = oldPts.front(), oldEnd = oldPts.back(), newStart = arc.start(), newEnd = arc.end();
    std::set<Id> mine(oldIds.begin(), oldIds.end());
    for (Wall w : std::vector<Wall>(project.walls())) {
        if (w.level != level || mine.count(w.id))
            continue;
        bool changed = false;
        for (Vec2 *e : {&w.start, &w.end}) {
            if (distance(*e, oldStart) <= kSame && distance(oldStart, newStart) > kSame) {
                *e = newStart;
                changed = true;
            } else if (distance(*e, oldEnd) <= kSame && distance(oldEnd, newEnd) > kSame) {
                *e = newEnd;
                changed = true;
            }
        }
        if (changed)
            project.replaceWall(w);
    }

    layOut(project, curve, like, oldIds, arc, segments, placed);
    followInRooms(project, level, oldPts, chainPoints(curveFacets(project, curve)));
    return true;
}

bool placeOnCurve(Project &project, Id openingId, double along)
{
    const Opening *o = project.opening(openingId);
    const Wall *host = o ? project.wall(o->wallId) : nullptr;
    if (!host || !host->curve)
        return false;
    const Id curve = host->curve;
    const auto chain = curveFacets(project, curve);
    const auto arc = curveArc(project, curve);
    if (!arc || o->width + 2 * kFlatTrim > 2 * arc->radius || arc->length() < o->width)
        return false;
    std::vector<Placed> placed = openingsOnCurve(project, chain, *arc);
    for (Placed &pl : placed)
        if (pl.opening.id == openingId)
            pl.along = along;
    const Wall like = *chain.front();
    const std::vector<Vec2> oldPts = chainPoints(chain);
    layOut(project, curve, like, idsOf(chain), *arc, like.curveSegments, placed);
    followInRooms(project, like.level, oldPts, chainPoints(curveFacets(project, curve)));
    return true;
}

bool addOpeningOnCurve(Project &project, Opening opening, Vec2 p)
{
    const Wall *host = project.wall(opening.wallId);
    if (!host || !host->curve)
        return false;
    const Id curve = host->curve;
    const auto chain = curveFacets(project, curve);
    const auto arc = curveArc(project, curve);
    if (!arc || opening.width + 2 * kFlatTrim > 2 * arc->radius || arc->length() < opening.width)
        return false;
    const std::vector<Vec2> oldPts = chainPoints(chain);
    std::vector<Placed> placed = openingsOnCurve(project, chain, *arc);
    placed.push_back({opening, arc->along(p)});
    const Wall like = *chain.front();
    layOut(project, curve, like, idsOf(chain), *arc, like.curveSegments, placed);
    followInRooms(project, like.level, oldPts, chainPoints(curveFacets(project, curve)));
    return true;
}

Id straightenCurve(Project &project, Id curve)
{
    const auto chain = curveFacets(project, curve);
    const auto arc = curveArc(project, curve);
    if (chain.empty() || !arc)
        return 0;
    const std::vector<Vec2> oldPts = chainPoints(chain);
    const std::vector<Id> ids = idsOf(chain);
    std::vector<Placed> placed = openingsOnCurve(project, chain, *arc);
    Wall w = *chain.front();
    w.start = oldPts.front();
    w.end = oldPts.back();
    w.curve = 0;
    w.curveCentre = {};
    w.curveRadius = 0;
    w.curveSegments = 0;
    const double L = arc->length(), len = w.length();
    for (const Placed &pl : placed) {
        Opening o = pl.opening;
        o.wallId = w.id;
        o.offset = L > 0 ? pl.along / L * len : len / 2;
        project.replaceOpening(o);
    }
    project.replaceWall(w);
    for (size_t i = 1; i < ids.size(); ++i)
        project.removeWall(ids[i]);
    followInRooms(project, w.level, oldPts, {w.start, w.end});
    // Openings that no longer fit.
    for (Opening o : project.openings())
        if (o.wallId == w.id) {
            const double c = o.width >= len ? len / 2 : std::clamp(o.offset, o.width / 2, len - o.width / 2);
            if (c != o.offset) {
                o.offset = c;
                project.replaceOpening(o);
            }
        }
    return w.id;
}

bool moveCurvePoint(Project &project, Vec2 from, Vec2 to)
{
    const Id level = project.activeLevel();
    bool moved = false;
    for (Id curve : curvesOn(project, level)) {
        const auto chain = curveFacets(project, curve);
        const auto arc = curveArc(project, curve);
        if (!arc || !sameCurveChain(chain))
            continue;
        const std::vector<Vec2> pts = chainPoints(chain);
        std::optional<Arc> next;
        if (distance(pts.front(), from) <= kSame)
            next = arcWithSweep(to, pts.back(), arc->sweep);
        else if (distance(pts.back(), from) <= kSame)
            next = arcWithSweep(pts.front(), to, arc->sweep);
        else if (onChain(pts, from))
            next = arcThrough(pts.front(), to, pts.back());
        else
            continue;
        if (next && rebuildCurve(project, curve, *next))
            moved = true;
    }
    return moved;
}

bool pushCurve(Project &project, Id facet, double dist)
{
    const Wall *f = project.wall(facet);
    if (!f || !f->curve)
        return false;
    const Id curve = f->curve;
    const auto arc = curveArc(project, curve);
    if (!arc)
        return false;
    const Vec2 n = (f->end - f->start).normalized().perpendicular();
    const Vec2 out = (arc->mid() - arc->centre).normalized();
    const auto next = arcThrough(arc->start(), arc->mid() + out * (dot(n, out) >= 0 ? dist : -dist), arc->end());
    return next && rebuildCurve(project, curve, *next);
}

std::optional<Id> curvedBay(Project &project, Id wallId, double centre, double width, double depth, int segments)
{
    const Wall *w0 = project.wall(wallId);
    if (!w0 || w0->curve || std::abs(depth) < units::inches(1) || width < units::inches(12))
        return std::nullopt;
    const Wall orig = *w0;
    const double L = orig.length();
    const double a = std::max(orig.thickness, centre - width / 2), b = std::min(L - orig.thickness, centre + width / 2);
    if (b - a < units::inches(12))
        return std::nullopt;
    const Vec2 d = (orig.end - orig.start).normalized();
    const Vec2 A = orig.start + d * a, B = orig.start + d * b;
    // Which side is out: away from the rooms, or from the middle of the floor.
    Vec2 left = d.perpendicular();
    const Vec2 mid = (A + B) * 0.5;
    const Vec2 probe = mid + left * (orig.thickness / 2 + units::inches(12));
    bool roomLeft = false, roomRight = false;
    for (const Room &r : project.rooms())
        if (r.level == orig.level && r.boundary.size() >= 3) {
            roomLeft = roomLeft || containsPoint(r.boundary, probe);
            roomRight = roomRight || containsPoint(r.boundary, mid - left * (orig.thickness / 2 + units::inches(12)));
        }
    double outSign = 1.0;
    if (roomLeft != roomRight)
        outSign = roomLeft ? -1.0 : 1.0;
    else {
        Vec2 middle;
        int n = 0;
        for (const Wall &w : project.walls())
            if (w.level == orig.level) {
                middle = middle + (w.start + w.end) * 0.5;
                ++n;
            }
        if (n)
            outSign = dot(mid - middle * (1.0 / n), left) >= 0 ? 1.0 : -1.0;
    }
    const auto arc = arcWithBulge(A, B, outSign * depth);
    if (!arc)
        return std::nullopt;

    // Rooms along the wall take the curve into their outline.
    const std::vector<Vec2> curvePts = facetPoints(*arc, segments);
    for (const Room &r : std::vector<Room>(project.rooms())) {
        if (r.level != orig.level)
            continue;
        Polygon poly;
        bool changed = false;
        const size_t n = r.boundary.size();
        for (size_t k = 0; k < n; ++k) {
            const Vec2 P = r.boundary[k], Q = r.boundary[(k + 1) % n];
            poly.push_back(P);
            // An edge along the wall that covers the bay's stretch.
            const Vec2 pq = Q - P;
            if (pq.length() < kSame || std::abs(cross(pq.normalized(), d)) > 1e-3)
                continue;
            if (distance(P, closestPointOnSegment(P, orig.start, orig.end)) > kSame ||
                distance(Q, closestPointOnSegment(Q, orig.start, orig.end)) > kSame)
                continue;
            const double p = dot(P - orig.start, d), q = dot(Q - orig.start, d);
            if (std::min(p, q) > a + kSame || std::max(p, q) < b - kSame)
                continue;
            std::vector<Vec2> path = curvePts;
            if (q < p)
                std::reverse(path.begin(), path.end());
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

    // The wall: start..A, the curve, B..end. Openings on the stretch go onto the curve.
    std::vector<Opening> onWall = project.openingsOnWall(wallId);
    Wall first = orig;
    first.end = A;
    Wall last = orig;
    last.id = project.nextId();
    last.start = B;
    last.hideDimension = false;
    project.replaceWall(first);
    project.addWall(last);
    Wall like = orig;
    like.roofRole = RoofRole::Auto;
    like.hideDimension = false;
    Id curve = 0;
    addCurvedWall(project, *arc, like, segments, &curve);
    std::vector<Placed> placed;
    for (Opening o : onWall) {
        if (o.offset > a && o.offset < b) {
            const Vec2 at = orig.start + d * o.offset + left * (outSign * depth);
            placed.push_back({o, arc->along(at)});
        } else if (o.offset >= b) {
            o.wallId = last.id;
            o.offset -= b;
            project.replaceOpening(o);
        }
    }
    if (!placed.empty()) {
        const auto chain = curveFacets(project, curve);
        const Wall facet = *chain.front();
        layOut(project, curve, facet, idsOf(chain), *arc, segments, placed);
        followInRooms(project, orig.level, curvePts, chainPoints(curveFacets(project, curve)));
    }
    if (first.length() < kSame)
        project.removeWall(first.id);
    if (last.length() < kSame)
        project.removeWall(last.id);
    return curve;
}

std::vector<Id> wallAndCurve(const Project &project, Id wallId)
{
    const Wall *w = project.wall(wallId);
    if (!w)
        return {};
    if (!w->curve)
        return {wallId};
    return idsOf(curveFacets(project, w->curve));
}

double wallAngle(const Wall &wall)
{
    const Vec2 d = wall.end - wall.start;
    double deg = std::atan2(d.y, d.x) * 180 / kPi;
    if (deg < 0)
        deg += 360;
    return std::round(deg * 1e6) / 1e6 == 360 ? 0 : deg;
}

void setWallAngle(Project &project, Id wallId, double degrees)
{
    const Wall *w = project.wall(wallId);
    if (!w || w->curve || w->length() < kSame)
        return;
    const double r = degrees * kPi / 180;
    const Vec2 end = w->start + Vec2{std::cos(r), std::sin(r)} * w->length();
    moveCorner(project, w->end, end);
}

void refitCurve(Project &project, Id curve)
{
    const auto chain = curveFacets(project, curve);
    if (chain.empty())
        return;
    const std::vector<Vec2> pts = chainPoints(chain);
    const auto arc = arcThrough(pts.front(), pts[pts.size() / 2], pts.back());
    // A facet that lies on its own (a one-facet curve): fit through its middle as it was.
    Vec2 centre = chain.front()->curveCentre;
    double radius = chain.front()->curveRadius;
    if (arc && pts.size() > 2) {
        centre = arc->centre;
        radius = arc->radius;
    }
    for (const Wall *f : chain) {
        Wall w = *f;
        w.curveCentre = centre;
        w.curveRadius = radius;
        project.replaceWall(w);
    }
}

} // namespace hewn
