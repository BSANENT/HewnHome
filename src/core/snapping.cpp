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

Vec2 snapAngle(Vec2 anchor, Vec2 p, double stepDegrees)
{
    const Vec2 d = p - anchor;
    const double len = d.length();
    if (len <= 0.0 || stepDegrees <= 0.0)
        return p;
    const double step = stepDegrees * std::numbers::pi / 180.0;
    const double angle = std::round(std::atan2(d.y, d.x) / step) * step;
    return anchor + Vec2{std::cos(angle), std::sin(angle)} * len;
}

SnapResult snapPoint(const Project &project, Vec2 raw, const SnapSettings &s, const Vec2 *anchor)
{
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
    const Vec2 lockedPoint = locked ? snapAngle(*anchor, raw, s.angleStepDegrees) : raw;
    auto aligned = [&](Vec2 e) {
        if (!locked)
            return true;
        const Vec2 d = e - *anchor;
        if (d.length() < 1)
            return false;
        const Vec2 on = snapAngle(*anchor, e, s.angleStepDegrees);
        return distance(on, e) <= std::max(1.0, d.length() * 0.0035);  // within about 0.2 degrees
    };
    std::optional<Vec2> offAngleEnd;
    if (s.endpoints) {
        double best = s.tolerance;
        std::optional<Vec2> hit;
        for (const Wall &w : project.walls()) {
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

    if (s.onWall && locked && distance(lockedPoint, *anchor) > 1) {
        const Vec2 u = (lockedPoint - *anchor).normalized();
        double best = s.tolerance;
        std::optional<Vec2> hit;
        for (const Wall &w : project.walls()) {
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

    if (s.onWall) {
        double best = s.tolerance;
        std::optional<Vec2> hit;
        for (const Wall &w : project.walls()) {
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
            return {*hit, SnapKind::OnWall};
    }

    if (anchor && s.angles) {
        Vec2 p = snapAngle(*anchor, raw, s.angleStepDegrees);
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

} // namespace hewn
