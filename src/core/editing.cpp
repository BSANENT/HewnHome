#include "editing.h"

#include "stairs.h"

#include <algorithm>
#include <cmath>

namespace hewn {

namespace {
constexpr double kSame = 1.0;  // 1 mm: points this close are the same corner
}

Hit hitTest(const Project &project, Vec2 p, double tolerance)
{
    for (const Wall &w : project.walls()) {
        if (!project.isLayerVisible(w.layer) || !project.onActiveLevel(w))
            continue;
        for (Vec2 e : {w.start, w.end})
            if (distance(p, e) <= tolerance + w.thickness / 2)
                return {HitKind::Corner, w.id, e};
    }
    for (const Opening &o : project.openings()) {
        const Wall *w = project.wall(o.wallId);
        if (!w || !project.isLayerVisible(o.layer) || !project.onActiveLevel(*w))
            continue;
        const Vec2 dir = (w->end - w->start).normalized();
        const double along = dot(p - w->start, dir);
        const double across = std::abs(dot(p - w->start, dir.perpendicular()));
        if (std::abs(along - o.offset) <= o.width / 2 && across <= w->thickness / 2 + tolerance)
            return {HitKind::Opening, o.id, {}};
    }
    if (project.isLayerVisible(project.fixtureLayer()))
        for (auto it = project.fixtures().rbegin(); it != project.fixtures().rend(); ++it)  // topmost first
            if (it->level == project.activeLevel() && containsPoint(it->outline(), p))
                return {HitKind::Fixture, it->id, {}};
    if (project.isLayerVisible(project.stairLayer()))
        for (const Stair &s : project.stairs()) {
            if (s.level != project.activeLevel())
                continue;
            for (const StairStep &step : layoutStair(project, s).steps)
                if (containsPoint(step.footprint, p))
                    return {HitKind::Stair, s.id, {}};
        }
    for (const Wall &w : project.walls()) {
        if (!project.isLayerVisible(w.layer) || !project.onActiveLevel(w))
            continue;
        if (distance(p, closestPointOnSegment(p, w.start, w.end)) <= w.thickness / 2 + tolerance)
            return {HitKind::Wall, w.id, {}};
    }
    return {};
}

std::vector<WallEnd> wallEndsAt(const Project &project, Vec2 p, double tolerance)
{
    std::vector<WallEnd> ends;
    for (const Wall &w : project.walls()) {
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
    for (const WallEnd &e : wallEndsAt(project, from, kSame)) {
        Wall w = *project.wall(e.wall);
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
}

void pushWall(Project &project, Id wallId, double dist)
{
    const Wall *w = project.wall(wallId);
    if (!w)
        return;
    const Vec2 shift = (w->end - w->start).normalized().perpendicular() * dist;
    const Vec2 a = w->start, b = w->end;
    moveCorner(project, a, a + shift);
    moveCorner(project, b, b + shift);
}

void setWallLength(Project &project, Id wallId, double length)
{
    const Wall *w = project.wall(wallId);
    if (!w || length <= 0.0)
        return;
    const Vec2 dir = (w->end - w->start).normalized();
    const double delta = length - w->length();
    const Vec2 end = w->end;

    std::vector<WallEnd> joined;
    for (const WallEnd &e : wallEndsAt(project, end, kSame))
        if (e.wall != wallId)
            joined.push_back(e);

    if (joined.size() == 1) {
        const Wall *other = project.wall(joined.front().wall);
        const Vec2 n = (other->end - other->start).normalized().perpendicular();
        const double along = dot(n, dir);
        if (std::abs(along) > 0.999) {  // square corner
            pushWall(project, other->id, delta / along);
            return;
        }
    }
    moveCorner(project, end, w->start + dir * length);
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

} // namespace hewn
