#include "selection.h"

#include <algorithm>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace hewn {

namespace {
bool onBoundary(const Room &r, Vec2 p)
{
    return std::any_of(r.boundary.begin(), r.boundary.end(), [p](Vec2 v) { return distance(v, p) < 1.0; });
}
} // namespace

Selection gather(const Project &project, const std::vector<Id> &ids)
{
    const std::unordered_set<Id> chosen(ids.begin(), ids.end());
    Selection sel;
    for (const Room &r : project.rooms())
        if (chosen.count(r.id))
            sel.rooms.push_back(r);

    std::unordered_set<Id> wallIds;
    for (const Wall &w : project.walls()) {
        bool take = chosen.count(w.id) > 0;
        for (const Room &r : sel.rooms)
            take = take || (w.level == r.level && onBoundary(r, w.start) && onBoundary(r, w.end));
        if (take) {
            sel.walls.push_back(w);
            wallIds.insert(w.id);
        }
    }
    for (const Opening &o : project.openings())
        if (wallIds.count(o.wallId))
            sel.openings.push_back(o);
    for (const Fixture &f : project.fixtures()) {
        bool take = chosen.count(f.id) > 0;
        for (const Room &r : sel.rooms)
            take = take || (f.level == r.level && containsPoint(r.boundary, f.position));
        if (take)
            sel.fixtures.push_back(f);
    }
    for (const Annotation &a : project.annotations())
        if (chosen.count(a.id))
            sel.annotations.push_back(a);
    for (const Deck &d : project.decks())
        if (chosen.count(d.id))
            sel.decks.push_back(d);
    return sel;
}

Bounds bounds(const Selection &sel)
{
    const double inf = std::numeric_limits<double>::infinity();
    Bounds b{{inf, inf}, {-inf, -inf}};
    auto add = [&b](Vec2 p) {
        b.min = {std::min(b.min.x, p.x), std::min(b.min.y, p.y)};
        b.max = {std::max(b.max.x, p.x), std::max(b.max.y, p.y)};
    };
    for (const Wall &w : sel.walls) {
        add(w.start);
        add(w.end);
    }
    for (const Room &r : sel.rooms)
        for (Vec2 v : r.boundary)
            add(v);
    for (const Fixture &f : sel.fixtures)
        for (Vec2 v : f.outline())
            add(v);
    for (const Annotation &a : sel.annotations) {
        add(a.start);
        add(a.end);
    }
    for (const Deck &d : sel.decks)
        for (Vec2 v : d.boundary)
            add(v);
    if (sel.empty())
        return {};
    return b;
}

void transformInPlace(Project &project, const Selection &sel, const PointMap &map, bool mirrors)
{
    for (Wall w : sel.walls) {
        w.start = map(w.start);
        w.end = map(w.end);
        project.replaceWall(w);
    }
    for (Room r : sel.rooms) {
        for (Vec2 &v : r.boundary)
            v = map(v);
        project.replaceRoom(r);
    }
    for (Fixture f : sel.fixtures) {
        const Vec2 front = map(f.position + f.facing);
        f.position = map(f.position);
        f.facing = (front - f.position).normalized();
        project.replaceFixture(f);
    }
    for (Annotation a : sel.annotations) {
        a.start = map(a.start);
        a.end = map(a.end);
        if (mirrors)
            a.offset = -a.offset;  // stays on the same side of the line
        project.replaceAnnotation(a);
    }
    for (Deck d : sel.decks) {
        for (Vec2 &v : d.boundary)
            v = map(v);
        project.replaceDeck(d);
    }
    if (mirrors) {
        // A reflection turns a wall's left side into its right side.
        for (Opening o : sel.openings) {
            o.swingFlipped = !o.swingFlipped;
            project.replaceOpening(o);
        }
    }
}

std::vector<Id> insertCopy(Project &project, const Selection &sel, const PointMap &map)
{
    std::vector<Id> added;
    std::unordered_map<Id, Id> newWallId;
    for (Wall w : sel.walls) {
        const Id fresh = project.nextId();
        newWallId[w.id] = fresh;
        w.id = fresh;
        w.start = map(w.start);
        w.end = map(w.end);
        project.addWall(w);
        added.push_back(fresh);
    }
    for (Opening o : sel.openings) {
        o.id = project.nextId();
        o.wallId = newWallId.at(o.wallId);
        project.addOpening(o);
        added.push_back(o.id);
    }
    for (Room r : sel.rooms) {
        r.id = project.nextId();
        for (Vec2 &v : r.boundary)
            v = map(v);
        project.addRoom(r);
        added.push_back(r.id);
    }
    for (Fixture f : sel.fixtures) {
        f.id = project.nextId();
        const Vec2 front = map(f.position + f.facing);
        f.position = map(f.position);
        f.facing = (front - f.position).normalized();
        project.addFixture(f);
        added.push_back(f.id);
    }
    for (Annotation a : sel.annotations) {
        a.id = project.nextId();
        a.start = map(a.start);
        a.end = map(a.end);
        project.addAnnotation(a);
        added.push_back(a.id);
    }
    for (Deck d : sel.decks) {
        d.id = project.nextId();
        for (Vec2 &v : d.boundary)
            v = map(v);
        project.addDeck(d);
        added.push_back(d.id);
    }
    return added;
}

PointMap translateBy(Vec2 delta)
{
    return [delta](Vec2 p) { return p + delta; };
}

PointMap mirrorLeftRight(double cx)
{
    return [cx](Vec2 p) { return Vec2{2 * cx - p.x, p.y}; };
}

PointMap mirrorTopBottom(double cy)
{
    return [cy](Vec2 p) { return Vec2{p.x, 2 * cy - p.y}; };
}

PointMap rotateQuarter(Vec2 c, bool clockwise)
{
    // Model space is y-up, so clockwise is (x, y) -> (y, -x).
    return [c, clockwise](Vec2 p) {
        const Vec2 d = p - c;
        return clockwise ? c + Vec2{d.y, -d.x} : c + Vec2{-d.y, d.x};
    };
}

} // namespace hewn
