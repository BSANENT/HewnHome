// Gutters and downspouts along the roof's level eaves.
//
// Each level eave edge of the roof gets a run of seamless K-style gutter at
// the face of the fascia. The roof that drains to it (in plan, raised for its
// pitch) and the design rainfall size it, by the usual tables:
//   5" K-style carries about 5,520 sq ft at 1"/hr, 6" about 7,960 sq ft;
//   a 2x3 downspout about 600 sq ft of roof, a 3x4 about 1,200 sq ft;
// with a downspout at the ends of the run and one for every 40' of gutter.
#include "foundation.h"
#include "geometry.h"
#include "roof.h"
#include "units.h"

#include <QStringList>
#include <algorithm>
#include <cmath>

namespace hewn {

namespace {

constexpr double kSqFt = 304.8 * 304.8;

double pitchFactor(double pitch)
{
    if (pitch <= 3.5)
        return 1.0;
    if (pitch <= 5.5)
        return 1.05;
    if (pitch <= 8.5)
        return 1.1;
    if (pitch <= 11.5)
        return 1.2;
    return 1.3;
}

Polygon planOf(const RoofFace &f)
{
    Polygon out;
    for (const Vec3 &v : f.outline)
        out.push_back({v.x, v.y});
    return out;
}

} // namespace

void buildGutters(const Project &p, RoofModel &roof)
{
    roof.gutters.clear();
    roof.downspouts.clear();
    if (!p.roof.gutters || !roof.valid() || roof.eaves.size() < 3 || p.roof.style == RoofStyle::Flat)
        return;
    const Polygon &E = roof.eaves;
    const bool ccw = signedArea(E) > 0;
    const double rain = std::clamp(p.roof.rainfall, 1.0, 15.0);

    // The level eaves: the roof is level along the edge and rises going in.
    for (size_t i = 0; i < E.size(); ++i) {
        const Vec2 a = E[i], b = E[(i + 1) % E.size()];
        const double len = distance(a, b);
        if (len < units::feet(3))
            continue;
        const Vec2 dir = (b - a) * (1.0 / len);
        Vec2 in = dir.perpendicular();
        if (!ccw)
            in = in * -1.0;
        double zs[3];
        bool ok = true;
        for (int k = 0; k < 3; ++k) {
            const Vec2 q = a + dir * (len * (k + 1) / 4.0) + in * 30.0;
            ok = ok && roofHeightAt(roof, q, zs[k]);
        }
        if (!ok || std::abs(zs[0] - zs[1]) > 15.0 || std::abs(zs[1] - zs[2]) > 15.0)
            continue;
        double zIn = 0;
        if (!roofHeightAt(roof, a + dir * (len / 2) + in * 600.0, zIn) || zIn < zs[1] + 20.0)
            continue;
        RoofModel::GutterRun g;
        g.a = a;
        g.b = b;
        g.out = in * -1.0;
        g.z = zs[1] - units::inches(1);  // tucked under the drip edge
        roof.gutters.push_back(g);
    }
    // The roof each run drains: every face whose low edge lies along it.
    std::vector<Polygon> plans;
    for (const RoofFace &f : roof.faces)
        plans.push_back(planOf(f));
    for (size_t fi = 0; fi < roof.faces.size(); ++fi) {
        const RoofFace &f = roof.faces[fi];
        const Vec2 g{f.plane.a, f.plane.b};
        if (g.length() < 0.01)
            continue;
        double low = 1e18;
        for (const Vec3 &v : f.outline)
            low = std::min(low, v.z);
        std::vector<Vec2> lowPts;
        for (const Vec3 &v : f.outline)
            if (v.z < low + 10.0)
                lowPts.push_back({v.x, v.y});
        if (lowPts.size() < 2)
            continue;
        const Vec2 mid = (lowPts.front() + lowPts.back()) * 0.5;
        int best = -1;
        double bestGap = units::inches(6);
        for (size_t r = 0; r < roof.gutters.size(); ++r) {
            const double gap = distance(closestPointOnSegment(mid, roof.gutters[r].a, roof.gutters[r].b), mid);
            if (gap < bestGap) {
                bestGap = gap;
                best = int(r);
            }
        }
        if (best >= 0)
            roof.gutters[size_t(best)].area += std::abs(signedArea(plans[fi])) * pitchFactor(g.length() * 12.0);
    }

    // Grade, for the foot of the downspouts.
    const Level *base = p.level(foundationLevel(p));
    const double grade = (base ? base->elevation : 0.0) + floorSystem(p).grade;
    const double gutter5 = 5520.0 / rain * kSqFt, gutter6 = 7960.0 / rain * kSqFt;
    const double small = 600.0 * kSqFt, large = 1200.0 * kSqFt;
    const double spacing = units::feet(40);
    for (size_t r = 0; r < roof.gutters.size(); ++r) {
        RoofModel::GutterRun &g = roof.gutters[r];
        const double len = g.length();
        int n = std::max(1, int(std::ceil(len / spacing - 1e-6)));
        bool big = false;
        if (g.area / n > small) {
            n = std::max(n, int(std::ceil(g.area / large)));
            big = g.area / n > small;
        }
        // Each downspout takes the gutter either side of it; the gutter
        // carries the most where one downspout serves a whole run.
        const double perDownspout = g.area / n;
        const bool six = perDownspout > gutter5;
        g.size = six ? QStringLiteral("6\" K-style") : QStringLiteral("5\" K-style");
        g.width = units::inches(six ? 6 : 5);
        g.depth = units::inches(six ? 4.5 : 3.75);
        Q_UNUSED(gutter6);
        // Where they go: at the ends of the run (by the corners), and evenly between.
        const Vec2 dir = (g.b - g.a) * (1.0 / std::max(1.0, len));
        const double inset = roof.overhang + units::inches(3);
        std::vector<double> along;
        auto taken = [&](double t) {
            // Gutters are mitred round outside corners, so one downspout at a corner serves both runs.
            const Vec2 at = g.a + dir * t;
            return std::any_of(roof.downspouts.begin(), roof.downspouts.end(), [&](const RoofModel::Downspout &d) {
                return distance(d.outlet, at) < units::feet(3);
            });
        };
        if (n == 1)
            along.push_back(taken(len - inset) && !taken(inset) ? inset : len - inset);
        else
            for (int k = 0; k < n; ++k)
                along.push_back(inset + (len - 2 * inset) * k / (n - 1));
        for (double t : along) {
            if (n > 1 && taken(t))
                continue;
            RoofModel::Downspout d;
            d.run = int(r);
            d.size = big ? QStringLiteral("3x4") : QStringLiteral("2x3");
            d.width = units::inches(big ? 4 : 3);
            d.depth = units::inches(big ? 3 : 2);
            d.out = g.out;
            const Vec2 onEave = g.a + dir * std::clamp(t, d.width, len - d.width);
            d.outlet = onEave + g.out * (g.width / 2);
            d.at = onEave - g.out * (roof.overhang - d.depth / 2 - units::inches(1));
            d.zTop = g.z - g.depth - units::inches(8);
            d.zBottom = grade + units::inches(4);
            if (d.zTop > d.zBottom + units::feet(2))
                roof.downspouts.push_back(d);
        }
    }
}

void addGuttersToMesh(const RoofModel &roof, Mesh &mesh)
{
    const unsigned white = 0xf1f0ea;
    auto push = [&](Vec3 a, Vec3 b, Vec3 c) {
        const Vec3 n = normalize(cross(b - a, c - a));
        mesh.triangles.push_back({{a, b, c}, n, Surface::Trim, white});
        mesh.triangles.push_back({{a, c, b}, n * -1.0, Surface::Trim, white});
    };
    for (const RoofModel::GutterRun &g : roof.gutters) {
        // K-style: a flat back on the fascia, a flat bottom and an ogee front with a lip.
        const double W = g.width, D = g.depth;
        const std::vector<std::pair<double, double>> profile = {
            {0, 0}, {0, -D}, {0.72 * W, -D}, {0.86 * W, -0.78 * D}, {0.8 * W, -0.55 * D}, {W, -0.32 * D}, {W, 0}, {0.9 * W, 0}};
        auto at = [&](Vec2 p, std::pair<double, double> q) {
            const Vec2 v = p + g.out * q.first;
            return Vec3{v.x, v.y, g.z + q.second};
        };
        for (size_t k = 0; k + 1 < profile.size(); ++k) {
            const Vec3 A = at(g.a, profile[k]), B = at(g.b, profile[k]), C = at(g.b, profile[k + 1]), Dv = at(g.a, profile[k + 1]);
            push(A, B, C);
            push(A, C, Dv);
        }
        // End caps.
        for (Vec2 e : {g.a, g.b})
            for (size_t k = 2; k + 1 < profile.size() - 1; ++k)
                push(at(e, profile[1]), at(e, profile[k]), at(e, profile[k + 1]));
        for (Vec2 e : {g.a, g.b})
            push(at(e, profile[0]), at(e, profile[1]), at(e, profile[6]));
    }
    for (const RoofModel::Downspout &d : roof.downspouts) {
        const size_t from = mesh.triangles.size();
        const Vec2 side = d.out.perpendicular();
        const double hw = d.width / 2;
        const RoofModel::GutterRun &g = roof.gutters[size_t(d.run)];
        const double outletZ = g.z - g.depth;
        // Outlet drop, the offset back to the wall, the pipe, and a kick-out at the foot.
        addBeam(mesh, d.outlet - side * hw, d.outlet + side * hw, d.depth / 2, d.zTop + units::inches(4), outletZ, Surface::Trim);
        addBeam(mesh, d.outlet, d.at, hw, d.zTop, d.zTop + units::inches(4), Surface::Trim);
        addBeam(mesh, d.at - side * hw, d.at + side * hw, d.depth / 2, d.zBottom + units::inches(4), d.zTop, Surface::Trim);
        const Vec2 kick = d.at + d.out * units::inches(14);
        addBeam(mesh, d.at, kick, hw, d.zBottom, d.zBottom + units::inches(4), Surface::Trim);
        for (size_t i = from; i < mesh.triangles.size(); ++i)
            mesh.triangles[i].color = white;
        // A splash block where it lets out.
        const Vec2 s0 = kick, s1 = kick + d.out * units::inches(24);
        addBeam(mesh, s0, s1, units::inches(6), d.zBottom - units::inches(4), d.zBottom - units::inches(2), Surface::Concrete);
    }
}

std::vector<DownspoutOutlet> downspoutOutlets(const Project &p)
{
    std::vector<DownspoutOutlet> out;
    if (!p.roof.gutters || !p.roof.enabled)
        return out;
    const RoofModel roof = buildRoof(p);
    for (const RoofModel::Downspout &d : roof.downspouts)
        out.push_back({d.at + d.out * units::inches(14 + 24), d.out, d.zBottom - units::inches(4)});
    return out;
}

QStringList gutterNotes(const Project &p, const RoofModel &roof)
{
    QStringList out;
    if (roof.gutters.empty())
        return out;
    out << QStringLiteral("Seamless aluminum K-style gutters sized for %1\"/hr rainfall; pitch 1/16\" per foot to the downspouts")
               .arg(p.roof.rainfall)
        << QStringLiteral("Hangers every 24\"; a downspout for every 40' of gutter, with a kick-out and splash block at least 3' from the foundation");
    return out;
}

} // namespace hewn
