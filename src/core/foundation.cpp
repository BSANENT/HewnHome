#include "foundation.h"

#include "materials.h"
#include "roof.h"

#include <QStringList>
#include <algorithm>
#include <cmath>

namespace hewn {

QString foundationKindName(FoundationKind kind)
{
    return kind == FoundationKind::Crawlspace ? QStringLiteral("Crawlspace on stem walls")
                                              : QStringLiteral("Slab on grade");
}

Polygon offsetPolygon(const Polygon &poly, double d)
{
    const size_t n = poly.size();
    if (n < 3)
        return poly;
    const double sign = signedArea(poly) >= 0 ? 1.0 : -1.0;  // outward is right of each edge for CCW
    Polygon out;
    for (size_t i = 0; i < n; ++i) {
        const Vec2 prev = poly[(i + n - 1) % n], cur = poly[i], next = poly[(i + 1) % n];
        const Vec2 e1 = (cur - prev).normalized(), e2 = (next - cur).normalized();
        const Vec2 n1 = e1.perpendicular() * -sign, n2 = e2.perpendicular() * -sign;  // outward normals
        Vec2 bis = n1 + n2;
        const double len = bis.length();
        if (len < 1e-9) {
            out.push_back(cur + n1 * d);
            continue;
        }
        bis = bis * (1.0 / len);
        const double cosHalf = dot(bis, n1);
        out.push_back(cur + bis * (d / std::max(cosHalf, 0.2)));
    }
    return out;
}

namespace {

double perimeterOf(const Polygon &poly)
{
    double total = 0.0;
    for (size_t i = 0; i < poly.size(); ++i)
        total += distance(poly[i], poly[(i + 1) % poly.size()]);
    return total;
}

// Where the line y = c (or x = c when `alongX` is false) runs inside the polygon.
std::vector<Segment> chordsAt(const Polygon &poly, double c, bool alongX)
{
    std::vector<double> hits;
    for (size_t i = 0; i < poly.size(); ++i) {
        const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
        const double ac = alongX ? a.y : a.x, bc = alongX ? b.y : b.x;
        if ((ac <= c) == (bc <= c))
            continue;
        const double t = (c - ac) / (bc - ac);
        hits.push_back(alongX ? a.x + (b.x - a.x) * t : a.y + (b.y - a.y) * t);
    }
    std::sort(hits.begin(), hits.end());
    std::vector<Segment> out;
    for (size_t i = 0; i + 1 < hits.size(); i += 2) {
        if (alongX)
            out.push_back({{hits[i], c}, {hits[i + 1], c}});
        else
            out.push_back({{c, hits[i]}, {c, hits[i + 1]}});
    }
    return out;
}

} // namespace

FoundationPlan foundationPlan(const Project &p)
{
    if (p.hasDemolition())
        return foundationPlan(asBuilt(p));
    FoundationPlan plan;
    if (p.levels().empty())
        return plan;
    // The lowest floor that has closed outside walls.
    Polygon centre;
    for (const Level &l : p.levels()) {
        centre = exteriorOutline(p, l.id);
        if (centre.size() >= 3) {
            plan.level = l.id;
            break;
        }
    }
    if (centre.size() < 3)
        return plan;
    if (signedArea(centre) < 0)
        std::reverse(centre.begin(), centre.end());
    double thick = p.defaults.exteriorWallThickness;
    for (const Wall &w : p.walls())
        if (w.level == plan.level && w.kind == WallKind::Exterior) {
            thick = w.thickness;
            break;
        }
    const FoundationSettings &f = p.foundation;
    plan.outline = offsetPolygon(centre, thick / 2);
    plan.perimeter = perimeterOf(plan.outline);
    plan.area = area(plan.outline);
    plan.wallOuter = plan.outline;
    if (f.kind == FoundationKind::Slab) {
        plan.wallThickness = f.footingWidth;
        plan.wallInner = offsetPolygon(plan.outline, -f.footingWidth);
        plan.footingOuter = plan.wallOuter;
        plan.footingInner = plan.wallInner;
    } else {
        const double stem = units::inches(8);
        plan.wallThickness = stem;
        plan.wallInner = offsetPolygon(plan.outline, -stem);
        const double mid = -stem / 2;
        plan.footingOuter = offsetPolygon(plan.outline, mid + f.footingWidth / 2);
        plan.footingInner = offsetPolygon(plan.outline, mid - f.footingWidth / 2);
    }

    // Anchor bolts in the sill: 12" from each corner, then no more than 6' apart.
    const Polygon sill = offsetPolygon(plan.outline, -units::inches(2.75));
    for (size_t i = 0; i < sill.size(); ++i) {
        const Vec2 a = sill[i], b = sill[(i + 1) % sill.size()];
        const double len = distance(a, b);
        const double end = units::inches(12);
        if (len < 2 * end) {
            plan.anchorBolts.push_back((a + b) * 0.5);
            continue;
        }
        const int gaps = std::max(1, int(std::ceil((len - 2 * end) / kAnchorSpacing - 1e-9)));
        for (int k = 0; k <= gaps; ++k)
            plan.anchorBolts.push_back(a + (b - a) * ((end + (len - 2 * end) * k / gaps) / len));
    }

    if (f.kind == FoundationKind::Crawlspace) {
        // Girders along the long side, close enough that the joists span no more than 14'.
        double minX = 1e18, maxX = -1e18, minY = 1e18, maxY = -1e18;
        for (Vec2 v : plan.wallInner) {
            minX = std::min(minX, v.x);
            maxX = std::max(maxX, v.x);
            minY = std::min(minY, v.y);
            maxY = std::max(maxY, v.y);
        }
        const bool alongX = (maxX - minX) >= (maxY - minY);
        const double lo = alongX ? minY : minX, hi = alongX ? maxY : maxX;
        const double span = hi - lo;
        const int rows = std::max(0, int(std::ceil(span / kMaxJoistSpan - 1e-9)) - 1);
        plan.joistSpan = span / (rows + 1);
        plan.joistDirection = alongX ? Vec2{0, 1} : Vec2{1, 0};
        for (int r = 1; r <= rows; ++r) {
            const double c = lo + span * r / (rows + 1);
            for (const Segment &g : chordsAt(plan.wallInner, c, alongX)) {
                plan.girders.push_back(g);
                const double len = distance(g.a, g.b);
                const int bays = std::max(1, int(std::ceil(len / kPierSpacing - 1e-9)));
                for (int k = 1; k < bays; ++k)
                    plan.piers.push_back(g.a + (g.b - g.a) * (double(k) / bays));
            }
        }
    }
    return plan;
}

QStringList foundationNotes(const Project &p, const FoundationPlan &plan)
{
    const FoundationSettings &f = p.foundation;
    auto len = [](double mm) { return units::formatLength(mm, units::System::Imperial, 4); };
    QStringList notes;
    if (f.kind == FoundationKind::Slab) {
        notes << QStringLiteral("%1 concrete slab, 3000 psi, on 10 mil vapor barrier over 4\" compacted gravel").arg(len(f.slabThickness))
              << QStringLiteral("Welded wire mesh or #3 bars at 18\" each way, held up in the slab")
              << QStringLiteral("Thickened edge %1 wide x %2 deep, two #4 bars continuous")
                     .arg(len(f.footingWidth), len(f.footingDepth + f.slabThickness));
    } else {
        notes << QStringLiteral("8\" concrete stem wall on %1 x %2 footing, two #4 bars continuous")
                     .arg(len(f.footingWidth), len(f.footingDepth))
              << QStringLiteral("Stem wall %1 above grade, #4 verticals at 48\" on centre").arg(len(f.stemHeight))
              << QStringLiteral("Girders: three 2x10 treated, on 16\" CMU piers %1 on centre max over 24\" x 24\" x 10\" footings")
                     .arg(len(kPierSpacing))
              << QStringLiteral("2x10 floor joists at 16\" on centre, longest span %1").arg(len(plan.joistSpan))
              << QStringLiteral("3/4\" tongue-and-groove subfloor, glued and screwed")
              << QStringLiteral("6 mil vapor barrier over the crawlspace ground; vents of 1 sq ft per 150 sq ft");
    }
    notes << QStringLiteral("Bottom of footings %1 below grade: confirm the local frost depth").arg(len(f.frostDepth))
          << QStringLiteral("1/2\" anchor bolts, 7\" into concrete, 12\" from corners and 6' on centre max (%1 bolts)")
                 .arg(plan.anchorBolts.size())
          << QStringLiteral("Treated 2x6 sill plate on sill seal");
    return notes;
}

void addFoundationMaterials(const Project &p, std::vector<MaterialLine> &lines)
{
    if (p.hasDemolition())
        { addFoundationMaterials(asBuilt(p), lines); return; }
    const FoundationPlan plan = foundationPlan(p);
    if (plan.empty())
        return;
    const FoundationSettings &f = p.foundation;
    const QString cat = QStringLiteral("Foundation");
    auto add = [&](const QString &item, double qty, const QString &unit, const QString &note = {}) {
        if (qty > 0)
            lines.push_back({cat, item, qty, unit, note});
    };
    auto up = [](double x) { return std::ceil(x - 1e-9); };
    const double ft = 304.8, sqft = ft * ft, cuyd = 27 * sqft * ft;
    const double perimFt = plan.perimeter / ft;
    const double inside = area(plan.wallInner);

    double footing = 0.0, walls = 0.0, slab = 0.0, piers = 0.0;
    double rebarFt = 0.0;
    if (f.kind == FoundationKind::Slab) {
        walls = plan.perimeter * f.footingWidth * (f.footingDepth + f.slabThickness);
        slab = inside * f.slabThickness;
        rebarFt = 2 * perimFt;
    } else {
        const double stemTotal = f.frostDepth - f.footingDepth + f.stemHeight;
        footing = plan.perimeter * f.footingWidth * f.footingDepth;
        walls = plan.perimeter * units::inches(8) * stemTotal;
        piers = double(plan.piers.size()) * units::inches(24) * units::inches(24) * units::inches(10);
        rebarFt = 3 * perimFt + (perimFt / 4) * (stemTotal / ft + 1);
    }
    const double concrete = (footing + walls + slab + piers) / cuyd * 1.05;
    QStringList parts;
    if (footing > 0)
        parts << QStringLiteral("footings %1").arg(formatQuantity(std::round(footing / cuyd * 10) / 10));
    if (walls > 0)
        parts << (f.kind == FoundationKind::Slab ? QStringLiteral("thickened edge %1") : QStringLiteral("stem walls %1"))
                     .arg(formatQuantity(std::round(walls / cuyd * 10) / 10));
    if (slab > 0)
        parts << QStringLiteral("slab %1").arg(formatQuantity(std::round(slab / cuyd * 10) / 10));
    if (piers > 0)
        parts << QStringLiteral("pier footings %1").arg(formatQuantity(std::round(piers / cuyd * 10) / 10));
    add(QStringLiteral("Ready-mix concrete, 3000 psi"), up(concrete * 2) / 2, QStringLiteral("cu yd"),
        parts.join(QStringLiteral(", ")) + QStringLiteral(" cu yd, plus 5%"));
    add(QStringLiteral("#4 rebar, 20'"), up(rebarFt * 1.1 / 20), QStringLiteral("pcs"));

    if (f.kind == FoundationKind::Slab) {
        add(QStringLiteral("Welded wire mesh, 5' x 10' sheets"), up(inside / sqft * 1.1 / 50), QStringLiteral("sheets"));
        add(QStringLiteral("10 mil vapor barrier"), up(inside / sqft * 1.15), QStringLiteral("sq ft"));
        add(QStringLiteral("Gravel base, 4\" compacted"), up(inside / sqft * (4.0 / 12) / 27 * 1.1), QStringLiteral("cu yd"));
    } else {
        add(QStringLiteral("6 mil vapor barrier"), up(inside / sqft * 1.15), QStringLiteral("sq ft"), QStringLiteral("Over the crawlspace ground"));
        add(QStringLiteral("Foundation vents, 8\" x 16\""), up(inside / sqft / 150 / 0.45), QStringLiteral("pcs"),
            QStringLiteral("1 sq ft of vent per 150 sq ft of crawlspace"));
        if (!plan.piers.empty()) {
            const double pierHeight = std::max(units::inches(8), f.frostDepth - f.footingDepth + f.stemHeight - units::inches(10.75));
            add(QStringLiteral("8x8x16 concrete blocks"), double(plan.piers.size()) * 2 * up(pierHeight / units::inches(8)),
                QStringLiteral("pcs"), QStringLiteral("%1 piers, two blocks a course").arg(plan.piers.size()));
        }
        double girderFt = 0.0;
        for (const Segment &g : plan.girders)
            girderFt += distance(g.a, g.b) / ft;
        add(QStringLiteral("2x10 x 16' girder stock, treated"), up(girderFt * 3 * 1.1 / 16), QStringLiteral("pcs"),
            QStringLiteral("Three plies, joints over piers"));
        double minA = 1e18, maxA = -1e18;
        const Vec2 along = plan.joistDirection.perpendicular();
        for (Vec2 v : plan.wallInner) {
            minA = std::min(minA, dot(v, along));
            maxA = std::max(maxA, dot(v, along));
        }
        const double run = maxA - minA;
        // Each joist row: one per 16" across the run, plus doubles at the ends.
        double minJ = 1e18, maxJ = -1e18;
        for (Vec2 v : plan.wallInner) {
            minJ = std::min(minJ, dot(v, plan.joistDirection));
            maxJ = std::max(maxJ, dot(v, plan.joistDirection));
        }
        const int joistRows = std::max(1, int(std::lround((maxJ - minJ) / std::max(plan.joistSpan, 1.0))));
        const int perRow = int(up(run / units::inches(16))) + 2;
        const int joistFeet = int(up((plan.joistSpan + units::inches(6)) / ft / 2) * 2);
        add(QStringLiteral("2x10 x %1' floor joists").arg(joistFeet), double(joistRows * perRow), QStringLiteral("pcs"),
            QStringLiteral("16\" on centre, %1 rows").arg(joistRows));
        add(QStringLiteral("2x10 x 16' rim board"), up(perimFt * 1.1 / 16), QStringLiteral("pcs"));
        add(QStringLiteral("3/4\" T&G subfloor, 4x8"), up(plan.area / sqft * 1.1 / 32), QStringLiteral("sheets"));
        add(QStringLiteral("Subfloor adhesive, 28 oz tubes"), up(plan.area / sqft / 100 * 2), QStringLiteral("tubes"));
    }
    add(QStringLiteral("Anchor bolts, 1/2\" x 10\", nuts and washers"), double(plan.anchorBolts.size()), QStringLiteral("pcs"));
    add(QStringLiteral("2x6 x 16' sill plate, treated"), up(perimFt * 1.1 / 16), QStringLiteral("pcs"));
    add(QStringLiteral("Sill seal gasket, 50' roll"), up(perimFt / 50), QStringLiteral("rolls"));
}

} // namespace hewn
