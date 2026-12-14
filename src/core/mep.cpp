#include "mep.h"

#include "manualj.h"
#include "materials.h"
#include "roof.h"

#include <QLocale>
#include <algorithm>
#include <cmath>
#include <map>

namespace hewn {

double Run::length() const
{
    double total = 0.0;
    for (size_t i = 1; i < points.size(); ++i)
        total += distance(points[i - 1], points[i]);
    return total;
}

int drainageUnits(FixtureKind k)
{
    switch (plumbingRole(k)) {
    case FixtureKind::Toilet: return 3;
    case FixtureKind::Bathtub:
    case FixtureKind::Shower:
    case FixtureKind::SinkBase:
    case FixtureKind::Washer:
    case FixtureKind::DoubleVanity: return 2;
    case FixtureKind::Vanity:
    case FixtureKind::Dishwasher: return 1;
    default: return 0;
    }
}

bool needsColdWater(FixtureKind k)
{
    k = plumbingRole(k);
    if (k == FixtureKind::Refrigerator || k == FixtureKind::WaterHeater)
        return true;  // ice maker; the heater's cold inlet
    return drainageUnits(k) > 0 && k != FixtureKind::Dishwasher;
}

bool needsHotWater(FixtureKind k)
{
    k = plumbingRole(k);
    return drainageUnits(k) > 0 && k != FixtureKind::Toilet;
}

namespace {

constexpr double kFt = 304.8;

struct Box {
    double minX = 1e18, minY = 1e18, maxX = -1e18, maxY = -1e18;
    void add(Vec2 v)
    {
        minX = std::min(minX, v.x);
        minY = std::min(minY, v.y);
        maxX = std::max(maxX, v.x);
        maxY = std::max(maxY, v.y);
    }
    bool valid() const { return maxX >= minX; }
    bool wide() const { return maxX - minX >= maxY - minY; }
    Vec2 centre() const { return {(minX + maxX) / 2, (minY + maxY) / 2}; }
};

Box levelBox(const Project &p, Id level)
{
    Box b;
    for (const Vec2 v : exteriorOutline(p, level))
        b.add(v);
    if (!b.valid())
        for (const Wall &w : p.walls())
            if (w.level == level) {
                b.add(w.start);
                b.add(w.end);
            }
    return b;
}

// Where a fixture's drain and supplies come out: the middle of its back edge.
Vec2 serviceAt(const Fixture &f)
{
    return f.position - f.facing * (f.depth / 2 - units::inches(4));
}

// L-shaped route from a to b: first along the main axis, then across.
std::vector<Vec2> elbow(Vec2 a, Vec2 b, bool xFirst)
{
    const Vec2 corner = xFirst ? Vec2{b.x, a.y} : Vec2{a.x, b.y};
    if (distance(a, corner) < 1 || distance(corner, b) < 1)
        return {a, b};
    return {a, corner, b};
}

const Fixture *waterHeater(const Project &p)
{
    for (const Fixture &f : p.fixtures())
        if (f.kind == FixtureKind::WaterHeater)
            return &f;
    return nullptr;
}

bool isWet(const QString &name)
{
    const QString n = name.toLower();
    return n.contains(QLatin1String("bath")) || n.contains(QLatin1String("powder")) || n.contains(QLatin1String("laundry"));
}

bool skipForHvac(const Room &r)
{
    const QString n = r.name.toLower();
    return n.contains(QLatin1String("garage")) || n.contains(QLatin1String("porch")) ||
           (n.contains(QLatin1String("closet")) && !n.contains(QLatin1String("walk"))) || area(r.boundary) < 20 * kFt * kFt;
}

// The fixture group's stack: where an upper floor's drains drop to the floor below.
Vec2 stackFor(const std::vector<Vec2> &points)
{
    Vec2 c;
    for (Vec2 v : points)
        c = c + v;
    return points.empty() ? c : c * (1.0 / double(points.size()));
}

} // namespace

MepPlan plumbingPlan(const Project &p, Id level)
{
    if (p.hasDemolition())
        return plumbingPlan(asBuilt(p), level);
    MepPlan plan;
    std::vector<const Fixture *> fixtures;
    for (const Fixture &f : p.fixtures())
        if (f.level == level && (drainageUnits(f.kind) > 0 || needsColdWater(f.kind)))
            fixtures.push_back(&f);
    if (fixtures.empty())
        return plan;
    const Box box = levelBox(p, level);
    if (!box.valid())
        return plan;
    const bool lowest = p.levels().front().id == level;
    const bool alongX = box.wide();

    // The drain line runs the long way through the middle of the drained fixtures.
    std::vector<const Fixture *> drained;
    int dfu = 0, toilets = 0;
    for (const Fixture *f : fixtures)
        if (drainageUnits(f->kind) > 0) {
            drained.push_back(f);
            dfu += drainageUnits(f->kind);
            toilets += plumbingRole(f->kind) == FixtureKind::Toilet;
        }
    // Stacks coming down from the floors above land on the lowest floor's drain.
    std::vector<Vec2> stacksFromAbove;
    if (lowest)
        for (const Level &l : p.levels())
            if (l.id != level)
                for (const Mark &m : plumbingPlan(p, l.id).marks)
                    if (m.kind == MarkKind::Stack && m.text != QLatin1String("VTR"))
                        stacksFromAbove.push_back(m.at);
    if (!drained.empty() || !stacksFromAbove.empty()) {
        std::vector<Vec2> pts;
        for (const Fixture *f : drained)
            pts.push_back(serviceAt(*f));
        for (const Vec2 s : stacksFromAbove)
            pts.push_back(s);
        const Vec2 mid = stackFor(pts);
        const double line = alongX ? mid.y : mid.x;
        double lo = 1e18, hi = -1e18;
        for (Vec2 v : pts) {
            lo = std::min(lo, alongX ? v.x : v.y);
            hi = std::max(hi, alongX ? v.x : v.y);
        }
        const QString mainSize = dfu > 42 || toilets > 3 ? QStringLiteral("4\"") : QStringLiteral("3\"");
        auto at = [&](double s) { return alongX ? Vec2{s, line} : Vec2{line, s}; };
        if (lowest) {
            // Out through the nearest end wall to the sewer or septic.
            const double outLo = alongX ? box.minX : box.minY, outHi = alongX ? box.maxX : box.maxY;
            const bool toLow = (lo - outLo) <= (outHi - hi);
            const double exitAt = toLow ? outLo - units::feet(5) : outHi + units::feet(5);
            plan.runs.push_back({RunKind::Drain, {at(toLow ? hi : lo), at(exitAt)}, mainSize});
            plan.marks.push_back({MarkKind::Cleanout, at(toLow ? outLo + units::feet(1) : outHi - units::feet(1)), QStringLiteral("CO")});
            plan.marks.push_back({MarkKind::Cleanout, at(exitAt), QStringLiteral("To sewer or septic, %1 at 1/4\" per ft").arg(mainSize)});
        } else {
            plan.runs.push_back({RunKind::Drain, {at(lo), at(hi)}, QStringLiteral("3\"")});
            plan.marks.push_back({MarkKind::Stack, at((lo + hi) / 2), QStringLiteral("3\" stack down")});
        }
        for (const Vec2 s : stacksFromAbove) {
            const Vec2 onMain = alongX ? Vec2{s.x, line} : Vec2{line, s.y};
            if (distance(s, onMain) > 1)
                plan.runs.push_back({RunKind::Drain, {s, onMain}, QStringLiteral("3\"")});
            plan.marks.push_back({MarkKind::Stack, s, QStringLiteral("3\" stack from above")});
        }
        for (const Fixture *f : drained) {
            const Vec2 s = serviceAt(*f);
            const Vec2 onMain = alongX ? Vec2{s.x, line} : Vec2{line, s.y};
            const FixtureKind role = plumbingRole(f->kind);
            const QString size = role == FixtureKind::Toilet ? QStringLiteral("3\"")
                                 : role == FixtureKind::Washer || role == FixtureKind::Shower ? QStringLiteral("2\"")
                                                                                                     : QStringLiteral("1 1/2\"");
            plan.runs.push_back({RunKind::Drain, {s, onMain}, size});
        }
        // Vents: one through the roof for each wet room's group.
        std::map<Id, std::vector<Vec2>> byRoom;
        for (const Fixture *f : drained)
            for (const Room &r : p.rooms())
                if (r.level == level && containsPoint(r.boundary, f->position))
                    byRoom[r.id].push_back(serviceAt(*f));
        for (const auto &[room, vpts] : byRoom) {
            const Vec2 v = stackFor(vpts);
            plan.marks.push_back({MarkKind::Stack, v, QStringLiteral("VTR")});
        }
    }

    // Hot and cold water from the water heater (or a riser from below), L-shaped runs.
    const Fixture *wh = waterHeater(p);
    Vec2 source = box.centre();
    if (wh && wh->level == level) {
        source = serviceAt(*wh);
        plan.marks.push_back({MarkKind::WaterHeater, wh->position, QStringLiteral("WH")});
    } else {
        std::vector<Vec2> pts;
        for (const Fixture *f : fixtures)
            pts.push_back(serviceAt(*f));
        source = stackFor(pts);
        plan.marks.push_back({MarkKind::Riser, source, lowest ? QStringLiteral("Water main in") : QStringLiteral("Supply risers from below")});
    }
    const Vec2 offset = alongX ? Vec2{0, units::inches(6)} : Vec2{units::inches(6), 0};
    for (const Fixture *f : fixtures) {
        if (f->kind == FixtureKind::WaterHeater)
            continue;
        const Vec2 s = serviceAt(*f);
        const QString size = plumbingRole(f->kind) == FixtureKind::Bathtub ? QStringLiteral("3/4\" PEX") : QStringLiteral("1/2\" PEX");
        if (needsColdWater(f->kind))
            plan.runs.push_back({RunKind::Cold, elbow(source - offset, s - offset, alongX), size});
        if (needsHotWater(f->kind))
            plan.runs.push_back({RunKind::Hot, elbow(source + offset, s + offset, alongX), size});
    }
    plan.notes << QStringLiteral("Drains slope 1/4\" per foot; %1 drainage fixture units on this floor").arg(dfu)
               << QStringLiteral("Each wet room's fixtures vent through the roof (VTR) or with an air admittance valve where allowed")
               << QStringLiteral("PEX water lines: 3/4\" mains, 1/2\" to each fixture; a shutoff at every fixture")
               << QStringLiteral("Schematic for layout and estimating: the plumber sizes and routes the final work");
    return plan;
}

HvacSizing hvacSizing(const Project &p)
{
    if (p.hasDemolition())
        return hvacSizing(asBuilt(p));
    HvacSizing s;
    for (const Room &r : p.rooms()) {
        const QString n = r.name.toLower();
        if (!n.contains(QLatin1String("garage")) && !n.contains(QLatin1String("porch")) && !n.contains(QLatin1String("shop")))
            s.heatedSqft += area(r.boundary) / (kFt * kFt);
    }
    const LoadReport loads = manualJ(p);
    if (!loads.empty()) {
        s.heatingBtu = loads.heatingBtu;
        s.coolingTons = loads.coolingTons;
        s.heatingLoad = loads.heating;
        s.coolingLoad = loads.cooling();
        s.fromLoads = true;
        return s;
    }
    s.heatingBtu = int(std::lround(s.heatedSqft * 30 / 1000.0)) * 1000;
    s.coolingTons = std::max(1.5, std::ceil(s.heatedSqft / 550.0 * 2 - 1e-9) / 2);
    return s;
}

MepPlan hvacPlan(const Project &p, Id level)
{
    if (p.hasDemolition())
        return hvacPlan(asBuilt(p), level);
    MepPlan plan;
    const Box box = levelBox(p, level);
    if (!box.valid())
        return plan;
    std::vector<const Room *> rooms;
    for (const Room &r : p.rooms())
        if (r.level == level && !skipForHvac(r))
            rooms.push_back(&r);
    if (rooms.empty())
        return plan;
    const bool alongX = box.wide();
    const Vec2 c = box.centre();
    const double line = alongX ? c.y : c.x;
    auto at = [&](double s) { return alongX ? Vec2{s, line} : Vec2{line, s}; };

    // The equipment: in the laundry, utility or garage on the lowest floor, else the middle.
    const bool lowest = p.levels().front().id == level;
    Vec2 equipment = c;
    QString equipmentText;
    if (lowest) {
        const Room *best = nullptr;
        for (const Room &r : p.rooms()) {
            if (r.level != level)
                continue;
            const QString n = r.name.toLower();
            if (n.contains(QLatin1String("mechanical")) || n.contains(QLatin1String("utility")) || n.contains(QLatin1String("laundry")) ||
                n.contains(QLatin1String("garage")) || (n.contains(QLatin1String("closet")) && !best && area(r.boundary) > 20 * kFt * kFt))
                if (!best || n.contains(QLatin1String("mechanical")) || n.contains(QLatin1String("utility")))
                    best = &r;
        }
        if (best)
            equipment = centroid(best->boundary);
        const HvacSizing s = hvacSizing(p);
        equipmentText = QStringLiteral("Furnace or air handler, %1 BTU/h heat, %2 ton cooling")
                            .arg(QLocale(QLocale::English).toString(s.heatingBtu))
                            .arg(s.coolingTons, 0, 'g', 2);
        if (s.fromLoads)
            equipmentText += QStringLiteral(" (loads: %1 BTU/h heating, %2 BTU/h cooling)")
                                 .arg(QLocale(QLocale::English).toString(qlonglong(std::llround(s.heatingLoad))),
                                      QLocale(QLocale::English).toString(qlonglong(std::llround(s.coolingLoad))));
        plan.marks.push_back({MarkKind::Equipment, equipment, equipmentText});
    }

    // Trunk down the middle of the floor, from the equipment's end to near the far wall.
    double lo = (alongX ? box.minX : box.minY) + units::feet(3), hi = (alongX ? box.maxX : box.maxY) - units::feet(3);
    std::vector<Vec2> registers;
    const LoadReport loads = manualJ(p);
    double levelCfm = 0;
    for (const Room *r : rooms) {
        // A supply near the exterior wall of the room (under the windows), else the middle.
        Vec2 reg = centroid(r->boundary);
        double bestD = 1e18;
        for (const Wall &w : p.walls()) {
            if (w.level != level || w.kind != WallKind::Exterior)
                continue;
            const Vec2 q = closestPointOnSegment(reg, w.start, w.end);
            const double d = distance(q, reg);
            const Vec2 in = (reg - q).normalized();
            const Vec2 cand = q + in * (w.thickness / 2 + units::inches(12));
            if (d < bestD && containsPoint(r->boundary, cand)) {
                bestD = d;
                reg = cand;
            }
        }
        const double sqft = area(r->boundary) / (kFt * kFt);
        int count = std::max(1, int(std::ceil(sqft / 150.0 - 1e-9)));
        const bool wet = isWet(r->name);
        // Sized from the room's heating and cooling load when there is one.
        QString regSize = wet ? QStringLiteral("4x10") : QStringLiteral("4x12"), branch = wet ? QStringLiteral("6\"") : QStringLiteral("7\"");
        for (const RoomLoad &l : loads.rooms)
            if (l.room == r->id) {
                count = l.registers;
                regSize = l.registerSize;
                branch = l.branch;
                levelCfm += l.cfm;
                if (l.cfm >= 1)
                    plan.marks.push_back({MarkKind::RoomLoad, centroid(r->boundary) - Vec2{0, units::inches(30)},
                                          QStringLiteral("%1 cfm").arg(std::round(l.cfm))});
            }
        for (int i = 0; i < count; ++i) {
            Vec2 v = reg;
            if (count > 1) {
                // Spread extra registers along the room's long side.
                const Vec2 cc = centroid(r->boundary);
                v = reg + (alongX ? Vec2{1, 0} : Vec2{0, 1}) * ((i - (count - 1) / 2.0) * units::feet(6));
                if (!containsPoint(r->boundary, v))
                    v = cc;
            }
            registers.push_back(v);
            plan.marks.push_back({MarkKind::Supply, v, regSize});
            const Vec2 onTrunk = alongX ? Vec2{v.x, line} : Vec2{line, v.y};
            lo = std::min(lo, alongX ? v.x : v.y);
            hi = std::max(hi, alongX ? v.x : v.y);
            plan.runs.push_back({RunKind::Branch, {onTrunk, v}, branch});
        }
        if (wet && !r->name.toLower().contains(QLatin1String("laundry")))
            plan.marks.push_back({MarkKind::Exhaust, centroid(r->boundary), QStringLiteral("Exhaust fan, ducted outside")});
        const QString n = r->name.toLower();
        if (n.contains(QLatin1String("bed")))
            plan.marks.push_back({MarkKind::Return, centroid(r->boundary) + (alongX ? Vec2{0, units::feet(2)} : Vec2{units::feet(2), 0}),
                                  QStringLiteral("Jump duct return")});
    }
    if (!lowest) {
        // Risers come up above the equipment, onto this floor's trunk.
        Vec2 riser = at(lo);
        for (const Mark &m : hvacPlan(p, p.levels().front().id).marks)
            if (m.kind == MarkKind::Equipment)
                riser = at(alongX ? m.at.x : m.at.y);
        lo = std::min(lo, alongX ? riser.x : riser.y);
        hi = std::max(hi, alongX ? riser.x : riser.y);
        plan.marks.push_back({MarkKind::Riser, riser, QStringLiteral("Supply and return risers from below")});
    }
    // The trunk carries this floor's air (and the floors above from the equipment).
    double trunkCfm = levelCfm;
    if (lowest)
        trunkCfm = std::max(levelCfm, loads.blowerCfm);
    const QString trunk = loads.empty() || trunkCfm <= 0 ? QStringLiteral("8x16")
                          : trunkCfm <= 600              ? QStringLiteral("8x14")
                          : trunkCfm <= 900              ? QStringLiteral("8x16")
                          : trunkCfm <= 1200             ? QStringLiteral("8x20")
                          : trunkCfm <= 1600             ? QStringLiteral("10x20")
                                                         : QStringLiteral("10x24");
    plan.runs.insert(plan.runs.begin(), {RunKind::Trunk, {at(lo), at(hi)}, trunk});
    if (lowest && distance(equipment, at(alongX ? equipment.x : equipment.y)) > 1)
        plan.runs.push_back({RunKind::Trunk, {equipment, at(alongX ? equipment.x : equipment.y)}, trunk});

    // A central return in the biggest room that is not a bedroom or wet room.
    // Living rooms and halls first: a kitchen return pulls in cooking smells.
    const Room *common = nullptr;
    auto rank = [](const Room *r) {
        const QString n = r->name.toLower();
        if (n.contains(QLatin1String("hall")) || n.contains(QLatin1String("living")) || n.contains(QLatin1String("family")) ||
            n.contains(QLatin1String("great")))
            return 2;
        return n.contains(QLatin1String("kitchen")) ? 0 : 1;
    };
    for (const Room *r : rooms) {
        const QString n = r->name.toLower();
        if (n.contains(QLatin1String("bed")) || isWet(r->name))
            continue;
        if (!common || rank(r) > rank(common) || (rank(r) == rank(common) && area(r->boundary) > area(common->boundary)))
            common = r;
    }
    if (common)
    {
        // Clear of any supply in the same room.
        Vec2 at = centroid(common->boundary);
        for (const Vec2 r : registers)
            if (distance(r, at) < units::feet(3)) {
                const Vec2 shifted = at + (alongX ? Vec2{units::feet(4), 0} : Vec2{0, units::feet(4)});
                if (containsPoint(common->boundary, shifted))
                    at = shifted;
            }
        plan.marks.push_back({MarkKind::Return, at, QStringLiteral("20x25 return")});
    }

    if (!loads.empty()) {
        plan.notes << QStringLiteral("Supplies sized from each room's heating and cooling load (cfm shown in the room), near exterior walls; "
                                     "bedrooms get a jump duct back to the hall")
                   << QStringLiteral("Trunk %1 sheet metal, branches insulated flex; seal all joints with mastic").arg(trunk)
                   << QStringLiteral("Bath fans to the outside, 50 cfm or more");
        for (const QString &n : loads.notes)
            plan.notes << n;
    } else {
        plan.notes << QStringLiteral("Supplies 1 per 150 sq ft of room, near exterior walls; bedrooms get a jump duct back to the hall")
                   << QStringLiteral("Trunk 8x16 sheet metal, branches insulated flex; seal all joints with mastic")
                   << QStringLiteral("Bath fans to the outside, 50 cfm or more")
                   << QStringLiteral("Sized from floor area: have the HVAC contractor run a Manual J load calculation");
    }
    return plan;
}

void addMepMaterials(const Project &p, std::vector<MaterialLine> &lines)
{
    if (p.hasDemolition())
        { addMepMaterials(asBuilt(p), lines); return; }
    std::map<QString, double> pipeFt;  // item -> feet
    int fixtures = 0, vents = 0, cleanouts = 0;
    std::map<QString, int> registers;
    int returns = 0, jumps = 0, fans = 0;
    double trunkFt = 0, flexFt[2] = {0, 0};
    for (const Level &l : p.levels()) {
        const MepPlan plumb = plumbingPlan(p, l.id);
        for (const Run &r : plumb.runs) {
            const double ft = r.length() / kFt + 3.0;  // plus the rise to the fixture
            switch (r.kind) {
            case RunKind::Drain: pipeFt[QStringLiteral("PVC DWV pipe, %1, 10'").arg(r.size)] += ft; break;
            case RunKind::Hot: pipeFt[QStringLiteral("PEX pipe, red (hot), %1").arg(r.size.left(r.size.indexOf(QLatin1Char(' '))))] += ft; break;
            case RunKind::Cold: pipeFt[QStringLiteral("PEX pipe, blue (cold), %1").arg(r.size.left(r.size.indexOf(QLatin1Char(' '))))] += ft; break;
            default: break;
            }
        }
        for (const Mark &m : plumb.marks) {
            vents += m.kind == MarkKind::Stack && m.text == QLatin1String("VTR");
            cleanouts += m.kind == MarkKind::Cleanout;
        }
        const MepPlan air = hvacPlan(p, l.id);
        for (const Run &r : air.runs) {
            if (r.kind == RunKind::Trunk)
                trunkFt += r.length() / kFt;
            else if (r.kind == RunKind::Branch)
                flexFt[r.size == QLatin1String("6\"") ? 0 : 1] += r.length() / kFt + 4.0;
        }
        for (const Mark &m : air.marks) {
            if (m.kind == MarkKind::Supply)
                ++registers[m.text];
            returns += m.kind == MarkKind::Return && !m.text.startsWith(QLatin1String("Jump"));
            jumps += m.kind == MarkKind::Return && m.text.startsWith(QLatin1String("Jump"));
            fans += m.kind == MarkKind::Exhaust;
        }
    }
    for (const Fixture &f : p.fixtures())
        fixtures += drainageUnits(f.kind) > 0 || needsColdWater(f.kind);

    auto add = [&](const QString &cat, const QString &item, double q, const QString &unit, const QString &note = {}) {
        if (q > 0)
            lines.push_back({cat, item, q, unit, note});
    };
    auto up = [](double x) { return std::ceil(x - 1e-9); };
    const QString plumbing = QStringLiteral("Plumbing");
    for (const auto &[item, ft] : pipeFt) {
        if (item.startsWith(QLatin1String("PVC")))
            add(plumbing, item, up(ft * 1.15 / 10), QStringLiteral("pcs"), QStringLiteral("%1 ft of run").arg(int(std::round(ft))));
        else
            add(plumbing, item, up(ft * 1.15), QStringLiteral("ft"));
    }
    if (vents)
        add(plumbing, QStringLiteral("PVC vent pipe, 2\", 10'"), up(vents * 2.5), QStringLiteral("pcs"), QStringLiteral("%1 vents through the roof").arg(vents));
    add(plumbing, QStringLiteral("Vent pipe roof flashing"), vents, QStringLiteral("pcs"));
    add(plumbing, QStringLiteral("Cleanout fittings"), cleanouts, QStringLiteral("pcs"));
    add(plumbing, QStringLiteral("DWV fittings and cement"), fixtures, QStringLiteral("fixtures"));
    add(plumbing, QStringLiteral("PEX fittings, crimp rings and stub-outs"), fixtures, QStringLiteral("fixtures"));
    add(plumbing, QStringLiteral("Fixture shutoff valves"), fixtures * 2, QStringLiteral("pcs"));

    const QString hvac = QStringLiteral("Heating and cooling");
    const HvacSizing s = hvacSizing(p);
    if (s.heatedSqft > 0 && trunkFt > 0) {
        add(hvac, QStringLiteral("Heat pump system, %1 ton").arg(s.coolingTons, 0, 'g', 2), 1, QStringLiteral("pcs"),
            QStringLiteral("Outdoor unit and air handler, about %1 BTU/h of heat").arg(QLocale(QLocale::English).toString(s.heatingBtu)));
        add(hvac, QStringLiteral("Trunk duct, 8x16 sheet metal"), up(trunkFt * 1.1), QStringLiteral("ft"));
        add(hvac, QStringLiteral("Insulated flex duct, 6\", 25' box"), up(flexFt[0] * 1.15 / 25), QStringLiteral("boxes"));
        add(hvac, QStringLiteral("Insulated flex duct, 7\", 25' box"), up(flexFt[1] * 1.15 / 25), QStringLiteral("boxes"));
        for (const auto &[size, n] : registers)
            add(hvac, QStringLiteral("Floor or ceiling register, %1, with boot").arg(size), n, QStringLiteral("pcs"));
        add(hvac, QStringLiteral("Return grille, 20x25, with filter"), returns, QStringLiteral("pcs"));
        add(hvac, QStringLiteral("Jump duct return kits"), jumps, QStringLiteral("pcs"));
        add(hvac, QStringLiteral("Bath exhaust fan duct kit"), fans, QStringLiteral("pcs"));
        add(hvac, QStringLiteral("Programmable thermostat"), 1, QStringLiteral("pcs"));
        add(hvac, QStringLiteral("Duct mastic, 1 gal"), up(trunkFt / 40 + 1), QStringLiteral("gal"));
    }
}

} // namespace hewn
