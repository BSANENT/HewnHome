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
        if (hit)
            return {*hit, SnapKind::Endpoint};
    }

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
