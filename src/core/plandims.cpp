#include "plandims.h"

#include "curvedwalls.h"

#include "foundation.h"
#include "framing.h"
#include "roof.h"
#include "units.h"

#include <algorithm>
#include <cmath>

namespace hewn {

namespace {

Vec2 rot(Vec2 p, double c, double s) { return {p.x * c - p.y * s, p.x * s + p.y * c}; }

double cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }

double segDistance(Vec2 p, Vec2 a, Vec2 b)
{
    const Vec2 ab = b - a;
    const double t = std::clamp(dot(p - a, ab) / std::max(1e-9, dot(ab, ab)), 0.0, 1.0);
    return distance(p, a + ab * t);
}

} // namespace

double dimensionFaceOffset(const Project &p, const Wall &w)
{
    if (p.planDims.face == DimensionFace::Finish)
        return w.thickness / 2;
    return std::min(w.thickness, studDepthFor(w)) / 2;
}

FaceSpan wallFaceSpan(const Project &p, const Wall &w, double side)
{
    FaceSpan out;
    const double len = w.length();
    if (len < 1.0)
        return out;
    const Vec2 dir = (w.end - w.start) * (1.0 / len), n = dir.perpendicular() * (side >= 0 ? 1.0 : -1.0);
    const Vec2 origin = w.start + n * dimensionFaceOffset(p, w);
    double ts[2] = {0.0, len};
    for (int end = 0; end < 2; ++end) {
        const Vec2 pt = end ? w.end : w.start;
        const Vec2 inward = end ? dir * -1.0 : dir;  // into this wall's body
        std::vector<const Wall *> meet;
        for (const Wall &o : p.walls()) {
            if (o.id == w.id || o.level != w.level || o.length() < 1.0 || o.phase == Phase::Demolish)
                continue;
            const Vec2 od = (o.end - o.start).normalized();
            if (std::abs(cross(od, dir)) < 0.17)
                continue;  // parallel: not a stop
            if (segDistance(pt, o.start, o.end) <= o.thickness / 2 + 1.0)
                meet.push_back(&o);
        }
        if (meet.empty())
            continue;
        // A tee when the walls met run on past this end both ways; else a corner.
        const Vec2 ref = (meet.front()->end - meet.front()->start).normalized();
        double lo = 0, hi = 0;
        for (const Wall *o : meet)
            for (Vec2 q : {o->start, o->end}) {
                const double a = dot(q - pt, ref);
                lo = std::min(lo, a), hi = std::max(hi, a);
            }
        const bool tee = lo < -1.0 && hi > 1.0;
        const Wall &o = *meet.front();
        const Vec2 od = (o.end - o.start).normalized();
        Vec2 on = od.perpendicular();
        if (dot(on, inward) < 0)
            on = on * -1.0;  // toward this wall's body
        bool towardBody = true;
        if (!tee) {
            // At a corner the face being measured meets the other wall's face on the
            // same side: the inside face meets its inside face, the outside its outside.
            const Vec2 far = distance(o.start, pt) > distance(o.end, pt) ? o.start : o.end;
            towardBody = dot(far - pt, n) > 0;
        }
        const Vec2 facePt = o.start + on * ((towardBody ? 1.0 : -1.0) * dimensionFaceOffset(p, o));
        const double den = dot(dir, on);
        if (std::abs(den) < 1e-9)
            continue;
        ts[end] = dot(facePt - origin, on) / den;
    }
    out.a = origin + dir * ts[0];
    out.b = origin + dir * ts[1];
    out.length = std::max(0.0, ts[1] - ts[0]);
    return out;
}

OpeningBounds openingBounds(const Project &p, const Opening &op)
{
    OpeningBounds b;
    const Wall *w = p.wall(op.wallId);
    if (!w || w->length() < 1.0)
        return b;
    const double len = w->length();
    const Vec2 dir = (w->end - w->start) * (1.0 / len), n = dir.perpendicular();
    const double rough = op.width / 2 + units::inches(0.5);
    b.roStart = op.offset - rough;
    b.roEnd = op.offset + rough;
    b.before = 0;
    b.after = len;
    bool haveBefore = false, haveAfter = false;
    for (const Wall &o : p.walls()) {
        if (o.id == w->id || o.level != w->level || o.length() < 1.0 || o.phase == Phase::Demolish)
            continue;
        const Vec2 od = (o.end - o.start).normalized();
        const double across = dot(od, n);
        if (std::abs(across) < 0.2)
            continue;
        const double t = -dot(o.start - w->start, n) / across;  // along o to where it crosses this centre line
        if (t < -w->thickness / 2 - 1.0 || t > o.length() + w->thickness / 2 + 1.0)
            continue;
        const double along = dot(o.start + od * t - w->start, dir);
        const double half = dimensionFaceOffset(p, o) / std::abs(across);
        const double fullHalf = o.thickness / 2 / std::abs(across);
        if (along < -fullHalf - 1.0 || along > len + fullHalf + 1.0)
            continue;
        // An exterior wall's corner: measure from the outside of the corner.
        const bool corner = w->kind == WallKind::Exterior && o.kind == WallKind::Exterior &&
                            (std::abs(along) < fullHalf + 1.0 || std::abs(along - len) < fullHalf + 1.0);
        if (along <= op.offset) {
            const double face = corner ? along - half : along + half;
            if (face <= b.roStart + 1.0 && (!haveBefore || face > b.before))
                b.before = face, haveBefore = true;
        } else {
            const double face = corner ? along + half : along - half;
            if (face >= b.roEnd - 1.0 && (!haveAfter || face < b.after))
                b.after = face, haveAfter = true;
        }
    }
    return b;
}

std::vector<DimensionString> planDimensionStrings(const Project &p, Id level, bool always)
{
    std::vector<DimensionString> out;
    const PlanDimensionSettings &set = p.planDims;
    if (!set.on && !always)
        return out;
    // A curve's joints aren't corners: drop them, so a curved bay on a straight
    // side leaves the strings square (the curve has its own dimensions).
    Polygon centre;
    for (Vec2 v : exteriorOutline(p, level))
        if (!isCurveJoint(p, level, v, 2.0))
            centre.push_back(v);
    if (centre.size() < 4)
        return out;
    double thick = 0, faceOut = 0;
    int n = 0;
    for (const Wall &w : p.walls())
        if (w.level == level && w.kind == WallKind::Exterior) {
            thick += w.thickness;
            faceOut += dimensionFaceOffset(p, w);
            ++n;
        }
    thick = n ? thick / n : p.defaults.exteriorWallThickness;
    faceOut = n ? faceOut / n : thick / 2;
    // The outside face: of the studs (framing dimensions) or of the finish.
    const Polygon face = offsetPolygon(centre, faceOut);
    if (face.size() != centre.size())
        return out;

    // Work square to the longest wall.
    size_t longest = 0;
    for (size_t i = 0; i < face.size(); ++i)
        if (distance(face[i], face[(i + 1) % face.size()]) > distance(face[longest], face[(longest + 1) % face.size()]))
            longest = i;
    const Vec2 axis = (face[(longest + 1) % face.size()] - face[longest]).normalized();
    const double c = axis.x, s = axis.y;
    Polygon local;
    for (Vec2 v : face)
        local.push_back(rot(v, c, -s));
    for (size_t i = 0; i < local.size(); ++i) {
        const Vec2 d = local[(i + 1) % local.size()] - local[i];
        if (std::min(std::abs(d.x), std::abs(d.y)) > 0.01 * d.length() + 1.0)
            return out;  // angled walls: not for strings
    }
    double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
    for (Vec2 v : local) {
        x0 = std::min(x0, v.x), y0 = std::min(y0, v.y), x1 = std::max(x1, v.x), y1 = std::max(y1, v.y);
    }
    const bool ccw = area(local) > 0;

    // Four sides: outward normal (local), and how far each tier sits out from the box.
    struct Side {
        Vec2 out;
        std::vector<double> openings, walls;
    };
    Side sides[4] = {{{0, -1}, {}, {}}, {{1, 0}, {}, {}}, {{0, 1}, {}, {}}, {{-1, 0}, {}, {}}};  // S, E, N, W
    auto sideOf = [&](Vec2 outward) {
        int best = 0;
        for (int k = 1; k < 4; ++k)
            if (dot(outward, sides[k].out) > dot(outward, sides[best].out))
                best = k;
        return best;
    };
    auto along = [&](int k, Vec2 v) { return sides[k].out.x != 0 ? v.y : v.x; };
    // Corners and jogs: each outline edge's ends go on the side it faces.
    for (size_t i = 0; i < local.size(); ++i) {
        const Vec2 a = local[i], b = local[(i + 1) % local.size()];
        const Vec2 d = (b - a).normalized();
        const Vec2 outward = ccw ? Vec2{d.y, -d.x} : Vec2{-d.y, d.x};
        const int k = sideOf(outward);
        sides[k].walls.push_back(along(k, a));
        sides[k].walls.push_back(along(k, b));
    }
    // Interior walls that end on an exterior wall: one face of each, the same
    // face every time (the one toward the low end of the string), never the centre.
    const Polygon centreLocal = [&] {
        Polygon l;
        for (Vec2 v : centre)
            l.push_back(rot(v, c, -s));
        return l;
    }();
    for (const Wall &w : p.walls()) {
        if (w.level != level || w.kind != WallKind::Interior || w.phase == Phase::Demolish)
            continue;
        for (Vec2 e : {w.start, w.end}) {
            const Vec2 le = rot(e, c, -s);
            for (size_t i = 0; i < centreLocal.size(); ++i) {
                const Vec2 a = centreLocal[i], b = centreLocal[(i + 1) % centreLocal.size()];
                if (distance(le, closestPointOnSegment(le, a, b)) > thick / 2 + 25)
                    continue;
                const Vec2 d = (b - a).normalized();
                const Vec2 outward = ccw ? Vec2{d.y, -d.x} : Vec2{-d.y, d.x};
                const int k = sideOf(outward);
                // Only if the wall runs square to this side, so its centre is a point on the string.
                const Vec2 wd = rot((w.end - w.start).normalized(), c, -s);
                if (std::abs(dot(wd, sides[k].out)) > 0.99)
                    sides[k].walls.push_back(along(k, le) - dimensionFaceOffset(p, w));
                break;
            }
        }
    }
    // Openings in exterior walls: their centres.
    for (const Opening &o : p.openings()) {
        const Wall *w = p.wall(o.wallId);
        if (!w || w->level != level || w->kind != WallKind::Exterior || o.phase == Phase::Demolish)
            continue;
        const Vec2 d = (w->end - w->start).normalized();
        const Vec2 at = rot(w->start + d * o.offset, c, -s);
        const Vec2 ld = rot(d, c, -s);
        // The side its wall faces: whichever outward normal of the wall points out of the house.
        Vec2 nrm{-ld.y, ld.x};
        if (containsPoint(centreLocal, at + nrm * (w->thickness + 10)))
            nrm = nrm * -1.0;
        sides[sideOf(nrm)].openings.push_back(along(sideOf(nrm), at));
    }

    const double gap = units::feet(3), step = units::feet(2);  // first string 3' out, then every 2'
    for (int k = 0; k < 4; ++k) {
        Side &sd = sides[k];
        const bool horizontal = sd.out.y != 0;
        const double lo = horizontal ? x0 : y0, hi = horizontal ? x1 : y1;
        const double edge = sd.out.y < 0 ? y0 : sd.out.y > 0 ? y1 : sd.out.x > 0 ? x1 : x0;
        auto clean = [&](std::vector<double> v, bool withEnds) {
            if (withEnds) {
                v.push_back(lo);
                v.push_back(hi);
            }
            std::sort(v.begin(), v.end());
            std::vector<double> r;
            for (double x : v)
                if (x >= lo - 1 && x <= hi + 1 && (r.empty() || x - r.back() > units::inches(0.5)))
                    r.push_back(x);
            return r;
        };
        std::vector<std::pair<int, std::vector<double>>> tiers;
        if (set.openings && !sd.openings.empty())
            tiers.push_back({0, clean(sd.openings, true)});
        if (set.walls) {
            auto w = clean(sd.walls, true);
            if (w.size() > 2)
                tiers.push_back({1, w});
        }
        if (set.overall)
            tiers.push_back({2, {lo, hi}});
        int row = 0;
        for (auto &[tier, xs] : tiers) {
            if (xs.size() < 2)
                continue;
            DimensionString ds;
            ds.tier = tier;
            // Order along dir so that dir's left points out: dir = out turned clockwise.
            const Vec2 dirLocal{sd.out.y, -sd.out.x};
            const bool reverse = (horizontal ? dirLocal.x : dirLocal.y) < 0;
            if (reverse)
                std::reverse(xs.begin(), xs.end());
            for (double x : xs) {
                const Vec2 pl = horizontal ? Vec2{x, edge} : Vec2{edge, x};
                ds.points.push_back(rot(pl, c, s));
            }
            ds.dir = rot(dirLocal, c, s);
            ds.offset = gap + step * row++;
            out.push_back(std::move(ds));
        }
    }
    return out;
}

std::vector<ExteriorDimension> exteriorDimensions(const Project &p, Id level, bool always)
{
    std::vector<ExteriorDimension> out;
    const auto strings = planDimensionStrings(p, level, always);
    for (const DimensionString &ds : strings) {
        // How far out to go: clear any deck on that side.
        double extra = 0;
        const Vec2 outward = ds.dir.perpendicular();
        for (const Deck &d : p.decks()) {
            if (d.level != level || !p.isLayerVisible(d.layer))
                continue;
            double far = -1e18, lo = 1e18, hi = -1e18;
            for (Vec2 v : d.boundary) {
                far = std::max(far, dot(v - ds.points.front(), outward));
                lo = std::min(lo, dot(v - ds.points.front(), ds.dir));
                hi = std::max(hi, dot(v - ds.points.front(), ds.dir));
            }
            if (far > 0 && hi > 0 && lo < dot(ds.points.back() - ds.points.front(), ds.dir))
                extra = std::max(extra, far);
        }
        for (size_t i = 0; i + 1 < ds.points.size(); ++i)
            if (distance(ds.points[i], ds.points[i + 1]) >= 1)
                out.push_back({ds.points[i], ds.points[i + 1], ds.offset + extra});
    }
    if (!strings.empty())
        return out;

    // Not square-cornered: each exterior wall on its own, on the side away from the rooms.
    Vec2 middle;
    int count = 0;
    for (const Wall &w : p.walls())
        if (w.level == level) {
            middle = middle + (w.start + w.end) * 0.5;
            ++count;
        }
    if (count)
        middle = middle * (1.0 / count);
    for (const Wall &w : p.walls()) {
        if (w.level != level || w.kind != WallKind::Exterior || w.length() < 1.0 || w.phase == Phase::Demolish || w.curve)
            continue;  // curved walls: dimensioned along the curve, in the plan
        const Vec2 mid = (w.start + w.end) * 0.5;
        const Vec2 n = (w.end - w.start).normalized().perpendicular();
        auto inRoom = [&](Vec2 pt) {
            return std::any_of(p.rooms().begin(), p.rooms().end(),
                               [&](const Room &r) { return r.level == level && containsPoint(r.boundary, pt); });
        };
        const bool plus = inRoom(mid + n * (w.thickness / 2 + units::inches(12)));
        const bool minus = inRoom(mid - n * (w.thickness / 2 + units::inches(12)));
        double side = dot(mid - middle, n) >= 0 ? 1.0 : -1.0;
        if (plus != minus)
            side = plus ? -1.0 : 1.0;
        // Along the outside face, corner to corner; the line stays 18" past the finish.
        const FaceSpan f = wallFaceSpan(p, w, side);
        out.push_back({f.a, f.b, side * (w.thickness / 2 - dimensionFaceOffset(p, w) + units::inches(18))});
    }
    return out;
}

int placeExteriorDimensions(Project &p, Id level)
{
    const Level *l = p.level(level);
    if (!l)
        return 0;
    std::vector<Id> old;
    for (const Annotation &a : p.annotations())
        if (a.level == level && a.autoExterior)
            old.push_back(a.id);
    for (Id id : old)
        p.removeAnnotation(id);
    const auto lines = exteriorDimensions(p, level, true);
    for (const ExteriorDimension &d : lines) {
        Annotation a = p.makeDimension(d.start, d.end, d.offset);
        a.level = level;
        a.autoExterior = true;
        p.addAnnotation(a);
    }
    Level next = *l;
    next.placedExteriorDims = !lines.empty();
    p.replaceLevel(next);
    return int(lines.size());
}

void unplaceExteriorDimensions(Project &p, Id level)
{
    std::vector<Id> old;
    for (const Annotation &a : p.annotations())
        if (a.level == level && a.autoExterior)
            old.push_back(a.id);
    for (Id id : old)
        p.removeAnnotation(id);
    // Deleted wall dimensions come back too.
    for (const Wall &w : std::vector<Wall>(p.walls()))
        if (w.level == level && w.hideDimension) {
            Wall c = w;
            c.hideDimension = false;
            p.replaceWall(c);
        }
    if (const Level *l = p.level(level)) {
        Level next = *l;
        next.placedExteriorDims = false;
        p.replaceLevel(next);
    }
}

} // namespace hewn
