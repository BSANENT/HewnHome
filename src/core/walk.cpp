#include "walk.h"

#include "roof.h"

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
    return false;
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
