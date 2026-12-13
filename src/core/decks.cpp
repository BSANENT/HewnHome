#include "decks.h"
#include "materials.h"
#include <QStringList>
#include "foundation.h"
#include "deckplan.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace hewn {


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
    // A summary of the deck builder's plan (see deckplan.h).
    DeckFraming f;
    const DeckPlan plan = deckPlan(project, deck);
    if (!plan.valid)
        return f;
    f.length = plan.length;
    f.width = plan.depth;
    f.joists = int(plan.joists.size());
    for (const DeckLine &l : plan.ledger)
        f.ledger += distance(l.a, l.b);
    for (const DeckLine &l : plan.rim)
        f.rim += distance(l.a, l.b);
    for (const DeckLine &l : plan.guards)
        f.railing += distance(l.a, l.b);
    f.beamRows = int(plan.beams.size());
    f.posts = int(plan.posts.size());
    f.postLength = plan.tallestPost + units::feet(2);
    return f;
}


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
    addDeckPlanToMesh(project, deck, deckPlan(project, deck), mesh, framing);
}

} // namespace hewn
