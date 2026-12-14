#include "snapping.h"

#include <cmath>
#include <algorithm>
#include <numbers>

namespace hewn {

Vec2 snapToGrid(Vec2 p, double spacing)
{
    if (spacing <= 0.0)
        return p;
    return {std::round(p.x / spacing) * spacing, std::round(p.y / spacing) * spacing};
}

Vec2 snapAngle(Vec2 anchor, Vec2 p, double stepDegrees, double baseDegrees)
{
    const Vec2 d = p - anchor;
    const double len = d.length();
    if (len <= 0.0 || stepDegrees <= 0.0)
        return p;
    const double step = stepDegrees * std::numbers::pi / 180.0;
    const double base = baseDegrees * std::numbers::pi / 180.0;
    const double angle = base + std::round((std::atan2(d.y, d.x) - base) / step) * step;
    return anchor + Vec2{std::cos(angle), std::sin(angle)} * len;
}

const char *snapKindName(SnapKind kind)
{
    switch (kind) {
    case SnapKind::Endpoint: return "end";
    case SnapKind::Midpoint: return "midpoint";
    case SnapKind::OnWall: return "on wall";
    case SnapKind::Face: return "wall face";
    case SnapKind::Opening: return "opening";
    case SnapKind::Angle: return "angle";
    case SnapKind::Grid: return "grid";
    case SnapKind::Guide: return "lined up";
    case SnapKind::None: break;
    }
    return "";
}

Vec2 projectOnOrtho(Vec2 anchor, Vec2 toward, Vec2 p, double stepDegrees, double baseDegrees)
{
    const Vec2 on = snapAngle(anchor, toward, stepDegrees, baseDegrees);
    const Vec2 d = on - anchor;
    if (d.length() <= 0.0)
        return anchor;
    const Vec2 u = d.normalized();
    return anchor + u * dot(p - anchor, u);
}

std::optional<double> straightBase(const Project &project, Vec2 anchor, Vec2 raw, const SnapSettings &s,
                                   const double *preferDegrees)
{
    const Vec2 d = raw - anchor;
    const double len = d.length();
    if (len < 1.0)
        return std::nullopt;
    const double deg = std::atan2(d.y, d.x) * 180.0 / std::numbers::pi;
    // How far (degrees) the mouse's direction is from the nearest line of a square set starting at base.
    auto off = [&](double base) {
        const double r = std::fmod(deg - base, 90.0);
        const double m = r < 0 ? r + 90.0 : r;
        return std::min(m, 90.0 - m);
    };
    auto close = [&](double offDeg) {
        const double side = len * std::sin(offDeg * std::numbers::pi / 180.0);
        return offDeg <= s.straightToleranceDegrees || side <= s.tolerance;
    };
    auto norm = [](double a) {
        const double m = std::fmod(a, 90.0);
        return m < 0 ? m + 90.0 : m;
    };
    if (preferDegrees && close(off(*preferDegrees)))
        return norm(*preferDegrees);
    // Square first; the angles of the walls already drawn (and square to them) too.
    std::optional<double> best;
    double bestOff = 1e9;
    auto consider = [&](double base, double bias) {
        const double o = off(base) - bias;
        if (o < bestOff && close(off(base))) {
            bestOff = o;
            best = norm(base);
        }
    };
    consider(0.0, 0.5);  // square wins a near tie
    for (const Wall &w : project.walls()) {
        if (!project.onActiveLevel(w) || w.curve || w.length() < units::inches(12) ||
            std::find(s.ignoreWalls.begin(), s.ignoreWalls.end(), w.id) != s.ignoreWalls.end())
            continue;
        const Vec2 v = w.end - w.start;
        consider(std::atan2(v.y, v.x) * 180.0 / std::numbers::pi, 0.0);
    }
    return best;
}

std::vector<Vec2> wallFaceCorners(const Project &project, Id level)
{
    struct Box {
        Vec2 a, b, n;  // ends (stretched over joints) and unit left normal
        double half;
    };
    std::vector<const Wall *> walls;
    for (const Wall &w : project.walls())
        if (w.level == level && w.length() >= 1)
            walls.push_back(&w);
    auto joined = [&](const Wall *w, Vec2 at) {
        return std::any_of(walls.begin(), walls.end(), [&](const Wall *o) {
            return o != w && distance(closestPointOnSegment(at, o->start, o->end), at) < 1.0;
        });
    };
    std::vector<Box> boxes;
    for (const Wall *w : walls) {
        const Vec2 d = (w->end - w->start).normalized();
        const double h = w->thickness / 2;
        boxes.push_back({w->start - d * (joined(w, w->start) ? h : 0.0), w->end + d * (joined(w, w->end) ? h : 0.0),
                         d.perpendicular(), h});
    }
    auto inside = [&](Vec2 p) {
        for (const Box &b : boxes) {
            const Vec2 d = (b.b - b.a).normalized();
            const double t = dot(p - b.a, d), s = dot(p - b.a, b.n);
            if (t > 0 && t < distance(b.a, b.b) && std::abs(s) < b.half)
                return true;
        }
        return false;
    };
    // Candidates: box corners, and where faces of walls meeting at a joint cross.
    std::vector<Vec2> cand;
    for (const Box &b : boxes)
        for (double s : {-b.half, b.half}) {
            cand.push_back(b.a + b.n * s);
            cand.push_back(b.b + b.n * s);
        }
    for (size_t i = 0; i < boxes.size(); ++i)
        for (size_t j = i + 1; j < boxes.size(); ++j) {
            const Box &p = boxes[i], &q = boxes[j];
            const Vec2 u = (p.b - p.a).normalized(), v = (q.b - q.a).normalized();
            const double den = u.x * v.y - u.y * v.x;
            if (std::abs(den) < 1e-6)
                continue;
            for (double s1 : {-p.half, p.half})
                for (double s2 : {-q.half, q.half}) {
                    const Vec2 a = p.a + p.n * s1, c = q.a + q.n * s2, w = c - a;
                    const double t = (w.x * v.y - w.y * v.x) / den;
                    const Vec2 x = a + u * t;
                    // Only near both walls.
                    const double reach = p.half + q.half + 2.0;
                    if (distance(closestPointOnSegment(x, p.a, p.b), x) < reach && distance(closestPointOnSegment(x, q.a, q.b), x) < reach)
                        cand.push_back(x);
                }
        }
    // Keep the points where the outline of the walls turns: one or three of
    // the four spots around it inside the walls.
    std::vector<Vec2> out;
    for (Vec2 c : cand) {
        int in = 0;
        for (Vec2 o : {Vec2{2, 2}, Vec2{-2, 2}, Vec2{-2, -2}, Vec2{2, -2}})
            in += inside(c + o);
        // Diagonal neighbours both in or both out on a straight face; check the axis-free case too.
        if (in != 1 && in != 3)
            continue;
        if (std::none_of(out.begin(), out.end(), [&](Vec2 o) { return distance(o, c) < 1.0; }))
            out.push_back(c);
    }
    return out;
}

namespace {
SnapResult snapPointFree(const Project &project, Vec2 raw, const SnapSettings &s, const Vec2 *anchor)
{
    if (s.faceCorners) {
        double best = s.tolerance;
        std::optional<Vec2> hit;
        for (Vec2 c : wallFaceCorners(project, project.activeLevel()))
            if (distance(raw, c) <= best) {
                best = distance(raw, c);
                hit = c;
            }
        if (hit)
            return {*hit, SnapKind::Endpoint};
    }
    // Snap to walls on this floor, and to wall ends on the floor below so
    // upper walls can be stacked on lower ones.
    const Level *below = project.levelBelow(project.activeLevel());
    auto ignored = [&](const Wall &w) {
        return !project.onActiveLevel(w) ||
               std::find(s.ignoreWalls.begin(), s.ignoreWalls.end(), w.id) != s.ignoreWalls.end();
    };
    auto usableEnd = [&](const Wall &w) { return !ignored(w) || (below && w.level == below->id); };
    // Drawing from an anchor with angle lock: the line keeps its angle and stops
    // where it meets a wall, rather than bending to the nearest point on it.
    const bool locked = anchor && s.angles;
    const Vec2 lockedPoint = locked ? snapAngle(*anchor, raw, s.angleStepDegrees, s.angleBaseDegrees) : raw;
    auto aligned = [&](Vec2 e) {
        if (!locked)
            return true;
        const Vec2 d = e - *anchor;
        if (d.length() < 1)
            return false;
        const Vec2 on = snapAngle(*anchor, e, s.angleStepDegrees, s.angleBaseDegrees);
        return distance(on, e) <= std::max(1.0, d.length() * 0.0035);  // within about 0.2 degrees
    };
    std::optional<Vec2> offAngleEnd;
    if (s.endpoints) {
        double best = s.tolerance;
        std::optional<Vec2> hit;
        for (const Wall &w : project.allWalls()) {
            if (!usableEnd(w))
                continue;
            for (Vec2 e : {w.start, w.end}) {
                const double d = distance(raw, e);
                if (d <= best) {
                    best = d;
                    hit = e;
                }
            }
        }
        if (hit && aligned(*hit))
            return {*hit, SnapKind::Endpoint};
        offAngleEnd = hit;
    }
    // Wall middles and door and window edges and centres: points like wall ends, a little weaker.
    if (s.midpoints || s.openings) {
        double best = s.tolerance * 0.8;
        std::optional<SnapResult> hit;
        auto consider = [&](Vec2 c, SnapKind kind) {
            const double d = distance(raw, c);
            if (d <= best && aligned(c)) {
                best = d;
                hit = SnapResult{c, kind};
            }
        };
        for (const Wall &w : project.allWalls()) {
            if (ignored(w) || w.length() < 1)
                continue;
            if (s.midpoints)
                consider((w.start + w.end) * 0.5, SnapKind::Midpoint);
        }
        if (s.openings)
            for (const Opening &o : project.openings()) {
                const Wall *w = project.wall(o.wallId);
                if (!w || ignored(*w) || w->length() < 1)
                    continue;
                const Vec2 d = (w->end - w->start).normalized();
                for (double along : {o.offset - o.width / 2, o.offset, o.offset + o.width / 2})
                    consider(w->start + d * along, SnapKind::Opening);
            }
        if (hit && !offAngleEnd)
            return *hit;
    }

    if (s.onWall && locked && distance(lockedPoint, *anchor) > 1) {
        const Vec2 u = (lockedPoint - *anchor).normalized();
        double best = s.tolerance;
        std::optional<Vec2> hit;
        for (const Wall &w : project.allWalls()) {
            if (ignored(w))
                continue;
            const Vec2 v = w.end - w.start;
            const double denom = u.x * v.y - u.y * v.x;
            if (std::abs(denom) < 1e-9)
                continue;  // parallel
            const Vec2 q = w.start - *anchor;
            const double t = (q.x * v.y - q.y * v.x) / denom;
            const double sw = (q.x * u.y - q.y * u.x) / denom;
            if (t <= 1 || sw < -1e-6 || sw > 1 + 1e-6)
                continue;
            const Vec2 c = *anchor + u * t;
            const double d = distance(raw, c);
            if (d <= best) {
                best = d;
                hit = c;
            }
        }
        if (hit)
            return {*hit, SnapKind::OnWall};
    }
    if (offAngleEnd)
        return {*offAngleEnd, SnapKind::Endpoint};

    auto centreLine = [&]() -> std::optional<SnapResult> {
        if (!s.onWall)
            return std::nullopt;
        double best = s.tolerance;
        std::optional<Vec2> hit;
        for (const Wall &w : project.allWalls()) {
            if (ignored(w))
                continue;
            const Vec2 c = closestPointOnSegment(raw, w.start, w.end);
            const double d = distance(raw, c);
            if (d <= best) {
                best = d;
                hit = c;
            }
        }
        if (hit)
            return SnapResult{*hit, SnapKind::OnWall};
        return std::nullopt;
    };
    auto faces = [&]() -> std::optional<SnapResult> {
        if (!s.wallFaces)
            return std::nullopt;
        // Face corners, then anywhere along a face.
        double best = s.tolerance;
        std::optional<SnapResult> hit;
        for (Vec2 c : wallFaceCorners(project, project.activeLevel()))
            if (const double d = distance(raw, c); d <= best && aligned(c)) {
                best = d;
                hit = SnapResult{c, SnapKind::Face};
            }
        if (hit)
            return hit;
        best = s.tolerance;
        for (const Wall &w : project.walls()) {
            if (ignored(w) || w.length() < 1)
                continue;
            const Vec2 n = (w.end - w.start).normalized().perpendicular();
            for (double side : {-0.5, 0.5}) {
                const Vec2 a = w.start + n * (w.thickness * side), b = w.end + n * (w.thickness * side);
                const Vec2 c = closestPointOnSegment(raw, a, b);
                if (const double d = distance(raw, c); d <= best) {
                    best = d;
                    hit = SnapResult{c, SnapKind::Face};
                }
            }
        }
        return hit;
    };
    // Walls join on their centre lines, so the wall tools try those first;
    // everything else (rooms, dimensions, moves) goes to the faces first.
    if (s.preferCentreLine) {
        if (auto r = centreLine())
            return *r;
        if (auto r = faces())
            return *r;
    } else {
        if (auto r = faces())
            return *r;
        if (auto r = centreLine())
            return *r;
    }

    if (anchor && s.angles) {
        // Ortho measures along its line (the mouse's shadow on it), as in CAD;
        // the angle snap keeps the mouse's distance from the anchor.
        Vec2 p = s.ortho ? projectOnOrtho(*anchor, raw, raw, s.angleStepDegrees, s.angleBaseDegrees) : snapAngle(*anchor, raw, s.angleStepDegrees, s.angleBaseDegrees);
        if (s.grid) {
            // Round the length to the grid so dimensions come out clean.
            const Vec2 d = p - *anchor;
            const double len = d.length();
            if (len > 0.0) {
                const double snappedLen = std::round(len / s.gridSpacing) * s.gridSpacing;
                p = *anchor + d.normalized() * snappedLen;
            }
        }
        return {p, SnapKind::Angle};
    }

    if (s.grid)
        return {snapToGrid(raw, s.gridSpacing), SnapKind::Grid};

    return {raw, SnapKind::None};
}

} // namespace

SnapResult snapPoint(const Project &project, Vec2 raw, const SnapSettings &s, const Vec2 *anchor)
{
    if (anchor && !s.ortho && s.keepStraight) {
        // Near square, or near the line of a wall already drawn: snap as usual
        // with the angle lock on that set of lines, then slide anything off the
        // line (a wall end a few inches to one side, say) onto it.
        if (const auto base = straightBase(project, *anchor, raw, s)) {
            SnapSettings locked = s;
            locked.angles = true;
            locked.angleStepDegrees = 90.0;
            locked.angleBaseDegrees = *base;
            SnapResult r = snapPointFree(project, raw, locked, anchor);
            const Vec2 on = projectOnOrtho(*anchor, raw, r.point, 90.0, *base);
            if (distance(on, r.point) > 0.5)
                r = {on, SnapKind::Angle};
            return r;
        }
    }
    if (!(s.ortho && anchor))
        return snapPointFree(project, raw, s, anchor);
    // Ortho: snap as usual with the angle lock at the ortho step, then slide
    // anything off the line (a wall end to one side, say) onto it.
    SnapSettings locked = s;
    locked.angles = true;
    locked.angleStepDegrees = s.orthoStepDegrees > 0 ? s.orthoStepDegrees : 90.0;
    locked.angleBaseDegrees = 0.0;
    SnapResult r = snapPointFree(project, raw, locked, anchor);
    if (distance(raw, *anchor) < 1e-6)
        return r;
    const Vec2 on = projectOnOrtho(*anchor, raw, r.point, locked.angleStepDegrees);
    if (distance(on, r.point) > 0.5)
        r = {on, SnapKind::Angle};
    return r;
}

std::optional<CornerGuide> cornerGuide(const Project &project, Vec2 raw, Vec2 snapped, const SnapSettings &s,
                                       const Vec2 *anchor, bool onLine, const std::vector<Vec2> &extra)
{
    if (!s.cornerGuides)
        return std::nullopt;
    std::vector<Vec2> corners = extra;
    for (const Wall &w : project.allWalls()) {
        if (!project.onActiveLevel(w) ||
            std::find(s.ignoreWalls.begin(), s.ignoreWalls.end(), w.id) != s.ignoreWalls.end())
            continue;
        corners.push_back(w.start);
        corners.push_back(w.end);
    }
    if (s.wallFaces || s.faceCorners)
        for (Vec2 c : wallFaceCorners(project, project.activeLevel()))
            corners.push_back(c);
    const double tol = s.tolerance;
    // A corner the mouse is on, or the point being drawn from, is no guide.
    auto usable = [&](Vec2 c) {
        return distance(c, snapped) > tol && (!anchor || distance(c, *anchor) > 1.0);
    };

    if (anchor && onLine && distance(snapped, *anchor) > 1.0) {
        // Along the line from the anchor: stop where it crosses a guide.
        const Vec2 u = (snapped - *anchor).normalized();
        std::optional<CornerGuide> best;
        double bestD = tol;
        for (Vec2 c : corners) {
            if (!usable(c))
                continue;
            for (int axis = 0; axis < 2; ++axis) {
                const double ua = axis == 0 ? u.x : u.y;
                if (std::abs(ua) < 0.05)
                    continue;  // the line runs along this guide
                const double t = ((axis == 0 ? c.x - anchor->x : c.y - anchor->y)) / ua;
                if (t <= 1.0)
                    continue;
                const Vec2 p = *anchor + u * t;
                const double d = distance(p, snapped);
                // Nearest wins; between equals, the nearer corner.
                if (d < bestD - 0.01 || (best && std::abs(d - bestD) <= 0.01 && distance(c, p) < distance(best->from.front(), p))) {
                    bestD = d;
                    best = CornerGuide{p, {c}};
                }
            }
        }
        return best;
    }

    // Free: a guide down the plan (same x) and one across (same y), nearest to the mouse.
    std::optional<Vec2> down, across;
    double bestX = tol, bestY = tol;
    for (Vec2 c : corners) {
        if (!usable(c))
            continue;
        const double dx = std::abs(raw.x - c.x), dy = std::abs(raw.y - c.y);
        if (dx < bestX - 0.01 || (down && std::abs(dx - bestX) <= 0.01 && distance(c, raw) < distance(*down, raw))) {
            bestX = dx;
            down = c;
        }
        if (dy < bestY - 0.01 || (across && std::abs(dy - bestY) <= 0.01 && distance(c, raw) < distance(*across, raw))) {
            bestY = dy;
            across = c;
        }
    }
    if (down && across)
        return CornerGuide{{down->x, across->y}, {*down, *across}};
    if (down)
        return CornerGuide{{down->x, snapped.y}, {*down}};
    if (across)
        return CornerGuide{{snapped.x, across->y}, {*across}};
    return std::nullopt;
}

} // namespace hewn
