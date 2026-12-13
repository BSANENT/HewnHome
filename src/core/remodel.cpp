#include "remodel.h"

#include "fixtures.h"
#include "units.h"

#include <cmath>
#include <map>

namespace hewn {

namespace {

constexpr double kFt = 304.8;

QString number(double v)
{
    return QString::number(std::round(v * 10) / 10, 'f', std::abs(v - std::round(v)) < 0.05 ? 0 : 1);
}

} // namespace

DemolitionTakeoff demolitionTakeoff(const Project &p)
{
    DemolitionTakeoff t;
    for (const Wall &w : p.walls()) {
        if (w.phase != Phase::Demolish)
            continue;
        const double heightFactor = std::max(0.5, w.height / units::feet(8));
        if (w.kind == WallKind::Exterior) {
            t.outsideWall += w.length();
            t.debrisCubicYards += w.length() / kFt * 0.35 * heightFactor;  // studs, sheathing, siding, drywall
        } else {
            t.insideWall += w.length();
            t.debrisCubicYards += w.length() / kFt * 0.2 * heightFactor;
        }
    }
    for (const Opening &o : p.openings()) {
        const Wall *w = p.wall(o.wallId);
        if (o.phase != Phase::Demolish || !w || w->phase == Phase::Demolish)
            continue;  // openings in walls that come out go with the wall
        (o.kind == OpeningKind::Door ? t.doors : t.windows) += 1;
        t.debrisCubicYards += 0.3;
    }
    for (const Fixture &f : p.fixtures()) {
        if (f.phase != Phase::Demolish || isFurniture(f.kind))
            continue;
        if (isElectrical(f.kind)) {
            ++t.devices;
        } else {
            ++t.fixtures;
            t.debrisCubicYards += 0.4;
        }
    }
    return t;
}

void addDemolitionMaterials(const Project &p, std::vector<MaterialLine> &lines)
{
    const DemolitionTakeoff t = demolitionTakeoff(p);
    const QString cat = QStringLiteral("Demolition");
    auto add = [&](const QString &item, double q, const QString &unit, const QString &note = {}) {
        if (q > 0)
            lines.push_back({cat, item, q, unit, note});
    };
    add(QStringLiteral("Remove exterior wall"), std::ceil(t.outsideWall / kFt), QStringLiteral("lin ft"),
        QStringLiteral("Have an engineer confirm whether it carries the roof or a floor; shore it first if it does"));
    add(QStringLiteral("Remove interior wall"), std::ceil(t.insideWall / kFt), QStringLiteral("lin ft"),
        QStringLiteral("Check for bearing, wiring, plumbing and ducts before opening it up"));
    add(QStringLiteral("Remove door"), t.doors, QStringLiteral("pcs"));
    add(QStringLiteral("Remove window"), t.windows, QStringLiteral("pcs"));
    add(QStringLiteral("Infill framing and patch, closed openings"), t.doors + t.windows, QStringLiteral("pcs"),
        QStringLiteral("Studs, sheathing, insulation and drywall where a door or window is taken out"));

    std::map<QString, int> fixtures;
    for (const Fixture &f : p.fixtures())
        if (f.phase == Phase::Demolish && !isFurniture(f.kind) && !isElectrical(f.kind))
            ++fixtures[fixtureSpec(f.kind).name];
    for (const auto &[name, n] : fixtures)
        add(QStringLiteral("Remove %1").arg(name.toLower()), n, QStringLiteral("pcs"));
    add(QStringLiteral("Remove electrical device"), t.devices, QStringLiteral("pcs"), QStringLiteral("Make safe and cap at the box"));

    if (t.debrisCubicYards > 0) {
        const double cy = t.debrisCubicYards * 1.25;  // debris bulks up once it's broken up
        if (cy <= 10)
            add(QStringLiteral("10 yd roll-off dumpster"), 1, QStringLiteral("pcs"), QStringLiteral("About %1 cu yd of debris").arg(number(cy)));
        else if (cy <= 20)
            add(QStringLiteral("20 yd roll-off dumpster"), 1, QStringLiteral("pcs"), QStringLiteral("About %1 cu yd of debris").arg(number(cy)));
        else
            add(QStringLiteral("30 yd roll-off dumpster"), std::ceil(cy / 30), QStringLiteral("pcs"),
                QStringLiteral("About %1 cu yd of debris").arg(number(cy)));
    }
}

QStringList remodelNotes(const Project &p)
{
    if (!p.isRemodel())
        return {};
    QStringList notes;
    notes << QStringLiteral("REMODEL: solid walls are new, light grey walls are existing to remain, "
                            "dashed walls, doors, windows and fixtures are to be removed.");
    const DemolitionTakeoff t = demolitionTakeoff(p);
    if (t.outsideWall > 0 || t.insideWall > 0)
        notes << QStringLiteral("Verify bearing before removing any wall; provide temporary shoring where walls carry the roof or a floor.");
    notes << QStringLiteral("Field-verify existing dimensions before ordering materials.");
    if (t.outsideWall + t.insideWall > 0 || t.doors + t.windows + t.fixtures > 0)
        notes << QStringLiteral("Test for lead paint and asbestos in homes built before 1980 before demolition.");
    notes << QStringLiteral("Patch and match existing finishes where work meets existing construction.");
    return notes;
}

} // namespace hewn
