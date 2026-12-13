#include "floorcopy.h"

#include "finishes.h"
#include "roof.h"

#include <map>

namespace hewn {

namespace {

bool upstairsRoom(const Room &r)
{
    const RoomType t = roomTypeOf(r);
    return t != RoomType::Garage && t != RoomType::Porch;
}

// Doors and garage doors stay downstairs; cased openings and the like in
// interior walls come up with the wall.
bool copiesOpening(const Opening &o, const Wall &w, const CopyFloorOptions &opt)
{
    if (o.phase == Phase::Demolish)
        return false;
    if (o.kind == OpeningKind::Window)
        return w.kind == WallKind::Exterior ? opt.windows : opt.interiorWalls;
    return w.kind == WallKind::Interior && opt.doors && o.doorStyle != DoorStyle::Garage;
}

bool copiesWall(const Wall &w, Id from, const CopyFloorOptions &opt)
{
    if (w.level != from || w.phase == Phase::Demolish || w.kneeWall)
        return false;
    return w.kind == WallKind::Exterior ? opt.exteriorWalls : opt.interiorWalls;
}

bool copiesFixture(const Project &p, const Fixture &f, Id from, const CopyFloorOptions &opt)
{
    if (!opt.fixtures || f.level != from || f.phase == Phase::Demolish || isFurniture(f.kind) || isElectrical(f.kind))
        return false;
    if (f.kind == FixtureKind::WaterHeater)
        return false;
    for (const Room &r : p.rooms())
        if (r.level == from && upstairsRoom(r) && containsPoint(r.boundary, f.position))
            return true;
    return false;
}

} // namespace

CopyFloorSummary copyFloorSummary(const Project &p, Id from, const CopyFloorOptions &opt)
{
    CopyFloorSummary s;
    for (const Wall &w : p.walls())
        if (copiesWall(w, from, opt))
            ++(w.kind == WallKind::Exterior ? s.exteriorWalls : s.interiorWalls);
    for (const Opening &o : p.openings())
        if (const Wall *w = p.wall(o.wallId); w && copiesWall(*w, from, opt) && copiesOpening(o, *w, opt))
            ++(o.kind == OpeningKind::Window ? s.windows : s.doors);
    if (opt.rooms)
        for (const Room &r : p.rooms())
            s.rooms += r.level == from && r.phase != Phase::Demolish && upstairsRoom(r) ? 1 : 0;
    else if (opt.outlineRoom && opt.exteriorWalls && exteriorOutline(p, from).size() >= 3)
        s.rooms = 1;
    for (const Fixture &f : p.fixtures())
        s.fixtures += copiesFixture(p, f, from, opt) ? 1 : 0;
    return s;
}

Id copyFloorUp(Project &p, Id from, const CopyFloorOptions &opt)
{
    if (!p.level(from))
        return 0;
    const Polygon outline = opt.exteriorWalls ? exteriorOutline(p, from) : Polygon{};
    const Project before = p;  // read from a stable copy while adding
    const Id id = p.addLevelAbove();
    std::map<Id, Id> wallIds, curveIds;  // a copied curved wall gets a curve of its own
    for (const Wall &src : before.walls()) {
        if (!copiesWall(src, from, opt))
            continue;
        Wall w = src;
        w.id = p.nextId();
        w.level = id;
        w.height = p.defaults.wallHeight;
        w.phase = Phase::New;
        w.hideDimension = false;
        if (w.curve) {
            auto [it, fresh] = curveIds.try_emplace(w.curve, 0);
            if (fresh)
                it->second = p.nextId();
            w.curve = it->second;
        }
        wallIds[src.id] = w.id;
        p.addWall(w);
    }
    for (const Opening &src : before.openings()) {
        const auto it = wallIds.find(src.wallId);
        const Wall *w = before.wall(src.wallId);
        if (it == wallIds.end() || !w || !copiesOpening(src, *w, opt))
            continue;
        Opening o = src;
        o.id = p.nextId();
        o.wallId = it->second;
        o.phase = Phase::New;
        p.addOpening(o);
    }
    if (opt.rooms) {
        for (const Room &src : before.rooms()) {
            if (src.level != from || src.phase == Phase::Demolish || !upstairsRoom(src))
                continue;
            Room r = src;
            r.id = p.nextId();
            r.level = id;
            r.phase = Phase::New;
            r.plateHeight = 0;
            r.floorKind = RoomFloor::Auto;
            r.stepDown = -1;
            p.addRoom(r);
        }
    } else if (opt.outlineRoom && outline.size() >= 3) {
        // One room over the whole floor: interior walls drawn across it split it up.
        Room r = p.makeRoom(outline, QStringLiteral("Open area"));
        r.level = id;
        p.addRoom(r);
    }
    for (const Fixture &src : before.fixtures()) {
        if (!copiesFixture(before, src, from, opt))
            continue;
        Fixture f = src;
        f.id = p.nextId();
        f.level = id;
        f.phase = Phase::New;
        f.switchedBy = 0;
        p.addFixture(f);
    }
    return id;
}

} // namespace hewn
