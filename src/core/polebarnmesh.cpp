#include "polebarnmesh.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace hewn::barn {

using units::feet;
using units::inches;

namespace {

double dot3(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

struct Builder {
    Mesh &m;
    void tri(Vec3 a, Vec3 b, Vec3 c, Surface s, unsigned color)
    {
        Triangle t{{a, b, c}, normalize(cross(b - a, c - a)), s};
        t.color = color;
        m.triangles.push_back(t);
    }
    // A quad facing `out` (the winding is fixed to match).
    void quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 out, Surface s, unsigned color)
    {
        if (dot3(cross(b - a, c - a), out) < 0) {
            std::swap(b, d);
        }
        tri(a, b, c, s, color);
        tri(a, c, d, s, color);
    }
    // A box from corner `o` along three edges.
    void box(Vec3 o, Vec3 ax, Vec3 ay, Vec3 az, Surface s, unsigned color)
    {
        const Vec3 c = o + (ax + ay + az) * 0.5;
        auto face = [&](Vec3 p, Vec3 u, Vec3 v) {
            const Vec3 a = p, b = p + u, cc = p + u + v, d = p + v;
            const Vec3 mid = (a + cc) * 0.5;
            quad(a, b, cc, d, mid - c, s, color);
        };
        face(o, ax, ay);
        face(o + az, ax, ay);
        face(o, ax, az);
        face(o + ay, ax, az);
        face(o, ay, az);
        face(o + ax, ay, az);
    }
    // A member from a to b (centre line), `w` wide across `side` and `d` deep along `up`.
    void member(Vec3 a, Vec3 b, Vec3 side, Vec3 up, double w, double d, Surface s, unsigned color)
    {
        side = normalize(side);
        up = normalize(up);
        box(a - side * (w / 2) - up * (d / 2), b - a, side * w, up * d, s, color);
    }
    // A sloped member from a to b (centre line) with plumb-cut ends: `w` wide
    // across `side` and `plumbDepth` measured straight up.
    void plumbCut(Vec3 a, Vec3 b, Vec3 side, double w, double plumbDepth, Surface s, unsigned color)
    {
        side = normalize(side);
        const Vec3 up{0, 0, plumbDepth};
        box(a - side * (w / 2) - up * 0.5, b - a, side * w, up, s, color);
    }
};

Vec3 P(Vec2 p, double z) { return {p.x, p.y, z}; }
Vec2 inwardOf(Wall w)
{
    switch (w) {
    case Wall::Front: return {0, 1};
    case Wall::Back: return {0, -1};
    case Wall::Left: return {1, 0};
    case Wall::Right: return {-1, 0};
    }
    return {};
}
double alongOf(const PoleBarn &b, Wall w, Vec2 c)
{
    switch (w) {
    case Wall::Front: return c.x;
    case Wall::Back: return b.length - c.x;
    case Wall::Left: return b.width - c.y;
    case Wall::Right: return c.y;
    }
    return 0;
}
const Wall kWalls[] = {Wall::Front, Wall::Back, Wall::Left, Wall::Right};
constexpr unsigned kWood = 0xd9bf8c, kTreated = 0x9fae7c, kConcrete = 0xc9c6bf, kDoor = 0xf1efea, kGlass = 0x9fb8c8;
double openingBottom(const Opening &o) { return o.kind == OpeningKind::Window ? o.sill : 0.0; }

} // namespace

Mesh barnMesh(const PoleBarn &b, const MeshOptions &opt)
{
    Mesh mesh;
    Builder B{mesh};
    const BarnLayout l = layout(b);
    const double W = b.width, L = b.length, e = b.eaveHeight, k = b.pitch / 12.0;
    const double heel = l.heelHeight, rise = roofRise(b);
    const double pd = postDepth(b.postSize), pw = postWidth(b.postSize);
    const double cosT = std::cos(std::atan(k));
    const double t = (b.girtMount == GirtMount::Flat ? inches(1.5) : 0) + inches(0.5);  // steel face outside the posts
    const double pDepth = b.purlinMount == PurlinMount::Flat ? inches(1.5) : purlinDepth(b);
    const double tc = inches(5.5) / cosT;  // top chord depth, plumb
    const Vec3 Z{0, 0, 1};
    const std::vector<AddOnGeometry> addOns = addOnGeometry(b);
    double porchL = 0, porchR = L;  // the carriers run out under a gable porch
    for (const AddOnGeometry &g : addOns)
        if (g.kind == AddOnKind::GablePorch && isEndwall(g.wall)) {
            if (g.wall == Wall::Left)
                porchL = std::min(porchL, -g.depth);
            else
                porchR = std::max(porchR, L + g.depth);
        }

    // Slab
    if (b.slab)
        B.box({0, 0, -b.slabThickness}, {L, 0, 0}, {0, W, 0}, {0, 0, b.slabThickness}, Surface::Concrete, kConcrete);

    auto wallTopVis = [&](Wall w, double u) {
        const double wl = wallLength(b, w);
        u = std::clamp(u, 0.0, wl);
        return isEndwall(w) ? e + heel + std::min(u, wl - u) * k : e + heel;
    };

    if (!opt.framing) {
        // ---- Steel walls, cut around doors and windows
        for (Wall w : kWalls) {
            const double wl = wallLength(b, w);
            const Vec2 in = inwardOf(w);
            const Vec2 outOff = in * (-t);
            // The steel runs past each end by its own depth so the corners close.
            std::vector<double> cuts{-t, wl + t};
            if (isEndwall(w))
                cuts.push_back(wl / 2);
            for (const Opening &o : b.openings)
                if (o.wall == w) {
                    cuts.push_back(std::clamp(o.offset, 0.0, wl));
                    cuts.push_back(std::clamp(o.offset + o.width, 0.0, wl));
                }
            std::sort(cuts.begin(), cuts.end());
            for (size_t i = 0; i + 1 < cuts.size(); ++i) {
                const double u0 = cuts[i], u1 = cuts[i + 1];
                if (u1 - u0 < 1)
                    continue;
                const double um = (u0 + u1) / 2;
                // Vertical spans of this strip not covered by an opening.
                std::vector<std::pair<double, double>> holes;
                for (const Opening &o : b.openings)
                    if (o.wall == w && um > o.offset && um < o.offset + o.width)
                        holes.push_back({openingBottom(o), openingBottom(o) + o.height});
                std::sort(holes.begin(), holes.end());
                std::vector<double> levels{0};
                if (b.wainscotHeight > 0)
                    levels.push_back(b.wainscotHeight);
                for (auto [h0, h1] : holes) {
                    levels.push_back(h0);
                    levels.push_back(h1);
                }
                std::sort(levels.begin(), levels.end());
                const Vec2 a2 = wallPoint(b, w, u0) + outOff, b2 = wallPoint(b, w, u1) + outOff;
                const Vec3 out{-in.x, -in.y, 0};
                const double top0 = wallTopVis(w, u0), top1 = wallTopVis(w, u1);
                levels.push_back(std::max(top0, top1));
                for (size_t j = 0; j + 1 < levels.size(); ++j) {
                    const double z0 = levels[j], z1 = levels[j + 1];
                    if (z1 - z0 < 1)
                        continue;
                    bool hole = false;
                    for (auto [h0, h1] : holes)
                        if ((z0 + z1) / 2 > h0 && (z0 + z1) / 2 < h1)
                            hole = true;
                    if (hole)
                        continue;
                    const bool last = j + 2 == levels.size();
                    const double zt0 = last ? top0 : z1, zt1 = last ? top1 : z1;
                    const unsigned c = (b.wainscotHeight > 0 && z1 <= b.wainscotHeight + 1) ? b.colors.wainscot : b.colors.walls;
                    const Vec3 p0 = P(a2, z0), p1 = P(b2, z0), p2 = P(b2, zt1), p3 = P(a2, zt0);
                    B.quad(p0, p1, p2, p3, out, Surface::Siding, c);
                    const Vec3 inv{in.x * inches(0.5), in.y * inches(0.5), 0};
                    B.quad(p0 + inv, p1 + inv, p2 + inv, p3 + inv, Vec3{in.x, in.y, 0}, Surface::Siding, c);
                }
            }
            // Corner trim on both ends (with the next wall's, it makes an L), and the
            // wainscot trim, which stops at doors.
            const Vec2 c0 = wallPoint(b, w, -t) + outOff, c1 = wallPoint(b, w, wl + t) + outOff;
            const Vec2 dir = (c1 - c0).normalized();
            for (Vec2 c : {c0 + dir * inches(2), c1 - dir * inches(2)})
                B.member(P(c - in * inches(0.5), 0), P(c - in * inches(0.5), e + heel), Vec3{dir.x, dir.y, 0}, Vec3{in.x, in.y, 0}, inches(4), inches(1),
                         Surface::Trim, b.colors.trim);
            if (b.wainscotHeight > 0) {
                std::vector<std::pair<double, double>> gaps;
                for (const Opening &o : b.openings)
                    if (o.wall == w && openingBottom(o) < b.wainscotHeight + inches(1.5) && openingBottom(o) + o.height > b.wainscotHeight)
                        gaps.push_back({o.offset - inches(2), o.offset + o.width + inches(2)});
                std::sort(gaps.begin(), gaps.end());
                double at = -t;
                auto run = [&](double a, double z) {
                    if (z - a > inches(1))
                        B.member(P(wallPoint(b, w, a) + outOff - in * inches(0.6), b.wainscotHeight), P(wallPoint(b, w, z) + outOff - in * inches(0.6), b.wainscotHeight), Z,
                                 Vec3{in.x, in.y, 0}, inches(1.5), inches(1), Surface::Trim, b.colors.trim);
                };
                for (auto [a, z] : gaps) {
                    run(at, a);
                    at = std::max(at, z);
                }
                run(at, wl + t);
            }
            // Doors and windows
            for (const Opening &o : b.openings) {
                if (o.wall != w)
                    continue;
                const Vec2 a = wallPoint(b, w, o.offset), z = wallPoint(b, w, o.offset + o.width);
                const double z0 = openingBottom(o), z1 = z0 + o.height;
                const Vec3 out{-in.x, -in.y, 0};
                auto panel = [&](Vec2 pa, Vec2 pb, double inset, Surface s, unsigned col) {
                    const Vec2 sa = pa + in * inset, sb = pb + in * inset;
                    B.quad(P(sa, z0), P(sb, z0), P(sb, z1), P(sa, z1), out, s, col);
                    B.quad(P(sa, z0), P(sb, z0), P(sb, z1), P(sa, z1), Vec3{in.x, in.y, 0}, s, col);
                };
                switch (o.kind) {
                case OpeningKind::Overhead: {
                    panel(a, z, inches(2), Surface::Trim, kDoor);
                    const int n = std::max(3, int(std::round(o.height / inches(21))));
                    for (int i = 1; i < n; ++i) {
                        const double h = o.height * i / n;
                        B.member(P(a - in * inches(-1.6), h), P(z - in * inches(-1.6), h), Z, out, inches(0.6), inches(0.4), Surface::Trim, 0xc9c6c0);
                    }
                    break;
                }
                case OpeningKind::Sliding:
                    panel(a, z, -t - inches(2), Surface::Siding, b.colors.walls);
                    B.member(P(a - in * (t + inches(3)) - dir * (o.width / 2), z1 + inches(4)), P(z - in * (t + inches(3)) + dir * (o.width / 2), z1 + inches(4)),
                             Z, out, inches(6), inches(3), Surface::Trim, b.colors.trim);
                    break;
                case OpeningKind::WalkDoor: panel(a, z, inches(1), Surface::Trim, kDoor); break;
                case OpeningKind::Window: panel(a, z, inches(1), Surface::Glass, kGlass); break;
                }
                // Trim around it: a 4" face on the steel (head, jambs and, under a
                // window, a sill), and a return lining the opening back to the door or glass.
                const bool window = o.kind == OpeningKind::Window;
                const Vec2 ta = a - in * (t + inches(0.5)), tz = z - in * (t + inches(0.5));
                const double jb = window ? z0 - inches(4) : z0;
                B.member(P(ta - dir * inches(2), z1 + inches(2)), P(tz + dir * inches(2), z1 + inches(2)), Z, out, inches(4), inches(1), Surface::Trim, b.colors.trim);
                for (Vec2 s : {ta - dir * inches(2), tz + dir * inches(2)})
                    B.member(P(s, jb), P(s, z1 + inches(4)), Vec3{dir.x, dir.y, 0}, out, inches(4), inches(1), Surface::Trim, b.colors.trim);
                if (window) {
                    B.member(P(ta - dir * inches(2), z0 - inches(2)), P(tz + dir * inches(2), z0 - inches(2)), Z, out, inches(4), inches(1), Surface::Trim, b.colors.trim);
                    // Drip cap over the head trim
                    B.box(P(ta - dir * inches(4) - in * inches(0.5), z1 + inches(4)), P(dir * (o.width + inches(8)), 0), P(in * inches(1.5), 0),
                          {0, 0, inches(0.75)}, Surface::Trim, b.colors.trim);
                }
                if (o.kind != OpeningKind::Sliding) {
                    const double inset = o.kind == OpeningKind::Overhead ? inches(2) : inches(1);
                    const Vec2 face0 = a - in * t, face1 = z - in * t;
                    const Vec3 depth = P(in * (t + inset), 0);
                    const double th = inches(0.5);
                    B.box(P(face0, z0), depth, P(dir * th, 0), {0, 0, o.height}, Surface::Trim, b.colors.trim);
                    B.box(P(face1, z0), depth, P(dir * -th, 0), {0, 0, o.height}, Surface::Trim, b.colors.trim);
                    B.box(P(face0, z1 - th), depth, P(dir * o.width, 0), {0, 0, th}, Surface::Trim, b.colors.trim);
                    if (window)
                        B.box(P(face0, z0), depth, P(dir * o.width, 0), {0, 0, th}, Surface::Trim, b.colors.trim);
                }
            }
        }
    }

    // ---- Roof
    if (opt.roof && !opt.framing) {
        const double rt = e + heel + pDepth;  // underside of the steel at the wall line
        const double x0 = -roofRunLeft(b) - t, x1 = L + roofRunRight(b) + t;
        for (int side = 0; side < 2; ++side) {
            const double sgn = side == 0 ? 1 : -1;
            const double yEdge = side == 0 ? -b.eaveOverhang - t : W + b.eaveOverhang + t;
            const double zEdge = rt - (b.eaveOverhang + t) * k;
            const double yR = W / 2, zR = rt + rise;
            const double th = inches(1.5);
            const Vec3 a{x0, yEdge, zEdge}, bb{x1, yEdge, zEdge}, c{x1, yR, zR}, d{x0, yR, zR};
            const Vec3 up{0, -sgn * k, 1};
            const Vec3 lift{0, 0, th};
            B.quad(a + lift, bb + lift, c + lift, d + lift, up, Surface::Roof, b.colors.roof);
            B.quad(a, bb, c, d, Vec3{0, 0, -1}, Surface::Trim, b.colors.trim);  // soffit and underside
            // Eave trim (fascia) and rake trim
            B.box({x0, yEdge - sgn * inches(1), zEdge - inches(6)}, {x1 - x0, 0, 0}, {0, sgn * inches(1), 0}, {0, 0, inches(7.5)}, Surface::Trim, b.colors.trim);
            for (double x : {x0 - inches(1), x1}) {
                const Vec3 s0{x, yEdge, zEdge - inches(5)}, s1{x, yR, zR - inches(5)};
                B.box(s0, s1 - s0, {inches(1), 0, 0}, {0, 0, inches(7)}, Surface::Trim, b.colors.trim);
            }
        }
        // Ridge cap: two flanges down the slopes from a raised crown, lying on the
        // ribs of the steel, out to the rake trim at each end.
        {
            const double steelTop = rt + rise + inches(1.5) + inches(0.75);  // over the ribs
            const double flange = inches(7), crown = inches(1);
            const double run = flange * cosT;
            for (int side = 0; side < 2; ++side) {
                const double sgn = side == 0 ? -1 : 1;
                const Vec3 c0{0, W / 2, steelTop + crown}, c1{0, W / 2 + sgn * run, steelTop - run * k};
                const Vec3 across = normalize(c1 - c0);
                Vec3 up = cross(Vec3{1, 0, 0}, across);
                if (up.z < 0)
                    up = up * -1.0;
                const Vec3 mid = (c0 + c1) * 0.5 + up * inches(0.1);
                B.member({x0 - inches(1), mid.y, mid.z}, {x1 + inches(1), mid.y, mid.z}, across, up, std::sqrt(dot3(c1 - c0, c1 - c0)), inches(0.2),
                         Surface::Trim, b.colors.trim);
            }
        }
        // Gable ends close up to the roof
    }

    if (opt.framing) {
        const double embedTop = 0;
        Q_UNUSED(embedTop);
        // Posts
        for (const Post &p : l.posts) {
            const bool end = isEndwall(p.wall);
            const double sx = end ? pd : pw, sy = end ? pw : pd;
            B.box({p.center.x - sx / 2, p.center.y - sy / 2, 0}, {sx, 0, 0}, {0, sy, 0}, {0, 0, p.height}, Surface::Lumber, kWood);
        }
        // Splash and girts on the outside faces
        for (Wall w : kWalls) {
            const double wl = wallLength(b, w);
            const Vec2 in = inwardOf(w);
            const Vec2 o0 = wallPoint(b, w, 0), o1 = wallPoint(b, w, wl);
            const Vec2 dir = (o1 - o0).normalized();
            for (int r = 0; r < (b.doubleSplash ? 2 : 1); ++r) {
                double at = 0;
                std::vector<std::pair<double, double>> doors;
                for (const Opening &o : b.openings)
                    if (o.wall == w && o.kind != OpeningKind::Window)
                        doors.push_back({o.offset, o.offset + o.width});
                std::sort(doors.begin(), doors.end());
                auto board = [&](double a, double z) {
                    if (z - a > 1)
                        B.box(P(wallPoint(b, w, a) - in * inches(1.5), r * inches(7.25)), P(dir * (z - a), 0), P(in * inches(1.5), 0),
                              {0, 0, inches(7.25)}, Surface::Lumber, kTreated);
                };
                for (auto [a, z] : doors) {
                    board(at, a);
                    at = std::max(at, z);
                }
                board(at, wl);
            }
            const double face = b.girtMount == GirtMount::Bookshelf ? inches(1.5) : b.girtSize == GirtSize::TwoByFour ? inches(3.5) : inches(5.5);
            const double thick = b.girtMount == GirtMount::Bookshelf ? (b.girtSize == GirtSize::TwoByFour ? inches(3.5) : inches(5.5)) : inches(1.5);
            const double offIn = b.girtMount == GirtMount::Flat ? -inches(1.5) : 0;
            for (const Girt &g : l.girts) {
                if (g.wall != w)
                    continue;
                if (isEndwall(w) && g.height > e)
                    continue;  // gable girts drawn with the end truss below
                B.box(P(wallPoint(b, w, g.from) + in * offIn, g.height), P(dir * (g.to - g.from), 0), P(in * thick, 0), {0, 0, face},
                      Surface::Lumber, kWood);
            }
            // Headers, sills and jambs at windows and walk doors, in the girts' plane
            for (const OpeningFrame &f : l.openingFrames)
                if (f.wall == w)
                    B.box(P(wallPoint(b, w, f.from) + in * offIn, f.bottom), P(dir * (f.to - f.from), 0), P(in * thick, 0), {0, 0, f.top - f.bottom},
                          Surface::Lumber, kWood);
            // Headers
            for (const Header &h : l.headers)
                if (h.wall == w)
                    B.box(P(wallPoint(b, w, h.from - pw), h.height), P(dir * (h.to - h.from + 2 * pw), 0), P(in * pd, 0), {0, 0, inches(11.25)},
                          Surface::Lumber, kWood);
        }
        // Carriers
        if (!l.carrierSize.isEmpty()) {
            const double cd = l.carrierSize.contains(QLatin1String("2x10")) ? inches(9.25) : inches(11.25);
            for (double y : {-inches(1.5), pd, W - pd - inches(1.5), W})
                B.box({porchL, y, e - cd}, {porchR - porchL, 0, 0}, {0, inches(1.5), 0}, {0, 0, cd}, Surface::Lumber, kWood);
        }
        // Trusses, the porch trusses after the barn's own
        std::vector<double> trussXs = l.trusses;
        for (const AddOnGeometry &g : addOns)
            if (g.kind == AddOnKind::GablePorch && isEndwall(g.wall))
                for (int i = 1; i <= g.rafters; ++i) {
                    const double d = std::min(i * g.depth / g.rafters, g.depth - inches(0.75));
                    trussXs.push_back(g.wall == Wall::Left ? -d : L + d);
                }
        for (size_t i = 0; i < trussXs.size(); ++i) {
            const double x = trussXs[i];
            const Vec3 side{1, 0, 0};
            auto chord = [&](Vec3 a, Vec3 c, double depth) {
                const Vec3 along = normalize(c - a);
                const Vec3 up = cross(side, along);
                B.member(a + up * (depth / 2), c + up * (depth / 2), side, up, inches(1.5), depth, Surface::Lumber, kWood);
            };
            chord({x, 0, e}, {x, W, e}, inches(3.5));
            const Vec3 tl{x, -b.eaveOverhang, e + heel - tc - b.eaveOverhang * k}, top{x, W / 2, e + heel + rise - tc};
            const Vec3 tr{x, W + b.eaveOverhang, e + heel - tc - b.eaveOverhang * k};
            // Top chords with plumb-cut tails, meeting plumb at the peak
            B.plumbCut(tl + Vec3{0, 0, tc / 2}, top + Vec3{0, 0, tc / 2}, side, inches(1.5), tc, Surface::Lumber, kWood);
            B.plumbCut(top + Vec3{0, 0, tc / 2}, tr + Vec3{0, 0, tc / 2}, side, inches(1.5), tc, Surface::Lumber, kWood);
            auto topAt = [&](double y) { return e + heel - tc / 2 + std::min(y, W - y) * k; };
            auto web = [&](double ya, double yb) {
                const Vec3 a{x, ya, e + inches(3.5)}, c{x, yb, topAt(yb)};
                B.member(a, c, side, cross(side, normalize(c - a)), inches(1.5), inches(3.5), Surface::Lumber, kWood);
            };
            const bool gable = i == 0 || i + 1 == l.trusses.size();  // porch trusses come after: common
            if (gable) {
                for (double y = inches(24); y < W - 1; y += inches(24))
                    if (topAt(y) - e > inches(8))
                        B.box({x - inches(0.75), y - inches(0.75), e + inches(3.5)}, {inches(1.5), 0, 0}, {0, inches(1.5), 0},
                              {0, 0, topAt(y) - e - inches(3.5) - tc / 2}, Surface::Lumber, kWood);
            } else {
                web(W / 3, W / 4);
                web(W / 3, W / 2);
                web(2 * W / 3, W / 2);
                web(2 * W / 3, 3 * W / 4);
            }
        }
        // Purlins
        if (opt.roof) {
            const double pw2 = b.purlinMount == PurlinMount::Flat ? inches(3.5) : inches(1.5);
            for (int side = 0; side < 2; ++side)
                for (int i = 0; i < l.purlinRows; ++i) {
                    double h = -b.eaveOverhang + inches(1) + i * b.purlinSpacing * cosT;
                    h = std::min(h, W / 2 - inches(3));
                    const double y = side == 0 ? h : W - h;
                    const double z = e + heel + h * k;
                    const Vec3 up = normalize(Vec3{0, side == 0 ? -k : k, 1});
                    const Vec3 across = normalize(Vec3{0, side == 0 ? 1.0 : -1.0, k});
                    B.member(Vec3{-roofRunLeft(b), y, z} + up * (pDepth / 2), Vec3{L + roofRunRight(b), y, z} + up * (pDepth / 2), across, up, pw2, pDepth,
                             Surface::Lumber, kWood);
                }
        }
    }

    // ---- Lean-tos and gable porches
    for (const AddOnGeometry &g : addOns) {
        if (g.kind == AddOnKind::GablePorch && !isEndwall(g.wall))
            continue;
        const Vec2 dir = (g.b - g.a).normalized();
        const Vec3 D{dir.x, dir.y, 0}, O{g.out.x, g.out.y, 0};
        auto Q = [&](double u, double d, double z) {
            const Vec2 p = g.a + dir * u + g.out * d;
            return Vec3{p.x, p.y, z};
        };
        const unsigned postColor = opt.framing ? kWood : b.colors.trim;
        const Surface postSurface = opt.framing ? Surface::Lumber : Surface::Trim;
        if (g.slab && b.slab)
            B.box(Q(0, 0, -b.slabThickness), D * g.length, O * g.depth, {0, 0, b.slabThickness}, Surface::Concrete, kConcrete);
        if (g.kind == AddOnKind::GablePorch) {
            // Posts along both eave lines, and the eave beams they carry
            for (Vec2 c : g.posts)
                B.box({c.x - pw / 2, c.y - pd / 2, 0}, {pw, 0, 0}, {0, pd, 0}, {0, 0, g.postHeight}, postSurface, postColor);
            if (!opt.framing || l.carrierSize.isEmpty())
                for (double y : {0.0, W - pd}) {
                    const double x0 = g.wall == Wall::Left ? -g.depth : L, x1 = g.wall == Wall::Left ? 0 : L + g.depth;
                    B.box({x0, y, e - inches(11.25)}, {x1 - x0, 0, 0}, {0, pd, 0}, {0, 0, inches(11.25)}, postSurface, postColor);
                }
            continue;
        }
        // Lean-to: rafters from a ledger on the wall down to a header on the outer posts
        const double s = g.pitch / 12.0, cosL = std::cos(std::atan(s));
        const double rd = g.rafterDepth / cosL;          // plumb depth of a rafter
        const double reach = g.depth + g.overhang;
        auto under = [&](double d) { return g.high - d * s; };  // rafter underside
        const double hd = inches(9.25);                   // outer header, 2-ply 2x10
        for (Vec2 c : g.posts) {
            const double sx = std::abs(dir.x) > 0.5 ? pw : pd, sy = std::abs(dir.x) > 0.5 ? pd : pw;
            B.box({c.x - sx / 2, c.y - sy / 2, 0}, {sx, 0, 0}, {0, sy, 0}, {0, 0, g.low}, postSurface, postColor);
        }
        const double hIn = g.depth - pd;
        B.box(Q(0, hIn, g.low - hd), D * g.length, O * pd, {0, 0, hd}, postSurface, postColor);
        if (opt.framing) {
            B.box(Q(0, -inches(1.5), g.high - inches(1)), D * g.length, O * inches(1.5), {0, 0, inches(11.25)}, Surface::Lumber, kWood);  // ledger
            for (int i = 0; i < g.rafters; ++i) {
                const double u = std::clamp(i * g.length / std::max(1, g.rafters - 1), inches(0.75), g.length - inches(0.75));
                const Vec3 a = Q(u, 0, g.high + rd / 2), z = Q(u, reach, under(reach) + rd / 2);
                B.plumbCut(a, z, D, inches(1.5), rd, Surface::Lumber, kWood);  // plumb cut at the ledger and the tail
            }
            if (opt.roof) {
                const Vec3 up = normalize(O * s + Vec3{0, 0, 1});
                const Vec3 across = normalize(O - Vec3{0, 0, s});
                for (int i = 0; i < g.purlinRows; ++i) {
                    const double d = std::min(inches(6) + i * inches(24) * cosL, reach - inches(2));
                    const double z = under(d) + rd + inches(0.75);
                    B.member(Q(0, d, z), Q(g.length, d, z), across, up, inches(3.5), inches(1.5), Surface::Lumber, kWood);
                }
            }
        } else {
            if (opt.roof) {
                // Steel roof, soffit, fascia and rakes
                const double top = rd + inches(1.5);
                const Vec3 up = normalize(O * s + Vec3{0, 0, 1});
                const Vec3 a = Q(-inches(2), 0, under(0) + top), bq = Q(g.length + inches(2), 0, under(0) + top);
                const Vec3 c = Q(g.length + inches(2), reach, under(reach) + top), d = Q(-inches(2), reach, under(reach) + top);
                const Vec3 lift{0, 0, inches(1)};
                B.quad(a + lift, bq + lift, c + lift, d + lift, up, Surface::Roof, b.colors.roof);
                const Vec3 soff{0, 0, rd};
                B.quad(a - soff, bq - soff, c - soff, d - soff, Vec3{0, 0, -1}, Surface::Trim, b.colors.trim);
                B.box(Q(-inches(2), reach, under(reach) - inches(1)), D * (g.length + inches(4)), O * inches(1), {0, 0, top + inches(2)}, Surface::Trim,
                      b.colors.trim);
                for (double u : {-inches(3), g.length + inches(2)})
                    B.member(Q(u + inches(0.5), 0, under(0) + top / 2), Q(u + inches(0.5), reach, under(reach) + top / 2), D, Vec3{0, 0, 1}, inches(1),
                             top + inches(2), Surface::Trim, b.colors.trim);
            }
            if (g.enclosed) {
                // Steel on the outer side and both ends, wainscot along the bottom
                const double ft = inches(0.5);
                const double wz = std::min(b.wainscotHeight, g.low);
                auto wallQuad = [&](Vec3 p0, Vec3 p1, double z0a, double z1a, double z0b, double z1b, Vec3 out, unsigned color, Surface sf) {
                    B.quad(p0 + Vec3{0, 0, z0a}, p1 + Vec3{0, 0, z0b}, p1 + Vec3{0, 0, z1b}, p0 + Vec3{0, 0, z1a}, out, sf, color);
                };
                // Outer wall
                const Vec3 o0 = Q(0, g.depth + ft, 0), o1 = Q(g.length, g.depth + ft, 0);
                if (wz > 0)
                    wallQuad(o0, o1, 0, wz, 0, wz, O, b.colors.wainscot, Surface::Siding);
                wallQuad(o0, o1, wz, g.low, wz, g.low, O, b.colors.walls, Surface::Siding);
                // Ends
                for (int end = 0; end < 2; ++end) {
                    const double u = end == 0 ? -ft : g.length + ft;
                    const Vec3 out = end == 0 ? D * -1.0 : D;
                    const Vec3 p0 = Q(u, 0, 0), p1 = Q(u, g.depth + ft, 0);
                    if (wz > 0)
                        wallQuad(p0, p1, 0, wz, 0, wz, out, b.colors.wainscot, Surface::Siding);
                    wallQuad(p0, p1, wz, under(0), wz, g.low, out, b.colors.walls, Surface::Siding);
                }
                // Corner trim
                for (double u : {0.0, g.length})
                    B.member(Q(u, g.depth, 0), Q(u, g.depth, g.low), D, O, inches(4), inches(4), Surface::Trim, b.colors.trim);
            }
        }
    }

    // ---- Inside walls: studs at 16" with double top plates, or the finished wall
    for (const Partition &p : b.partitions) {
        const double len = distance(p.a, p.b);
        if (len < inches(6))
            continue;
        const Vec2 d = (p.b - p.a).normalized();
        const Vec3 D{d.x, d.y, 0};
        const Vec3 N{-d.y, d.x, 0};
        const double H = partitionHeight(b, p), th = partitionThickness(p), studD = p.twoBySix ? inches(5.5) : inches(3.5);
        const double doorA = std::clamp(p.doorAt, 0.0, len), doorZ = std::clamp(p.doorAt + p.doorWidth, doorA, len);
        const double doorH = std::min(inches(80), H - inches(6));
        const bool door = p.doorWidth > 1 && doorZ - doorA > inches(12);
        auto at = [&](double u, double z) { return P(p.a + d * u, z); };
        if (opt.framing) {
            const double plate = inches(1.5);
            auto plateRun = [&](double u0, double u1, double z, unsigned c) {
                if (u1 - u0 > 1)
                    B.member(at(u0, z + plate / 2), at(u1, z + plate / 2), N, Z, studD, plate, Surface::Lumber, c);
            };
            if (door) {
                plateRun(0, doorA, 0, kTreated);
                plateRun(doorZ, len, 0, kTreated);
            } else {
                plateRun(0, len, 0, kTreated);
            }
            plateRun(0, len, H - 2 * plate, kWood);
            plateRun(0, len, H - plate, kWood);
            std::vector<double> us;
            for (double u = inches(0.75); u < len - inches(0.75); u += inches(16))
                us.push_back(u);
            us.push_back(len - inches(0.75));
            for (double u : us) {
                if (door && u > doorA - inches(0.75) && u < doorZ + inches(0.75))
                    continue;
                B.member(at(u, plate), at(u, H - 2 * plate), N, Z, studD, inches(1.5), Surface::Lumber, kWood);
            }
            if (door) {
                for (double u : {doorA - inches(0.75), doorZ + inches(0.75)})
                    B.member(at(u, plate), at(u, H - 2 * plate), N, Z, studD, inches(1.5), Surface::Lumber, kWood);
                const double hd = p.twoBySix ? inches(9.25) : inches(7.25);
                B.member(at(doorA - inches(1.5), doorH + hd / 2), at(doorZ + inches(1.5), doorH + hd / 2), N, Z, studD, hd, Surface::Lumber, kWood);
            }
        } else {
            const unsigned c = p.finish == PartitionFinish::Osb ? 0xcfb487u : p.finish == PartitionFinish::None ? kWood : 0xf2f1ec;
            auto slab = [&](double u0, double u1, double z0, double z1) {
                if (u1 - u0 > 1 && z1 - z0 > 1)
                    B.box(at(u0, z0) - N * (th / 2), D * (u1 - u0), N * th, Z * (z1 - z0), Surface::Wall, c);
            };
            if (door) {
                slab(0, doorA, 0, H);
                slab(doorZ, len, 0, H);
                slab(doorA, doorZ, doorH, H);
                // The door, shut, in the middle of the wall
                B.box(at(doorA, 0) - N * inches(0.875), D * (doorZ - doorA), N * inches(1.75), Z * doorH, Surface::Trim, kDoor);
            } else {
                slab(0, len, 0, H);
            }
        }
    }

    // Bounds
    const double inf = std::numeric_limits<double>::infinity();
    mesh.min = {inf, inf, inf};
    mesh.max = {-inf, -inf, -inf};
    for (const Triangle &tr : mesh.triangles)
        for (const Vec3 &v : tr.p) {
            mesh.min = {std::min(mesh.min.x, v.x), std::min(mesh.min.y, v.y), std::min(mesh.min.z, v.z)};
            mesh.max = {std::max(mesh.max.x, v.x), std::max(mesh.max.y, v.y), std::max(mesh.max.z, v.z)};
        }
    if (mesh.triangles.empty())
        mesh.min = mesh.max = {};
    mesh.groundZ = 0;
    return mesh;
}

} // namespace hewn::barn
