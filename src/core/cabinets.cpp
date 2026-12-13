#include "cabinets.h"

#include "geometry.h"
#include "mesh.h"

#include <algorithm>
#include <functional>
#include <map>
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
    case K::BaseFiller: case K::WallFiller: case K::TallFiller:
        return true;
    default:
        return false;
    }
}

bool isWallHung(FixtureKind k)
{
    return k == K::WallCabinet || k == K::WallBlindCorner || k == K::WallCorner || k == K::WallOverFridge || k == K::WallFiller ||
           k == K::RangeHood || k == K::Microwave || k == K::MedicineCabinet || k == K::TowelBar || k == K::GrabBar ||
           k == K::PaperHolder;
}

bool takesCrown(FixtureKind k)
{
    return (isCabinet(k) && isWallHung(k)) || k == K::TallCabinet || k == K::OvenCabinet || k == K::LinenCabinet || k == K::TallFiller;
}

QString cabinetCode(const Fixture &f)
{
    auto n = [](double mm) {
        const double v = mm / units::inches(1);
        return std::abs(v - std::round(v)) < 0.05 ? QString::number(std::lround(v)) : QString::number(v, 'f', 1);
    };
    const QString w = n(f.width), h = n(f.height), side = f.mirrored ? QStringLiteral("R") : QStringLiteral("L");
    switch (f.kind) {
    case K::BaseCabinet: return QStringLiteral("B") + w;
    case K::DrawerBase: return QStringLiteral("DB") + w;
    case K::SinkBase: return QStringLiteral("SB") + w;
    case K::BlindCornerBase: return QStringLiteral("BBC") + w + side;
    case K::LazySusanBase: return QStringLiteral("LS") + w;
    case K::Island: return QStringLiteral("ISL") + w;
    case K::WallCabinet: return QStringLiteral("W") + w + h;
    case K::WallBlindCorner: return QStringLiteral("WBC") + w + h + side;
    case K::WallCorner: return QStringLiteral("WDC") + w + h;
    case K::WallOverFridge: return QStringLiteral("W") + w + h + QStringLiteral("-24");
    case K::TallCabinet: return QStringLiteral("P") + w + h;
    case K::OvenCabinet: return QStringLiteral("OV") + w + h;
    case K::LinenCabinet: return QStringLiteral("LC") + w + h;
    case K::Vanity: return QStringLiteral("V") + w;
    case K::DoubleVanity: return QStringLiteral("VD") + w;
    case K::VanityDrawers: return QStringLiteral("VDB") + w;
    case K::BaseFiller: return QStringLiteral("BF") + w;
    case K::WallFiller: return QStringLiteral("WF") + w + h;
    case K::TallFiller: return QStringLiteral("TF") + w + h;
    default: return {};
    }
}

QString counterName(CounterKind k)
{
    switch (k) {
    case CounterKind::Quartz: return QStringLiteral("Quartz");
    case CounterKind::Granite: return QStringLiteral("Granite");
    case CounterKind::Laminate: return QStringLiteral("Laminate");
    case CounterKind::ButcherBlock: return QStringLiteral("Butcher block");
    case CounterKind::SolidSurface: return QStringLiteral("Solid surface");
    }
    return {};
}

unsigned counterColor(CounterKind k)
{
    switch (k) {
    case CounterKind::Quartz: return 0xeceae4;
    case CounterKind::Granite: return 0x5f5a56;
    case CounterKind::Laminate: return 0xd6cfc0;
    case CounterKind::ButcherBlock: return 0xb5854f;
    case CounterKind::SolidSurface: return 0xe4ded2;
    }
    return 0;
}

QString endPanelsName(EndPanels e)
{
    switch (e) {
    case EndPanels::Auto: return QStringLiteral("On open ends");
    case EndPanels::None: return QStringLiteral("None");
    case EndPanels::Left: return QStringLiteral("Left");
    case EndPanels::Right: return QStringLiteral("Right");
    case EndPanels::Both: return QStringLiteral("Both");
    }
    return {};
}

QString backsplashName(Backsplash b)
{
    switch (b) {
    case Backsplash::None: return QStringLiteral("None");
    case Backsplash::Short: return QStringLiteral("4\" splash");
    case Backsplash::FullHeight: return QStringLiteral("Tile to the wall cabinets");
    }
    return {};
}

QString counterEdgeName(CounterEdge e)
{
    switch (e) {
    case CounterEdge::Eased: return QStringLiteral("Eased");
    case CounterEdge::Bevel: return QStringLiteral("Bevel");
    case CounterEdge::HalfBullnose: return QStringLiteral("Half bullnose");
    case CounterEdge::FullBullnose: return QStringLiteral("Full bullnose");
    case CounterEdge::Ogee: return QStringLiteral("Ogee");
    case CounterEdge::Mitered: return QStringLiteral("Mitered 3\" apron");
    }
    return {};
}

bool takesSeatingOverhang(FixtureKind k)
{
    return k == K::Island || k == K::BaseCabinet || k == K::DrawerBase;
}

int seatingStools(const Fixture &f)
{
    if (!takesSeatingOverhang(f.kind) || f.seatingOverhang < in(9.5))
        return 0;
    return int(std::floor((f.width + in(1)) / in(24)));
}

bool hasCountertop(FixtureKind k)
{
    switch (k) {
    case K::BaseCabinet: case K::SinkBase: case K::Island: case K::Vanity: case K::DoubleVanity:
    case K::DrawerBase: case K::BlindCornerBase: case K::LazySusanBase: case K::VanityDrawers: case K::BaseFiller:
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
    const bool wall = isWallHung(f.kind);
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
            s.counter.push_back(rect(0, takesSeatingOverhang(f.kind) ? -f.seatingOverhang : 0, W, D));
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
    case K::BaseFiller:
    case K::WallFiller:
    case K::TallFiller:
        fr.push_back({0, W, z0, z1, FrontPart::Panel});
        box(fr);
        break;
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

CabinetSides cabinetSides(const Project &p, const Fixture &f)
{
    CabinetSides out;
    if (!isCabinet(f.kind))
        return out;
    const double probeY = std::min(f.depth, in(24)) / 2;
    const double z0 = f.elevation, z1 = f.elevation + f.height;
    for (int side = 0; side < 2; ++side) {
        const Vec2 probe = cabinetToPlan(f, {side == 0 ? -in(1.5) : f.width + in(1.5), probeY});
        for (const Wall &w : p.walls()) {
            if (w.level != f.level)
                continue;
            const Vec2 d = w.end - w.start;
            const double len = d.length();
            if (len < 1)
                continue;
            const double t = std::clamp(dot(probe - w.start, d) / (len * len), 0.0, 1.0);
            if ((probe - (w.start + d * t)).length() < w.thickness / 2 + in(2))
                out.wall[side] = true;
        }
        bool covered = out.wall[side];
        for (const Fixture &g : p.fixtures()) {
            if (covered)
                break;
            if (g.id == f.id || g.level != f.level || isElectrical(g.kind) || isFurniture(g.kind))
                continue;
            if (g.elevation >= z1 - in(1) || g.elevation + g.height <= z0 + in(1))
                continue;
            covered = containsPoint(g.outline(), probe);
        }
        out.exposed[side] = !covered;
    }
    switch (f.endPanels) {
    case EndPanels::Auto:
        out.panel[0] = out.exposed[0];
        out.panel[1] = out.exposed[1];
        break;
    case EndPanels::None: break;
    case EndPanels::Left: out.panel[0] = true; break;
    case EndPanels::Right: out.panel[1] = true; break;
    case EndPanels::Both: out.panel[0] = out.panel[1] = true; break;
    }
    // Corner cabinets' corner side is against the other run, fillers are trim themselves.
    if (f.kind == K::BaseFiller || f.kind == K::WallFiller || f.kind == K::TallFiller)
        out.panel[0] = out.panel[1] = false;
    if (f.kind == K::LazySusanBase || f.kind == K::WallCorner)
        out.panel[f.mirrored ? 1 : 0] = false;
    return out;
}

double backsplashTop(const Project &p, const Fixture &f)
{
    double top = f.elevation + f.height + in(18);
    const Polygon mine = f.outline();
    for (const Fixture &g : p.fixtures()) {
        if (g.level != f.level || !isWallHung(g.kind) || g.elevation < f.elevation + f.height)
            continue;
        // A wall cabinet over this one: tile up to its bottom.
        bool over = false;
        for (Vec2 q : g.outline())
            over |= containsPoint(mine, q);
        over |= containsPoint(mine, g.position);
        if (over)
            top = std::min(top, g.elevation);
    }
    return std::max(top, f.elevation + f.height + in(4));
}

void addDishwasherTop(const Project &p, const Fixture &f, double floorZ, Mesh &mesh)
{
    // The cabinet with a counter on either side sets the top.
    const Fixture *next = nullptr;
    for (double x : {-in(3), f.width + in(3)}) {
        const Vec2 probe = cabinetToPlan(f, {x, f.depth / 2});
        for (const Fixture &g : p.fixtures())
            if (!next && g.id != f.id && g.level == f.level && hasCountertop(g.kind) && g.elevation < in(1) && containsPoint(g.outline(), probe))
                next = &g;
    }
    const double base = floorZ + f.elevation;
    const double top = next ? next->height : std::max(f.height + in(1.5), in(36));
    auto plan = [&](const Polygon &local) {
        Polygon out;
        for (Vec2 q : local)
            out.push_back(cabinetToPlan(f, q));
        return out;
    };
    const size_t from = mesh.triangles.size();
    prism(mesh, plan(rect(0, 0, f.width, f.depth)), base + f.height, base + top, Surface::Counter);
    const Backsplash splash = next ? next->backsplash : Backsplash::Short;
    if (splash != Backsplash::None) {
        const bool full = splash == Backsplash::FullHeight;
        Fixture as = next ? *next : f;
        as.position = f.position;
        as.facing = f.facing;
        as.width = f.width;
        as.depth = f.depth;
        const double splashTop = full ? backsplashTop(p, as) : top + in(4);
        const size_t s0 = mesh.triangles.size();
        prism(mesh, plan(rect(0, 0, f.width, full ? in(0.375) : in(0.75))), base + top, floorZ + splashTop, full ? Surface::Wall : Surface::Counter);
        if (full)
            for (size_t i = s0; i < mesh.triangles.size(); ++i)
                mesh.triangles[i].color = 0xe9e4da;
    }
    if (next && !p.exterior.partColors.count(surfaceKey(Surface::Counter)))
        for (size_t i = from; i < mesh.triangles.size(); ++i)
            if (mesh.triangles[i].surface == Surface::Counter)
                mesh.triangles[i].color = counterColor(next->counter);
}

void addCabinetToMesh(const Project &p, const Fixture &f, double floorZ, Mesh &mesh)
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
    // The countertop in its material's colour, unless a counter colour was picked in 3D.
    const bool picked = p.exterior.partColors.count(surfaceKey(Surface::Counter)) > 0;
    const size_t counterStart = mesh.triangles.size();
    for (const Polygon &c : s.counter)
        prism(mesh, plan(c), base + s.bodyTop, base + f.height, Surface::Counter);
    if (!s.counter.empty() && f.backsplash != Backsplash::None && f.kind != K::Island) {
        // Along the back of the counter: a 4" splash, or tile up to the wall cabinets.
        const double W = f.width;
        const bool full = f.backsplash == Backsplash::FullHeight;
        const double top = full ? backsplashTop(p, f) - f.elevation : f.height + in(4);
        const double t = full ? in(0.375) : in(0.75);
        const Surface surf = full ? Surface::Wall : Surface::Counter;
        const size_t from = mesh.triangles.size();
        prism(mesh, plan(rect(0, 0, W, t)), base + f.height, base + top, surf);
        if (f.kind == K::LazySusanBase)  // and along the other wall
            prism(mesh, plan(f.mirrored ? rect(W - t, t, W, f.depth) : rect(0, t, t, f.depth)), base + f.height, base + top, surf);
        if (full)
            for (size_t i = from; i < mesh.triangles.size(); ++i)
                mesh.triangles[i].color = 0xe9e4da;  // tile
    }
    if (!picked)
        for (size_t i = counterStart; i < mesh.triangles.size(); ++i)
            if (mesh.triangles[i].surface == Surface::Counter)
                mesh.triangles[i].color = counterColor(f.counter);

    // Trim: end panels, scribe, crown and light rail.
    const CabinetSides sides = cabinetSides(p, f);
    const double W = f.width, D = f.depth;
    const double faceY = s.faces.empty() ? D : std::max(s.faces.front().a.y, s.faces.front().b.y);
    for (int side = 0; side < 2; ++side) {
        const double x0 = side == 0 ? -in(0.75) : W, x1 = side == 0 ? 0.0 : W + in(0.75);
        if (sides.panel[side])
            prism(mesh, plan(rect(x0, 0, x1, std::min(faceY, D))), base, base + s.bodyTop, Surface::Cabinet);  // to the floor, over the toe kick
        if (sides.wall[side] && !s.faces.empty()) {
            const double sx0 = side == 0 ? 0.0 : W - in(0.25), sx1 = side == 0 ? in(0.25) : W;
            prism(mesh, plan(rect(sx0, faceY, sx1, faceY + in(0.75))), base + s.toe, base + s.bodyTop, Surface::Cabinet);
        }
    }
    if (f.crown && takesCrown(f.kind)) {
        // A stepped crown: a 1 1/2" band 1" proud, then 2" more stepping out to 2 1/2".
        const double l0 = sides.exposed[0] ? -in(1) : 0.0, r0 = sides.exposed[1] ? W + in(1) : W;
        const double l1 = sides.exposed[0] ? -in(2.5) : 0.0, r1 = sides.exposed[1] ? W + in(2.5) : W;
        prism(mesh, plan(rect(l0, 0, r0, faceY + in(1))), base + s.bodyTop, base + s.bodyTop + in(1.5), Surface::Cabinet);
        prism(mesh, plan(rect(l1, 0, r1, faceY + in(2.5))), base + s.bodyTop + in(1.5), base + s.bodyTop + in(3.5), Surface::Cabinet);
    }
    if (f.lightRail && isWallHung(f.kind) && isCabinet(f.kind) && !s.faces.empty())
        prism(mesh, plan(rect(0, faceY - in(0.75), W, faceY + in(0.25))), base - in(1.5), base, Surface::Cabinet);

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
            const CabinetStyle style = c.part == FrontPart::Blind || c.part == FrontPart::Panel ? CabinetStyle::Slab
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

namespace {

double segmentDistance(Vec2 p, Vec2 a, Vec2 b)
{
    const Vec2 ab = b - a;
    const double len2 = dot(ab, ab);
    const double t = len2 > 0 ? std::clamp(dot(p - a, ab) / len2, 0.0, 1.0) : 0.0;
    const Vec2 c = a + ab * t;
    return (p - c).length();
}

} // namespace

std::vector<CountertopPiece> countertopTakeoff(const Project &p)
{
    struct Top {
        const Fixture *f;
        std::vector<Polygon> polys;
        int material;  // -1: takes its neighbour's (a dishwasher)
        bool vanity;
    };
    std::vector<Top> tops;
    for (const Fixture &f : p.fixtures()) {
        if (f.elevation > in(1) || f.phase == Phase::Existing || f.phase == Phase::Demolish)
            continue;
        Top t{&f, {}, int(f.counter), f.kind == K::Vanity || f.kind == K::DoubleVanity || f.kind == K::VanityDrawers};
        if (f.kind == K::Dishwasher) {
            t.polys.push_back({cabinetToPlan(f, {0, 0}), cabinetToPlan(f, {f.width, 0}), cabinetToPlan(f, {f.width, f.depth}), cabinetToPlan(f, {0, f.depth})});
            t.material = -1;
        } else if (isCabinet(f.kind) && hasCountertop(f.kind)) {
            for (const Polygon &c : cabinetShape(f).counter) {
                Polygon poly;
                for (Vec2 v : c)
                    poly.push_back(cabinetToPlan(f, v));
                t.polys.push_back(poly);
            }
        }
        if (!t.polys.empty())
            tops.push_back(std::move(t));
    }
    const size_t n = tops.size();
    std::vector<size_t> parent(n);
    for (size_t i = 0; i < n; ++i)
        parent[i] = i;
    std::function<size_t(size_t)> root = [&](size_t i) { return parent[i] == i ? i : parent[i] = root(parent[i]); };
    auto inside = [&](size_t j, Vec2 q) {
        for (const Polygon &poly : tops[j].polys)
            if (containsPoint(poly, q))
                return true;
        return false;
    };
    // Boxes, to only look at what is near each top.
    struct Box { Vec2 lo, hi; };
    auto boxOf = [](const std::vector<Polygon> &polys, double grow) {
        Box b{{1e300, 1e300}, {-1e300, -1e300}};
        for (const Polygon &poly : polys)
            for (Vec2 v : poly)
                b.lo = {std::min(b.lo.x, v.x), std::min(b.lo.y, v.y)}, b.hi = {std::max(b.hi.x, v.x), std::max(b.hi.y, v.y)};
        b.lo = b.lo - Vec2{grow, grow}, b.hi = b.hi + Vec2{grow, grow};
        return b;
    };
    auto overlaps = [](const Box &a, const Box &b) { return a.lo.x <= b.hi.x && b.lo.x <= a.hi.x && a.lo.y <= b.hi.y && b.lo.y <= a.hi.y; };
    std::vector<Box> boxes;
    for (const Top &t : tops)
        boxes.push_back(boxOf(t.polys, in(2)));
    // Walk every edge of every top in 1" steps, a half inch outside it.
    std::vector<double> finished(n, 0.0);
    const double step = in(1);
    for (size_t i = 0; i < n; ++i) {
        const Id level = tops[i].f->level;
        std::vector<size_t> nearTops;
        for (size_t j = 0; j < n; ++j)
            if (j != i && tops[j].f->level == level && overlaps(boxes[i], boxes[j]))
                nearTops.push_back(j);
        std::vector<const Wall *> nearWalls;
        for (const Wall &w : p.walls()) {
            if (w.level != level)
                continue;
            const Box wb = boxOf({{w.start, w.end}}, w.thickness / 2 + in(2));
            if (overlaps(boxes[i], wb))
                nearWalls.push_back(&w);
        }
        std::vector<const Fixture *> nearTall;
        for (const Fixture &g : p.fixtures())
            if (g.level == level && g.id != tops[i].f->id &&
                (g.kind == K::Refrigerator || g.kind == K::TallCabinet || g.kind == K::OvenCabinet || g.kind == K::LinenCabinet || g.kind == K::TallFiller) &&
                overlaps(boxes[i], boxOf({g.outline()}, 0)))
                nearTall.push_back(&g);
        for (const Polygon &poly : tops[i].polys) {
            for (size_t e = 0; e < poly.size(); ++e) {
                const Vec2 a = poly[e], b = poly[(e + 1) % poly.size()];
                const double len = (b - a).length();
                if (len < 1)
                    continue;
                const Vec2 dir = (b - a) * (1.0 / len);
                Vec2 out{dir.y, -dir.x};
                const Vec2 mid = (a + b) * 0.5;
                if (containsPoint(poly, mid + out * in(0.5)))
                    out = out * -1.0;
                const int samples = std::max(1, int(std::round(len / step)));
                for (int k = 0; k < samples; ++k) {
                    const Vec2 q = a + dir * (len * (k + 0.5) / samples) + out * in(0.5);
                    if (inside(i, q))
                        continue;  // inside its own other part (an L corner)
                    bool shared = false;
                    for (size_t j : nearTops)
                        if (inside(j, q)) {
                            shared = true;
                            const int mi = tops[i].material, mj = tops[j].material;
                            if (mi < 0 || mj < 0 || (mi == mj && tops[i].vanity == tops[j].vanity))
                                parent[root(i)] = root(j);
                            break;
                        }
                    if (shared)
                        continue;
                    bool against = false;
                    for (const Wall *w : nearWalls)
                        if (segmentDistance(q, w->start, w->end) <= w->thickness / 2 + in(1)) {
                            against = true;
                            break;
                        }
                    for (const Fixture *g : nearTall)
                        if (!against && containsPoint(g->outline(), q))
                            against = true;
                    if (!against)
                        finished[i] += len / samples;
                }
            }
        }
    }
    std::map<size_t, CountertopPiece> pieces;
    std::map<size_t, bool> hasMaterial;
    for (size_t i = 0; i < n; ++i) {
        CountertopPiece &pc = pieces[root(i)];
        const Fixture &f = *tops[i].f;
        if (tops[i].material >= 0 && !hasMaterial[root(i)]) {
            hasMaterial[root(i)] = true;
            pc.material = CounterKind(tops[i].material);
            pc.edge = f.counterEdge;
            pc.vanity = tops[i].vanity;
        }
        pc.cabinets.push_back(f.id);
        for (const Polygon &poly : tops[i].polys)
            pc.area += std::abs(area(poly));
        pc.finishedEdge += finished[i];
        if (f.kind == K::SinkBase || f.kind == K::Vanity)
            ++pc.sinkCutouts;
        if (f.kind == K::DoubleVanity)
            pc.sinkCutouts += 2;
        if (f.backsplash == Backsplash::Short && f.kind != K::Island && f.kind != K::Dishwasher)
            pc.splashLength += f.width;
        pc.seats += seatingStools(f);
        if (pc.room.isEmpty())
            for (const Room &r : p.rooms())
                if (r.level == f.level && containsPoint(r.boundary, f.position)) {
                    pc.room = r.name;
                    break;
                }
    }
    std::vector<CountertopPiece> out;
    for (auto &[k, pc] : pieces) {
        // A top that is only a dishwasher has nothing over it to quote.
        bool real = false;
        for (Id id : pc.cabinets)
            if (const Fixture *f = p.fixture(id); f && f->kind != K::Dishwasher)
                real = true;
        if (real)
            out.push_back(pc);
    }
    std::sort(out.begin(), out.end(), [](const CountertopPiece &a, const CountertopPiece &b) {
        if (a.vanity != b.vanity)
            return !a.vanity;
        return a.area > b.area;
    });
    return out;
}

} // namespace hewn
