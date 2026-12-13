#include "cabinets.h"

#include "geometry.h"
#include "mesh.h"

#include <algorithm>
#include <cmath>

namespace hewn {

namespace {
using K = FixtureKind;
double in(double v) { return units::inches(v); }

Polygon rect(double x0, double y0, double x1, double y1) { return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; }

// A row of one door or a pair, filling x0..x1, z0..z1.
void doors(std::vector<CabinetFront> &out, double x0, double x1, double z0, double z1, int hingeIfOne = -1)
{
    if (x1 - x0 > in(24.5)) {
        const double m = (x0 + x1) / 2;
        out.push_back({x0, m, z0, z1, FrontPart::Door, -1});
        out.push_back({m, x1, z0, z1, FrontPart::Door, +1});
    } else {
        out.push_back({x0, x1, z0, z1, FrontPart::Door, hingeIfOne});
    }
}

// A row of one drawer front, or two side by side on wide cabinets.
void drawers(std::vector<CabinetFront> &out, double x0, double x1, double z0, double z1, FrontPart part = FrontPart::Drawer)
{
    if (x1 - x0 >= in(30)) {
        const double m = (x0 + x1) / 2;
        out.push_back({x0, m, z0, z1, part});
        out.push_back({m, x1, z0, z1, part});
    } else {
        out.push_back({x0, x1, z0, z1, part});
    }
}

// A base cabinet's usual front: a drawer over doors (narrow ones are all door).
void baseFront(std::vector<CabinetFront> &out, double x0, double x1, double z0, double z1, FrontPart top = FrontPart::Drawer)
{
    if (x1 - x0 < in(11.9) && top == FrontPart::Drawer) {
        out.push_back({x0, x1, z0, z1, FrontPart::Door, -1});
        return;
    }
    drawers(out, x0, x1, z1 - in(6), z1, top);
    doors(out, x0, x1, z0, z1 - in(6));
}

// A stack of drawers: a shallow one on top and two deep ones.
void drawerStack(std::vector<CabinetFront> &out, double x0, double x1, double z0, double z1)
{
    const double top = z1 - in(6), mid = z0 + (top - z0) / 2;
    out.push_back({x0, x1, top, z1, FrontPart::Drawer});
    out.push_back({x0, x1, mid, top, FrontPart::Drawer});
    out.push_back({x0, x1, z0, mid, FrontPart::Drawer});
}

void mirror(CabinetShape &s, double w)
{
    auto flip = [w](Vec2 p) { return Vec2{w - p.x, p.y}; };
    auto flipPoly = [&](Polygon &poly) {
        for (Vec2 &p : poly)
            p = flip(p);
        std::reverse(poly.begin(), poly.end());
    };
    for (Polygon &p : s.body)
        flipPoly(p);
    for (Polygon &p : s.toeKick)
        flipPoly(p);
    for (Polygon &p : s.counter)
        flipPoly(p);
    flipPoly(s.outline);
    for (CabinetFace &face : s.faces) {
        const double len = face.length();
        const Vec2 a = flip(face.b), b = flip(face.a);
        face.a = a;
        face.b = b;
        face.normal.x = -face.normal.x;
        for (CabinetFront &fr : face.fronts) {
            const double x0 = len - fr.x1, x1 = len - fr.x0;
            fr.x0 = x0;
            fr.x1 = x1;
            fr.hinge = -fr.hinge;
        }
    }
}
} // namespace

bool isCabinet(FixtureKind k)
{
    switch (k) {
    case K::BaseCabinet: case K::SinkBase: case K::WallCabinet: case K::TallCabinet: case K::Island:
    case K::Vanity: case K::DoubleVanity:
    case K::DrawerBase: case K::BlindCornerBase: case K::LazySusanBase: case K::WallBlindCorner: case K::WallCorner:
    case K::WallOverFridge: case K::OvenCabinet: case K::LinenCabinet: case K::VanityDrawers:
        return true;
    default:
        return false;
    }
}

bool hasCountertop(FixtureKind k)
{
    switch (k) {
    case K::BaseCabinet: case K::SinkBase: case K::Island: case K::Vanity: case K::DoubleVanity:
    case K::DrawerBase: case K::BlindCornerBase: case K::LazySusanBase: case K::VanityDrawers:
        return true;
    default:
        return false;
    }
}

bool isCornerCabinet(FixtureKind k)
{
    return k == K::BlindCornerBase || k == K::LazySusanBase || k == K::WallBlindCorner || k == K::WallCorner;
}

QString cabinetStyleName(CabinetStyle s)
{
    switch (s) {
    case CabinetStyle::Shaker: return QStringLiteral("Shaker");
    case CabinetStyle::Slab: return QStringLiteral("Flat slab");
    case CabinetStyle::RaisedPanel: return QStringLiteral("Raised panel");
    case CabinetStyle::Glass: return QStringLiteral("Glass");
    }
    return {};
}

CabinetShape cabinetShape(const Fixture &f)
{
    CabinetShape s;
    const double W = f.width, D = f.depth, H = f.height, t = in(0.75);
    s.frontThickness = t;
    const bool counter = hasCountertop(f.kind);
    const bool wall = f.kind == K::WallCabinet || f.kind == K::WallBlindCorner || f.kind == K::WallCorner ||
                      f.kind == K::WallOverFridge || f.kind == K::RangeHood || f.kind == K::Microwave;
    s.toe = wall ? 0.0 : in(4);
    s.bodyTop = counter ? H - in(1.5) : H;
    const double z0 = s.toe, z1 = s.bodyTop;

    // The usual straight box: fronts on the face line, the counter 1" past it.
    auto box = [&](std::vector<CabinetFront> fronts) {
        const double face = counter ? D - in(1) : D;
        s.body.push_back(rect(0, 0, W, face - t));
        if (s.toe > 0)
            s.toeKick.push_back(rect(0, 0, W, face - in(3)));
        if (counter)
            s.counter.push_back(rect(0, 0, W, D));
        s.outline = rect(0, 0, W, D);
        s.faces.push_back({{0, face}, {W, face}, {0, 1}, std::move(fronts)});
    };

    std::vector<CabinetFront> fr;
    switch (f.kind) {
    case K::BaseCabinet:
        baseFront(fr, 0, W, z0, z1);
        box(fr);
        break;
    case K::SinkBase:
    case K::Vanity:
        baseFront(fr, 0, W, z0, z1, FrontPart::FalseFront);
        box(fr);
        break;
    case K::DoubleVanity: {
        // Sink cabinets at both ends, drawers between.
        const double mid = std::min(in(18), W / 4);
        const double a = (W - mid) / 2;
        baseFront(fr, 0, a, z0, z1, FrontPart::FalseFront);
        drawerStack(fr, a, a + mid, z0, z1);
        baseFront(fr, a + mid, W, z0, z1, FrontPart::FalseFront);
        box(fr);
        break;
    }
    case K::Island: {
        // Bays of up to 36", each a drawer over doors; the seating side is a plain panel.
        const int bays = std::max(1, int(std::ceil(W / in(36) - 1e-6)));
        for (int i = 0; i < bays; ++i)
            baseFront(fr, W * i / bays, W * (i + 1) / bays, z0, z1);
        box(fr);
        break;
    }
    case K::DrawerBase:
    case K::VanityDrawers:
        drawerStack(fr, 0, W, z0, z1);
        box(fr);
        break;
    case K::BlindCornerBase: {
        // The left part hides behind the cabinets of the other run.
        const double blind = std::min(in(24), W - in(9));
        fr.push_back({0, blind, z0, z1, FrontPart::Blind});
        baseFront(fr, blind, W, z0, z1);
        for (CabinetFront &c : fr)
            if (c.part == FrontPart::Door && W - blind <= in(24.5))
                c.hinge = +1;  // opens toward the blind side, to reach in
        box(fr);
        break;
    }
    case K::WallBlindCorner: {
        const double blind = std::min(in(12), W - in(9));
        fr.push_back({0, blind, z0, z1, FrontPart::Blind});
        doors(fr, blind, W, z0, z1, +1);
        box(fr);
        break;
    }
    case K::WallCabinet:
    case K::WallOverFridge:
        doors(fr, 0, W, z0, z1);
        box(fr);
        break;
    case K::TallCabinet: {
        const double split = z0 + (z1 - z0) * 0.5;
        doors(fr, 0, W, z0, split);
        doors(fr, 0, W, split, z1);
        box(fr);
        break;
    }
    case K::LinenCabinet: {
        const double d0 = std::min(z0 + in(28), z1 - in(30));
        doors(fr, 0, W, z0, d0);
        fr.push_back({0, W, d0, d0 + in(6), FrontPart::Drawer});
        fr.push_back({0, W, d0 + in(6), d0 + in(12), FrontPart::Drawer});
        doors(fr, 0, W, d0 + in(12), z1);
        box(fr);
        break;
    }
    case K::OvenCabinet: {
        // A drawer under a 30" wall oven, with doors over it.
        const double o0 = z0 + in(10), o1 = std::min(o0 + in(29), z1 - in(12));
        fr.push_back({0, W, z0, o0, FrontPart::Drawer});
        fr.push_back({0, W, o0, o1, FrontPart::Oven});
        doors(fr, 0, W, o1, z1);
        box(fr);
        break;
    }
    case K::LazySusanBase: {
        // An L around the inside corner, with a door on each side of the notch.
        const double leg = std::min({D - in(1), W - in(9), in(24)});  // face line of each leg
        const double face = leg - t;
        s.body.push_back(rect(0, 0, W, face));
        s.body.push_back(rect(0, face, face, D));
        s.toeKick.push_back(rect(0, 0, W, leg - in(3)));
        s.toeKick.push_back(rect(0, leg - in(3), leg - in(3), D));
        const double c = leg + in(1);
        s.counter.push_back(rect(0, 0, W, c));
        s.counter.push_back(rect(0, c, c, D));
        s.outline = {{0, 0}, {W, 0}, {W, c}, {c, c}, {c, D}, {0, D}};
        s.faces.push_back({{leg, leg}, {W, leg}, {0, 1}, {{0, W - leg, z0, z1, FrontPart::Door, +1}}});
        s.faces.push_back({{leg, D}, {leg, leg}, {1, 0}, {{0, D - leg, z0, z1, FrontPart::Door, -1}}});
        break;
    }
    case K::WallCorner: {
        // A diagonal corner cabinet: legs `leg` deep, one door across the angle.
        const double leg = std::min({in(12), W / 2, D / 2});
        const Vec2 a{leg, D}, b{W, leg};
        const Vec2 n = Vec2{1, 1}.normalized();
        s.outline = {{0, 0}, {W, 0}, b, a, {0, D}};
        s.body.push_back({{0, 0}, {W, 0}, b - n * t, a - n * t, {0, D}});
        s.faces.push_back({a, b, n, {}});
        doors(s.faces.back().fronts, 0, (b - a).length(), z0, z1, -1);
        break;
    }
    case K::RangeHood: {
        s.appliance = true;
        s.body.push_back(rect(0, 0, W, D));
        s.outline = rect(0, 0, W, D);
        break;
    }
    case K::Microwave: {
        s.appliance = true;
        s.body.push_back(rect(0, 0, W, D - t));
        s.outline = rect(0, 0, W, D);
        s.faces.push_back({{0, D}, {W, D}, {0, 1}, {{0, W, 0, H, FrontPart::Microwave}}});
        break;
    }
    default:
        s.body.push_back(rect(0, 0, W, D));
        s.outline = rect(0, 0, W, D);
        break;
    }
    if (f.mirrored && isCornerCabinet(f.kind))
        mirror(s, W);
    return s;
}

Vec2 cabinetToPlan(const Fixture &f, Vec2 local)
{
    const Vec2 fw = f.facing.normalized();
    const Vec2 right{-fw.y, fw.x};  // to your right as you face the cabinet
    const Vec2 origin = f.position - fw * (f.depth / 2) - right * (f.width / 2);
    return origin + right * local.x + fw * local.y;
}

Vec2 cabinetDirToPlan(const Fixture &f, Vec2 dir)
{
    const Vec2 fw = f.facing.normalized();
    const Vec2 right{-fw.y, fw.x};
    return right * dir.x + fw * dir.y;
}

namespace {

// A solid from a convex outline (plan coordinates), z0 to z1.
void prism(Mesh &mesh, Polygon poly, double z0, double z1, Surface s)
{
    if (poly.size() < 3 || z1 - z0 < 0.1)
        return;
    if (signedArea(poly) < 0)
        std::reverse(poly.begin(), poly.end());
    for (size_t i = 1; i + 1 < poly.size(); ++i) {
        mesh.triangles.push_back({{Vec3{poly[0].x, poly[0].y, z1}, Vec3{poly[i].x, poly[i].y, z1}, Vec3{poly[i + 1].x, poly[i + 1].y, z1}}, {0, 0, 1}, s});
        mesh.triangles.push_back({{Vec3{poly[0].x, poly[0].y, z0}, Vec3{poly[i + 1].x, poly[i + 1].y, z0}, Vec3{poly[i].x, poly[i].y, z0}}, {0, 0, -1}, s});
    }
    for (size_t i = 0; i < poly.size(); ++i) {
        const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
        if ((b - a).length() < 0.01)
            continue;
        const Vec3 n = normalize(Vec3{b.y - a.y, a.x - b.x, 0});
        const Vec3 A{a.x, a.y, z0}, B{b.x, b.y, z0}, C{b.x, b.y, z1}, E{a.x, a.y, z1};
        mesh.triangles.push_back({{A, B, C}, n, s});
        mesh.triangles.push_back({{A, C, E}, n, s});
    }
}

} // namespace

void addCabinetToMesh(const Fixture &f, double floorZ, Mesh &mesh)
{
    const CabinetShape s = cabinetShape(f);
    const double base = floorZ + f.elevation;
    auto plan = [&](const Polygon &local) {
        Polygon out;
        for (Vec2 p : local)
            out.push_back(cabinetToPlan(f, p));
        return out;
    };
    const Surface bodySurface = s.appliance ? Surface::Appliance : Surface::Cabinet;
    for (const Polygon &p : s.body)
        prism(mesh, plan(p), base + s.toe, base + s.bodyTop, bodySurface);
    for (const Polygon &p : s.toeKick)
        prism(mesh, plan(p), base, base + s.toe, Surface::Cabinet);
    for (const Polygon &p : s.counter)
        prism(mesh, plan(p), base + s.bodyTop, base + f.height, Surface::Counter);

    // Fronts: each is a box on the face line, built out toward the room.
    const double t = s.frontThickness, gap = in(1.0 / 16);
    for (const CabinetFace &face : s.faces) {
        const Vec2 a = cabinetToPlan(f, face.a), b = cabinetToPlan(f, face.b);
        const Vec2 u = (b - a).normalized(), n = cabinetDirToPlan(f, face.normal).normalized();
        // A box over x0..x1 along the face, z0..z1 (cabinet heights), n0..n1 out from the face line.
        auto slab = [&](double x0, double x1, double z0, double z1, double n0, double n1, Surface surf) {
            if (x1 - x0 < 0.5 || z1 - z0 < 0.5)
                return;
            prism(mesh, {a + u * x0 + n * n0, a + u * x1 + n * n0, a + u * x1 + n * n1, a + u * x0 + n * n1}, base + z0, base + z1, surf);
        };
        for (const CabinetFront &c : face.fronts) {
            const double x0 = c.x0 + gap, x1 = c.x1 - gap, z0 = c.z0 + gap, z1 = c.z1 - gap;
            const double w = x1 - x0, h = z1 - z0;
            if (c.part == FrontPart::Oven || c.part == FrontPart::Microwave) {
                slab(x0, x1, z0, z1, -t, 0, Surface::Appliance);
                const double m = in(2.5);
                const double gx1 = c.part == FrontPart::Microwave ? x0 + w * 0.7 : x1 - m;
                slab(x0 + m, gx1, z0 + m, z1 - (c.part == FrontPart::Oven ? in(6) : m), 0, in(0.1), Surface::Glass);
                if (c.part == FrontPart::Oven)
                    slab(x0 + in(3), x1 - in(3), z1 - in(4), z1 - in(3), in(0.5), in(1.5), Surface::Appliance);
                else
                    slab(x0 + w * 0.8, x0 + w * 0.8 + in(1), z0 + h * 0.2, z1 - h * 0.2, 0, in(0.5), Surface::Appliance);
                continue;
            }
            const CabinetStyle style = c.part == FrontPart::Blind ? CabinetStyle::Slab
                                    : (c.part != FrontPart::Door && f.cabinetStyle == CabinetStyle::Glass) ? CabinetStyle::Shaker
                                                                                                         : f.cabinetStyle;
            const double rail = std::min({in(2.25), w / 4, h / 4});
            switch (style) {
            case CabinetStyle::Slab:
                slab(x0, x1, z0, z1, -t, 0, Surface::Cabinet);
                break;
            case CabinetStyle::Glass:
                slab(x0 + rail, x1 - rail, z0 + rail, z1 - rail, -t * 0.5, -t * 0.4, Surface::Glass);
                [[fallthrough]];
            case CabinetStyle::Shaker:
            case CabinetStyle::RaisedPanel: {
                if (style != CabinetStyle::Glass)
                    slab(x0, x1, z0, z1, -t, -in(0.25), Surface::Cabinet);  // the recessed panel
                slab(x0, x0 + rail, z0, z1, -t, 0, Surface::Cabinet);  // stiles and rails
                slab(x1 - rail, x1, z0, z1, -t, 0, Surface::Cabinet);
                slab(x0 + rail, x1 - rail, z0, z0 + rail, -t, 0, Surface::Cabinet);
                slab(x0 + rail, x1 - rail, z1 - rail, z1, -t, 0, Surface::Cabinet);
                if (style == CabinetStyle::RaisedPanel && w > 4 * rail && h > 4 * rail) {
                    const double r = rail + in(0.75);
                    slab(x0 + r, x1 - r, z0 + r, z1 - r, -in(0.25), in(0.125), Surface::Cabinet);
                }
                break;
            }
            }
            // Pulls: across the top of drawers, upright by the opening edge of doors.
            const Surface metal = Surface::Appliance;
            if (c.part == FrontPart::Drawer) {
                const double len = std::clamp(w / 3, in(3), in(8));
                const double zc = h <= in(8) ? (z0 + z1) / 2 : z1 - in(2.5);
                const double xc = (x0 + x1) / 2;
                slab(xc - len / 2, xc + len / 2, zc - in(0.25), zc + in(0.25), 0, in(1), metal);
            } else if (c.part == FrontPart::Door) {
                const double hx = c.hinge > 0 ? x0 + in(1.75) : x1 - in(1.75);
                const double above = f.elevation + (z0 + z1) / 2;  // door centre above the floor
                const double len = std::min(in(4), h / 3);
                const double zA = above > in(48) ? z0 + in(2) : z1 - in(2) - len;
                slab(hx - in(0.25), hx + in(0.25), zA, zA + len, 0, in(1), metal);
            }
        }
    }
}

} // namespace hewn
