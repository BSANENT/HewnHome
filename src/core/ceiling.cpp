#include "ceiling.h"

#include "foundation.h"
#include "mesh.h"
#include "roof.h"
#include "units.h"

#include <algorithm>
#include <cmath>

namespace hewn {

namespace {

double wallTop(const Project &p, const Room &r)
{
    if (r.ceilingHeight > 0)
        return r.ceilingHeight;
    double h = 0;
    for (const Wall &w : p.walls())
        if (w.level == r.level)
            h = std::max(h, w.height);
    return h > 0 ? h : p.defaults.wallHeight;
}

double triArea(const std::array<Vec3, 3> &t)
{
    const Vec3 c = cross(t[1] - t[0], t[2] - t[0]);
    return 0.5 * std::sqrt(c.x * c.x + c.y * c.y + c.z * c.z);
}

Polygon clip(const Polygon &poly, Vec2 origin, Vec2 normal)
{
    Polygon out;
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = poly[i], b = poly[(i + 1) % n];
        const double da = dot(a - origin, normal), db = dot(b - origin, normal);
        if (da >= 0)
            out.push_back(a);
        if ((da >= 0) != (db >= 0))
            out.push_back(a + (b - a) * (da / (da - db)));
    }
    return out;
}

// Flat or sloped: triangles of a polygon with heights from `z`, facing down.
template <typename Height>
void fill(CeilingShape &shape, const Polygon &poly, Height z)
{
    if (poly.size() < 3)
        return;
    for (const auto &t : triangulate(poly)) {
        std::array<Vec3, 3> tri;
        for (int k = 0; k < 3; ++k) {
            const Vec2 v = poly[size_t(t[size_t(k)])];
            tri[size_t(k)] = {v.x, v.y, z(v)};
        }
        if (cross(tri[1] - tri[0], tri[2] - tri[0]).z > 0)
            std::swap(tri[1], tri[2]);  // face down
        shape.triangles.push_back(tri);
        shape.area += triArea(tri);
    }
}

} // namespace

QString ceilingKindName(CeilingKind kind)
{
    switch (kind) {
    case CeilingKind::Flat: return QStringLiteral("Flat");
    case CeilingKind::Vaulted: return QStringLiteral("Vaulted");
    case CeilingKind::Tray: return QStringLiteral("Tray");
    }
    return {};
}

CeilingShape roomCeiling(const Project &p, const Room &r)
{
    CeilingShape shape;
    if (r.boundary.size() < 3)
        return shape;
    const Level *level = p.level(r.level);
    const double floorZ = level ? level->elevation : 0.0;
    const double base = wallTop(p, r);
    shape.low = shape.high = base;
    const double z0 = floorZ + base;

    if (r.ceiling == CeilingKind::Tray) {
        const double inset = std::max(units::inches(6), r.trayInset);
        Polygon inner = offsetPolygon(r.boundary, -inset);
        if (inner.size() == r.boundary.size() && std::abs(area(inner)) > units::feet(4) * units::feet(4) &&
            std::abs(area(inner)) < std::abs(area(r.boundary))) {
            double z1 = z0 + std::max(0.0, r.trayDepth);
            // Keep the raised part under the roof (trusses get low near exterior walls).
            if (p.roof.enabled) {
                const RoofModel roof = buildRoof(p);
                if (roof.valid())
                    for (Vec2 v : inner) {
                        double rz = 0;
                        if (roofHeightAt(roof, v, rz))
                            z1 = std::min(z1, rz - units::inches(6));
                    }
                z1 = std::max(z1, z0);
            }
            shape.high = z1 - floorZ;
            shape.trayOutline = inner;
            const size_t n = r.boundary.size();
            for (size_t i = 0; i < n; ++i) {
                const Vec2 a = r.boundary[i], b = r.boundary[(i + 1) % n], c = inner[(i + 1) % n], d = inner[i];
                fill(shape, {a, b, c, d}, [&](Vec2) { return z0; });
                // The step up, facing into the room.
                std::array<Vec3, 3> s1{Vec3{d.x, d.y, z0}, Vec3{c.x, c.y, z0}, Vec3{c.x, c.y, z1}};
                std::array<Vec3, 3> s2{Vec3{d.x, d.y, z0}, Vec3{c.x, c.y, z1}, Vec3{d.x, d.y, z1}};
                shape.triangles.push_back(s1);
                shape.triangles.push_back(s2);
                shape.area += triArea(s1) + triArea(s2);
            }
            fill(shape, inner, [&](Vec2) { return z1; });
            return shape;
        }
        // Too small for a tray: flat.
    }
    if (r.ceiling == CeilingKind::Vaulted) {
        // The ridge runs along the room's longest side, through its middle.
        size_t longest = 0;
        double best = 0;
        for (size_t i = 0; i < r.boundary.size(); ++i) {
            const double len = distance(r.boundary[i], r.boundary[(i + 1) % r.boundary.size()]);
            if (len > best) {
                best = len;
                longest = i;
            }
        }
        const Vec2 along = r.vaultAlong.length() > 0.5 ? r.vaultAlong.normalized()
                                                       : (r.boundary[(longest + 1) % r.boundary.size()] - r.boundary[longest]).normalized();
        const Vec2 across = along.perpendicular();
        double lo = 1e18, hi = -1e18, alo = 1e18, ahi = -1e18;
        for (Vec2 v : r.boundary) {
            lo = std::min(lo, dot(v, across));
            hi = std::max(hi, dot(v, across));
            alo = std::min(alo, dot(v, along));
            ahi = std::max(ahi, dot(v, along));
        }
        const double mid = (lo + hi) / 2, half = (hi - lo) / 2;
        const double pitch = (r.vaultPitch > 0 ? r.vaultPitch : (p.roof.enabled ? p.roof.pitch : 6.0)) / 12.0;
        // Stay a foot under the roof where there is one.
        double cap = 1e18;
        if (p.roof.enabled) {
            const RoofModel roof = buildRoof(p);
            double rz = 0;
            const Vec2 centre = along * ((alo + ahi) / 2) + across * mid;
            if (roof.valid() && roofHeightAt(roof, centre, rz))
                cap = rz - units::feet(1);
        }
        if (r.vaultTop > 0)
            cap = std::min(cap, floorZ + r.vaultTop);
        auto height = [&](Vec2 v) {
            const double fromSide = half - std::abs(dot(v, across) - mid);
            return std::min(z0 + std::max(0.0, fromSide) * pitch, std::max(z0, cap));
        };
        const Vec2 origin = across * mid;
        Polygon sideA = clip(r.boundary, origin, across), sideB = clip(r.boundary, origin, across * -1.0);
        fill(shape, sideA, height);
        fill(shape, sideB, height);
        // Close the vault over each wall: drywall from the wall top up to the slope.
        const size_t n = r.boundary.size();
        for (size_t i = 0; i < n; ++i) {
            const Vec2 a = r.boundary[i], b = r.boundary[(i + 1) % n];
            std::vector<Vec2> pts{a};
            const double da = dot(a, across) - mid, db = dot(b, across) - mid;
            if ((da > 0) != (db > 0) && std::abs(da - db) > 1e-6)
                pts.push_back(a + (b - a) * (da / (da - db)));
            pts.push_back(b);
            for (size_t k = 0; k + 1 < pts.size(); ++k) {
                const Vec2 u = pts[k], w = pts[k + 1];
                const double hu = height(u), hw = height(w);
                if (hu - z0 < 1 && hw - z0 < 1)
                    continue;
                std::array<Vec3, 3> t1{Vec3{u.x, u.y, z0}, Vec3{w.x, w.y, z0}, Vec3{w.x, w.y, hw}};
                std::array<Vec3, 3> t2{Vec3{u.x, u.y, z0}, Vec3{w.x, w.y, hw}, Vec3{u.x, u.y, hu}};
                for (const auto &t : {t1, t2})
                    if (triArea(t) > 1) {
                        shape.ends.push_back(t);
                        shape.endArea += triArea(t);
                    }
            }
        }
        shape.high = std::min(base + half * pitch, std::max(base, cap - floorZ));
        shape.ridgeA = along * alo + across * mid;
        shape.ridgeB = along * ahi + across * mid;
        return shape;
    }
    fill(shape, r.boundary, [&](Vec2) { return z0; });
    return shape;
}

QString ceilingNote(const Project &p, const Room &r)
{
    if (r.ceiling == CeilingKind::Flat) {
        if (r.ceilingHeight > 0)
            return QStringLiteral("%1 ceiling").arg(units::formatLength(r.ceilingHeight, p.unitSystem));
        return {};
    }
    const CeilingShape c = roomCeiling(p, r);
    if (c.triangles.empty())
        return {};
    return QStringLiteral("%1 ceiling, %2 to %3")
        .arg(ceilingKindName(r.ceiling), units::formatLength(c.low, p.unitSystem), units::formatLength(c.high, p.unitSystem));
}

} // namespace hewn
