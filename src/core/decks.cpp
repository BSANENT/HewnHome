#include "decks.h"
#include "materials.h"
#include <QStringList>
#include "foundation.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace hewn {

namespace {
constexpr double kJoistDepth = 184.15;    // 2x8, 7 1/4"
constexpr double kBoardThickness = 25.4;  // 5/4 decking, 1"
constexpr double kStepDown = 25.4;        // deck surface 1" below the floor inside
constexpr double kRailHeight = 914.4;     // 36"

double levelFloor(const Project &p, Id level)
{
    const Level *l = p.level(level);
    return l ? l->elevation : 0.0;
}
} // namespace

bool deckEdgeAgainstHouse(const Project &project, const Deck &deck, size_t edge)
{
    const Vec2 a = deck.boundary[edge], b = deck.boundary[(edge + 1) % deck.boundary.size()];
    const double len = distance(a, b);
    if (len < 1)
        return false;
    const Vec2 dir = (b - a) * (1.0 / len);
    const Vec2 mid = (a + b) * 0.5;
    for (const Wall &w : project.walls()) {
        if (w.level != deck.level || w.length() < 1)
            continue;
        const Vec2 wd = (w.end - w.start).normalized();
        if (std::abs(dot(wd, dir)) < 0.999)
            continue;  // not parallel
        const Vec2 q = closestPointOnSegment(mid, w.start, w.end);
        if (distance(q, mid) <= w.thickness / 2 + units::inches(2))
            return true;
    }
    return false;
}

Vec2 deckBoardDirection(const Project &project, const Deck &deck)
{
    const size_t n = deck.boundary.size();
    Vec2 best{1, 0};
    double bestLen = -1;
    bool bestAgainst = false;
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = deck.boundary[i], b = deck.boundary[(i + 1) % n];
        const double len = distance(a, b);
        const bool against = !deck.flatwork() && deckEdgeAgainstHouse(project, deck, i);
        if ((against && !bestAgainst) || (against == bestAgainst && len > bestLen)) {
            best = (b - a).normalized();
            bestLen = len;
            bestAgainst = against;
        }
    }
    return best;
}

DeckFraming deckFraming(const Project &project, const Deck &deck)
{
    DeckFraming f;
    const Vec2 u = deckBoardDirection(project, deck), v = u.perpendicular();
    double u0 = std::numeric_limits<double>::infinity(), u1 = -u0, v0 = u0, v1 = -u0;
    for (Vec2 pt : deck.boundary) {
        u0 = std::min(u0, dot(pt, u));
        u1 = std::max(u1, dot(pt, u));
        v0 = std::min(v0, dot(pt, v));
        v1 = std::max(v1, dot(pt, v));
    }
    f.length = u1 - u0;
    f.width = v1 - v0;
    f.joists = int(std::ceil(f.length / units::inches(16) - 1e-6)) + 1;
    for (size_t i = 0; i < deck.boundary.size(); ++i) {
        const double len = distance(deck.boundary[i], deck.boundary[(i + 1) % deck.boundary.size()]);
        if (deckEdgeAgainstHouse(project, deck, i)) {
            f.ledger += len;
        } else {
            f.rim += len;
            if (deck.railing)
                f.railing += len;
        }
    }
    // 2x8 joists span about 12'; a beam every 12' of span, posts every 8' along it.
    // Free-standing decks need a beam on the house side too.
    f.beamRows = int(std::ceil(f.width / units::feet(12) - 1e-6)) + (f.ledger > 0 ? 0 : 1);
    f.beamRows = std::max(f.beamRows, 1);
    f.posts = f.beamRows * (int(std::ceil(f.length / units::feet(8) - 1e-6)) + 1);
    f.postLength = std::max(0.0, deck.height - kBoardThickness - kJoistDepth) + units::feet(2);  // plus 2' set in the footing
    return f;
}

namespace {
void addBox(Mesh &m, Vec2 a, Vec2 b, double halfWidth, double z0, double z1, Surface s)
{
    addBeam(m, a, b, halfWidth, z0, z1, s);
}
} // namespace

QString outdoorKindName(OutdoorKind kind)
{
    switch (kind) {
    case OutdoorKind::Deck: return QStringLiteral("Deck or porch");
    case OutdoorKind::ConcretePatio: return QStringLiteral("Concrete patio");
    case OutdoorKind::PaverPatio: return QStringLiteral("Paver patio");
    case OutdoorKind::Walkway: return QStringLiteral("Sidewalk");
    case OutdoorKind::Driveway: return QStringLiteral("Driveway");
    case OutdoorKind::Outbuilding: return QStringLiteral("Shed or outbuilding");
    }
    return {};
}

double flatworkTop(const Project &project)
{
    const double grade = foundationPlan(project).empty() ? 0.0 : floorSystem(project).grade;
    return grade + units::inches(1);
}

void addFlatworkMaterials(const Project &p, std::vector<MaterialLine> &lines)
{
    const QString cat = QStringLiteral("Flatwork");
    auto add = [&](const QString &item, double qty, const QString &unit, const QString &note = {}) {
        if (qty > 0)
            lines.push_back({cat, item, qty, unit, note});
    };
    auto up = [](double x) { return std::ceil(x - 1e-9); };
    const double ft = 304.8, sqft = ft * ft, cuft = sqft * ft;
    double concrete = 0, concreteArea = 0, edgeFt = 0, driveArea = 0, pavers = 0, paverEdge = 0;
    QStringList parts;
    for (const Deck &d : p.decks()) {
        if (!d.flatwork() || d.kind == OutdoorKind::Outbuilding)
            continue;
        const double a = std::abs(area(d.boundary));
        double perim = 0;
        for (size_t i = 0; i < d.boundary.size(); ++i)
            perim += distance(d.boundary[i], d.boundary[(i + 1) % d.boundary.size()]);
        if (d.kind == OutdoorKind::PaverPatio) {
            pavers += a;
            paverEdge += perim;
            continue;
        }
        concrete += a * d.thickness;
        concreteArea += a;
        edgeFt += perim / ft;
        if (d.kind == OutdoorKind::Driveway)
            driveArea += a;
        parts << QStringLiteral("%1 %2 sq ft at %3").arg(d.name).arg(std::lround(a / sqft)).arg(units::formatLength(d.thickness, units::System::Imperial));
    }
    if (concreteArea > 0) {
        add(QStringLiteral("Ready-mix concrete, 3000 psi"), up(concrete / (27 * cuft) * 1.05 * 2) / 2, QStringLiteral("cu yd"),
            parts.join(QStringLiteral("; ")) + QStringLiteral(", plus 5%"));
        add(QStringLiteral("Gravel base, 4\" compacted"), up(concreteArea / sqft * (4.0 / 12) / 27 * 1.1), QStringLiteral("cu yd"));
        add(QStringLiteral("#4 rebar, 20'"), up(driveArea / sqft / 4 * 1.1 / 20 * 2), QStringLiteral("pcs"),
            QStringLiteral("Driveways: 24\" each way"));
        add(QStringLiteral("Welded wire mesh, 5' x 10' sheets"), up((concreteArea - driveArea) / sqft * 1.1 / 50), QStringLiteral("sheets"),
            QStringLiteral("Patios and walks"));
        add(QStringLiteral("2x4 x 12' form boards"), up(edgeFt * 1.1 / 12), QStringLiteral("pcs"), QStringLiteral("Edge forms, reusable"));
        add(QStringLiteral("Expansion joint, 1/2\" x 4\""), up(edgeFt * 0.5), QStringLiteral("lin ft"),
            QStringLiteral("Against the house, steps and other slabs; tool control joints every 8' to 10'"));
        add(QStringLiteral("Concrete sealer"), up(concreteArea / sqft / 250), QStringLiteral("gal"));
    }
    if (pavers > 0) {
        add(QStringLiteral("Concrete pavers"), up(pavers / sqft * 1.08), QStringLiteral("sq ft"), QStringLiteral("Plus 8% for cuts"));
        add(QStringLiteral("Gravel base, 6\" compacted"), up(pavers / sqft * 0.5 / 27 * 1.1), QStringLiteral("cu yd"), QStringLiteral("Under the pavers"));
        add(QStringLiteral("Bedding sand, 1\""), up(pavers / sqft / 12 / 27 * 1.1 * 10) / 10, QStringLiteral("cu yd"));
        add(QStringLiteral("Paver edge restraint, 8'"), up(paverEdge / ft / 8 * 1.05), QStringLiteral("pcs"));
        add(QStringLiteral("Polymeric sand, 50 lb"), up(pavers / sqft / 60), QStringLiteral("bags"));
    }
}

void addDeckToMesh(const Project &project, const Deck &deck, Mesh &mesh, bool framing)
{
    const size_t n = deck.boundary.size();
    if (n < 3)
        return;
    if (deck.kind == OutdoorKind::Outbuilding) {
        // A simple box with a low roof: walls in the siding colour, roof in the roof colour.
        const double base = flatworkTop(project) - units::inches(1), top = base + deck.thickness, peak = top + units::feet(1);
        const bool ccw = signedArea(deck.boundary) > 0;
        for (size_t i = 0; i < n; ++i) {
            Vec2 a = deck.boundary[i], b = deck.boundary[(i + 1) % n];
            if (!ccw)
                std::swap(a, b);
            const Vec3 p0{a.x, a.y, base}, p1{b.x, b.y, base}, p2{b.x, b.y, top}, p3{a.x, a.y, top};
            const Vec3 nn = normalize(cross(p1 - p0, p2 - p0));
            mesh.triangles.push_back({{p0, p1, p2}, nn, Surface::Siding});
            mesh.triangles.push_back({{p0, p2, p3}, nn, Surface::Siding});
            // A low hip up to the middle.
            Vec2 mid;
            for (Vec2 v : deck.boundary)
                mid = mid + v;
            mid = mid * (1.0 / double(n));
            const Vec3 apex{mid.x, mid.y, peak};
            const Vec3 rn = normalize(cross(p2 - p3, apex - p3));
            mesh.triangles.push_back({{p3, p2, apex}, rn, Surface::Roof});
        }
        return;
    }
    if (deck.flatwork()) {
        // A slab at grade: concrete, or pavers in a warm brick colour.
        const double top = flatworkTop(project), bottom = top - deck.thickness;
        const unsigned colour = deck.kind == OutdoorKind::PaverPatio ? 0xa88468u : 0u;
        for (const auto &t : triangulate(deck.boundary)) {
            Vec3 a{deck.boundary[t[0]].x, deck.boundary[t[0]].y, top};
            Vec3 b{deck.boundary[t[1]].x, deck.boundary[t[1]].y, top};
            Vec3 c{deck.boundary[t[2]].x, deck.boundary[t[2]].y, top};
            if (cross(b - a, c - a).z < 0)
                std::swap(b, c);
            mesh.triangles.push_back({{a, b, c}, {0, 0, 1}, Surface::Concrete, colour});
        }
        const bool ccw = signedArea(deck.boundary) > 0;
        for (size_t i = 0; i < n; ++i) {
            Vec2 a = deck.boundary[i], b = deck.boundary[(i + 1) % n];
            if (!ccw)
                std::swap(a, b);
            const Vec3 p0{a.x, a.y, bottom}, p1{b.x, b.y, bottom}, p2{b.x, b.y, top}, p3{a.x, a.y, top};
            const Vec3 nn = normalize(cross(p1 - p0, p2 - p0));
            mesh.triangles.push_back({{p0, p1, p2}, nn, Surface::Concrete, colour});
            mesh.triangles.push_back({{p0, p2, p3}, nn, Surface::Concrete, colour});
        }
        return;
    }
    // A step down from the floor inside, but never under the ground plane.
    // The ground is below the first floor by the foundation's height (see floorSystem).
    const double grade = foundationPlan(project).empty() ? 0.0 : floorSystem(project).grade;
    const double top = std::max(levelFloor(project, deck.level) - kStepDown, grade + 6.0);
    const double ground = std::max(top - deck.height, grade);
    const double underside = std::max(top - kBoardThickness - kJoistDepth, ground);

    const DeckFraming f = deckFraming(project, deck);
    const Vec2 u = deckBoardDirection(project, deck), v = u.perpendicular();
    double u0 = std::numeric_limits<double>::infinity(), u1 = -u0, v0 = u0, v1 = -u0;
    for (Vec2 pt : deck.boundary) {
        u0 = std::min(u0, dot(pt, u));
        u1 = std::max(u1, dot(pt, u));
        v0 = std::min(v0, dot(pt, v));
        v1 = std::max(v1, dot(pt, v));
    }
    // Beams sit at the far edge from the house and evenly between.
    const bool houseAtLow = [&] {
        for (size_t i = 0; i < n; ++i)
            if (deckEdgeAgainstHouse(project, deck, i)) {
                const Vec2 mid = (deck.boundary[i] + deck.boundary[(i + 1) % n]) * 0.5;
                return dot(mid, v) - v0 < v1 - dot(mid, v);
            }
        return true;
    }();
    std::vector<double> beamRows;
    for (int r = 0; r < f.beamRows; ++r) {
        double t = f.ledger > 0 ? double(r + 1) / f.beamRows : (f.beamRows > 1 ? double(r) / (f.beamRows - 1) : 1.0);
        if (f.ledger > 0 && !houseAtLow)
            t = 1.0 - t;
        beamRows.push_back(v0 + (v1 - v0) * t + (t > 0.5 ? -1 : 1) * units::inches(18));  // a little in from the edge
    }
    const int perRow = f.posts / std::max(1, f.beamRows);
    auto postsOf = [&](double vv) {
        std::vector<Vec2> out;
        for (int k = 0; k < perRow; ++k) {
            const double uu = u0 + units::inches(6) + (u1 - u0 - units::inches(12)) * (perRow > 1 ? double(k) / (perRow - 1) : 0.5);
            const Vec2 c = u * uu + v * vv;
            if (containsPoint(deck.boundary, c))
                out.push_back(c);
        }
        return out;
    };
    // Where a line along v crosses the deck: [lo, hi] in v, or empty.
    auto chord = [&](double uu, double &lo, double &hi) {
        lo = 1e18, hi = -1e18;
        for (size_t i = 0; i < n; ++i) {
            const Vec2 a = deck.boundary[i], b = deck.boundary[(i + 1) % n];
            const double da = dot(a, u) - uu, db = dot(b, u) - uu;
            if ((da < 0) == (db < 0) && da != 0 && db != 0)
                continue;
            const double t = std::abs(da - db) < 1e-9 ? 0.0 : da / (da - db);
            const double vv = dot(a + (b - a) * t, v);
            lo = std::min(lo, vv), hi = std::max(hi, vv);
        }
        return hi > lo;
    };

    if (framing) {
        const double jTop = top - kBoardThickness, jBot = jTop - kJoistDepth;
        const Surface L = Surface::Lumber;
        // Ledger against the house, rim (band) joists round the rest.
        for (size_t i = 0; i < n; ++i) {
            const Vec2 a = deck.boundary[i], b = deck.boundary[(i + 1) % n];
            const Vec2 inward = (b - a).normalized().perpendicular() * (signedArea(deck.boundary) > 0 ? 1.0 : -1.0);
            addBox(mesh, a + inward * 19, b + inward * 19, 19, jBot, jTop, L);
        }
        // Joists at 16" across the boards, hung from the ledger and rim.
        for (double uu = u0 + units::inches(16); uu < u1 - 20; uu += units::inches(16)) {
            double lo, hi;
            if (!chord(uu, lo, hi))
                continue;
            addBox(mesh, u * uu + v * (lo + 38), u * uu + v * (hi - 38), 19, jBot, jTop, L);
        }
        // Doubled 2x10 beams under the joists, on 6x6 posts on footings.
        const double beamBot = jBot - units::inches(9.25);
        for (double vv : beamRows) {
            double lo = 1e18, hi = -1e18;
            for (Vec2 pt : deck.boundary)
                lo = std::min(lo, dot(pt, u)), hi = std::max(hi, dot(pt, u));
            addBox(mesh, u * (lo + 38) + v * vv, u * (hi - 38) + v * vv, 38, beamBot, jBot, L);
            for (Vec2 c : postsOf(vv)) {
                if (beamBot - ground > 1)
                    addBox(mesh, c - u * 70, c + u * 70, 70, ground, beamBot, L);
                addBox(mesh, c - u * 203, c + u * 203, 203, ground - units::inches(12), ground + units::inches(2), Surface::Concrete);
            }
        }
        return;
    }

    // Board surface.
    for (const auto &t : triangulate(deck.boundary)) {
        Vec3 a{deck.boundary[t[0]].x, deck.boundary[t[0]].y, top};
        Vec3 b{deck.boundary[t[1]].x, deck.boundary[t[1]].y, top};
        Vec3 c{deck.boundary[t[2]].x, deck.boundary[t[2]].y, top};
        if (cross(b - a, c - a).z < 0)
            std::swap(b, c);
        mesh.triangles.push_back({{a, b, c}, {0, 0, 1}, Surface::Deck});
    }
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = deck.boundary[i], b = deck.boundary[(i + 1) % n];
        const bool house = deckEdgeAgainstHouse(project, deck, i);
        // Rim joist face under the boards, inset so it sits inside the outline.
        const Vec2 inward = (b - a).normalized().perpendicular() * (signedArea(deck.boundary) > 0 ? 1.0 : -1.0);
        if (!house)
            addBox(mesh, a + inward * 19, b + inward * 19, 19, underside, top - 0.5, Surface::Deck);
        if (house || !deck.railing)
            continue;
        // Wood railing: 4x4 posts at 6' or less, a 2x6 cap, 2x4 top and bottom
        // rails and 2x2 spindles with 4" between them.
        const double len = distance(a, b);
        const Vec2 dir = (b - a).normalized();
        const int spans = std::max(1, int(std::ceil(len / units::feet(6))));
        const Vec2 a2 = a + inward * 45, b2 = b + inward * 45;
        for (int k = 0; k <= spans; ++k) {
            const Vec2 p = a2 + (b2 - a2) * (double(k) / spans);
            addBox(mesh, p - dir * 44, p + dir * 44, 44, top, top + kRailHeight - 38, Surface::Railing);
        }
        addBox(mesh, a2, b2, 70, top + kRailHeight - 38, top + kRailHeight, Surface::Railing);           // cap
        addBox(mesh, a2, b2, 19, top + kRailHeight - 38 - 89, top + kRailHeight - 38, Surface::Railing); // top rail
        addBox(mesh, a2, b2, 19, top + 89, top + 178, Surface::Railing);                                 // bottom rail
        const double spindle = 38, gap = 101.6;
        for (int k = 0; k < spans; ++k) {
            const double s0 = len * k / spans + 44, s1 = len * (k + 1) / spans - 44;
            const int count = std::max(0, int(std::floor((s1 - s0 - gap) / (spindle + gap))));
            const double used = count * spindle + (count + 1) * gap, start = s0 + (s1 - s0 - used) / 2 + gap;
            for (int q = 0; q < count; ++q) {
                const Vec2 c = a2 + dir * (start + q * (spindle + gap) + spindle / 2);
                addBox(mesh, c - dir * 19, c + dir * 19, 19, top + 178, top + kRailHeight - 38 - 89, Surface::Railing);
            }
        }
    }
    // Posts down to the ground under each beam row.
    if (underside - ground > 1)
        for (double vv : beamRows)
            for (Vec2 c : postsOf(vv))
                addBox(mesh, c - u * 70, c + u * 70, 70, ground, underside, Surface::Railing);
}

} // namespace hewn
