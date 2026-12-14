#include "plumbingdiagram.h"

#include "foundation.h"

#include <QObject>
#include <algorithm>
#include <cmath>
#include <map>

namespace hewn {

namespace {
double in(double x) { return units::inches(x); }

Vec2 serviceAt(const Fixture &f) { return f.position - f.facing * (f.depth / 2 - in(4)); }

// Where a fixture's trap sits above its floor.
double trapHeight(FixtureKind k)
{
    switch (plumbingRole(k)) {
    case FixtureKind::Toilet:
    case FixtureKind::Bathtub:
    case FixtureKind::Shower: return 0;
    case FixtureKind::Washer: return in(30);
    default: return in(18);
    }
}
// Where the supply stops (angle valves, tub and shower valves) above the floor.
double valveHeight(FixtureKind k)
{
    switch (plumbingRole(k)) {
    case FixtureKind::Toilet: return in(8);
    case FixtureKind::Bathtub: return in(30);
    case FixtureKind::Shower: return in(48);
    case FixtureKind::Washer: return in(42);
    case FixtureKind::Refrigerator: return in(12);
    default: return in(20);
    }
}

QString trapSize(FixtureKind k)
{
    const FixtureKind r = plumbingRole(k);
    return r == FixtureKind::Toilet ? QStringLiteral("3\"")
           : r == FixtureKind::Washer || r == FixtureKind::Shower ? QStringLiteral("2\"")
                                                                   : QStringLiteral("1 1/2\"");
}

struct Floors {
    std::map<Id, double> floorZ, drainZ, supplyZ;
    double roofZ = 0;
    Id lowest = 0;
};
Floors floorsOf(const Project &p)
{
    Floors f;
    if (p.levels().empty())
        return f;
    f.lowest = p.levels().front().id;
    for (const Level &l : p.levels()) {
        f.floorZ[l.id] = l.elevation;
        // Upper floors drain in the joist space; the lowest under the slab or in the crawlspace.
        f.drainZ[l.id] = l.elevation - (l.id == f.lowest ? in(18) : in(10));
        f.supplyZ[l.id] = l.elevation - in(6);
        f.roofZ = std::max(f.roofZ, l.elevation + std::max(l.height, p.defaults.wallHeight) + units::feet(3));
    }
    return f;
}

Vec3 at3(Vec2 v, double z) { return {v.x, v.y, z}; }

const Fixture *fixtureAt(const Project &p, Id level, Vec2 service)
{
    for (const Fixture &f : p.fixtures())
        if (f.level == level && distance(serviceAt(f), service) < 2.0)
            return &f;
    return nullptr;
}
} // namespace

Vec2 isoProject(Vec3 p)
{
    const double c = std::cos(M_PI / 6), s = std::sin(M_PI / 6);
    return {(p.x - p.y) * c, (p.x + p.y) * s + p.z};
}

double waterSupplyUnits(FixtureKind k)
{
    switch (plumbingRole(k)) {
    case FixtureKind::Toilet: return 2.2;
    case FixtureKind::Bathtub:
    case FixtureKind::Shower:
    case FixtureKind::SinkBase:
    case FixtureKind::Dishwasher:
    case FixtureKind::Washer: return 1.4;
    case FixtureKind::Vanity: return 0.7;
    case FixtureKind::DoubleVanity: return 1.4;
    case FixtureKind::Refrigerator: return 0.2;
    default: return 0;
    }
}

QString fixtureTag(FixtureKind k)
{
    switch (plumbingRole(k)) {
    case FixtureKind::Toilet: return QStringLiteral("WC");
    case FixtureKind::Vanity: return QStringLiteral("LAV");
    case FixtureKind::DoubleVanity: return QStringLiteral("LAV (2)");
    case FixtureKind::SinkBase: return QStringLiteral("KS");
    case FixtureKind::Bathtub: return QStringLiteral("TUB");
    case FixtureKind::Shower: return QStringLiteral("SHWR");
    case FixtureKind::Washer: return QStringLiteral("CW");
    case FixtureKind::Dishwasher: return QStringLiteral("DW");
    case FixtureKind::Refrigerator: return QStringLiteral("REF");
    case FixtureKind::WaterHeater: return QStringLiteral("WH");
    default: return QStringLiteral("FIX");
    }
}

IsoDiagram dwvDiagram(const Project &proj)
{
    const Project &p = proj.hasDemolition() ? asBuilt(proj) : proj;
    IsoDiagram d;
    d.title = QObject::tr("Drain, waste and vent riser diagram");
    const Floors fl = floorsOf(p);
    int dfu = 0, toilets = 0;
    QString mainSize;
    for (const Level &l : p.levels()) {
        const MepPlan plan = plumbingPlan(p, l.id);
        if (plan.empty())
            continue;
        const double dz = fl.drainZ.at(l.id), floor = fl.floorZ.at(l.id);
        std::vector<Vec2> vtrs;
        for (const Mark &m : plan.marks)
            if (m.kind == MarkKind::Stack && m.text == QLatin1String("VTR"))
                vtrs.push_back(m.at);
        bool first = true;
        for (const Run &r : plan.runs) {
            if (r.kind != RunKind::Drain || r.points.size() < 2)
                continue;
            const Fixture *f = fixtureAt(p, l.id, r.points.front());
            for (size_t i = 1; i < r.points.size(); ++i)
                d.segments.push_back({at3(r.points[i - 1], dz), at3(r.points[i], dz), RunKind::Drain, r.size});
            if (l.id == fl.lowest && first && !f) {
                // The building drain out to the sewer.
                mainSize = r.size;
                d.texts.push_back({at3((r.points.front() + r.points.back()) * 0.5, dz - in(14)),
                                   QObject::tr("%1 building drain @ 1/4\"/ft").arg(r.size)});
            }
            first = false;
            if (!f)
                continue;
            // The trap arm up to the fixture, its tag, and its vent to the nearest vent through the roof.
            const Vec2 s = r.points.front();
            const double trap = floor + trapHeight(f->kind);
            d.segments.push_back({at3(s, dz), at3(s, trap), RunKind::Drain, r.size});
            dfu += drainageUnits(f->kind);
            toilets += plumbingRole(f->kind) == FixtureKind::Toilet;
            d.texts.push_back({at3(s, trap + in(4)),
                               QStringLiteral("%1 %2 (%3 DFU)").arg(fixtureTag(f->kind), trapSize(f->kind)).arg(drainageUnits(f->kind)), true});
            if (!vtrs.empty()) {
                Vec2 v = vtrs.front();
                for (Vec2 c : vtrs)
                    if (distance(c, s) < distance(v, s))
                        v = c;
                const double ventZ = floor + in(42);
                d.segments.push_back({at3(s, trap), at3(s, ventZ), RunKind::Vent, QStringLiteral("1 1/2\"")});
                if (distance(s, v) > 1)
                    d.segments.push_back({at3(s, ventZ), at3(v, ventZ), RunKind::Vent, QStringLiteral("1 1/2\"")});
            }
        }
        for (const Mark &m : plan.marks) {
            if (m.kind == MarkKind::Cleanout) {
                d.cleanouts.push_back(at3(m.at, dz));
                if (m.text != QLatin1String("CO"))
                    d.texts.push_back({at3(m.at, dz - in(30)), m.text});
                else
                    d.texts.push_back({at3(m.at, dz + in(10)), QObject::tr("CO")});
            } else if (m.kind == MarkKind::Stack && m.text == QLatin1String("VTR")) {
                // Vent stack from the drain up through the roof.
                d.segments.push_back({at3(m.at, dz), at3(m.at, fl.roofZ), RunKind::Vent, QStringLiteral("2\"")});
                d.texts.push_back({at3(m.at, fl.roofZ + in(8)), QObject::tr("VTR")});
            } else if (m.kind == MarkKind::Stack && m.text.contains(QLatin1String("down"))) {
                // A stack from this floor to the floor below's drain.
                d.segments.push_back({at3(m.at, dz), at3(m.at, fl.drainZ.at(fl.lowest)), RunKind::Drain, QStringLiteral("3\"")});
                d.texts.push_back({at3(m.at, (dz + fl.drainZ.at(fl.lowest)) / 2), QObject::tr("3\" stack")});
            }
        }
    }
    if (d.segments.empty())
        return d;
    d.notes << QObject::tr("%1 drainage fixture units in all (IRC Table P3004.1); %2 building drain at 1/4\" per foot (Table P3005.4.2)")
                   .arg(dfu)
                   .arg(mainSize.isEmpty() ? QStringLiteral("3\"") : mainSize)
            << QObject::tr("Every trap vented (IRC P3101); at least one 3\" vent stack through the roof where a toilet drains")
            << QObject::tr("Cleanouts at the base of each stack, at changes of direction over 45° and where the drain leaves the building")
            << QObject::tr("Schematic, not to scale: the plumber sizes and routes the final work");
    (void)toilets;
    return d;
}

IsoDiagram waterDiagram(const Project &proj)
{
    const Project &p = proj.hasDemolition() ? asBuilt(proj) : proj;
    IsoDiagram d;
    d.title = QObject::tr("Water supply riser diagram");
    const Floors fl = floorsOf(p);
    double wsfu = 0;
    Vec3 source;
    bool haveSource = false;
    std::map<Id, std::vector<Vec2>> risers;
    for (const Level &l : p.levels()) {
        const MepPlan plan = plumbingPlan(p, l.id);
        if (plan.empty())
            continue;
        const double sz = fl.supplyZ.at(l.id), floor = fl.floorZ.at(l.id);
        for (const Run &r : plan.runs) {
            if ((r.kind != RunKind::Hot && r.kind != RunKind::Cold) || r.points.size() < 2)
                continue;
            // Hot runs sit a little above cold so the two read apart.
            const double z = sz + (r.kind == RunKind::Hot ? in(4) : 0);
            for (size_t i = 1; i < r.points.size(); ++i)
                d.segments.push_back({at3(r.points[i - 1], z), at3(r.points[i], z), r.kind, r.size});
            // The stub up to the fixture's valve.
            const Vec2 end = r.points.back();
            const Fixture *f = nullptr;
            for (const Fixture &x : p.fixtures())
                if (x.level == l.id && distance(serviceAt(x), end) < in(8))
                    f = &x;
            const double valve = floor + (f ? valveHeight(f->kind) : in(20));
            d.segments.push_back({at3(end, z), at3(end, valve), r.kind, r.size});
            if (f && r.kind == RunKind::Cold) {
                wsfu += waterSupplyUnits(f->kind);
                d.texts.push_back({at3(end, valve + in(6)),
                                   QStringLiteral("%1 %2 (%3 WSFU)").arg(fixtureTag(f->kind), r.size.section(QLatin1Char(' '), 0, 0))
                                       .arg(waterSupplyUnits(f->kind), 0, 'g', 2),
                                   true});
            } else if (f && r.kind == RunKind::Hot && !needsColdWater(f->kind)) {
                wsfu += waterSupplyUnits(f->kind);
                d.texts.push_back({at3(end, valve + in(6)), QStringLiteral("%1 %2").arg(fixtureTag(f->kind), r.size.section(QLatin1Char(' '), 0, 0)), true});
            }
        }
        for (const Mark &m : plan.marks) {
            if (m.kind == MarkKind::WaterHeater) {
                d.texts.push_back({at3(m.at, floor + in(66)), QObject::tr("WH, 50 gal")});
                d.segments.push_back({at3(m.at, sz), at3(m.at, floor + in(60)), RunKind::Hot, QStringLiteral("3/4\"")});
            }
            if (m.kind == MarkKind::WaterHeater || m.kind == MarkKind::Riser) {
                if (l.id == fl.lowest && !haveSource) {
                    source = at3(m.at, sz), haveSource = true;
                    if (m.kind == MarkKind::Riser)
                        d.texts.push_back({at3(m.at, sz - in(20)), m.text});
                } else if (l.id != fl.lowest) {
                    risers[l.id].push_back(m.at);
                }
            }
        }
    }
    if (d.segments.empty())
        return d;
    // Hot and cold risers between the lowest floor's supply and every floor above
    // (the water heater upstairs, or the branches it feeds).
    for (const auto &[level, pts] : risers)
        for (Vec2 v : pts) {
            const double top = fl.supplyZ.at(level);
            const Vec3 base = haveSource ? source : at3(v, fl.supplyZ.at(fl.lowest));
            for (const auto &[kind, dz] : {std::pair{RunKind::Cold, 0.0}, std::pair{RunKind::Hot, in(4)}}) {
                const Vec3 a{base.x, base.y, base.z + dz}, b{v.x, v.y, base.z + dz}, c{v.x, v.y, top + dz};
                if (distance(Vec2{a.x, a.y}, Vec2{b.x, b.y}) > 1)
                    d.segments.push_back({a, b, kind, QStringLiteral("3/4\" PEX")});
                d.segments.push_back({b, c, kind, QStringLiteral("3/4\" PEX")});
            }
            d.texts.push_back({at3(v, (base.z + top) / 2), QObject::tr("3/4\" H & C risers")});
        }
    // The water service in.
    const QString service = wsfu <= 14 ? QStringLiteral("3/4\"") : wsfu <= 30 ? QStringLiteral("1\"") : QStringLiteral("1 1/4\"");
    if (haveSource) {
        const Vec3 out{source.x - units::feet(6), source.y, source.z - in(24)};
        d.segments.push_back({out, {source.x, source.y, out.z}, RunKind::Cold, service});
        d.segments.push_back({{source.x, source.y, out.z}, source, RunKind::Cold, service});
        d.texts.push_back({out, QObject::tr("%1 water service from the meter").arg(service)});
    }
    d.notes << QObject::tr("%1 water supply fixture units in all (IRC Table P2903.6): %2 service and main (check Table P2903.7 for the "
                           "street pressure and length)")
                   .arg(wsfu, 0, 'f', 1)
                   .arg(service)
            << QObject::tr("PEX, 3/4\" mains and 1/2\" to each fixture (3/4\" to a tub); a shutoff at every fixture")
            << QObject::tr("Thermal expansion tank and a T&P relief line to the outside at the water heater")
            << QObject::tr("Schematic, not to scale: the plumber sizes and routes the final work");
    return d;
}

} // namespace hewn
