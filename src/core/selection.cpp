#include "selection.h"
#include "editing.h"

#include "curvedwalls.h"

#include <optional>

#include <set>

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
    // A curved wall goes as a whole: picking one of its flat sections picks them all.
    std::unordered_set<Id> curves;
    for (const Wall &w : project.walls())
        if (w.curve && chosen.count(w.id))
            curves.insert(w.curve);
    for (const Wall &w : project.allWalls()) {
        bool take = chosen.count(w.id) > 0 || (w.curve && curves.count(w.curve));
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
        if (mirrors && w.hold != WallFace::Centre)  // the held face is now on the other hand
            w.hold = w.hold == WallFace::Left ? WallFace::Right : WallFace::Left;
        w.curveCentre = map(w.curveCentre);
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
    std::unordered_map<Id, Id> newWallId, newCurve;
    for (Wall w : sel.walls) {
        const Id fresh = project.nextId();
        newWallId[w.id] = fresh;
        w.id = fresh;
        w.start = map(w.start);
        w.end = map(w.end);
        if (w.curve) {
            // The copy is a curve of its own.
            if (!newCurve.count(w.curve))
                newCurve[w.curve] = project.nextId();
            w.curve = newCurve[w.curve];
            w.curveCentre = map(w.curveCentre);
        }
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

namespace {

struct Piece {
    Selection sel;
    Bounds box;
};

std::vector<Piece> piecesOf(const Project &p, const std::vector<Id> &ids)
{
    // Rooms first, so walls and fixtures a room brings aren't also their own pieces.
    std::vector<Id> order;
    for (Id id : ids)
        if (p.room(id))
            order.push_back(id);
    for (Id id : ids)
        if (!p.room(id))
            order.push_back(id);
    std::set<Id> taken;
    std::vector<Piece> out;
    for (Id id : order) {
        if (taken.count(id))
            continue;
        Selection s = gather(p, {id});
        auto drop = [&](auto &v) {
            v.erase(std::remove_if(v.begin(), v.end(), [&](const auto &x) { return taken.count(x.id) > 0; }), v.end());
            for (const auto &x : v)
                taken.insert(x.id);
        };
        drop(s.walls);
        drop(s.openings);
        drop(s.rooms);
        drop(s.fixtures);
        drop(s.annotations);
        drop(s.decks);
        if (s.empty())
            continue;
        out.push_back({s, bounds(s)});
    }
    return out;
}

} // namespace

int alignPieces(Project &p, const std::vector<Id> &ids, AlignEdge edge)
{
    const std::vector<Piece> pieces = piecesOf(p, ids);
    if (pieces.size() < 2)
        return 0;
    Bounds all = pieces.front().box;
    for (const Piece &pc : pieces) {
        all.min = {std::min(all.min.x, pc.box.min.x), std::min(all.min.y, pc.box.min.y)};
        all.max = {std::max(all.max.x, pc.box.max.x), std::max(all.max.y, pc.box.max.y)};
    }
    int moved = 0;
    for (const Piece &pc : pieces) {
        Vec2 d;
        switch (edge) {
        case AlignEdge::Left: d.x = all.min.x - pc.box.min.x; break;
        case AlignEdge::Right: d.x = all.max.x - pc.box.max.x; break;
        case AlignEdge::CentreX: d.x = all.center().x - pc.box.center().x; break;
        case AlignEdge::Bottom: d.y = all.min.y - pc.box.min.y; break;
        case AlignEdge::Top: d.y = all.max.y - pc.box.max.y; break;
        case AlignEdge::CentreY: d.y = all.center().y - pc.box.center().y; break;
        }
        if (std::abs(d.x) < 0.01 && std::abs(d.y) < 0.01)
            continue;
        transformInPlace(p, pc.sel, translateBy(d));
        ++moved;
    }
    return moved;
}

static int spaceOut(Project &p, const std::vector<Id> &ids, bool acrossX, std::optional<double> gap)
{
    std::vector<Piece> pieces = piecesOf(p, ids);
    if (pieces.size() < (gap ? 2u : 3u))
        return 0;
    auto lo = [&](const Bounds &b) { return acrossX ? b.min.x : b.min.y; };
    auto hi = [&](const Bounds &b) { return acrossX ? b.max.x : b.max.y; };
    std::sort(pieces.begin(), pieces.end(), [&](const Piece &a, const Piece &b) {
        return (lo(a.box) + hi(a.box)) < (lo(b.box) + hi(b.box));
    });
    double step = 0;
    if (gap)
        step = *gap;
    else {
        double sizes = 0;
        for (const Piece &pc : pieces)
            sizes += hi(pc.box) - lo(pc.box);
        step = (hi(pieces.back().box) - lo(pieces.front().box) - sizes) / double(pieces.size() - 1);
    }
    double at = hi(pieces.front().box) + step;
    int moved = 0;
    const size_t last = gap ? pieces.size() : pieces.size() - 1;
    for (size_t i = 1; i < last; ++i) {
        const double shift = at - lo(pieces[i].box);
        at += hi(pieces[i].box) - lo(pieces[i].box) + step;
        if (std::abs(shift) < 0.01)
            continue;
        transformInPlace(p, pieces[i].sel, translateBy(acrossX ? Vec2{shift, 0} : Vec2{0, shift}));
        ++moved;
    }
    return moved;
}

int distributePieces(Project &p, const std::vector<Id> &ids, bool acrossX) { return spaceOut(p, ids, acrossX, std::nullopt); }

int spacePieces(Project &p, const std::vector<Id> &ids, bool acrossX, double gap) { return spaceOut(p, ids, acrossX, gap); }

Id offsetWall(Project &p, Id wallId, double clear, bool left)
{
    const Wall *src = p.wall(wallId);
    if (!src || src->length() < 1 || clear < 0)
        return 0;
    Wall w = *src;
    const Vec2 n = (w.end - w.start).normalized().perpendicular() * (left ? 1.0 : -1.0);
    const double shift = clear + w.thickness;  // face to face, same thickness
    if (w.curve) {
        // A curved wall: a curve of its own round the same centre, nearer or further out.
        const auto arc = curveArc(p, w.curve);
        if (!arc)
            return 0;
        const double out = dot(n, ((w.start + w.end) * 0.5 - arc->centre).normalized()) >= 0 ? 1.0 : -1.0;
        Arc copy = *arc;
        copy.radius += out * shift;
        if (copy.radius < w.thickness)
            return 0;
        Wall like = w;
        like.roofRole = RoofRole::Auto;
        const auto ids = addCurvedWall(p, copy, like, w.curveSegments);
        return ids.empty() ? 0 : ids.front();
    }
    w.id = p.nextId();
    w.start = w.start + n * shift;
    w.end = w.end + n * shift;
    w.roofRole = RoofRole::Auto;
    p.addWall(w);
    return w.id;
}


bool canMatchFrom(const Project &project, Id id) { return project.wall(id) || project.opening(id); }

bool matchProperties(Project &project, Id source, Id target)
{
    if (source == target)
        return false;
    if (const Wall *from = project.wall(source)) {
        const Wall *to = project.wall(target);
        if (!to)
            return false;
        const Wall s = *from;
        Wall w = *to;
        w.kind = s.kind;
        w.height = s.height;
        w.hold = s.hold;
        if (w.curve) {
            // A curved wall's facets all change together, about their centre line.
            for (Wall f : std::vector<Wall>(project.walls().begin(), project.walls().end()))
                if (f.curve == w.curve) {
                    f.kind = s.kind;
                    f.height = s.height;
                    f.thickness = s.thickness;
                    project.replaceWall(f);
                }
            return true;
        }
        project.replaceWall(w);
        setWallThickness(project, target, s.thickness);
        return true;
    }
    if (const Opening *from = project.opening(source)) {
        const Opening *to = project.opening(target);
        if (!to || to->kind != from->kind)
            return false;
        const Opening s = *from;
        Opening o = *to;
        o.width = s.width;
        o.height = s.height;
        o.sill = s.sill;
        o.doorStyle = s.doorStyle;
        o.windowStyle = s.windowStyle;
        o.header = s.header;
        o.grids = s.grids;
        o.gridPattern = s.gridPattern;
        o.doorDesign = s.doorDesign;
        o.garageDesign = s.garageDesign;
        o.casing = s.casing;
        o.shutters = s.shutters;
        o.supplier = s.supplier;
        o.model = s.model;
        project.replaceOpening(o);
        clampOpenings(project);
        return true;
    }
    return false;
}

} // namespace hewn
