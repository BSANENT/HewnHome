#include "porch.h"

#include "decks.h"
#include "foundation.h"
#include "materials.h"
#include "roof.h"
#include "units.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hewn {

namespace {

constexpr double kBeamDepth = 285.75;  // doubled 2x12, 11 1/4"
constexpr double kHeadroom = 2286.0;   // 7' 6" clear under the beam
constexpr double kOverhang = 304.8;    // 12" eaves past the beam and the sides

double deckSurface(const Project &p, const Deck &d)
{
    if (d.flatwork())
        return flatworkTop(p);
    const Level *l = p.level(d.level);
    const double grade = foundationPlan(p).empty() ? 0.0 : floorSystem(p).grade;
    return std::max((l ? l->elevation : 0.0) - 25.4, grade + 6.0);
}

void quad(Mesh &m, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Surface s, unsigned color = 0)
{
    const Vec3 n = normalize(cross(b - a, c - a));
    m.triangles.push_back({{a, b, c}, n, s, color});
    m.triangles.push_back({{a, c, d}, n, s, color});
}

// A square frustum: `b0` across at the bottom, `b1` at the top.
void frustum(Mesh &m, Vec2 c, Vec2 u, double b0, double b1, double z0, double z1, Surface s, unsigned color = 0)
{
    const Vec2 v = u.perpendicular();
    auto at = [&](double half, int k, double z) {
        const double sx = (k == 0 || k == 3) ? -1 : 1, sy = (k < 2) ? -1 : 1;
        const Vec2 p = c + u * (sx * half) + v * (sy * half);
        return Vec3{p.x, p.y, z};
    };
    for (int k = 0; k < 4; ++k) {
        const int j = (k + 1) % 4;
        quad(m, at(b0 / 2, k, z0), at(b0 / 2, j, z0), at(b1 / 2, j, z1), at(b1 / 2, k, z1), s, color);
    }
    quad(m, at(b1 / 2, 0, z1), at(b1 / 2, 1, z1), at(b1 / 2, 2, z1), at(b1 / 2, 3, z1), s, color);
}

void cylinder(Mesh &m, Vec2 c, double r0, double r1, double z0, double z1, Surface s)
{
    constexpr int kSides = 16;
    for (int k = 0; k < kSides; ++k) {
        const double a0 = 2 * std::numbers::pi * k / kSides, a1 = 2 * std::numbers::pi * (k + 1) / kSides;
        const Vec3 p0{c.x + r0 * std::cos(a0), c.y + r0 * std::sin(a0), z0}, p1{c.x + r0 * std::cos(a1), c.y + r0 * std::sin(a1), z0};
        const Vec3 p2{c.x + r1 * std::cos(a1), c.y + r1 * std::sin(a1), z1}, p3{c.x + r1 * std::cos(a0), c.y + r1 * std::sin(a0), z1};
        quad(m, p0, p1, p2, p3, s);
    }
}

} // namespace

QString columnStyleName(ColumnStyle s)
{
    switch (s) {
    case ColumnStyle::Post: return QStringLiteral("Wood post");
    case ColumnStyle::Square: return QStringLiteral("Square boxed column");
    case ColumnStyle::Tapered: return QStringLiteral("Tapered craftsman column");
    case ColumnStyle::Round: return QStringLiteral("Round column");
    case ColumnStyle::StoneBase: return QStringLiteral("Tapered column on a stone base");
    }
    return {};
}

QString columnStyleKey(ColumnStyle s)
{
    switch (s) {
    case ColumnStyle::Post: return QStringLiteral("post");
    case ColumnStyle::Square: return QStringLiteral("square");
    case ColumnStyle::Tapered: return QStringLiteral("tapered");
    case ColumnStyle::Round: return QStringLiteral("round");
    case ColumnStyle::StoneBase: return QStringLiteral("stone-base");
    }
    return {};
}

ColumnStyle columnStyleFromKey(const QString &key)
{
    for (int k = 0; k <= int(kLastColumnStyle); ++k)
        if (columnStyleKey(ColumnStyle(k)) == key)
            return ColumnStyle(k);
    return ColumnStyle::Square;
}

double usualColumnSize(ColumnStyle s)
{
    switch (s) {
    case ColumnStyle::Post: return units::inches(5.5);
    case ColumnStyle::Square: return units::inches(8);
    case ColumnStyle::Tapered: return units::inches(10);
    case ColumnStyle::Round: return units::inches(8);
    case ColumnStyle::StoneBase: return units::inches(18);
    }
    return units::inches(8);
}

PorchCover porchCover(const Project &p, const Deck &d)
{
    PorchCover pc;
    const size_t n = d.boundary.size();
    if (!d.covered || n < 3 || d.kind == OutdoorKind::Outbuilding)
        return pc;
    // The house side: the longest edge against the house, or the longest edge if it stands alone.
    size_t houseEdge = 0;
    double best = -1;
    bool against = false;
    for (size_t i = 0; i < n; ++i) {
        const bool h = deckEdgeAgainstHouse(p, d, i);
        const double len = distance(d.boundary[i], d.boundary[(i + 1) % n]);
        if ((h && !against) || (h == against && len > best)) {
            houseEdge = i;
            best = len;
            against = h;
        }
    }
    const Vec2 ea = d.boundary[houseEdge], eb = d.boundary[(houseEdge + 1) % n];
    const Vec2 u = (eb - ea).normalized();
    Vec2 v = u.perpendicular();
    Vec2 centre;
    for (Vec2 q : d.boundary)
        centre = centre + q;
    centre = centre * (1.0 / double(n));
    if (dot(centre - ea, v) < 0)
        v = v * -1.0;  // v runs from the house out across the porch
    double u0 = 1e18, u1 = -1e18, v1 = -1e18;
    for (Vec2 q : d.boundary) {
        u0 = std::min(u0, dot(q - ea, u));
        u1 = std::max(u1, dot(q - ea, u));
        v1 = std::max(v1, dot(q - ea, v));
    }
    if (u1 - u0 < units::feet(3) || v1 < units::feet(3))
        return pc;

    pc.floor = deckSurface(p, d);
    pc.size = d.columnSize > 0 ? d.columnSize : usualColumnSize(d.columns);
    // Where it meets the house: under the house's eave, or at the wall top.
    double wallTop = 0;
    for (const Wall &w : p.walls())
        if (w.level == d.level && w.kind == WallKind::Exterior)
            wallTop = std::max(wallTop, w.height);
    const Level *l = p.level(d.level);
    wallTop = (l ? l->elevation : 0.0) + (wallTop > 0 ? wallTop : p.defaults.wallHeight);
    double ledger = wallTop - units::inches(4);
    if (against && (p.roof.enabled || !p.roofPlanes.empty())) {
        const RoofModel roof = buildRoof(p);
        if (roof.valid() && roof.level == d.level)
            ledger = std::min(ledger, roof.eaveHeight - units::inches(6));
    }
    if (!against)
        ledger = pc.floor + kHeadroom + kBeamDepth + units::feet(2);
    const double run = v1 + kOverhang;
    const double s = (d.roofPitch > 0 ? d.roofPitch : std::min(p.roof.enabled ? p.roof.pitch : 4.0, 4.0)) / 12.0;
    // The beam sits on the columns just inside the open edge, with the porch at least
    // 7' 6" clear, and close to the house's own ceiling height. When that's above what
    // fits under the house eave, the porch roof ties into the main roof instead.
    const double beamV = v1 - pc.size / 2;
    const double clear = std::max(kHeadroom, wallTop - units::inches(12) - pc.floor);
    const double needed = pc.floor + clear + kBeamDepth + s * beamV;
    if (needed > ledger)
        ledger = needed;
    pc.pitch = s * 12;
    pc.ledger = ledger;
    pc.beamTop = ledger - s * beamV;
    pc.beamBottom = pc.beamTop - kBeamDepth;
    pc.beamA = ea + u * u0 + v * beamV;
    pc.beamB = ea + u * u1 + v * beamV;
    // Columns: at both ends and no more than 10' apart.
    const double span = (u1 - u0) - pc.size;
    const int bays = std::max(1, int(std::ceil(span / units::feet(10))));
    for (int k = 0; k <= bays; ++k)
        pc.columns.push_back(ea + u * (u0 + pc.size / 2 + span * k / bays) + v * beamV);
    if (!against) {
        // Standing alone: columns along the high side too.
        for (int k = 0; k <= bays; ++k)
            pc.columns.push_back(ea + u * (u0 + pc.size / 2 + span * k / bays) + v * (pc.size / 2));
    }
    const double r0 = against ? 0.0 : -kOverhang;
    pc.roof = {ea + u * (u0 - kOverhang) + v * r0, ea + u * (u1 + kOverhang) + v * r0, ea + u * (u1 + kOverhang) + v * run,
               ea + u * (u0 - kOverhang) + v * run};
    pc.rafterRun = run - r0;
    pc.roofArea = (u1 - u0 + 2 * kOverhang) * pc.rafterRun * std::sqrt(1 + s * s);
    pc.rafters = int(std::ceil((u1 - u0 + 2 * kOverhang) / units::inches(16))) + 1;
    pc.valid = true;
    return pc;
}

void addPorchCoverToMesh(const Project &p, const Deck &d, Mesh &mesh, bool withRoof)
{
    const PorchCover pc = porchCover(p, d);
    if (!pc.valid)
        return;
    const Vec2 u = (pc.beamB - pc.beamA).normalized();
    const double sz = pc.size;
    // Columns.
    for (Vec2 c : pc.columns) {
        const double z0 = pc.floor, z1 = pc.beamBottom;
        switch (d.columns) {
        case ColumnStyle::Post:
            frustum(mesh, c, u, sz, sz, z0, z1, Surface::Lumber);
            break;
        case ColumnStyle::Square:
            frustum(mesh, c, u, sz + 50, sz + 50, z0, z0 + units::inches(10), Surface::Trim);  // base trim
            frustum(mesh, c, u, sz, sz, z0 + units::inches(10), z1 - units::inches(6), Surface::Trim);
            frustum(mesh, c, u, sz + 50, sz + 50, z1 - units::inches(6), z1, Surface::Trim);  // cap
            break;
        case ColumnStyle::Tapered:
            frustum(mesh, c, u, sz + 76, sz + 76, z0, z0 + units::inches(12), Surface::Trim);
            frustum(mesh, c, u, sz, sz * 0.62, z0 + units::inches(12), z1 - units::inches(8), Surface::Trim);
            frustum(mesh, c, u, sz * 0.62 + 50, sz * 0.62 + 50, z1 - units::inches(8), z1, Surface::Trim);
            break;
        case ColumnStyle::Round:
            frustum(mesh, c, u, sz + 76, sz + 76, z0, z0 + units::inches(4), Surface::Trim);
            cylinder(mesh, c, sz / 2, sz * 0.44, z0 + units::inches(4), z1 - units::inches(4), Surface::Trim);
            frustum(mesh, c, u, sz + 76, sz + 76, z1 - units::inches(4), z1, Surface::Trim);
            break;
        case ColumnStyle::StoneBase: {
            const double baseTop = z0 + units::inches(40);
            frustum(mesh, c, u, sz, sz, z0, baseTop, Surface::Concrete, 0x8c8173);
            frustum(mesh, c, u, sz + 50, sz + 50, baseTop, baseTop + units::inches(3), Surface::Concrete, 0x9e978c);  // cap stone
            frustum(mesh, c, u, sz * 0.6, sz * 0.4, baseTop + units::inches(3), z1 - units::inches(6), Surface::Trim);
            frustum(mesh, c, u, sz * 0.4 + 50, sz * 0.4 + 50, z1 - units::inches(6), z1, Surface::Trim);
            break;
        }
        }
    }
    // The beam, wrapped in trim.
    addBeam(mesh, pc.beamA, pc.beamB, units::inches(3), pc.beamBottom, pc.beamTop, Surface::Trim);
    if (!withRoof)
        return;
    // Roof surface, a little above the rafters, and the porch ceiling under it.
    const Polygon &r = pc.roof;
    const Vec2 v = u.perpendicular() * (dot(r[3] - r[0], u.perpendicular()) > 0 ? 1.0 : -1.0);
    const double s = pc.pitch / 12.0;
    const Vec2 houseLine = pc.beamA - v * dot(pc.beamA - r[0], v);  // the roof's high edge, on the house side
    auto zAt = [&](Vec2 q) { return pc.ledger + units::inches(7) - s * dot(q - houseLine, v) - s * 0.0; };
    Vec3 R[4];
    for (int k = 0; k < 4; ++k)
        R[k] = {r[k].x, r[k].y, zAt(r[k])};
    // Faces up and outward.
    const bool up = cross(R[1] - R[0], R[2] - R[0]).z > 0;
    if (up)
        quad(mesh, R[0], R[1], R[2], R[3], Surface::Roof);
    else
        quad(mesh, R[0], R[3], R[2], R[1], Surface::Roof);
    // Fascia along the low edge and the two rakes, and a sloped ceiling under the rafters.
    const double fascia = units::inches(7.25);
    addBeam(mesh, r[2] - v * 12, r[3] - v * 12, 12, R[2].z - fascia, R[2].z, Surface::Fascia);
    for (int k : {0, 1}) {
        const Vec2 a = r[k], b = r[k == 0 ? 3 : 2];
        const Vec3 A{a.x, a.y, zAt(a)}, B{b.x, b.y, zAt(b)};
        const Vec3 A0{a.x, a.y, A.z - fascia}, B0{b.x, b.y, B.z - fascia};
        quad(mesh, A0, B0, B, A, Surface::Fascia);
        quad(mesh, A, B, B0, A0, Surface::Fascia);
    }
    Vec3 C[4];
    for (int k = 0; k < 4; ++k)
        C[k] = {r[k].x, r[k].y, zAt(r[k]) - fascia};
    if (up)
        quad(mesh, C[0], C[3], C[2], C[1], Surface::Ceiling);
    else
        quad(mesh, C[0], C[1], C[2], C[3], Surface::Ceiling);
}

void addPorchMaterials(const Project &p, std::vector<MaterialLine> &lines)
{
    const QString cat = QStringLiteral("Covered porches");
    auto add = [&](const QString &item, double qty, const QString &unit, const QString &note = {}) {
        if (qty > 0)
            lines.push_back({cat, item, qty, unit, note});
    };
    auto up = [](double x) { return std::ceil(x - 1e-9); };
    const double ft = 304.8;
    std::map<QString, int> columns;
    double beam = 0, ledger = 0, roof = 0;
    std::map<int, int> rafters;  // length in feet -> count
    int footings = 0;
    for (const Deck &d : p.decks()) {
        const PorchCover pc = porchCover(p, d);
        if (!pc.valid)
            continue;
        columns[QStringLiteral("%1, %2").arg(columnStyleName(d.columns), units::formatLength(pc.size, units::System::Imperial))] +=
            int(pc.columns.size());
        beam += distance(pc.beamA, pc.beamB);
        ledger += distance(pc.roof[0], pc.roof[1]);
        roof += pc.roofArea;
        rafters[int(std::ceil(pc.rafterRun * std::sqrt(1 + pc.pitch * pc.pitch / 144) / ft / 2) * 2)] += pc.rafters;
        if (d.flatwork())
            footings += int(pc.columns.size());
    }
    for (const auto &[name, count] : columns)
        add(name, count, QStringLiteral("pcs"), QStringLiteral("With post bases and caps"));
    add(QStringLiteral("2x12 beam, doubled, wrapped in trim"), up(beam * 2 / ft * 1.1), QStringLiteral("lin ft"));
    add(QStringLiteral("2x8 ledger, bolted to the house"), up(ledger / ft * 1.1), QStringLiteral("lin ft"),
        QStringLiteral("Flash over it before the siding goes back on"));
    for (const auto &[len, count] : rafters)
        add(QStringLiteral("2x6 x %1' rafters, 16\" o.c.").arg(len), count, QStringLiteral("pcs"));
    add(QStringLiteral("1/2\" roof sheathing, 4x8"), up(roof / (ft * ft) * 1.1 / 32), QStringLiteral("sheets"));
    add(QStringLiteral("Porch roofing"), up(roof / (ft * ft) * 1.1 / 100), QStringLiteral("squares"),
        QStringLiteral("Match the house roof; low slopes under 3/12 need membrane"));
    add(QStringLiteral("Beadboard porch ceiling"), up(roof / (ft * ft) * 1.05), QStringLiteral("sq ft"));
    add(QStringLiteral("Column footings, 16\" round"), footings, QStringLiteral("pcs"), QStringLiteral("Under each column on a slab porch"));
}

} // namespace hewn
