#include "mesh.h"

#include "decks.h"
#include "finishes.h"
#include "foundation.h"
#include "roof.h"
#include "stairs.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace hewn {

Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

Vec3 normalize(Vec3 v)
{
    const double len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return len > 0 ? v * (1.0 / len) : v;
}

namespace {

void addQuad(Mesh &m, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Surface s)
{
    const Vec3 n = normalize(cross(b - a, c - a));
    m.triangles.push_back({{a, b, c}, n, s});
    m.triangles.push_back({{a, c, d}, n, s});
}

// A box along a wall: from `along0` to `along1` on the centre line, between
// heights z0 and z1, `half` thick each side.
void addWallBox(Mesh &m, Vec2 origin, Vec2 dir, double half, double along0, double along1, double z0, double z1,
                Surface s = Surface::Wall)
{
    if (along1 - along0 < 0.5 || z1 - z0 < 0.5)
        return;
    const Vec2 n = dir.perpendicular() * half;
    auto at = [&](double t, double side, double z) {
        const Vec2 p = origin + dir * t + n * side;
        return Vec3{p.x, p.y, z};
    };
    // Corners: L = left face (+n), R = right face (-n); 0/1 = along0/along1.
    const Vec3 L0b = at(along0, 1, z0), L1b = at(along1, 1, z0), L1t = at(along1, 1, z1), L0t = at(along0, 1, z1);
    const Vec3 R0b = at(along0, -1, z0), R1b = at(along1, -1, z0), R1t = at(along1, -1, z1), R0t = at(along0, -1, z1);
    addQuad(m, R0b, R1b, R1t, R0t, s);  // right face
    addQuad(m, L1b, L0b, L0t, L1t, s);  // left face
    addQuad(m, R0t, R1t, L1t, L0t, s);  // top
    addQuad(m, L0b, L1b, R1b, R0b, s);  // bottom
    addQuad(m, L0b, R0b, R0t, L0t, s);  // start end
    addQuad(m, R1b, L1b, L1t, R1t, s);  // far end
}

bool joinedAt(const Project &p, const Wall &w, Vec2 pt)
{
    return std::any_of(p.walls().begin(), p.walls().end(), [&](const Wall &o) {
        return o.id != w.id && o.level == w.level && (distance(o.start, pt) < 1.0 || distance(o.end, pt) < 1.0);
    });
}

double cross2(Vec2 a, Vec2 b, Vec2 c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }

bool insideTriangle(Vec2 p, Vec2 a, Vec2 b, Vec2 c)
{
    const double d1 = cross2(a, b, p), d2 = cross2(b, c, p), d3 = cross2(c, a, p);
    return d1 >= 0 && d2 >= 0 && d3 >= 0;
}

} // namespace

std::vector<std::array<int, 3>> triangulate(const Polygon &poly)
{
    std::vector<std::array<int, 3>> out;
    const int n = int(poly.size());
    if (n < 3)
        return out;
    std::vector<int> idx(n);
    for (int i = 0; i < n; ++i)
        idx[i] = i;
    if (signedArea(poly) < 0)
        std::reverse(idx.begin(), idx.end());  // work counter-clockwise

    int guard = 0;
    while (idx.size() > 3 && guard++ < 10000) {
        bool clipped = false;
        const int m = int(idx.size());
        for (int i = 0; i < m; ++i) {
            const int ia = idx[(i + m - 1) % m], ib = idx[i], ic = idx[(i + 1) % m];
            const Vec2 a = poly[ia], b = poly[ib], c = poly[ic];
            if (cross2(a, b, c) <= 1e-9)
                continue;  // reflex or flat corner
            bool contains = false;
            for (int j : idx)
                if (j != ia && j != ib && j != ic && insideTriangle(poly[j], a, b, c)) {
                    contains = true;
                    break;
                }
            if (contains)
                continue;
            out.push_back({ia, ib, ic});
            idx.erase(idx.begin() + i);
            clipped = true;
            break;
        }
        if (!clipped)
            break;  // not a simple polygon; return what we have
    }
    if (idx.size() == 3)
        out.push_back({idx[0], idx[1], idx[2]});
    return out;
}

Mesh buildMesh(const Project &p, Id upToLevel)
{
    if (p.hasDemolition())
        return buildMesh(asBuilt(p), upToLevel);
    const Level *cap = upToLevel ? p.level(upToLevel) : nullptr;
    auto shown = [&](Id levelId) {
        const Level *l = p.level(levelId);
        return !cap || !l || l->elevation <= cap->elevation;
    };
    Mesh mesh;
    const Id foundation = foundationLevel(p);
    std::map<Id, Polygon> outlines;  // outside outline of each floor, for which side of a wall is outside
    if (p.isLayerVisible(p.wallLayer())) {
        for (const Wall &w : p.walls()) {
            const double len = w.length();
            if (len < 1.0 || !shown(w.level))
                continue;
            const Vec2 dir = (w.end - w.start).normalized();
            const double half = w.thickness / 2;
            const Level *lvl = p.level(w.level);
            double base = lvl ? lvl->elevation : 0.0;
            // A wall beside a garage or porch slab comes down to that slab.
            double drop = 0.0;
            bool houseBeyond = false;  // the other side is the house floor, not outside
            if (w.level == foundation) {
                const Vec2 mid = (w.start + w.end) * 0.5, side = dir.perpendicular() * (half + 200.0);
                for (double sgn : {1.0, -1.0}) {
                    const Vec2 at = mid + side * sgn;
                    double here = 0.0;
                    for (const Room &r : p.rooms())
                        if (r.level == w.level && containsPoint(r.boundary, at))
                            here = std::max(here, roomStepDown(p, r));
                    if (here > drop) {
                        drop = here;
                        const Vec2 other = mid - side * sgn;
                        auto outline = outlines.find(w.level);
                        if (outline == outlines.end())
                            outline = outlines.emplace(w.level, exteriorOutline(p, w.level)).first;
                        houseBeyond = outline->second.size() >= 3 && containsPoint(outline->second, other);
                    }
                }
            }
            base -= drop;
            // An outside wall under a shown storey runs up through the floor structure
            // (the rim joist), so the house has no gap between floors.
            double height = w.height + drop;
            if (lvl && w.kind == WallKind::Exterior) {
                const auto above = std::find_if(p.levels().begin(), p.levels().end(),
                                                [&](const Level &l) { return l.elevation > lvl->elevation; });
                if (above != p.levels().end() && shown(above->id))
                    height = std::max(height, above->elevation - lvl->elevation + drop);
            }
            const size_t first = mesh.triangles.size();
            // Extend joined ends so corners close, as in the plan.
            const double ext0 = joinedAt(p, w, w.start) ? half : 0.0;
            const double ext1 = joinedAt(p, w, w.end) ? half : 0.0;

            auto openings = p.openingsOnWall(w.id);
            std::sort(openings.begin(), openings.end(), [](const Opening &a, const Opening &b) { return a.offset < b.offset; });
            // Windows, and doors into the house, stay where they are; doors to the outside reach the slab.
            for (Opening &o : openings)
                if (o.kind == OpeningKind::Window || houseBeyond)
                    o.sill += drop;

            double cursor = -ext0;
            for (const Opening &o : openings) {
                const double a = std::max(o.offset - o.width / 2, cursor);
                const double b = std::min(o.offset + o.width / 2, len);
                if (b <= a)
                    continue;
                addWallBox(mesh, w.start, dir, half, cursor, a, 0, height);           // solid up to the opening
                addWallBox(mesh, w.start, dir, half, a, b, 0, o.sill);                // below a window
                addWallBox(mesh, w.start, dir, half, a, b, o.sill + o.height, height);  // above the head
                if (o.kind == OpeningKind::Window)
                    addWallBox(mesh, w.start, dir, 6.0, a, b, o.sill, o.sill + o.height, Surface::Glass);
                cursor = b;
            }
            addWallBox(mesh, w.start, dir, half, cursor, len + ext1, 0, height);

            if (w.kind == WallKind::Exterior) {
                // Which side is outside: the side away from the inside of the floor's outline.
                auto outline = outlines.find(w.level);
                if (outline == outlines.end())
                    outline = outlines.emplace(w.level, exteriorOutline(p, w.level)).first;
                const Vec2 left = dir.perpendicular();
                const Vec2 mid = (w.start + w.end) * 0.5;
                const bool leftInside = outline->second.size() >= 3 && containsPoint(outline->second, mid + left * (half + 50));
                const Vec2 out = leftInside ? left * -1.0 : left;
                // The outside face and the exposed ends take the siding.
                for (size_t i = first; i < mesh.triangles.size(); ++i) {
                    Triangle &t = mesh.triangles[i];
                    if (t.surface != Surface::Wall || std::abs(t.normal.z) > 0.1)
                        continue;
                    const double facing = t.normal.x * out.x + t.normal.y * out.y;
                    const Vec2 c{(t.p[0].x + t.p[1].x + t.p[2].x) / 3, (t.p[0].y + t.p[1].y + t.p[2].y) / 3};
                    const double along = dot(c - w.start, dir);
                    const bool wallEnd = along < -ext0 + 1 || along > len + ext1 - 1;  // not the sides of an opening
                    if (facing > 0.9 || (std::abs(facing) < 0.1 && wallEnd))
                        t.surface = Surface::Siding;
                }
                // Casings around doors and windows, standing 1" proud of the siding.
                const double trim = units::inches(3.5), proud = units::inches(1);
                const Vec2 o = w.start + out * (half + proud / 2);
                for (const Opening &op : openings) {
                    const double a = op.offset - op.width / 2, b = op.offset + op.width / 2;
                    const double bottom = op.kind == OpeningKind::Door ? 0.0 : op.sill;
                    const double top = op.sill + op.height;
                    addWallBox(mesh, o, dir, proud / 2, a - trim, b + trim, top, top + trim, Surface::Trim);
                    addWallBox(mesh, o, dir, proud / 2, a - trim, a, bottom, top, Surface::Trim);
                    addWallBox(mesh, o, dir, proud / 2, b, b + trim, bottom, top, Surface::Trim);
                    if (op.kind == OpeningKind::Window)
                        addWallBox(mesh, o, dir, proud / 2, a - trim, b + trim, bottom - units::inches(2), bottom, Surface::Trim);
                }
            }
            // Inside faces take the paint colour of the room they face.
            for (size_t i = first; i < mesh.triangles.size(); ++i) {
                Triangle &t = mesh.triangles[i];
                if (t.surface != Surface::Wall || std::abs(t.normal.z) > 0.1)
                    continue;
                const Vec2 c{(t.p[0].x + t.p[1].x + t.p[2].x) / 3 + t.normal.x * 60,
                             (t.p[0].y + t.p[1].y + t.p[2].y) / 3 + t.normal.y * 60};
                for (const Room &r : p.rooms())
                    if (r.level == w.level && containsPoint(r.boundary, c)) {
                        t.color = r.wallColor;
                        break;
                    }
            }
            for (size_t i = first; i < mesh.triangles.size(); ++i)
                for (Vec3 &v : mesh.triangles[i].p)
                    v.z += base;
        }
    }

    // Stair holes in each floor, with the floor's edge and a guard around the open sides.
    std::map<Id, std::vector<StairOpening>> openingsOn;
    if (p.isLayerVisible(p.stairLayer()))
        for (const Level &l : p.levels())
            if (shown(l.id))
                if (auto o = floorOpenings(p, l.id); !o.empty())
                    openingsOn[l.id] = std::move(o);
    for (const auto &[levelId, openings] : openingsOn) {
        const Level *lvl = p.level(levelId);
        const double z = lvl ? lvl->elevation : 0.0;
        for (const StairOpening &o : openings) {
            for (const Segment &e : o.edges) {
                // The cut edge of the floor: rim board from the ceiling below up to the floor.
                const Vec2 d = (e.b - e.a).normalized();
                const Vec2 out = d.perpendicular() * -19.0;  // nudge into the floor so it reads as the hole's side
                addBeam(mesh, e.a + out, e.b + out, 19.0, z - p.defaults.floorStructure, z + 2.0, Surface::Trim);
            }
            for (const Segment &g : o.guards) {
                const Vec2 u = (g.b - g.a).normalized();
                const double len = distance(g.a, g.b);
                const int bays = std::max(1, int(std::ceil(len / units::feet(5))));
                for (int i = 0; i <= bays; ++i) {
                    const Vec2 c = g.a + (g.b - g.a) * (double(i) / bays);
                    addBeam(mesh, c - u * 38, c + u * 38, 38, z, z + kStairGuardHeight, Surface::Railing);
                }
                addBeam(mesh, g.a, g.b, 32, z + kStairGuardHeight - 38, z + kStairGuardHeight, Surface::Railing);
                addBeam(mesh, g.a, g.b, 16, z + 60, z + 98, Surface::Railing);
                addBeam(mesh, g.a, g.b, 6, z + 98, z + kStairGuardHeight - 38, Surface::Railing);
            }
        }
    }

    if (p.isLayerVisible(p.roomLayer())) {
        for (const Room &r : p.rooms()) {
            if (!shown(r.level))
                continue;
            const Level *lvl = p.level(r.level);
            const double z = (lvl ? lvl->elevation : 0.0) - roomStepDown(p, r) + 2.0;  // just above the slab so floors never flicker
            // Stair openings from the floor below are cut out of the floor.
            auto holes = openingsOn.find(r.level);
            for (const auto &t : triangulate(r.boundary)) {
                std::vector<Polygon> parts{{r.boundary[t[0]], r.boundary[t[1]], r.boundary[t[2]]}};
                if (holes != openingsOn.end())
                    for (const StairOpening &o : holes->second)
                        for (const Polygon &cut : o.pieces) {
                            std::vector<Polygon> next;
                            for (const Polygon &part : parts)
                                for (Polygon &left : subtractConvex(part, cut))
                                    next.push_back(std::move(left));
                            parts = std::move(next);
                        }
                for (const Polygon &part : parts)
                    for (size_t k = 1; k + 1 < part.size(); ++k) {
                        Vec3 a{part[0].x, part[0].y, z};
                        Vec3 b{part[k].x, part[k].y, z};
                        Vec3 c{part[k + 1].x, part[k + 1].y, z};
                        if (cross(b - a, c - a).z < 0)
                            std::swap(b, c);
                        mesh.triangles.push_back({{a, b, c}, {0, 0, 1}, Surface::Floor, floorFinishColor(r.floor)});
                    }
            }
        }
    }

    if (p.isLayerVisible(p.stairLayer())) {
        for (const Stair &s : p.stairs()) {
            if (!shown(s.level))
                continue;
            const Level *lvl = p.level(s.level);
            const double base = lvl ? lvl->elevation : 0.0;
            // Each step is a solid block from the floor up to its tread: simple and reads well.
            for (const StairStep &step : layoutStair(p, s).steps) {
                const Polygon &f = step.footprint;
                const Vec2 a = f[0], b = f[1], d = f[3];
                const Vec2 along = (b - a).normalized();
                const Vec2 centreStart = (a + d) * 0.5;
                addWallBox(mesh, centreStart, along, distance(a, d) / 2, 0, distance(a, b), base, base + step.top,
                           Surface::Stair);
            }
        }
    }

    {
        for (const Fixture &f : p.fixtures()) {
            if (!shown(f.level) || isElectrical(f.kind) || !p.isLayerVisible(f.layer))
                continue;
            const Level *lvl = p.level(f.level);
            const double base = (lvl ? lvl->elevation : 0.0) + f.elevation;
            const Vec2 fw = f.facing.normalized();
            const Vec2 side{fw.y, -fw.x};
            // A box from `back` to `front` (measured from the back face), between heights.
            auto box = [&](double back, double front, double z0, double z1, Surface s, double inset = 0) {
                const Vec2 o = f.position - fw * (f.depth / 2 - (back + front) / 2) - side * (f.width / 2);
                addWallBox(mesh, o, side, (front - back) / 2, inset, f.width - inset, base + z0, base + z1, s);
            };
            const double top = units::inches(1.5);
            switch (f.kind) {
            case FixtureKind::BaseCabinet:
            case FixtureKind::SinkBase:
            case FixtureKind::Island:
            case FixtureKind::Vanity:
            case FixtureKind::DoubleVanity:
                box(0, f.depth - units::inches(1), 0, f.height - top, Surface::Cabinet);
                box(0, f.depth, f.height - top, f.height, Surface::Counter);
                break;
            case FixtureKind::Dishwasher:
                box(0, f.depth, 0, f.height - top, Surface::Appliance);
                box(0, f.depth, f.height - top, f.height, Surface::Counter);
                break;
            case FixtureKind::WallCabinet:
            case FixtureKind::TallCabinet:
                box(0, f.depth, 0, f.height, Surface::Cabinet);
                break;
            case FixtureKind::Refrigerator:
            case FixtureKind::Range:
            case FixtureKind::Washer:
            case FixtureKind::Dryer:
            case FixtureKind::WaterHeater:
                box(0, f.depth, 0, f.height, Surface::Appliance);
                break;
            case FixtureKind::Toilet:
                box(0, units::inches(8), 0, f.height, Surface::Porcelain, units::inches(1));
                box(units::inches(8), f.depth, 0, units::inches(15), Surface::Porcelain, units::inches(3));
                break;
            case FixtureKind::Bathtub:
                box(0, f.depth, 0, f.height, Surface::Porcelain);
                break;
            case FixtureKind::Shower:
                box(0, f.depth, 0, units::inches(3), Surface::Porcelain);
                box(f.depth - 8, f.depth, units::inches(3), units::inches(76), Surface::Glass);
                break;
            case FixtureKind::QueenBed:
            case FixtureKind::KingBed:
            case FixtureKind::TwinBed:
                box(0, units::inches(3), 0, units::inches(44), Surface::Furniture);  // headboard
                box(units::inches(3), f.depth, units::inches(4), units::inches(14), Surface::Furniture, units::inches(1));
                box(units::inches(3), f.depth, units::inches(14), f.height, Surface::Fabric, units::inches(1));
                break;
            case FixtureKind::Sofa:
            case FixtureKind::Loveseat:
            case FixtureKind::Armchair: {
                const double arm = units::inches(6);
                box(0, f.depth, units::inches(4), units::inches(18), Surface::Fabric);
                box(0, units::inches(9), units::inches(18), f.height, Surface::Fabric);
                const Vec2 o = f.position - fw * (f.depth / 2) - side * (f.width / 2);
                addWallBox(mesh, o + fw * (f.depth / 2), side, f.depth / 2, 0, arm, base + units::inches(4), base + units::inches(25), Surface::Fabric);
                addWallBox(mesh, o + fw * (f.depth / 2), side, f.depth / 2, f.width - arm, f.width, base + units::inches(4), base + units::inches(25), Surface::Fabric);
                break;
            }
            case FixtureKind::DiningTable:
            case FixtureKind::CoffeeTable:
            case FixtureKind::Desk: {
                const double leg = units::inches(2.5), top = units::inches(1.5);
                box(0, f.depth, f.height - top, f.height, Surface::Furniture);
                box(units::inches(2), units::inches(2) + leg, 0, f.height - top, Surface::Furniture, units::inches(2));
                box(f.depth - units::inches(2) - leg, f.depth - units::inches(2), 0, f.height - top, Surface::Furniture, units::inches(2));
                break;
            }
            case FixtureKind::Dresser:
            case FixtureKind::Nightstand:
            case FixtureKind::TvConsole:
            case FixtureKind::Bookshelf:
                box(0, f.depth, units::inches(2), f.height, Surface::Furniture);
                break;
            default:
                break;
            }
        }
    }

    // The foundation and the first floor's structure; the ground sits at grade below them.
    addFoundationToMesh(p, mesh);

    for (const Deck &d : p.decks())
        if (shown(d.level) && p.isLayerVisible(d.layer))
            addDeckToMesh(p, d, mesh);

    if (p.isLayerVisible(p.roofLayer()) && (p.roof.enabled || !p.roofPlanes.empty())) {
        const Id top = roofLevel(p);
        if (top && shown(top))
            addRoofToMesh(buildRoof(p), mesh);
    }

    if (!mesh.triangles.empty()) {
        const double inf = std::numeric_limits<double>::infinity();
        mesh.min = {inf, inf, inf};
        mesh.max = {-inf, -inf, -inf};
        for (const Triangle &t : mesh.triangles)
            for (const Vec3 &v : t.p) {
                mesh.min = {std::min(mesh.min.x, v.x), std::min(mesh.min.y, v.y), std::min(mesh.min.z, v.z)};
                mesh.max = {std::max(mesh.max.x, v.x), std::max(mesh.max.y, v.y), std::max(mesh.max.z, v.z)};
            }
    }
    return mesh;
}

void addBeam(Mesh &m, Vec2 a, Vec2 b, double halfWidth, double z0, double z1, Surface s)
{
    const double len = distance(a, b);
    if (len < 0.5 || z1 - z0 < 0.5)
        return;
    const Vec2 dir = (b - a) * (1.0 / len), n = dir.perpendicular() * halfWidth;
    auto P = [](Vec2 p, double z) { return Vec3{p.x, p.y, z}; };
    const Vec2 c[4] = {a - n, b - n, b + n, a + n};
    auto quad = [&](Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3) {
        const Vec3 nn = normalize(cross(p1 - p0, p2 - p0));
        m.triangles.push_back({{p0, p1, p2}, nn, s});
        m.triangles.push_back({{p0, p2, p3}, nn, s});
    };
    quad(P(c[0], z1), P(c[1], z1), P(c[2], z1), P(c[3], z1));  // top
    quad(P(c[3], z0), P(c[2], z0), P(c[1], z0), P(c[0], z0));  // bottom
    for (int i = 0; i < 4; ++i) {
        const Vec2 p = c[i], q = c[(i + 1) % 4];
        quad(P(p, z0), P(q, z0), P(q, z1), P(p, z1));
    }
}

} // namespace hewn
