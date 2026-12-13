#include "energy.h"

#include "finishes.h"
#include "foundation.h"
#include "roof.h"

#include <QRegularExpression>
#include <functional>
#include <algorithm>
#include <cmath>

namespace hewn {

namespace {

constexpr double kSqFt = 304.8 * 304.8;

bool conditioned(const Room &r)
{
    const RoomType t = roomTypeOf(r);
    return t != RoomType::Garage && t != RoomType::Porch;
}

const Room *roomAt(const Project &p, Id level, Vec2 at)
{
    for (const Room &r : p.rooms())
        if (r.level == level && containsPoint(r.boundary, at))
            return &r;
    return nullptr;
}

QString rText(double r) { return QStringLiteral("R-%1").arg(r, 0, 'g', 3); }
QString uText(double u) { return QStringLiteral("U-%1").arg(u, 0, 'f', 3); }

} // namespace

int energyClimateZone(const Project &p, bool *marine)
{
    const EnergySettings &e = p.contract.energy;
    if (e.climateZone >= 1) {
        if (marine)
            *marine = e.marine && e.climateZone == 4;
        return e.climateZone;
    }
    const QString text = p.info.climateZone;
    const QRegularExpressionMatch m = QRegularExpression(QStringLiteral("([0-8])\\s*([ABC])?"), QRegularExpression::CaseInsensitiveOption).match(text);
    if (m.hasMatch()) {
        const int zone = std::max(1, m.captured(1).toInt());
        if (marine)
            *marine = zone == 4 && (m.captured(2).compare(QLatin1String("C"), Qt::CaseInsensitive) == 0 ||
                                    text.contains(QLatin1String("marine"), Qt::CaseInsensitive));
        return zone;
    }
    if (marine)
        *marine = false;
    return 5;
}

CodeUFactors codeUFactors(int zone, bool marine)
{
    // 2021 IECC Table R402.1.2.
    switch (std::clamp(zone, 0, 8)) {
    case 0:
    case 1: return {0.50, 0.75, 0.035, 0.084, 0.064, 0.360, 0.477};
    case 2: return {0.40, 0.65, 0.026, 0.084, 0.064, 0.360, 0.477};
    case 3: return {0.30, 0.55, 0.026, 0.060, 0.047, 0.091, 0.136};
    case 4:
        if (!marine)
            return {0.30, 0.55, 0.024, 0.045, 0.047, 0.059, 0.065};
        [[fallthrough]];
    case 5: return {0.30, 0.55, 0.024, 0.045, 0.033, 0.050, 0.055};
    case 6: return {0.30, 0.55, 0.024, 0.045, 0.033, 0.050, 0.055};
    default: return {0.30, 0.55, 0.024, 0.045, 0.028, 0.050, 0.055};
    }
}

CodeRValues codeRValues(int zone, bool marine)
{
    // 2021 IECC Table R402.1.3.
    const QString cold = QStringLiteral("30, 20+5ci, 13+10ci or 0+20ci");
    switch (std::clamp(zone, 0, 8)) {
    case 0:
    case 1: return {QStringLiteral("R-30"), QStringLiteral("13 or 0+10ci"), QStringLiteral("R-13"), QStringLiteral("none"), QStringLiteral("none"), QStringLiteral("none")};
    case 2: return {QStringLiteral("R-49"), QStringLiteral("13 or 0+10ci"), QStringLiteral("R-13"), QStringLiteral("none"), QStringLiteral("none"), QStringLiteral("none")};
    case 3: return {QStringLiteral("R-49"), QStringLiteral("20, 13+5ci or 0+15ci"), QStringLiteral("R-19"), QStringLiteral("5ci or 13"),
                    QStringLiteral("R-10, 2 ft"), QStringLiteral("5ci or 13")};
    case 4:
        if (!marine)
            return {QStringLiteral("R-60"), cold, QStringLiteral("R-19"), QStringLiteral("10ci or 13"), QStringLiteral("R-10, 4 ft"), QStringLiteral("10ci or 13")};
        [[fallthrough]];
    case 5:
    case 6: return {QStringLiteral("R-60"), cold, QStringLiteral("R-30"), QStringLiteral("15ci, 19 or 13+5ci"), QStringLiteral("R-10, 4 ft"),
                    QStringLiteral("15ci, 19 or 13+5ci")};
    default: return {QStringLiteral("R-60"), cold, QStringLiteral("R-38"), QStringLiteral("15ci, 19 or 13+5ci"), QStringLiteral("R-10, 4 ft"),
                     QStringLiteral("15ci, 19 or 13+5ci")};
    }
}

// Parallel paths through the studs and the cavity (25% framing at 16" on
// centre), with air films, drywall, sheathing and siding in both.
double frameWallU(double cavityR, double continuousR, double studDepthInches)
{
    const double layers = 0.68 + 0.45 + 0.62 + 0.62 + 0.17 + continuousR;  // inside film, drywall, OSB, siding, outside film
    const double stud = studDepthInches * 1.25;                              // softwood, about R-1.25 an inch
    const double cavity = std::max(cavityR, 0.9);                            // an empty cavity is an air space
    const double framing = 0.25;
    return framing / (stud + layers) + (1 - framing) / (cavity + layers);
}

double ceilingU(double r) { return 1.0 / (std::max(r, 0.0) + 0.61 + 0.45 + 0.61); }
double framedFloorU(double r)
{
    // Joists at 16" (10% framing), subfloor, finish floor and still air either side.
    const double layers = 0.92 + 0.94 + 0.68 + 0.92;
    return 0.10 / (9.25 * 1.25 + layers) + 0.90 / (std::max(r, 0.9) + layers);
}
double belowGradeWallU(double r) { return 1.0 / (std::max(r, 0.0) + 6.8); }  // concrete, films and the soil against it

bool EnergyReport::passes() const
{
    if (!passesUA())
        return false;
    for (const QString &r : requirements)
        if (r.startsWith(QLatin1String("Fails:")))
            return false;
    return true;
}

EnergyReport energyReport(const Project &p)
{
    EnergyReport rep;
    const EnergySettings &e = p.contract.energy;
    rep.zone = energyClimateZone(p, &rep.marine);
    const CodeUFactors code = codeUFactors(rep.zone, rep.marine);
    const CodeRValues codeR = codeRValues(rep.zone, rep.marine);
    const bool twoBySix = p.defaults.exteriorWallThickness >= units::inches(6);
    const double cavityR = e.wallCavityR > 0 ? e.wallCavityR : (twoBySix ? 21.0 : 13.0);
    const double studDepth = twoBySix ? 5.5 : 3.5;

    bool anyRooms = false;
    for (const Room &r : p.rooms())
        if (conditioned(r)) {
            anyRooms = true;
            rep.conditionedArea += r.area() / kSqFt;
        }

    // Walls, windows and doors around the conditioned rooms.
    double wallGross = 0, windowArea = 0, windowUA = 0, doorArea = 0, doorUA = 0, belowGrade = 0;
    for (const Wall &w : p.walls()) {
        if (w.kind != WallKind::Exterior || w.length() < 1)
            continue;
        const Level *lvl = p.level(w.level);
        if (!lvl)
            continue;
        const Vec2 dir = (w.end - w.start).normalized(), n = dir.perpendicular();
        const Vec2 mid = (w.start + w.end) * 0.5;
        bool heated = false, cold = false, roomBeside = false;
        for (double s : {1.0, -1.0})
            if (const Room *r = roomAt(p, w.level, mid + n * (s * (w.thickness / 2 + 300)))) {
                roomBeside = true;
                (conditioned(*r) ? heated : cold) = true;
            }
        if (!heated && (cold || (anyRooms && roomBeside)))
            continue;  // a garage or porch wall
        const bool above = std::any_of(p.levels().begin(), p.levels().end(), [&](const Level &l) { return l.elevation > lvl->elevation + 1; });
        const double height = above ? std::max(lvl->height, w.height) : w.height;
        const double gross = w.length() * height / kSqFt;
        if (lvl->elevation < -1) {
            belowGrade += gross;
            continue;
        }
        wallGross += gross;
        for (const Opening &o : p.openings()) {
            if (o.wallId != w.id)
                continue;
            const double a = o.width * o.height / kSqFt;
            const auto own = e.openingU.find(o.id);
            const bool glass = o.kind == OpeningKind::Window || o.doorStyle == DoorStyle::Sliding;
            const double u = own != e.openingU.end() ? own->second : glass ? e.windowU : e.doorU;
            if (glass) {
                windowArea += a;
                windowUA += a * u;
            } else {
                doorArea += a;
                doorUA += a * u;
            }
        }
    }
    rep.wallArea = wallGross;
    rep.windowArea = windowArea;

    // Ceilings: conditioned rooms with no conditioned room above them.
    double ceiling = 0, floorOverCold = 0;
    for (const Room &r : p.rooms()) {
        if (!conditioned(r) || r.boundary.size() < 3)
            continue;
        const Level *lvl = p.level(r.level);
        if (!lvl)
            continue;
        const Vec2 c = centroid(r.boundary);
        const Level *up = nullptr;
        for (const Level &l : p.levels())
            if (l.elevation > lvl->elevation + 1 && (!up || l.elevation < up->elevation))
                up = &l;
        const Room *over = up ? roomAt(p, up->id, c) : nullptr;
        if (!over || !conditioned(*over))
            ceiling += r.area() / kSqFt;
        // A room over a garage has a floor to the cold.
        const Level *down = p.levelBelow(r.level);
        if (down)
            if (const Room *under = roomAt(p, down->id, c); under && !conditioned(*under))
                floorOverCold += r.area() / kSqFt;
    }

    const FoundationSettings &f = p.foundation;
    const Id base = foundationLevel(p);
    const Polygon outline = exteriorOutline(p, base);
    double perimeter = 0;
    for (size_t i = 0; i < outline.size(); ++i)
        perimeter += distance(outline[i], outline[(i + 1) % outline.size()]);
    perimeter /= 304.8;  // feet
    double crawlWall = 0;
    if (f.kind == FoundationKind::Crawlspace) {
        if (e.crawlWallR > 0)
            crawlWall = perimeter * (floorSystem(p).wallTop - floorSystem(p).crawlFloor + units::inches(12)) / 304.8;
        else
            for (const Room &r : p.rooms())
                if (r.level == base && conditioned(r))
                    floorOverCold += r.area() / kSqFt;
    }
    if (f.kind == FoundationKind::Basement && belowGrade <= 0)
        belowGrade = perimeter * f.basementWallHeight / 304.8;

    auto add = [&](const QString &name, double area, const QString &asBuilt, double u, double codeU, const QString &cr) {
        if (area <= 0.01)
            return;
        rep.assemblies.push_back({name, area, asBuilt, u, codeU, cr});
    };
    const QString wallText = e.wallContinuousR > 0 ? QStringLiteral("R-%1 + %2ci").arg(cavityR, 0, 'g', 3).arg(e.wallContinuousR, 0, 'g', 3)
                                                   : rText(cavityR);
    add(QStringLiteral("Ceiling under attic"), ceiling, rText(e.ceilingR), ceilingU(e.ceilingR), code.ceiling, codeR.ceiling);
    add(QStringLiteral("Walls, %1 studs").arg(twoBySix ? QStringLiteral("2x6") : QStringLiteral("2x4")),
        std::max(0.0, wallGross - windowArea - doorArea), wallText, frameWallU(cavityR, e.wallContinuousR, studDepth), code.frameWall,
        codeR.frameWall);
    add(QStringLiteral("Windows and glass doors"), windowArea, uText(windowArea > 0 ? windowUA / windowArea : e.windowU),
        windowArea > 0 ? windowUA / windowArea : e.windowU, code.fenestration, uText(code.fenestration));
    add(QStringLiteral("Doors"), doorArea, uText(doorArea > 0 ? doorUA / doorArea : e.doorU), doorArea > 0 ? doorUA / doorArea : e.doorU,
        code.fenestration, uText(code.fenestration));
    add(f.kind == FoundationKind::Crawlspace ? QStringLiteral("Floor over crawlspace") : QStringLiteral("Floor over unheated space"),
        floorOverCold, rText(e.floorR), framedFloorU(e.floorR), code.floor, codeR.floor);
    add(QStringLiteral("Basement walls"), belowGrade, rText(e.basementWallR) + QStringLiteral("ci"), belowGradeWallU(e.basementWallR),
        code.basementWall, codeR.basementWall);
    add(QStringLiteral("Crawlspace walls"), crawlWall, rText(e.crawlWallR) + QStringLiteral("ci"), belowGradeWallU(e.crawlWallR),
        code.crawlWall, codeR.crawlWall);
    for (const EnergyAssembly &a : rep.assemblies) {
        rep.ua += a.ua();
        rep.codeUA += a.codeUA();
    }

    // What the UA trade-off cannot buy back.
    QStringList &req = rep.requirements;
    const bool slab = f.kind == FoundationKind::Slab || f.kind == FoundationKind::StemWallSlab;
    if (slab && rep.zone >= 3) {
        const double depth = rep.zone == 3 ? units::feet(2) : units::feet(4);
        const bool ok = e.slabEdgeR >= 10 - 1e-9 && e.slabEdgeDepth >= depth - 1;
        req << QStringLiteral("%1Slab edge insulation R-10 down %2 ft (have R-%3, %4 ft) on %5 ft of slab edge.")
                   .arg(ok ? QString() : QStringLiteral("Fails: "))
                   .arg(depth / 304.8, 0, 'f', 0)
                   .arg(e.slabEdgeR, 0, 'g', 3)
                   .arg(e.slabEdgeDepth / 304.8, 0, 'f', 1)
                   .arg(std::round(perimeter));
    }
    if (rep.zone <= 3) {
        const bool ok = e.windowSHGC <= 0.25 + 1e-9;
        req << QStringLiteral("%1Window SHGC 0.25 or less (have %2).").arg(ok ? QString() : QStringLiteral("Fails: ")).arg(e.windowSHGC, 0, 'f', 2);
    }
    if (rep.zone >= 4 && windowArea > 0) {
        const double cap = rep.zone >= 6 ? 0.40 : 0.48;
        const double avg = windowUA / windowArea;
        if (avg > cap + 1e-9)
            req << QStringLiteral("Fails: windows average U-%1; trading off needs U-%2 or less (R402.5).").arg(avg, 0, 'f', 2).arg(cap, 0, 'f', 2);
    }
    {
        const double cap = rep.zone <= 2 ? 5.0 : 3.0;
        const bool ok = e.ach50 <= cap + 1e-9;
        req << QStringLiteral("%1Blower door test at %2 ACH50 or less (target %3).").arg(ok ? QString() : QStringLiteral("Fails: ")).arg(cap, 0, 'g', 2).arg(e.ach50, 0, 'g', 2);
    }
    req << QStringLiteral("Ducts outside the conditioned space sealed and tested; R-8 in attics (R403.3).");
    req << QStringLiteral("Programmable thermostat, and a certificate posted at the electrical panel (R401.3).");
    return rep;
}

QStringList energySuggestions(const Project &p)
{
    QStringList out;
    if (energyReport(p).passesUA())
        return out;
    struct Try {
        QString text;
        std::function<void(EnergySettings &)> change;
    };
    const EnergySettings &now = p.contract.energy;
    std::vector<Try> tries;
    if (now.ceilingR < 60)
        tries.push_back({QStringLiteral("Blow the attic to R-60"), [](EnergySettings &e) { e.ceilingR = 60; }});
    for (double u : {0.27, 0.25, 0.22})
        if (now.windowU > u)
            tries.push_back({QStringLiteral("Order windows at U-%1 or better").arg(u, 0, 'f', 2), [u](EnergySettings &e) { e.windowU = u; }});
    for (double ci : {5.0, 7.5, 10.0})
        if (now.wallContinuousR < ci)
            tries.push_back({QStringLiteral("Add R-%1 continuous insulation outside the wall sheathing").arg(ci, 0, 'g', 3),
                             [ci](EnergySettings &e) { e.wallContinuousR = ci; }});
    for (const Try &t : tries) {
        Project q = p;
        t.change(q.contract.energy);
        if (energyReport(q).passesUA())
            out << t.text;
    }
    if (out.isEmpty()) {
        Project q = p;
        q.contract.energy.ceilingR = std::max(60.0, now.ceilingR);
        q.contract.energy.windowU = std::min(0.25, now.windowU);
        q.contract.energy.wallContinuousR = std::max(10.0, now.wallContinuousR);
        if (energyReport(q).passesUA())
            out << QStringLiteral("R-60 attic, U-0.25 windows and R-10 continuous wall insulation together");
    }
    return out;
}

QString energyReportHtml(const Project &p, const EnergyReport &r)
{
    auto esc = [](const QString &s) { return s.toHtmlEscaped(); };
    QString h;
    h += QStringLiteral("<html><head><meta charset='utf-8'><style>body{font-family:sans-serif;font-size:10pt}"
                        "table{border-collapse:collapse;width:100%}td,th{border:1px solid #999;padding:3px 6px}"
                        "th{background:#eee;text-align:left}.num{text-align:right}.fail{color:#b00020;font-weight:bold}"
                        ".pass{color:#1b5e20;font-weight:bold}</style></head><body>");
    const QString name = p.info.projectName.isEmpty() ? p.planSet.projectName : p.info.projectName;
    h += QStringLiteral("<h2>Energy code check%1</h2>").arg(name.isEmpty() ? QString() : QStringLiteral(": ") + esc(name));
    h += QStringLiteral("<p>2021 IECC, climate zone %1%2. Total UA (REScheck-style) trade-off. %3 sq ft conditioned, "
                        "%4% window to wall.</p>")
             .arg(r.zone)
             .arg(r.marine ? QStringLiteral(" marine") : QString())
             .arg(std::round(r.conditionedArea))
             .arg(std::round(r.windowToWall() * 100));
    h += QStringLiteral("<table width='100%' cellspacing='0'><tr><th>Assembly</th><th class='num'>Area, sq ft</th><th>As built</th><th class='num'>U</th>"
                        "<th class='num'>Code U</th><th>Code R (prescriptive)</th><th class='num'>UA</th><th class='num'>Code UA</th></tr>");
    for (const EnergyAssembly &a : r.assemblies)
        h += QStringLiteral("<tr><td>%1</td><td class='num'>%2</td><td>%3</td><td class='num %9'>%4</td><td class='num'>%5</td>"
                            "<td>%6</td><td class='num'>%7</td><td class='num'>%8</td></tr>")
                 .arg(esc(a.name))
                 .arg(std::round(a.area))
                 .arg(esc(a.asBuilt))
                 .arg(a.u, 0, 'f', 3)
                 .arg(a.codeU, 0, 'f', 3)
                 .arg(esc(a.codeR))
                 .arg(a.ua(), 0, 'f', 1)
                 .arg(a.codeUA(), 0, 'f', 1)
                 .arg(a.passes() ? QString() : QStringLiteral("fail"));
    h += QStringLiteral("<tr><th>Total</th><td></td><td></td><td></td><td></td><td></td><th class='num'>%1</th><th class='num'>%2</th></tr></table>")
             .arg(r.ua, 0, 'f', 1)
             .arg(r.codeUA, 0, 'f', 1);
    h += QStringLiteral("<p class='%1'>%2: the house loses %3% %4 heat than the same house built to code.</p>")
             .arg(r.passesUA() ? QStringLiteral("pass") : QStringLiteral("fail"))
             .arg(r.passesUA() ? QStringLiteral("Passes") : QStringLiteral("Does not pass"))
             .arg(std::abs(std::round(r.marginPercent())))
             .arg(r.marginPercent() >= 0 ? QStringLiteral("less") : QStringLiteral("more"));
    if (!r.passesUA()) {
        const QStringList fixes = energySuggestions(p);
        if (!fixes.isEmpty()) {
            h += QStringLiteral("<p>Any one of these would pass:</p><ul>");
            for (const QString &f : fixes)
                h += QStringLiteral("<li>%1</li>").arg(esc(f));
            h += QStringLiteral("</ul>");
        }
    }
    h += QStringLiteral("<h3>Also required</h3><ul>");
    for (const QString &req : r.requirements)
        h += QStringLiteral("<li%1>%2</li>").arg(req.startsWith(QLatin1String("Fails:")) ? QStringLiteral(" class='fail'") : QString(), esc(req));
    h += QStringLiteral("</ul><p style='color:#666'>A design check against the 2021 IECC. Local amendments and the official "
                        "compliance software decide the permit.</p></body></html>");
    return h;
}

QString energyReportCsv(const EnergyReport &r)
{
    auto field = [](QString s) {
        if (s.contains(QLatin1Char(',')) || s.contains(QLatin1Char('"')))
            s = QLatin1Char('"') + s.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"');
        return s;
    };
    QString out = QStringLiteral("Assembly,Area (sq ft),As built,U,Code U,Code R,UA,Code UA\n");
    for (const EnergyAssembly &a : r.assemblies)
        out += QStringLiteral("%1,%2,%3,%4,%5,%6,%7,%8\n")
                   .arg(field(a.name))
                   .arg(std::round(a.area))
                   .arg(field(a.asBuilt))
                   .arg(a.u, 0, 'f', 3)
                   .arg(a.codeU, 0, 'f', 3)
                   .arg(field(a.codeR))
                   .arg(a.ua(), 0, 'f', 1)
                   .arg(a.codeUA(), 0, 'f', 1);
    out += QStringLiteral("Total,,,,,,%1,%2\n").arg(r.ua, 0, 'f', 1).arg(r.codeUA, 0, 'f', 1);
    for (const QString &req : r.requirements)
        out += field(req) + QLatin1Char('\n');
    return out;
}

} // namespace hewn
