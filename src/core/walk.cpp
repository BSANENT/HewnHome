#include "walk.h"

#include "roof.h"
#include "stairs.h"

#include <algorithm>
#include <cmath>

namespace hewn {

WalkPose walkStart(const Project &p)
{
    WalkPose pose;
    if (p.levels().empty())
        return pose;
    const Id ground = p.levels().front().id;
    pose.level = ground;
    const Polygon outline = exteriorOutline(p, ground);
    // The front door: an outside, people-size door on the first floor, the one nearest the street (lowest y).
    const Opening *best = nullptr;
    Vec2 bestMid, bestOut;
    for (const Opening &o : p.openings()) {
        if (o.kind != OpeningKind::Door || o.doorStyle == DoorStyle::Garage || openingBottom(o) > 0 || o.phase == Phase::Demolish)
            continue;
        const Wall *w = p.wall(o.wallId);
        if (!w || w->phase == Phase::Demolish || w->level != ground || w->kind != WallKind::Exterior)
            continue;
        const Vec2 dir = (w->end - w->start).normalized();
        const Vec2 mid = w->start + dir * o.offset;
        Vec2 out = dir.perpendicular();
        if (outline.size() >= 3 && containsPoint(outline, mid + out * w->thickness))
            out = out * -1.0;
        if (!best || mid.y < bestMid.y) {
            best = &o;
            bestMid = mid;
            bestOut = out;
        }
    }
    if (best) {
        pose.position = bestMid + bestOut * 2500.0;
        pose.facing = bestOut * -1.0;
        return pose;
    }
    const Room *biggest = nullptr;
    for (const Room &r : p.rooms())
        if (r.level == ground && (!biggest || r.area() > biggest->area()))
            biggest = &r;
    if (biggest)
        pose.position = centroid(biggest->boundary);
    return pose;
}

bool walkBlocked(const Project &p, Id level, Vec2 at, double radius)
{
    for (const Wall &w : p.walls()) {
        if (w.level != level || w.phase == Phase::Demolish)
            continue;
        const double len = w.length();
        if (len < 1.0)
            continue;
        const Vec2 dir = (w.end - w.start) * (1.0 / len);
        const double along = dot(at - w.start, dir);
        const double across = std::abs(dot(at - w.start, dir.perpendicular()));
        // Distance to the wall as a box: along its length past either end, and across its thickness.
        const double outside = std::max({-along, along - len, 0.0});
        const double gap = std::hypot(outside, std::max(0.0, across - w.thickness / 2));
        if (gap >= radius)
            continue;
        // A doorway lets you through if you are within its width.
        bool doorway = false;
        for (const Opening &o : p.openings())
            if (o.wallId == w.id && o.kind == OpeningKind::Door && openingBottom(o) <= 0 && o.phase != Phase::Demolish && std::abs(along - o.offset) < o.width / 2 - radius * 0.4) {
                doorway = true;
                break;
            }
        if (!doorway)
            return true;
    }
    // The guard rail round a stair's hole in this floor.
    for (const StairOpening &o : floorOpenings(p, level))
        for (const Segment &g : o.guards)
            if (distance(at, closestPointOnSegment(at, g.a, g.b)) < radius * 0.6)
                return true;
    return false;
}

double walkStairHeight(const Project &p, Id level, Vec2 at, double *rise, double *riser)
{
    double best = 0;
    bool on = false;
    for (const Stair &s : p.stairs()) {
        if (s.level != level)
            continue;
        const StairLayout layout = layoutStair(p, s);
        for (const StairStep &step : layout.steps)
            if (step.top > best && step.footprint.size() >= 3 && containsPoint(step.footprint, at)) {
                best = step.top;
                on = true;
                if (rise)
                    *rise = layout.rise;
                if (riser)
                    *riser = layout.riser;
            }
    }
    return on ? best : 0.0;
}

bool walkOverStairHole(const Project &p, Id level, Vec2 at)
{
    for (const StairOpening &o : floorOpenings(p, level))
        for (const Polygon &piece : o.pieces)
            if (piece.size() >= 3 && containsPoint(piece, at))
                return true;
    return false;
}

Vec2 walkMove(const Project &p, Id &level, Vec2 from, Vec2 to, double radius)
{
    // Near the top of a stair, the next step may be onto the floor above: try it there.
    double rise = 0, riser = 0;
    const double h = walkStairHeight(p, level, from, &rise, &riser);
    if (h > 0 && h >= rise - 1.5 * riser)
        if (const Level *above = levelAbove(p, level)) {
            // Up here you are among the upper floor's walls and the guard round the hole.
            const Vec2 up = walkStep(p, above->id, from, to, radius);
            if (walkStairHeight(p, level, up) > 0)
                return up;  // still on the stair
            if (!walkOverStairHole(p, above->id, up)) {
                level = above->id;
                return up;
            }
        }
    const Vec2 next = walkStep(p, level, from, to, radius);
    // Stepping into a hole in the floor puts you on the stair coming up through it.
    if (walkOverStairHole(p, level, next))
        if (const Level *below = p.levelBelow(level))
            if (walkStairHeight(p, below->id, next) > 0)
                level = below->id;
    return next;
}

Vec2 walkLanding(const Project &p, Id level, Vec2 near)
{
    const Room *best = nullptr;
    double bestDistance = 0;
    for (const Room &r : p.rooms()) {
        if (r.level != level || r.boundary.size() < 3)
            continue;
        if (containsPoint(r.boundary, near) && !walkBlocked(p, level, near) && !walkOverStairHole(p, level, near))
            return near;
        const double d = distance(centroid(r.boundary), near);
        if (!best || d < bestDistance)
            best = &r, bestDistance = d;
    }
    return best ? centroid(best->boundary) : near;
}

Vec2 walkStep(const Project &p, Id level, Vec2 from, Vec2 to, double radius)
{
    // Small sub-steps so a quick move can't hop over a wall.
    const double dist = distance(from, to);
    const int steps = std::max(1, int(std::ceil(dist / (radius * 0.5))));
    Vec2 at = from;
    const Vec2 d = (to - from) * (1.0 / steps);
    for (int i = 0; i < steps; ++i) {
        const Vec2 next = at + d;
        if (!walkBlocked(p, level, next, radius)) {
            at = next;
            continue;
        }
        // Slide along whichever way is free.
        const Vec2 sx = at + Vec2{d.x, 0}, sy = at + Vec2{0, d.y};
        if (std::abs(d.x) > 1e-9 && !walkBlocked(p, level, sx, radius))
            at = sx;
        else if (std::abs(d.y) > 1e-9 && !walkBlocked(p, level, sy, radius))
            at = sy;
        else
            break;
    }
    return at;
}

} // namespace hewn
