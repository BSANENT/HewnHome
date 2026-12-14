#include "costs.h"
#include "catalog.h"

#include "foundation.h"
#include "mep.h"

#include <QLocale>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace hewn {

const std::vector<CostRegion> &costRegions()
{
    static const std::vector<CostRegion> regions{
        {QStringLiteral("US average"), 1.00},
        {QStringLiteral("Northeast metro (New York, Boston)"), 1.28},
        {QStringLiteral("Mid-Atlantic (Philadelphia, Washington DC)"), 1.10},
        {QStringLiteral("Southeast (Atlanta, Charlotte, Florida)"), 0.90},
        {QStringLiteral("Texas and South Central"), 0.88},
        {QStringLiteral("Midwest metro (Chicago, Minneapolis)"), 1.08},
        {QStringLiteral("Midwest towns"), 0.95},
        {QStringLiteral("Mountain West (Denver, Salt Lake City, Boise)"), 1.00},
        {QStringLiteral("Southwest (Phoenix, Las Vegas, Albuquerque)"), 0.94},
        {QStringLiteral("California coast"), 1.30},
        {QStringLiteral("Pacific Northwest (Seattle, Portland)"), 1.15},
        {QStringLiteral("Alaska and Hawaii"), 1.35},
        {QStringLiteral("Rural areas"), 0.88},
    };
    return regions;
}

namespace {

// Dimensional lumber, per linear foot, by nominal size.
double lumberPerFoot(const QString &size, bool treated)
{
    struct Row {
        const char *size;
        double perFoot;
        bool alwaysTreated;
    };
    static const Row rows[] = {
        {"1x3", 0.45, false}, {"1x4", 0.75, false}, {"1x6", 1.30, false}, {"1x10", 2.60, false},
        {"2x2", 0.45, false}, {"2x4", 0.62, false}, {"2x6", 0.95, false}, {"2x8", 1.30, false},
        {"2x10", 1.75, false}, {"2x12", 2.30, false}, {"4x4", 1.60, true}, {"6x6", 4.00, true},
        {"5/4x6", 1.45, true},
    };
    for (const Row &r : rows)
        if (size == QLatin1String(r.size))
            return r.perFoot * (treated && !r.alwaysTreated ? 1.25 : 1.0);
    return 0.0;
}

double lumberPrice(const QString &item)
{
    const bool treated = item.contains(QLatin1String("treated"));
    // Precut studs: "2x4 studs, 92 5/8" precut (8' walls)"
    static const QRegularExpression precut(QStringLiteral("^(\\d+x\\d+) studs.*\\((\\d+)' walls\\)"));
    if (auto m = precut.match(item); m.hasMatch())
        return lumberPerFoot(m.captured(1), treated) * (m.captured(2).toDouble() - 0.3);
    // "2x6 x 16' plates", "2x12 x 18' stringers", "5/4x6 x 16' deck boards", "2x6 x 12' studs, cut to …"
    static const QRegularExpression sized(QStringLiteral("^(\\d+(?:/\\d+)?x\\d+) x (\\d+)'"));
    if (auto m = sized.match(item); m.hasMatch())
        return lumberPerFoot(m.captured(1), treated) * m.captured(2).toDouble();
    // "1x4 casing trim, 12'", "1x10 boards, 10'"
    static const QRegularExpression trailing(QStringLiteral("^(\\d+x\\d+) .*, (\\d+)'$"));
    if (auto m = trailing.match(item); m.hasMatch())
        return lumberPerFoot(m.captured(1), treated) * m.captured(2).toDouble();
    // "2x2 x 36" balusters"
    static const QRegularExpression inches(QStringLiteral("^(\\d+x\\d+) x (\\d+)\""));
    if (auto m = inches.match(item); m.hasMatch())
        return lumberPerFoot(m.captured(1), true) * m.captured(2).toDouble() / 12.0;
    return 0.0;
}

// Width in inches from "…, 36" wide" or "…, 36" x 80"".
double widthInches(const QString &item)
{
    static const QRegularExpression w(QStringLiteral(", (\\d+(?:\\.\\d+)?)(?: \\d+/\\d+)?\" (?:wide|x)"));
    const auto m = w.match(item);
    return m.hasMatch() ? m.captured(1).toDouble() : 0.0;
}

double heightInches(const QString &item)
{
    static const QRegularExpression h(QStringLiteral(" x (\\d+(?:\\.\\d+)?)(?: \\d+/\\d+)?\"$"));
    const auto m = h.match(item);
    return m.hasMatch() ? m.captured(1).toDouble() : 0.0;
}

struct Price {
    const char *startsWith;
    double price;
};

// Items priced per unit as listed, matched on how the name starts. First match wins.
const Price kPriceBook[] = {
    // Landscaping (see landscape.cpp): by the plant or fixture, nursery stock.
    {"Shade tree:", 350.0}, {"Ornamental tree:", 220.0}, {"Evergreen tree:", 280.0}, {"Shrub:", 45.0}, {"Perennial:", 15.0},
    {"Groundcover:", 8.0}, {"Path light:", 90.0}, {"Uplight:", 110.0}, {"Post light:", 450.0}, {"Low-voltage transformer", 260.0},
    {"Low-voltage cable", 0.9}, {"Shredded bark mulch", 38.0}, {"Exterior wall light", 85.0},
    // Foundation
    {"Ready-mix concrete", 165.0}, {"#4 rebar", 14.0}, {"Welded wire mesh", 12.0}, {"10 mil vapor barrier", 0.12},
    {"6 mil vapor barrier", 0.08}, {"Gravel base", 45.0}, {"Foundation vents", 25.0}, {"8x8x16 concrete blocks", 2.5},
    {"Anchor bolts", 3.0}, {"LVL, 1 3/4\" x 9 1/4\"", 7.5}, {"LVL, 1 3/4\" x 11 7/8\"", 9.5}, {"LVL, 1 3/4\" x 14\"", 12.0},
    {"PSL beam", 28.0}, {"Glulam beam, 5 1/8\"", 32.0}, {"Glulam beam, 5 1/2\"", 38.0}, {"Steel beam, W8x18", 42.0}, {"Steel beam, W10x22", 50.0}, {"Concrete pavers", 4.25}, {"Bedding sand", 55.0}, {"Paver edge restraint", 9.0}, {"Polymeric sand", 32.0}, {"Wall forms, rented", 1.75}, {"Damp-proofing", 1.10}, {"Perforated drain tile", 1.25},
    {"Drain gravel", 48.0}, {"Adjustable steel columns", 65.0}, {"Joist hangers", 2.5}, {"Hurricane ties", 1.6}, {"Expansion joint", 1.2}, {"Sill seal", 15.0}, {"3/4\" T&G subfloor", 38.0}, {"Subfloor adhesive", 7.0},
    // Plumbing and HVAC
    {"PVC DWV pipe, 4\"", 38.0}, {"PVC DWV pipe, 3\"", 28.0}, {"PVC DWV pipe, 2\"", 16.0}, {"PVC DWV pipe, 1 1/2\"", 12.0},
    {"PVC vent pipe", 16.0}, {"PEX pipe, red (hot), 3/4\"", 0.95}, {"PEX pipe, blue (cold), 3/4\"", 0.95},
    {"PEX pipe, red (hot), 1/2\"", 0.55}, {"PEX pipe, blue (cold), 1/2\"", 0.55}, {"Vent pipe roof flashing", 18.0},
    {"Cleanout fittings", 15.0}, {"DWV fittings and cement", 45.0}, {"PEX fittings", 40.0}, {"Fixture shutoff valves", 12.0},
    {"Heat pump system", 0.0}, {"Trunk duct", 14.0}, {"Insulated flex duct, 6\"", 60.0}, {"Insulated flex duct, 7\"", 70.0},
    {"Floor or ceiling register", 22.0}, {"Return grille", 45.0}, {"Jump duct return kits", 60.0},
    {"Bath exhaust fan duct kit", 30.0}, {"Programmable thermostat", 120.0}, {"Duct mastic", 25.0},
    // Sheets, wraps and insulation
    {"7/16\" OSB", 16.0}, {"1/2\" drywall", 15.0}, {"1/2\" cement board", 13.0}, {"House wrap", 180.0},
    {"R-21 wall insulation", 0.95}, {"R-49 attic insulation", 1.40},
    // Flooring, per sq ft
    {"Luxury vinyl plank,", 3.00}, {"Laminate,", 2.50}, {"Hardwood,", 6.50}, {"Carpet,", 3.00}, {"Tile,", 4.00},
    {"Sealed concrete,", 0.0}, {"Thinset mortar", 25.0}, {"Grout", 28.0}, {"Carpet pad", 5.0},
    {"Underlayment, 100 sq ft", 35.0}, {"Concrete sealer", 45.0},
    // Trim, drywall finishing and paint
    {"Baseboard, 16'", 16.0}, {"Door casing sets", 30.0}, {"Window casing sets", 35.0}, {"Joint compound", 20.0},
    {"Drywall tape", 8.0}, {"Primer", 28.0}, {"Ceiling paint", 32.0}, {"Wall paint", 42.0}, {"Exterior paint", 55.0},
    // Appliances and plumbing fixtures
    {"Refrigerator", 1800.0}, {"Range hood", 350.0}, {"Microwave over the range", 450.0}, {"Range", 950.0}, {"Dishwasher", 750.0}, {"Washer", 850.0}, {"Dryer", 800.0},
    {"Water heater", 1300.0}, {"Toilet", 280.0}, {"Bathtub", 550.0}, {"Shower", 950.0},
    {"Tub and shower", 750.0}, {"Freestanding tub", 1400.0}, {"Walk-in shower", 1800.0}, {"Neo-angle shower", 1100.0},
    {"Wall-hung toilet", 650.0}, {"Bidet", 450.0}, {"Pedestal sink", 220.0}, {"Wall-mount sink", 180.0}, {"Medicine cabinet", 160.0},
    {"Towel bar", 30.0}, {"Grab bar", 45.0}, {"Paper holder", 20.0},
    {"Countertop, quartz", 95.0}, {"Countertop, granite", 85.0}, {"Countertop, laminate", 35.0}, {"Countertop, butcher block", 60.0},
    {"Countertop, solid surface", 75.0}, {"Countertop", 95.0}, {"Vanity top, laminate", 35.0}, {"Vanity top", 85.0},
    {"4\" backsplash", 22.0}, {"Backsplash tile", 9.0}, {"Finished end panel, base", 85.0}, {"Finished end panel, wall", 60.0},
    {"Finished end panel, tall", 160.0}, {"Crown molding, 8'", 34.0}, {"Light rail molding, 8'", 24.0}, {"Scribe molding, 8'", 9.0},
    {"Toe kick skin, 8'", 15.0},
    // Openings with no door (see materials.cpp)
    {"Coffer beams", 14.0}, {"Coffer crown molding", 3.0}, {"Box beam, wood", 24.0},
    {"Cased opening, ", 85.0}, {"Pass-through, ", 120.0}, {"Wall niche, ", 60.0},
    // Closets, built-ins and fireplaces (see builtins.cpp)
    {"Closet shelf, ", 3.5}, {"Closet rod", 2.5}, {"1x4 closet cleat", 0.9}, {"Shelf and rod brackets", 6.0}, {"Rod sockets", 4.0},
    {"Closet shelf tower", 220.0}, {"Built-in bookcase", 950.0}, {"Built-in bench", 480.0}, {"Bench cushion", 120.0},
    {"Direct-vent gas fireplace", 2400.0}, {"Direct-vent pipe kit", 350.0}, {"Mantel shelf", 250.0}, {"Hearth, stone or tile", 22.0},
    {"Fireplace surround", 18.0}, {"Chase studs", 5.0}, {"Chase sheathing", 16.0}, {"Chase siding", 4.0}, {"Chase cap", 280.0},
    // Demolition, priced installed (labour included)
    {"Remove exterior wall", 22.0}, {"Remove interior wall", 9.0}, {"Remove door", 75.0}, {"Remove window", 110.0},
    {"Remove electrical device", 25.0}, {"Remove ", 90.0}, {"Infill framing and patch", 250.0},
    {"10 yd roll-off dumpster", 450.0}, {"20 yd roll-off dumpster", 550.0}, {"30 yd roll-off dumpster", 650.0},
    // Electrical
    {"GFCI outlet", 24.0}, {"Outlet", 3.5}, {"Light switch", 3.5}, {"3-way switch", 8.0}, {"Ceiling light", 55.0},
    {"Recessed light", 28.0}, {"Wall light", 65.0}, {"Ceiling fan", 180.0}, {"Smoke alarm", 38.0}, {"Bath fan", 95.0},
    {"Single-gang wall box", 1.2}, {"Round ceiling box", 3.5}, {"Fan-rated ceiling box", 16.0}, {"Cover plate", 1.5},
    // Decks
    {"2x8 joist hangers", 2.25}, {"1/2\" ledger lag", 3.5}, {"Deck screws, 5 lb", 48.0}, {"Concrete footings", 18.0},
    {"2x6 joist hangers", 1.75}, {"2x10 joist hangers", 2.9}, {"2x12 joist hangers", 3.6}, {"Post bases, 6x6", 24.0},
    {"Post bases, 4x4", 12.0}, {"Post caps, 6x6", 22.0}, {"Post caps, 4x4", 11.0}, {"Ledger flashing", 16.0},
    {"Lateral load connectors", 32.0}, {"Composite deck boards", 48.0}, {"Hidden deck fasteners", 42.0},
    {"Footing form tubes, 12", 12.0}, {"Footing form tubes, 14", 15.0}, {"Footing form tubes, 16", 19.0},
    {"Footing form tubes, 18", 24.0}, {"Footing form tubes", 30.0}, {"Concrete mix, 80 lb", 6.5},
    {"Aluminum balusters", 4.5}, {"Stainless cable", 1.1}, {"Cable tensioners", 28.0}, {"Handrail, graspable", 38.0},
    {"Riser boards, 1x8", 9.0},
    // Stairs
    {"Treads,", 45.0}, {"Riser boards,", 20.0}, {"Doubled header and trimmer", 45.0}, {"Guard rail", 38.0},
    {"Balusters", 6.0},
    // Siding
    {"Fiber cement lap siding", 17.0}, {"Siding nails", 65.0}, {"Vinyl siding", 140.0}, {"Vinyl starter strip", 9.0},
    {"J-channel", 9.0}, {"Outside corner posts", 28.0}, {"Cedar shingles", 75.0}, {"Stucco, three-coat", 48.0},
    {"Metal lath", 11.0}, {"Weep screed", 8.0}, {"Modular brick", 0.75}, {"Mortar, 80 lb", 11.0}, {"Brick ties", 0.25},
    {"Steel lintels", 7.0}, {"Vented soffit panels", 4.0}, {"Gutters", 9.0}, {"Downspouts, ", 14.0}, {"Gutter elbows", 5.0}, {"Gutter outlets", 6.0}, {"Gutter end caps", 3.0},
    {"Splash blocks", 9.0},
    // Roofing
    {"Architectural shingles", 42.0}, {"Starter strip shingles", 1.1}, {"Standing seam metal panels", 6.0},
    {"Metal ridge and hip cap", 9.0}, {"Panel clips", 18.0}, {"Concrete roof tiles", 2.6}, {"Ridge and hip tiles", 6.0},
    {"Synthetic underlayment", 130.0}, {"Drip edge", 11.0}, {"Hip and ridge cap shingles", 62.0}, {"Ice and water shield", 1.6},
};

} // namespace

double typicalUnitPrice(const MaterialLine &l)
{
    const QString &item = l.item;
    if (const double lumber = lumberPrice(item); lumber > 0)
        return lumber;

    // Doors and windows, by style and size.
    if (l.category == QLatin1String("Doors and windows")) {
        const double w = widthInches(item), h = heightInches(item);
        if (item.contains(QLatin1String(" window, "))) {
            const double sqft = std::max(4.0, w * h / 144.0);
            double rate = 35.0;
            if (item.startsWith(QLatin1String("Fixed")))
                rate = 30.0;
            else if (item.startsWith(QLatin1String("Double hung")))
                rate = 40.0;
            else if (item.startsWith(QLatin1String("Casement")))
                rate = 52.0;
            return std::max(220.0, sqft * rate);
        }
        if (item.startsWith(QLatin1String("Hinged")))
            return w >= 36 ? 480.0 : 170.0;  // 36" is usually the entry door
        if (item.startsWith(QLatin1String("Double")))
            return 1100.0;
        if (item.startsWith(QLatin1String("Sliding patio")))
            return 1400.0;
        if (item.startsWith(QLatin1String("Pocket")))
            return 320.0;
        if (item.startsWith(QLatin1String("Bifold")))
            return w >= 48 ? 190.0 : 140.0;
        if (item.startsWith(QLatin1String("Overhead garage")))
            return w >= 144 ? 1900.0 : 1150.0;
        return 0.0;
    }

    // Cabinets by the inch of width.
    if (l.category == QLatin1String("Cabinets and fixtures")) {
        struct PerInch {
            const char *name;
            double perInch;
        };
        static const PerInch cabinets[] = {
            {"Base cabinet,", 9.0}, {"Sink base,", 8.0}, {"Wall cabinet,", 6.5}, {"Pantry cabinet,", 14.0},
            {"Island,", 11.0}, {"Double vanity,", 13.0}, {"Vanity drawer base,", 13.0}, {"Vanity,", 12.0},
            {"Drawer base,", 12.0}, {"Blind corner base,", 9.0}, {"Lazy Susan corner base,", 15.0}, {"Wall blind corner,", 7.0},
            {"Wall corner, angled,", 10.0}, {"Over-refrigerator cabinet,", 6.0}, {"Wall oven cabinet,", 16.0}, {"Linen cabinet,", 12.0},
            {"Base filler,", 6.0}, {"Wall filler,", 5.0}, {"Tall filler,", 9.0},
        };
        for (const PerInch &c : cabinets)
            if (item.startsWith(QLatin1String(c.name)))
                return c.perInch * widthInches(item);
    }

    // Trusses by span: about $5.50 a foot of span for commons, more for gable ends.
    if (item.startsWith(QLatin1String("Roof trusses, ")) || item.startsWith(QLatin1String("Gable-end trusses, "))) {
        static const QRegularExpression span(QStringLiteral("(\\d+)' span"));
        const auto m = span.match(item);
        const double feet = m.hasMatch() ? m.captured(1).toDouble() : 0.0;
        return (item.startsWith(QLatin1Char('G')) ? 7.5 : 5.5) * feet + 20.0;
    }
    // Trusses by mark from the truss order: by the foot of span, by type.
    if (item.startsWith(QLatin1String("Truss "))) {
        static const QRegularExpression span(QStringLiteral("(\\d+)'(?: ([\\d /]+)\")? span"));
        const auto m = span.match(item);
        double feet = m.hasMatch() ? m.captured(1).toDouble() : 0.0;
        if (m.hasMatch() && !m.captured(2).isEmpty())
            feet += m.captured(2).section(QLatin1Char(' '), 0, 0).toDouble() / 12.0;
        double perFoot = 5.5;
        if (item.contains(QLatin1String(": gable end")))
            perFoot = 7.5;
        else if (item.contains(QLatin1String(": hip girder")))
            perFoot = 5.5 * 1.6 * (item.contains(QLatin1String("3-ply")) ? 3 : 2);
        else if (item.contains(QLatin1String(": hip step-down")) || item.contains(QLatin1String(": room-in-attic")))
            perFoot = item.contains(QLatin1String("attic")) ? 14.0 : 6.5;
        else if (item.contains(QLatin1String("jack")) || item.contains(QLatin1String(": mono")))
            perFoot = 6.0;
        else if (item.contains(QLatin1String(": valley set")))
            perFoot = 3.5;
        return perFoot * feet + 20.0;
    }
    // Heat pumps by size: about $2,300 a ton for the equipment.
    if (item.startsWith(QLatin1String("Heat pump system, "))) {
        static const QRegularExpression tons(QStringLiteral("(\\d+(?:\\.\\d+)?) ton"));
        const auto m = tons.match(item);
        return m.hasMatch() ? 2300.0 * m.captured(1).toDouble() : 0.0;
    }
    if (const CatalogProduct *product = catalogProductNamed(item); product && product->price > 0)
        return product->price;
    for (const Price &p : kPriceBook)
        if (item.startsWith(QLatin1String(p.startsWith)))
            return p.price;
    return 0.0;
}

double laborFactor(const QString &category)
{
    static const std::pair<const char *, double> factors[] = {
        {"Demolition", 0.0}, {"Foundation", 1.4}, {"Site work", 1.3}, {"Plumbing", 3.5}, {"Heating and cooling", 1.0}, {"Framing", 1.1}, {"Sheathing and insulation", 0.8}, {"Flooring", 0.9}, {"Trim", 2.0},
        {"Drywall and paint", 2.2}, {"Doors and windows", 0.35}, {"Cabinets and fixtures", 0.3},
        {"Decks and porches", 1.0}, {"Roof framing", 0.9}, {"Flatwork", 1.2}, {"Electrical", 3.0}, {"Stairs", 1.2}, {"Siding and trim", 1.1}, {"Roofing", 0.9},
        {"Landscaping", 0.6}, {"Closets and built-ins", 0.7}, {"Fireplaces", 0.5},
    };
    for (const auto &[name, f] : factors)
        if (category == QLatin1String(name))
            return f;
    return 0.8;
}

double CostEstimate::perSquareFoot() const
{
    const double sqft = floorArea / (304.8 * 304.8);
    return sqft > 1 ? total / sqft : 0.0;
}

CostEstimate estimateCost(const Project &p, const std::vector<MaterialLine> &lines)
{
    CostEstimate e;
    const CostSettings &s = p.costs;
    for (const MaterialLine &l : lines) {
        CostLine c;
        c.line = l;
        if (auto it = s.prices.find(l.item); it != s.prices.end()) {
            c.unitPrice = it->second;
            c.custom = true;
        } else {
            c.unitPrice = typicalUnitPrice(l) * s.regionFactor;
        }
        if (c.unitPrice <= 0 && !c.custom && !l.item.startsWith(QLatin1String("Sealed concrete")))
            ++e.unpriced;
        c.material = c.unitPrice * l.quantity;
        c.labor = s.includeLabor ? c.material * laborFactor(l.category) : 0.0;
        e.material += c.material;
        e.labor += c.labor;
        auto cat = std::find_if(e.categories.begin(), e.categories.end(), [&](const CostCategory &x) { return x.name == l.category; });
        if (cat == e.categories.end()) {
            e.categories.push_back({l.category});
            cat = e.categories.end() - 1;
        }
        cat->material += c.material;
        cat->labor += c.labor;
        e.lines.push_back(std::move(c));
    }
    // Work the plan does not draw yet, priced installed per square foot or per fixture.
    const QString allowCat = QStringLiteral("Allowances (installed)");
    // In a remodel only new rooms and fixtures count; existing ones are already wired, plumbed and heated.
    const bool remodel = p.isRemodel();
    double houseSqft = 0.0, groundSqft = 0.0;
    for (const Room &r : p.rooms())
        if (r.phase == Phase::New) {
            houseSqft += area(r.boundary) / (304.8 * 304.8);
            if (!p.levels().empty() && r.level == p.levels().front().id)
                groundSqft += area(r.boundary) / (304.8 * 304.8);
        }
    double heatedSqft = 0.0;  // garages and porches are not heated
    for (const Room &r : p.rooms()) {
        if (r.phase != Phase::New)
            continue;
        const QString n = r.name.toLower();
        if (!n.contains(QLatin1String("garage")) && !n.contains(QLatin1String("porch")) && !n.contains(QLatin1String("shop")))
            heatedSqft += area(r.boundary) / (304.8 * 304.8);
    }
    bool hasPlumbingPlan = false, hasHvacPlan = false;
    for (const CostLine &c : e.lines) {
        hasPlumbingPlan |= c.line.category == QLatin1String("Plumbing");
        hasHvacPlan |= c.line.category == QLatin1String("Heating and cooling");
    }
    int plumbing = 0;
    for (const Fixture &f : p.fixtures()) {
        if (f.phase != Phase::New)
            continue;
        switch (plumbingRole(f.kind)) {
        case FixtureKind::DoubleVanity: plumbing += 2; break;
        case FixtureKind::Toilet: case FixtureKind::Vanity: case FixtureKind::Bathtub: case FixtureKind::Shower:
        case FixtureKind::SinkBase: case FixtureKind::Dishwasher: case FixtureKind::Washer: case FixtureKind::WaterHeater:
            ++plumbing;
            break;
        default: break;
        }
    }
    const struct {
        const char *item;
        double quantity;
        const char *unit;
        double price;
        const char *note;
    } allowances[] = {
        {"Foundation and slab", foundationPlan(p).empty() && !(remodel && p.remodel.keepFoundation) ? groundSqft : 0.0, "sq ft", 14.0,
         "Footings, stem wall or slab under the first floor"},
        {"Plumbing rough-in and supply", hasPlumbingPlan ? 0.0 : double(plumbing), "fixtures", 1150.0, "Drain, waste, vent and water lines per fixture"},
        {"Heating and cooling", hasHvacPlan ? 0.0 : heatedSqft, "sq ft", 9.0, "Furnace or heat pump, ducts and registers"},
        {"Electrical wiring and panel", houseSqft, "sq ft", 6.0, "Panel, circuits and wire; devices are listed above"},
        {"Permits and plan review", houseSqft, "sq ft", 2.0, "Varies a lot by town"},
    };
    for (const auto &a : allowances) {
        if (a.quantity <= 0)
            continue;
        CostLine c;
        c.line = {allowCat, QString::fromLatin1(a.item), std::round(a.quantity), QString::fromLatin1(a.unit), QString::fromLatin1(a.note)};
        if (auto it = s.prices.find(c.line.item); it != s.prices.end()) {
            c.unitPrice = it->second;
            c.custom = true;
        } else {
            c.unitPrice = a.price * s.regionFactor;
        }
        c.material = c.unitPrice * c.line.quantity;  // installed: labour is in the price
        e.allowances += c.material;
        if (e.categories.empty() || e.categories.back().name != allowCat)
            e.categories.push_back({allowCat});
        e.categories.back().material += c.material;
        e.lines.push_back(std::move(c));
    }

    e.tax = e.material * s.salesTax / 100.0;
    e.overheadProfit = (e.material + e.labor + e.allowances) * s.overheadProfit / 100.0;
    const double subtotal = e.material + e.labor + e.allowances + e.tax + e.overheadProfit;
    e.contingency = subtotal * s.contingency / 100.0;
    e.total = subtotal + e.contingency;
    e.floorArea = p.totalRoomArea();
    return e;
}

CostEstimate estimateCost(const Project &project)
{
    return estimateCost(project, materialsList(project));
}

QString formatMoney(double dollars, bool cents)
{
    const QLocale us(QLocale::English, QLocale::UnitedStates);
    if (cents)
        return QStringLiteral("$") + us.toString(dollars, 'f', 2);
    return QStringLiteral("$") + us.toString(std::round(dollars), 'f', 0);
}

QString costCsv(const CostEstimate &e)
{
    auto field = [](QString s) {
        if (s.contains(QLatin1Char(',')) || s.contains(QLatin1Char('"')) || s.contains(QLatin1Char('\n')))
            s = QLatin1Char('"') + s.replace(QLatin1String("\""), QLatin1String("\"\"")) + QLatin1Char('"');
        return s;
    };
    auto money = [](double v) { return QString::number(v, 'f', 2); };
    QString out = QStringLiteral("Category,Item,Quantity,Unit,Unit price,Material,Labor\n");
    for (const CostLine &c : e.lines)
        out += QStringList{field(c.line.category), field(c.line.item), formatQuantity(c.line.quantity).remove(QLatin1Char(',')),
                           field(c.line.unit), money(c.unitPrice), money(c.material), money(c.labor)}
                   .join(QLatin1Char(',')) +
               QLatin1Char('\n');
    out += QLatin1Char('\n');
    const std::pair<const char *, double> totals[] = {
        {"Materials", e.material}, {"Labor", e.labor}, {"Allowances", e.allowances}, {"Sales tax", e.tax},
        {"Overhead and profit", e.overheadProfit}, {"Contingency", e.contingency}, {"Total", e.total},
    };
    for (const auto &[name, v] : totals)
        out += QStringLiteral(",%1,,,,%2,\n").arg(QLatin1String(name), money(v));
    return out;
}

} // namespace hewn
