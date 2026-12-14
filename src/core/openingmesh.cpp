#include "openingmesh.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace hewn {

namespace {

const double kIn = units::inches(1);

// A point on the face of a wall: `s` along it from its start, `z` up.
struct Pt {
    double s, z;
};

double dot3(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// Builds solids in a wall's own frame: along the wall, across it (depth from
// the centre line, toward the wall's left side) and up.
class Builder {
public:
    Builder(Mesh &mesh, const Wall &w)
        : m(mesh), start(w.start), dir((w.end - w.start).normalized()), n(dir.perpendicular())
    {
    }

    Vec3 at(double s, double depth, double z) const
    {
        const Vec2 p = start + dir * s + n * depth;
        return {p.x, p.y, z};
    }

    // A convex polygon in the wall's plane, standing from depth - half to depth + half.
    void prism(const std::vector<Pt> &poly, double depth, double half, Surface surface, unsigned color = 0)
    {
        if (poly.size() < 3 || half <= 0)
            return;
        double cs = 0, cz = 0;
        for (const Pt &p : poly)
            cs += p.s, cz += p.z;
        cs /= poly.size(), cz /= poly.size();
        const Vec3 front{n.x, n.y, 0};
        for (size_t i = 1; i + 1 < poly.size(); ++i) {
            tri(at(poly[0].s, depth + half, poly[0].z), at(poly[i].s, depth + half, poly[i].z),
                at(poly[i + 1].s, depth + half, poly[i + 1].z), front, surface, color);
            tri(at(poly[0].s, depth - half, poly[0].z), at(poly[i].s, depth - half, poly[i].z),
                at(poly[i + 1].s, depth - half, poly[i + 1].z), front * -1.0, surface, color);
        }
        for (size_t i = 0; i < poly.size(); ++i) {
            const Pt p = poly[i], q = poly[(i + 1) % poly.size()];
            const double ds = q.s - p.s, dz = q.z - p.z;
            if (std::abs(ds) + std::abs(dz) < 0.01)
                continue;
            // The edge's normal in the plane, away from the middle.
            double ns = dz, nz = -ds;
            if (ns * ((p.s + q.s) / 2 - cs) + nz * ((p.z + q.z) / 2 - cz) < 0)
                ns = -ns, nz = -nz;
            const Vec3 want{dir.x * ns, dir.y * ns, nz};
            const Vec3 a = at(p.s, depth - half, p.z), b = at(q.s, depth - half, q.z);
            const Vec3 c = at(q.s, depth + half, q.z), d = at(p.s, depth + half, p.z);
            tri(a, b, c, want, surface, color);
            tri(a, c, d, want, surface, color);
        }
    }

    void box(double s0, double s1, double z0, double z1, double depth, double half, Surface surface, unsigned color = 0)
    {
        if (s1 - s0 < 0.5 || z1 - z0 < 0.5)
            return;
        prism({{s0, z0}, {s1, z0}, {s1, z1}, {s0, z1}}, depth, half, surface, color);
    }

    // A straight bar of width `width` from p to q, in the wall's plane.
    void bar(Pt p, Pt q, double width, double depth, double half, Surface surface, unsigned color = 0)
    {
        const double ds = q.s - p.s, dz = q.z - p.z, len = std::hypot(ds, dz);
        if (len < 1)
            return;
        const double os = -dz / len * width / 2, oz = ds / len * width / 2;
        prism({{p.s + os, p.z + oz}, {q.s + os, q.z + oz}, {q.s - os, q.z - oz}, {p.s - os, p.z - oz}}, depth, half, surface, color);
    }

private:
    void tri(Vec3 a, Vec3 b, Vec3 c, Vec3 want, Surface surface, unsigned color)
    {
        Vec3 nn = cross(b - a, c - a);
        if (dot3(nn, nn) < 1e-6)
            return;  // degenerate
        if (dot3(nn, want) < 0) {
            std::swap(b, c);
            nn = nn * -1.0;
        }
        Triangle t{{a, b, c}, normalize(nn), surface};
        t.color = color;
        m.triangles.push_back(t);
    }

    Mesh &m;
    Vec2 start, dir, n;
};

// A half or whole ellipse, sampled: centre (cs, cz), radii rs and rz, from angle
// 0 (the right end) round to `sweep`.
std::vector<Pt> ellipse(double cs, double cz, double rs, double rz, double sweep, int steps)
{
    std::vector<Pt> out;
    for (int i = 0; i <= steps; ++i) {
        const double t = sweep * i / steps;
        out.push_back({cs + rs * std::cos(t), cz + rz * std::sin(t)});
    }
    return out;
}

// A band between two sampled curves with the same number of points.
void band(Builder &B, const std::vector<Pt> &outer, const std::vector<Pt> &inner, double depth, double half, Surface s,
          unsigned color = 0)
{
    for (size_t i = 0; i + 1 < outer.size() && i + 1 < inner.size(); ++i)
        B.prism({outer[i], outer[i + 1], inner[i + 1], inner[i]}, depth, half, s, color);
}

// Grilles in one pane of glass, by the opening's pattern. `role` says which sash
// of a hung window the pane is, so patterns can treat the top sash differently.
enum class Pane { Whole, Upper, Lower };

void grilles(Builder &B, const Opening &o, double x0, double x1, double y0, double y1, double depth, Pane role)
{
    const double barW = 0.75 * kIn, h = 0.5 * kIn;
    const double w = x1 - x0, ht = y1 - y0;
    if (w < 4 * kIn || ht < 4 * kIn)
        return;
    auto vertical = [&](double s, double q0, double q1) { B.box(s - barW / 2, s + barW / 2, q0, q1, depth, h, Surface::Trim); };
    auto horizontal = [&](double z, double p0, double p1) { B.box(p0, p1, z - barW / 2, z + barW / 2, depth, h, Surface::Trim); };
    auto colonial = [&](double p0, double p1, double q0, double q1, int rows, int cols = 0) {
        if (!cols)
            cols = std::clamp(int(std::lround((p1 - p0) / (12 * kIn))), 2, 4);
        for (int c = 1; c < cols; ++c)
            vertical(p0 + (p1 - p0) * c / cols, q0, q1);
        for (int r = 1; r < rows; ++r)
            horizontal(q0 + (q1 - q0) * r / rows, p0, p1);
    };
    switch (o.gridPattern) {
    case GridPattern::Colonial:
        colonial(x0, x1, y0, y1, role == Pane::Whole ? std::clamp(int(std::lround(ht / (14 * kIn))), 2, 5) : 2);
        break;
    case GridPattern::Prairie: {
        const double d = std::min({4 * kIn, w / 5, ht / 5});
        vertical(x0 + d, y0, y1);
        vertical(x1 - d, y0, y1);
        if (role != Pane::Lower)
            horizontal(y1 - d, x0, x1);
        if (role != Pane::Upper)
            horizontal(y0 + d, x0, x1);
        break;
    }
    case GridPattern::TopOnly:
        if (role == Pane::Upper)
            colonial(x0, x1, y0, y1, 2);
        else if (role == Pane::Whole) {
            const double split = y1 - ht / 3;
            horizontal(split, x0, x1);
            colonial(x0, x1, split, y1, 1);
        }
        break;
    case GridPattern::Craftsman:
        if (role == Pane::Upper)
            colonial(x0, x1, y0, y1, 1, 3);
        else if (role == Pane::Whole) {
            const double split = y1 - ht / 3;
            horizontal(split, x0, x1);
            colonial(x0, x1, split, y1, 1, 3);
        }
        break;
    case GridPattern::Diamond: {
        // Bars at 45 degrees both ways, clipped to the pane.
        const double pitch = std::clamp(w / 3, 6 * kIn, 10 * kIn);
        for (int way : {1, -1}) {
            // Lines z = way * s + k through the pane.
            const double kMin = way > 0 ? y0 - x1 : y0 + x0, kMax = way > 0 ? y1 - x0 : y1 + x1;
            const double first = kMin + std::fmod(kMax - kMin, pitch) / 2;
            for (double k = first; k <= kMax + 0.5; k += pitch) {
                double s0, s1;
                if (way > 0)
                    s0 = std::max(x0, y0 - k), s1 = std::min(x1, y1 - k);
                else
                    s0 = std::max(x0, k - y1), s1 = std::min(x1, k - y0);
                if (s1 - s0 < 1 * kIn)
                    continue;
                B.bar({s0, way * s0 + k}, {s1, way * s1 + k}, barW, depth, h, Surface::Trim);
            }
        }
        break;
    }
    }
}

// The glass and frames of an arch-top or round window, and the wall that fills
// the corners of its rectangular hole.
void curvedWindow(Builder &B, const Opening &o, double a, double b, double bottom, double top, double half, bool grids)
{
    const double jamb = 0.75 * kIn, rail = 1.75 * kIn, sashDepth = 0.75 * kIn;
    const bool round = o.windowStyle == WindowStyle::Round;
    const double cs = (a + b) / 2, rs = (b - a) / 2;
    double cz, rz;
    if (round) {
        cz = (bottom + top) / 2;
        rz = (top - bottom) / 2;
    } else {
        rz = std::min(rs, std::max(0.0, top - bottom - 6 * kIn));
        cz = top - rz;
    }
    const int steps = 24;
    const double pi = std::numbers::pi;
    auto curve = [&](double sweepFrom, double inset) {
        std::vector<Pt> pts = ellipse(cs, cz, rs - inset, rz - inset, pi, steps);
        if (sweepFrom != 0)
            for (Pt &p : pts)
                p = {cs - (p.s - cs), cz - (p.z - cz)};  // the lower half: turned half way round
        return pts;
    };
    for (int halfTurn = 0; halfTurn < (round ? 2 : 1); ++halfTurn) {
        const double from = halfTurn ? pi : 0;
        const double edge = halfTurn ? bottom : top;
        const std::vector<Pt> outer = curve(from, 0);
        // Wall in the corners: strips from the curve to the head (or the floor of the hole).
        for (size_t i = 0; i + 1 < outer.size(); ++i)
            B.prism({outer[i], outer[i + 1], {outer[i + 1].s, edge}, {outer[i].s, edge}}, 0, half, Surface::Wall);
        band(B, outer, curve(from, jamb), 0, half, Surface::Trim);                               // jamb
        band(B, curve(from, jamb), curve(from, jamb + rail), 0, sashDepth, Surface::Trim);       // sash
        const std::vector<Pt> glass = curve(from, jamb + rail * 0.5);
        for (size_t i = 0; i + 1 < glass.size(); ++i)
            B.prism({{cs, cz}, glass[i], glass[i + 1]}, 0, 3.0, Surface::Glass);
    }
    if (!round) {
        // The square part under the arch: jambs, sill, sash and a bar at the spring line.
        B.box(a, a + jamb, bottom, cz, 0, half, Surface::Trim);
        B.box(b - jamb, b, bottom, cz, 0, half, Surface::Trim);
        B.box(a + jamb, b - jamb, bottom, bottom + jamb, 0, half, Surface::Trim);
        const double a0 = a + jamb, a1 = b - jamb, z0 = bottom + jamb;
        if (cz - z0 > 2 * rail) {
            B.box(a0, a0 + rail, z0, cz, 0, sashDepth, Surface::Trim);
            B.box(a1 - rail, a1, z0, cz, 0, sashDepth, Surface::Trim);
            B.box(a0 + rail, a1 - rail, z0, z0 + rail, 0, sashDepth, Surface::Trim);
            B.box(a0 + rail, a1 - rail, cz - rail / 2, cz + rail / 2, 0, sashDepth, Surface::Trim);
            B.box(a0, a1, z0, cz, 0, 3.0, Surface::Glass);
            if (grids)
                grilles(B, o, a0 + rail, a1 - rail, z0 + rail, cz - rail / 2, 0, Pane::Lower);
        }
    }
    if (grids) {
        // Spokes from the middle of the arch (a sunburst); a round window gets a cross.
        const double barW = 0.75 * kIn, inner = jamb + rail;
        if (round) {
            B.box(cs - barW / 2, cs + barW / 2, cz - rz + inner, cz + rz - inner, 0, 0.5 * kIn, Surface::Trim);
            B.box(cs - rs + inner, cs + rs - inner, cz - barW / 2, cz + barW / 2, 0, 0.5 * kIn, Surface::Trim);
        } else {
            for (double t : {pi / 4, pi / 2, 3 * pi / 4})
                B.bar({cs, cz}, {cs + (rs - inner) * std::cos(t), cz + (rz - inner) * std::sin(t)}, barW, 0, 0.5 * kIn,
                      Surface::Trim);
        }
    }
}

void addWindowUnit(Builder &B, const Opening &o, double a, double b, double bottom, double top, double half)
{
    if (o.windowStyle == WindowStyle::ArchTop || o.windowStyle == WindowStyle::Round) {
        curvedWindow(B, o, a, b, bottom, top, half, o.grids);
        return;
    }
    const double jamb = 0.75 * kIn;
    B.box(a, a + jamb, bottom, top, 0, half, Surface::Trim);
    B.box(b - jamb, b, bottom, top, 0, half, Surface::Trim);
    B.box(a + jamb, b - jamb, top - jamb, top, 0, half, Surface::Trim);
    B.box(a + jamb, b - jamb, bottom, bottom + jamb, 0, half, Surface::Trim);  // sill
    const double a0 = a + jamb, a1 = b - jamb, z0 = bottom + jamb, zTop = top - jamb;
    const double sashDepth = 0.75 * kIn, rail = 2.25 * kIn;
    auto frame = [&](double s0, double s1, double q0, double q1, double depth, double r) {
        B.box(s0, s0 + r, q0, q1, depth, sashDepth, Surface::Trim);
        B.box(s1 - r, s1, q0, q1, depth, sashDepth, Surface::Trim);
        B.box(s0 + r, s1 - r, q0, q0 + r, depth, sashDepth, Surface::Trim);
        B.box(s0 + r, s1 - r, q1 - r, q1, depth, sashDepth, Surface::Trim);
    };
    struct GlassPane {
        double x0, x1, y0, y1;
        Pane role;
    };
    std::vector<GlassPane> panes;
    switch (o.windowStyle) {
    case WindowStyle::Fixed:
        frame(a0, a1, z0, zTop, 0, 1.5 * kIn);
        panes.push_back({a0 + 1.5 * kIn, a1 - 1.5 * kIn, z0 + 1.5 * kIn, zTop - 1.5 * kIn, Pane::Whole});
        break;
    case WindowStyle::Casement:
    case WindowStyle::Awning:
    case WindowStyle::Hopper: {
        // A frame, and the sash inside it standing a little to the outside. An
        // awning's sash has a deeper bottom rail, a hopper's a deeper top one.
        const double f = 1.0 * kIn;
        frame(a0, a1, z0, zTop, 0, f);
        const double s0 = a0 + f, s1 = a1 - f, q0 = z0 + f, q1 = zTop - f;
        const double lowRail = o.windowStyle == WindowStyle::Awning ? 3 * kIn : rail;
        const double highRail = o.windowStyle == WindowStyle::Hopper ? 3 * kIn : rail;
        B.box(s0, s0 + rail, q0, q1, 0.25 * kIn, sashDepth, Surface::Trim);
        B.box(s1 - rail, s1, q0, q1, 0.25 * kIn, sashDepth, Surface::Trim);
        B.box(s0 + rail, s1 - rail, q0, q0 + lowRail, 0.25 * kIn, sashDepth, Surface::Trim);
        B.box(s0 + rail, s1 - rail, q1 - highRail, q1, 0.25 * kIn, sashDepth, Surface::Trim);
        panes.push_back({s0 + rail, s1 - rail, q0 + lowRail, q1 - highRail, Pane::Whole});
        break;
    }
    case WindowStyle::DoubleHung:
    case WindowStyle::SingleHung: {
        // A single hung's top sash is fixed in the frame's outer track; both look alike shut.
        const double mid = (z0 + zTop) / 2;
        frame(a0, a1, mid - 0.75 * kIn, zTop, sashDepth, rail);   // upper sash, outside
        frame(a0, a1, z0, mid + 0.75 * kIn, -sashDepth, rail);    // lower sash, inside
        panes.push_back({a0 + rail, a1 - rail, mid + rail, zTop - rail, Pane::Upper});
        panes.push_back({a0 + rail, a1 - rail, z0 + rail, mid - rail, Pane::Lower});
        break;
    }
    case WindowStyle::Sliding: {
        const double mid = (a0 + a1) / 2;
        frame(a0, mid + 0.75 * kIn, z0, zTop, sashDepth, rail);
        frame(mid - 0.75 * kIn, a1, z0, zTop, -sashDepth, rail);
        panes.push_back({a0 + rail, mid - rail, z0 + rail, zTop - rail, Pane::Whole});
        panes.push_back({mid + rail, a1 - rail, z0 + rail, zTop - rail, Pane::Whole});
        break;
    }
    case WindowStyle::ArchTop:
    case WindowStyle::Round:
        break;
    }
    if (o.grids)
        for (const GlassPane &p : panes)
            grilles(B, o, p.x0, p.x1, p.y0, p.y1, 0, p.role);
    B.box(a0, a1, z0, zTop, 0, 3.0, Surface::Glass);
}

const unsigned kPaintedWhite = 0xf3f1eb;
const unsigned kBarnWood = 0x8b6a4a;
const unsigned kDarkMetal = 0x2f2f2f;

// One door leaf, shut, in the opening's design: the slab, with panels, glass,
// louvers or planks and braces on both faces.
void doorLeaf(Builder &B, const Opening &o, DoorDesign design, double s0, double s1, double zb, double zt, double depth,
              double halfThick, unsigned color)
{
    const double w = s1 - s0, h = zt - zb;
    if (w < 2 * kIn || h < 2 * kIn)
        return;
    const double stile = std::min(4.5 * kIn, w * 0.22), topRail = std::min(4.5 * kIn, h * 0.08);
    const double botRail = std::min(9 * kIn, h * 0.12), proud = 0.25 * kIn;
    const double p0 = s0 + stile, p1 = s1 - stile;
    // On both faces, standing `out` proud of the slab.
    auto onFaces = [&](double a0, double a1, double z0, double z1, double out, unsigned c) {
        for (double f : {-1.0, 1.0})
            B.box(a0, a1, z0, z1, depth + f * (halfThick + out / 2), out / 2, Surface::Trim, c);
    };
    auto barOnFaces = [&](Pt p, Pt q, double width, double out, unsigned c) {
        for (double f : {-1.0, 1.0})
            B.bar(p, q, width, depth + f * (halfThick + out / 2), out / 2, Surface::Trim, c);
    };
    auto raised = [&](double a0, double a1, double z0, double z1) {
        if (a1 - a0 > 2 * kIn && z1 - z0 > 2 * kIn)
            onFaces(a0, a1, z0, z1, proud, color);
    };
    // The slab with a glass light cut in it, or whole.
    auto slab = [&](double g0, double g1, double q0, double q1, bool glass) {
        if (!glass || g1 - g0 < 2 * kIn || q1 - q0 < 2 * kIn) {
            B.box(s0, s1, zb, zt, depth, halfThick, Surface::Trim, color);
            return;
        }
        B.box(s0, s1, zb, q0, depth, halfThick, Surface::Trim, color);
        B.box(s0, s1, q1, zt, depth, halfThick, Surface::Trim, color);
        B.box(s0, g0, q0, q1, depth, halfThick, Surface::Trim, color);
        B.box(g1, s1, q0, q1, depth, halfThick, Surface::Trim, color);
        B.box(g0, g1, q0, q1, depth, 3.0, Surface::Glass);
    };
    switch (design) {
    case DoorDesign::Flush:
        slab(0, 0, 0, 0, false);
        break;
    case DoorDesign::Panel: {
        slab(0, 0, 0, 0, false);
        const double h0 = zb + 9 * kIn, h1 = zt - 5 * kIn;
        if (p1 - p0 < 4 * kIn || h1 - h0 < 20 * kIn)
            break;
        const int count = 3;
        const double gap = 4 * kIn, each = (h1 - h0 - gap * (count - 1)) / count;
        for (int i = 0; i < count; ++i)
            raised(p0, p1, h0 + i * (each + gap), h0 + i * (each + gap) + each);
        break;
    }
    case DoorDesign::SixPanel: {
        // Two columns of three: short panels at the top, tall in the middle, a lock rail, then the bottom pair.
        slab(0, 0, 0, 0, false);
        const double mullion = std::min(4 * kIn, w * 0.14), gap = std::min(4 * kIn, h * 0.05);
        const double q0 = zb + botRail, q1 = zt - topRail, avail = q1 - q0 - 2 * gap;
        const double m0 = (s0 + s1) / 2 - mullion / 2, m1 = (s0 + s1) / 2 + mullion / 2;
        const double bottomH = avail * 0.36, middleH = avail * 0.44;
        const double rows[3][2] = {{q0, q0 + bottomH}, {q0 + bottomH + gap, q0 + bottomH + gap + middleH},
                                   {q0 + bottomH + middleH + 2 * gap, q1}};
        for (const auto &r : rows) {
            raised(p0, m0, r[0], r[1]);
            raised(m1, p1, r[0], r[1]);
        }
        break;
    }
    case DoorDesign::Shaker: {
        // Flat panels set in a frame: the stiles and rails stand proud.
        slab(0, 0, 0, 0, false);
        const double midRail = std::min(7 * kIn, h * 0.09), midAt = zb + h * 0.45;
        onFaces(s0, p0, zb, zt, proud, color);
        onFaces(p1, s1, zb, zt, proud, color);
        onFaces(p0, p1, zb, zb + botRail, proud, color);
        onFaces(p0, p1, zt - topRail, zt, proud, color);
        onFaces(p0, p1, midAt - midRail / 2, midAt + midRail / 2, proud, color);
        break;
    }
    case DoorDesign::Craftsman: {
        // Three tall lites in the top third over a dentil shelf, three flat panels below.
        const double q1 = zt - topRail, q0 = zt - h * 0.33;
        slab(p0, p1, q0, q1, true);
        for (int i = 1; i < 3; ++i) {
            const double at = p0 + (p1 - p0) * i / 3;
            B.box(at - 0.5 * kIn, at + 0.5 * kIn, q0, q1, depth, halfThick, Surface::Trim, color);
        }
        onFaces(p0 - 0.5 * kIn, p1 + 0.5 * kIn, q0 - 2 * kIn, q0, 0.75 * kIn, color);  // shelf
        const double gap = std::min(3 * kIn, (p1 - p0) * 0.08), each = (p1 - p0 - 2 * gap) / 3;
        for (int i = 0; i < 3; ++i)
            raised(p0 + i * (each + gap), p0 + i * (each + gap) + each, zb + botRail, q0 - 6 * kIn);
        break;
    }
    case DoorDesign::HalfGlass: {
        const double q1 = zt - topRail, q0 = zb + h * 0.5;
        slab(p0, p1, q0, q1, true);
        if (o.grids)
            grilles(B, o, p0, p1, q0, q1, depth, Pane::Whole);
        raised(p0, p1, zb + botRail, q0 - 5 * kIn);
        break;
    }
    case DoorDesign::FullGlass: {
        const double q0 = zb + botRail, q1 = zt - topRail;
        slab(p0, p1, q0, q1, true);
        if (o.grids)
            grilles(B, o, p0, p1, q0, q1, depth, Pane::Whole);
        break;
    }
    case DoorDesign::Louvered: {
        // Two banks of slats, above and below a middle rail.
        slab(0, 0, 0, 0, false);
        const double midAt = zb + h * 0.45, midRail = std::min(6 * kIn, h * 0.08);
        onFaces(s0, p0, zb, zt, proud, color);
        onFaces(p1, s1, zb, zt, proud, color);
        onFaces(p0, p1, zb, zb + botRail, proud, color);
        onFaces(p0, p1, zt - topRail, zt, proud, color);
        onFaces(p0, p1, midAt - midRail / 2, midAt + midRail / 2, proud, color);
        for (const auto [q0, q1] : {std::pair{zb + botRail, midAt - midRail / 2}, std::pair{midAt + midRail / 2, zt - topRail}})
            for (double z = q0 + 0.75 * kIn; z + 0.75 * kIn < q1; z += 1.75 * kIn)
                onFaces(p0, p1, z, z + 0.9 * kIn, proud * 0.7, color);
        break;
    }
    case DoorDesign::BarnZ:
    case DoorDesign::BarnX: {
        // Planks with a frame of boards and a brace across them.
        slab(0, 0, 0, 0, false);
        const unsigned seam = ((color >> 1) & 0x7f7f7f);
        const int planks = std::max(2, int(std::lround(w / (6 * kIn))));
        for (int i = 1; i < planks; ++i) {
            const double at = s0 + w * i / planks;
            onFaces(at - 0.12 * kIn, at + 0.12 * kIn, zb, zt, 0.05 * kIn, seam);
        }
        const double board = std::min(4.5 * kIn, w * 0.15), out = 0.75 * kIn;
        onFaces(s0, s0 + board, zb, zt, out, color);
        onFaces(s1 - board, s1, zb, zt, out, color);
        onFaces(s0 + board, s1 - board, zb, zb + board, out, color);
        onFaces(s0 + board, s1 - board, zt - board, zt, out, color);
        const double i0 = s0 + board, i1 = s1 - board, j0 = zb + board, j1 = zt - board;
        if (design == DoorDesign::BarnZ) {
            const double midAt = (zb + zt) / 2;
            onFaces(i0, i1, midAt - board / 2, midAt + board / 2, out, color);
            barOnFaces({i0, j0 + board / 2}, {i1, midAt - board / 2}, board * 0.9, out, color);
            barOnFaces({i0, midAt + board / 2}, {i1, j1 - board / 2}, board * 0.9, out, color);
        } else {
            barOnFaces({i0, j0}, {i1, j1}, board * 0.9, out, color);
            barOnFaces({i0, j1}, {i1, j0}, board * 0.9, out, color);
        }
        break;
    }
    }
}

// A glass panel in its own frame, for patio doors and sidelights.
void glassPanel(Builder &B, const Opening &o, double s0, double s1, double zb, double zt, double depth, double halfThick,
                double rail, unsigned color)
{
    B.box(s0, s0 + rail, zb, zt, depth, halfThick, Surface::Trim, color);
    B.box(s1 - rail, s1, zb, zt, depth, halfThick, Surface::Trim, color);
    B.box(s0 + rail, s1 - rail, zb, zb + rail * 1.2, depth, halfThick, Surface::Trim, color);
    B.box(s0 + rail, s1 - rail, zt - rail, zt, depth, halfThick, Surface::Trim, color);
    B.box(s0 + rail, s1 - rail, zb + rail * 1.2, zt - rail, depth, 3.0, Surface::Glass);
    if (o.grids)
        grilles(B, o, s0 + rail, s1 - rail, zb + rail * 1.2, zt - rail, depth, Pane::Whole);
}

void garageDoor(Builder &B, const Opening &o, double a0, double a1, double bottom, double zTop, double depth, double outward)
{
    // Sectional door: four sections with a shallow groove between them; `outward`
    // is +1 or -1, the way to the outside face.
    const unsigned body = o.garageDesign == GarageDesign::FullView ? 0x3b3d40 : 0xeeede8;
    const int sections = zTop - bottom > units::feet(8.5) ? 5 : 4;
    const double each = (zTop - bottom) / sections, thick = kIn, proud = 0.3 * kIn;
    for (int i = 0; i < sections; ++i)
        B.box(a0, a1, bottom + i * each + (i ? 0.25 * kIn : 0.0), bottom + (i + 1) * each, depth, thick, Surface::Trim, body);
    const double face = depth + outward * (thick + proud / 2);
    auto onFace = [&](double s0, double s1, double z0, double z1, unsigned c, Surface s = Surface::Trim) {
        B.box(s0, s1, z0, z1, face, proud / 2, s, c);
    };
    const double w = a1 - a0;
    auto panelsIn = [&](int section, bool glass) {
        const int across = std::max(2, int(std::lround(w / (21 * kIn))));
        const double margin = 3 * kIn, gap = 3 * kIn, pw = (w - 2 * margin - gap * (across - 1)) / across;
        const double z0 = bottom + section * each + 3 * kIn, z1 = bottom + (section + 1) * each - 3 * kIn;
        for (int k = 0; k < across; ++k) {
            const double s0 = a0 + margin + k * (pw + gap);
            if (glass)
                B.box(s0, s0 + pw, z0, z1, face, 1.5, Surface::Glass);
            else
                onFace(s0, s0 + pw, z0, z1, body);
        }
    };
    switch (o.garageDesign) {
    case GarageDesign::RaisedPanel:
        for (int i = 0; i < sections; ++i)
            panelsIn(i, false);
        break;
    case GarageDesign::Flush:
        break;
    case GarageDesign::WindowsTop:
        for (int i = 0; i < sections; ++i)
            panelsIn(i, i == sections - 1);
        break;
    case GarageDesign::FullView: {
        // Aluminium sections, every lite glass.
        const int across = std::max(2, int(std::lround(w / (30 * kIn))));
        const double frame = 2.5 * kIn, lw = (w - frame * (across + 1)) / across;
        for (int i = 0; i < sections; ++i)
            for (int k = 0; k < across; ++k) {
                const double s0 = a0 + frame + k * (lw + frame);
                B.box(s0, s0 + lw, bottom + i * each + frame, bottom + (i + 1) * each - frame, face, 1.5, Surface::Glass);
            }
        break;
    }
    case GarageDesign::CarriageHouse: {
        // Made to look like a pair of swinging doors: board overlays, a crossbuck
        // below, a row of lites on top and black handles in the middle.
        const double board = 4 * kIn, mid = (a0 + a1) / 2;
        const double topRow = bottom + (sections - 1) * each;
        onFace(a0, a0 + board, bottom, zTop, body);
        onFace(a1 - board, a1, bottom, zTop, body);
        onFace(mid - board / 2, mid + board / 2, bottom, zTop, body);
        onFace(a0 + board, a1 - board, bottom, bottom + board, body);
        onFace(a0 + board, a1 - board, zTop - board, zTop, body);
        onFace(a0 + board, a1 - board, topRow - board / 2, topRow + board / 2, body);
        for (const auto [s0, s1] : {std::pair{a0 + board, mid - board / 2}, std::pair{mid + board / 2, a1 - board}}) {
            const int lites = std::max(2, int(std::lround((s1 - s0) / (16 * kIn))));
            const double lw = (s1 - s0 - (lites - 1) * 2 * kIn) / lites;
            for (int k = 0; k < lites; ++k) {
                const double l0 = s0 + k * (lw + 2 * kIn);
                B.box(l0, l0 + lw, topRow + board / 2 + 1 * kIn, zTop - board - 1 * kIn, face, 1.5, Surface::Glass);
            }
            const double j0 = bottom + board, j1 = topRow - board / 2;
            for (double f : {1.0, -1.0})
                B.bar({f > 0 ? s0 : s1, j0}, {f > 0 ? s1 : s0, j1}, board * 0.8, face, proud / 2, Surface::Trim, body);
        }
        const double handleZ = bottom + (zTop - bottom) * 0.45;
        for (double s : {mid - board, mid + board})
            B.box(s - 0.5 * kIn, s + 0.5 * kIn, handleZ - 6 * kIn, handleZ + 6 * kIn, face + outward * kIn, 0.5 * kIn,
                  Surface::Appliance, kDarkMetal);
        break;
    }
    }
}

// A barn door hung on the face of the wall: its leaf (or two), the track above
// with a hanger strap at each end of each leaf, and a pull.
void barnDoor(Builder &B, const Opening &o, double a, double b, double bottom, double top, double half, double side,
              unsigned color)
{
    const double overlap = 2 * kIn, thick = 0.75 * kIn, standoff = 0.5 * kIn;
    const double depth = side * (half + standoff + thick);
    const double s0 = a - overlap, s1 = b + overlap, zb = bottom + 0.5 * kIn, zt = top + overlap;
    const bool pair = o.doorStyle == DoorStyle::DoubleBarn;
    const double w = s1 - s0;
    const double mid = (s0 + s1) / 2;
    std::vector<std::pair<double, double>> leaves;
    if (pair)
        leaves = {{s0, mid - 0.125 * kIn}, {mid + 0.125 * kIn, s1}};
    else
        leaves = {{s0, s1}};
    for (const auto &[l0, l1] : leaves)
        doorLeaf(B, o, o.doorDesign, l0, l1, zb, zt, depth, thick, color);
    // The track, long enough for each leaf to roll clear of the opening.
    double t0 = s0, t1 = s1;
    if (pair)
        t0 -= w / 2, t1 += w / 2;
    else if (o.hingeAtEnd)
        t1 += w;
    else
        t0 -= w;
    const double trackZ = zt + 2.5 * kIn, trackDepth = side * (half + 0.25 * kIn);
    B.box(t0, t1, trackZ, trackZ + 1.5 * kIn, trackDepth, 0.25 * kIn, Surface::Appliance, kDarkMetal);
    for (const auto &[l0, l1] : leaves) {
        for (double s : {l0 + 4 * kIn, l1 - 4 * kIn})
            B.box(s - 0.75 * kIn, s + 0.75 * kIn, zt - 6 * kIn, trackZ + 1.5 * kIn, depth + side * (thick + 0.1 * kIn), 0.1 * kIn,
                  Surface::Appliance, kDarkMetal);
    }
    // Pulls: at the meeting edges of a pair, or the edge a single leaf is pulled from.
    std::vector<double> pulls;
    if (pair)
        pulls = {mid - 3 * kIn, mid + 3 * kIn};
    else
        pulls = {o.hingeAtEnd ? s0 + 3 * kIn : s1 - 3 * kIn};
    for (double s : pulls)
        for (double f : {-1.0, 1.0})
            B.box(s - 0.5 * kIn, s + 0.5 * kIn, units::inches(30), units::inches(44), depth + f * (thick + 0.6 * kIn), 0.5 * kIn,
                  Surface::Appliance, kDarkMetal);
}

} // namespace

void addOpeningUnit(Mesh &mesh, const Wall &w, const Opening &o, bool open)
{
    Builder B(mesh, w);
    const double half = w.thickness / 2;
    const double a = o.offset - o.width / 2, b = o.offset + o.width / 2;
    const double bottom = openingBottom(o);
    const double top = o.sill + o.height;
    if (o.kind == OpeningKind::Door && o.doorStyle == DoorStyle::Niche) {
        // A recess into one face: drywall returns on its sides and head, and a painted shelf for a sill.
        const double depth = nicheDepth(w), s = o.swingFlipped ? -1.0 : 1.0, at = s * (half - depth / 2);
        B.box(a, b, bottom, bottom + 0.75 * kIn, s * (half - depth / 2 + 0.5 * kIn), depth / 2 + 0.5 * kIn, Surface::Trim);
        B.box(a, a + 0.5 * kIn, bottom, top, at, depth / 2, Surface::Wall);
        B.box(b - 0.5 * kIn, b, bottom, top, at, depth / 2, Surface::Wall);
        B.box(a, b, top - 0.5 * kIn, top, at, depth / 2, Surface::Wall);
        return;
    }
    if (o.kind == OpeningKind::Window) {
        addWindowUnit(B, o, a, b, bottom, top, half);
        return;
    }
    // Jambs line the opening, wall face to wall face.
    const double jamb = 0.75 * kIn;
    B.box(a, a + jamb, bottom, top, 0, half, Surface::Trim);
    B.box(b - jamb, b, bottom, top, 0, half, Surface::Trim);
    B.box(a + jamb, b - jamb, top - jamb, top, 0, half, Surface::Trim);
    const double a0 = a + jamb, a1 = b - jamb, zTop = top - jamb;

    if (isDoorless(o.doorStyle)) {
        // Cased openings: just the jambs and head. A pass-through adds a stool to set things on.
        if (o.doorStyle == DoorStyle::PassThrough)
            B.box(a - 2 * kIn, b + 2 * kIn, bottom - 1.25 * kIn, bottom, 0, half + 1.5 * kIn, Surface::Trim);
        return;
    }
    // Doors sit against the stop on the side they swing to.
    const double slabHalf = 0.875 * kIn;
    const double side = o.swingFlipped ? -1.0 : 1.0;
    const double stopDepth = side * std::max(0.0, half - slabHalf - 0.5 * kIn);
    const unsigned slabColor = w.kind == WallKind::Exterior ? 0x6e4a2f : kPaintedWhite;  // stained wood out, painted white in
    const bool barnLook = o.doorDesign == DoorDesign::BarnZ || o.doorDesign == DoorDesign::BarnX;
    const unsigned leafColor = barnLook && w.kind != WallKind::Exterior ? kBarnWood : slabColor;
    const double z0 = bottom + 0.5 * kIn, zt = zTop - 0.125 * kIn;
    auto knobAt = [&](double along, double depth) {
        const double k = 1.25 * kIn;
        B.box(along - k, along + k, units::inches(36) - k, units::inches(36) + k, depth, slabHalf + 2.25 * kIn, Surface::Appliance,
              0xb9b4a8);
    };
    // An open leaf: swung back square to the wall about its hinge, into the side it swings to.
    auto openLeaf = [&](double hinge, double width, bool hingeAtEnd) {
        const double at = hinge + (hingeAtEnd ? -slabHalf : slabHalf);
        B.box(at - slabHalf, at + slabHalf, z0, zt, stopDepth + side * (slabHalf + width) / 2, (width - slabHalf) / 2,
              Surface::Trim, leafColor);
        // Its knob, on the far edge, both faces.
        const double k = 1.25 * kIn;
        B.box(at - slabHalf - 2.25 * kIn, at + slabHalf + 2.25 * kIn, units::inches(36) - k, units::inches(36) + k,
              stopDepth + side * (width - 2.5 * kIn), k, Surface::Appliance, 0xb9b4a8);
    };
    if (open) {
        switch (o.doorStyle) {
        case DoorStyle::Hinged:
        case DoorStyle::Dutch:
            openLeaf(o.hingeAtEnd ? a1 : a0, a1 - a0, o.hingeAtEnd);
            return;
        case DoorStyle::Double:
            openLeaf(a0, (a1 - a0) / 2, false);
            openLeaf(a1, (a1 - a0) / 2, true);
            return;
        case DoorStyle::Pocket:        // slid into the wall
        case DoorStyle::DoublePocket:
        case DoorStyle::Garage:        // rolled up out of sight
            return;
        case DoorStyle::Bifold: {
            // Folded flat against the jambs: a stack of leaves at each side, standing out from the wall.
            const int leaves = o.width > units::inches(48) ? 4 : 2;
            const double each = (a1 - a0) / leaves, stack = 1.2 * kIn * (leaves / 2);
            const double depth = side * (each / 2);
            B.box(a0, a0 + stack, z0, zt, depth, each / 2, Surface::Trim, kPaintedWhite);
            if (leaves > 2 || o.width > units::inches(36))
                B.box(a1 - stack, a1, z0, zt, depth, each / 2, Surface::Trim, kPaintedWhite);
            return;
        }
        case DoorStyle::Sliding: {
            // The inside panel slid across behind the fixed one.
            const double mid = (a0 + a1) / 2, rail = 3.5 * kIn, d = 1.0 * kIn;
            glassPanel(B, o, a0, mid + 1.5 * kIn, bottom, zTop, d, d, rail, kPaintedWhite);
            glassPanel(B, o, a0 + 2 * kIn, mid + 3.5 * kIn, bottom, zTop, -d, d, rail, kPaintedWhite);
            return;
        }
        default:
            break;
        }
    }
    switch (o.doorStyle) {
    case DoorStyle::Cased:
    case DoorStyle::PassThrough:
    case DoorStyle::Niche:
        break;
    case DoorStyle::Hinged:
        doorLeaf(B, o, o.doorDesign, a0, a1, z0, zt, stopDepth, slabHalf, leafColor);
        knobAt(o.hingeAtEnd ? a0 + 2.5 * kIn : a1 - 2.5 * kIn, stopDepth);
        break;
    case DoorStyle::Dutch: {
        // Split across the middle; the bottom leaf carries a little shelf.
        const double split = std::min(z0 + units::inches(42), (z0 + zt) / 2 + units::inches(4));
        const bool glass = o.doorDesign == DoorDesign::HalfGlass || o.doorDesign == DoorDesign::FullGlass ||
                           o.doorDesign == DoorDesign::Craftsman;
        doorLeaf(B, o, glass ? DoorDesign::Shaker : o.doorDesign, a0, a1, z0, split, stopDepth, slabHalf, leafColor);
        doorLeaf(B, o, glass ? DoorDesign::FullGlass : o.doorDesign, a0, a1, split + 0.125 * kIn, zt, stopDepth, slabHalf, leafColor);
        B.box(a0, a1, split - 1 * kIn, split, stopDepth + side * (slabHalf + 1.25 * kIn), 1.25 * kIn, Surface::Trim, leafColor);
        knobAt(o.hingeAtEnd ? a0 + 2.5 * kIn : a1 - 2.5 * kIn, stopDepth);
        break;
    }
    case DoorStyle::Double: {
        const double mid = (a0 + a1) / 2;
        doorLeaf(B, o, o.doorDesign, a0, mid - 0.0625 * kIn, z0, zt, stopDepth, slabHalf, leafColor);
        doorLeaf(B, o, o.doorDesign, mid + 0.0625 * kIn, a1, z0, zt, stopDepth, slabHalf, leafColor);
        knobAt(mid - 2.5 * kIn, stopDepth);
        knobAt(mid + 2.5 * kIn, stopDepth);
        break;
    }
    case DoorStyle::EntrySidelights: {
        // A door between two glass sidelights, with a mullion each side of the door.
        const double sl = sidelightWidth(o), l0 = a + sl, l1 = b - sl;
        for (double m : {l0, l1})
            B.box(m - jamb, m + jamb, bottom, top, 0, half, Surface::Trim);
        glassPanel(B, o, a0, l0 - jamb, z0, zt, stopDepth, slabHalf, 2.5 * kIn, leafColor);
        glassPanel(B, o, l1 + jamb, a1, z0, zt, stopDepth, slabHalf, 2.5 * kIn, leafColor);
        doorLeaf(B, o, o.doorDesign, l0 + jamb, l1 - jamb, z0, zt, stopDepth, slabHalf, leafColor);
        knobAt(o.hingeAtEnd ? l0 + jamb + 2.5 * kIn : l1 - jamb - 2.5 * kIn, stopDepth);
        break;
    }
    case DoorStyle::Pocket:
        doorLeaf(B, o, o.doorDesign, a0, a1, z0, zt, 0, slabHalf, kPaintedWhite);
        break;
    case DoorStyle::DoublePocket: {
        const double mid = (a0 + a1) / 2;
        doorLeaf(B, o, o.doorDesign, a0, mid - 0.0625 * kIn, z0, zt, 0, slabHalf, kPaintedWhite);
        doorLeaf(B, o, o.doorDesign, mid + 0.0625 * kIn, a1, z0, zt, 0, slabHalf, kPaintedWhite);
        break;
    }
    case DoorStyle::Barn:
    case DoorStyle::DoubleBarn:
        barnDoor(B, o, a, b, bottom, top, half, side, leafColor);
        break;
    case DoorStyle::Bifold: {
        const int leaves = o.width > units::inches(48) ? 4 : 2;
        const double each = (a1 - a0) / leaves;
        for (int i = 0; i < leaves; ++i)
            doorLeaf(B, o, o.doorDesign, a0 + i * each + 0.0625 * kIn, a0 + (i + 1) * each - 0.0625 * kIn, z0, zt, 0, 0.6 * kIn,
                     kPaintedWhite);
        break;
    }
    case DoorStyle::Sliding: {
        // Patio door: two glass panels in white frames, one in front of the other.
        const double mid = (a0 + a1) / 2, rail = 3.5 * kIn, d = 1.0 * kIn;
        glassPanel(B, o, a0, mid + 1.5 * kIn, bottom, zTop, d, d, rail, kPaintedWhite);
        glassPanel(B, o, mid - 1.5 * kIn, a1, bottom, zTop, -d, d, rail, kPaintedWhite);
        break;
    }
    case DoorStyle::MultiSlide: {
        // Three to six panels on stepped tracks, overlapping a little.
        const int panels = std::clamp(int(std::lround((a1 - a0) / units::inches(40))), 3, 6);
        const double each = (a1 - a0) / panels, overlap = 1.5 * kIn;
        const double span = std::max(0.0, half - 0.75 * kIn), step = panels > 1 ? 2 * span / (panels - 1) : 0;
        const double halfThick = std::min(0.75 * kIn, std::max(step / 2, 0.3 * kIn));
        for (int i = 0; i < panels; ++i) {
            const double s0 = a0 + i * each - (i ? overlap : 0.0), s1 = a0 + (i + 1) * each + (i + 1 < panels ? overlap : 0.0);
            glassPanel(B, o, s0, s1, bottom, zTop, -span + i * step, halfThick, 2.5 * kIn, kPaintedWhite);
        }
        break;
    }
    case DoorStyle::FoldingPatio: {
        // Narrow glass panels in one plane that fold up against one jamb.
        const int panels = std::clamp(int(std::lround((a1 - a0) / units::inches(32))), 3, 8);
        const double each = (a1 - a0) / panels;
        for (int i = 0; i < panels; ++i)
            glassPanel(B, o, a0 + i * each + 0.125 * kIn, a0 + (i + 1) * each - 0.125 * kIn, bottom, zTop, 0, kIn, 2.5 * kIn,
                       kPaintedWhite);
        break;
    }
    case DoorStyle::Garage: {
        const double depth = -side * std::max(0.0, half - kIn);
        garageDoor(B, o, a0, a1, bottom, zTop, depth, -side);
        break;
    }
    }
}

void addOpeningOutsideTrim(Mesh &mesh, const Wall &w, const Opening &op, Vec2 out)
{
    if (op.kind == OpeningKind::Door && op.doorStyle == DoorStyle::Niche)
        return;
    Builder B(mesh, w);
    const Vec2 left = (w.end - w.start).normalized().perpendicular();
    const double sgn = left.x * out.x + left.y * out.y >= 0 ? 1.0 : -1.0;
    const double half = w.thickness / 2, proud = kIn, at = sgn * (half + proud / 2);
    const double a = op.offset - op.width / 2, b = op.offset + op.width / 2;
    const double bottom = openingBottom(op), top = op.sill + op.height;
    const double trim = casingWidth(op.casing), head = casingHeadHeight(op.casing);
    const bool window = op.kind == OpeningKind::Window;
    const bool round = window && op.windowStyle == WindowStyle::Round;
    const bool arch = window && op.windowStyle == WindowStyle::ArchTop;

    if (op.casing != CasingStyle::None) {
        if (round || arch) {
            // Casing that follows the curve.
            const double cs = (a + b) / 2, rs = (b - a) / 2;
            double cz, rz;
            if (round)
                cz = (bottom + top) / 2, rz = (top - bottom) / 2;
            else
                rz = std::min(rs, std::max(0.0, top - bottom - 6 * kIn)), cz = top - rz;
            const double pi = std::numbers::pi;
            const double sweep = round ? 2 * pi : pi;
            const int steps = round ? 48 : 24;
            band(B, ellipse(cs, cz, rs + trim, rz + trim, sweep, steps), ellipse(cs, cz, rs, rz, sweep, steps), at, proud / 2,
                 Surface::Trim);
            if (arch) {
                B.box(a - trim, a, bottom, cz, at, proud / 2, Surface::Trim);
                B.box(b, b + trim, bottom, cz, at, proud / 2, Surface::Trim);
            }
        } else {
            const double over = op.casing == CasingStyle::Craftsman ? 0.75 * kIn : 0.0;
            B.box(a - trim - over, b + trim + over, top, top + head, at, proud / 2, Surface::Trim);
            B.box(a - trim, a, bottom, top, at, proud / 2, Surface::Trim);
            B.box(b, b + trim, bottom, top, at, proud / 2, Surface::Trim);
            if (op.casing == CasingStyle::Craftsman) {
                // A cap standing out over the head, with a thin bed mould under it.
                const double capOut = 1.75 * kIn;
                B.box(a - trim - over - 1 * kIn, b + trim + over + 1 * kIn, top + head, top + head + 1 * kIn,
                      sgn * (half + capOut / 2), capOut / 2, Surface::Trim);
                B.box(a - trim - over, b + trim + over, top + head - 0.75 * kIn, top + head, sgn * (half + (proud + 0.5 * kIn) / 2),
                      (proud + 0.5 * kIn) / 2, Surface::Trim);
            }
        }
    }
    if (window && !round) {
        const double t = std::max(trim, 2 * kIn);
        B.box(a - t, b + t, bottom - units::inches(2), bottom, at, proud / 2, Surface::Trim);  // sill
    }

    if (!window || round || arch || op.shutters == ShutterStyle::None)
        return;
    // Shutters, each half the window's width (within reason), the window's height.
    const unsigned color = 0x2e3d35;
    const double sw = std::clamp(op.width / 2, units::inches(12), units::inches(24));
    const double thick = 1 * kIn, base = sgn * (half + thick / 2 + 0.25 * kIn);
    const double face = sgn * (half + thick + 0.25 * kIn + 0.125 * kIn);
    const double gap = std::max(trim, 0.0) + 0.5 * kIn;
    for (const auto [s0, s1] : {std::pair{a - gap - sw, a - gap}, std::pair{b + gap, b + gap + sw}}) {
        B.box(s0, s1, bottom, top, base, thick / 2, Surface::Trim, color);
        auto detail = [&](double p0, double p1, double z0, double z1) { B.box(p0, p1, z0, z1, face, 0.125 * kIn, Surface::Trim, color); };
        const double stile = 2 * kIn, mid = (bottom + top) / 2;
        switch (op.shutters) {
        case ShutterStyle::None:
            break;
        case ShutterStyle::Louvered:
            detail(s0, s0 + stile, bottom, top);
            detail(s1 - stile, s1, bottom, top);
            detail(s0 + stile, s1 - stile, bottom, bottom + 3 * kIn);
            detail(s0 + stile, s1 - stile, top - 3 * kIn, top);
            detail(s0 + stile, s1 - stile, mid - 1.5 * kIn, mid + 1.5 * kIn);
            for (double z = bottom + 4 * kIn; z + 1 * kIn < top - 3 * kIn; z += 1.75 * kIn)
                if (std::abs(z - mid) > 2.25 * kIn)
                    B.box(s0 + stile, s1 - stile, z, z + 0.9 * kIn, face - sgn * 0.0625 * kIn, 0.0625 * kIn, Surface::Trim, color);
            break;
        case ShutterStyle::Panel:
            detail(s0 + stile, s1 - stile, bottom + 3 * kIn, mid - 1.5 * kIn);
            detail(s0 + stile, s1 - stile, mid + 1.5 * kIn, top - 3 * kIn);
            break;
        case ShutterStyle::BoardAndBatten: {
            const unsigned seam = (color >> 1) & 0x7f7f7f;
            for (int i = 1; i < 3; ++i) {
                const double x = s0 + (s1 - s0) * i / 3;
                B.box(x - 0.1 * kIn, x + 0.1 * kIn, bottom, top, face - sgn * 0.08 * kIn, 0.04 * kIn, Surface::Trim, seam);
            }
            const double batten = 3.5 * kIn;
            detail(s0 + 1 * kIn, s1 - 1 * kIn, bottom + 6 * kIn, bottom + 6 * kIn + batten);
            detail(s0 + 1 * kIn, s1 - 1 * kIn, top - 6 * kIn - batten, top - 6 * kIn);
            B.bar({s0 + 1.5 * kIn, bottom + 6 * kIn + batten}, {s1 - 1.5 * kIn, top - 6 * kIn - batten}, batten * 0.9, face, 0.125 * kIn,
                  Surface::Trim, color);
            break;
        }
        }
    }
}

} // namespace hewn
