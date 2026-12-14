#include "manualj.h"

#include "contractdata.h"
#include "energy.h"
#include "finishes.h"
#include "foundation.h"
#include "roof.h"
#include "serialization.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QLocale>
#include <QObject>
#include <QRegularExpression>
#include <algorithm>
#include <deque>
#include <cmath>
#include <map>

namespace hewn {

namespace {
constexpr double kFt = units::kMmPerFoot;
constexpr double kSqFt = kFt * kFt;
double in(double x) { return units::inches(x); }

bool conditionedRoom(const Room &r)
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

QChar zoneLetter(const Project &p, bool marine)
{
    if (marine)
        return QLatin1Char('C');
    const auto m = QRegularExpression(QStringLiteral("[0-8]\\s*([ABC])"), QRegularExpression::CaseInsensitiveOption).match(p.info.climateZone);
    return m.hasMatch() ? m.captured(1).toUpper().at(0) : QLatin1Char('A');
}

// Peak solar gain through glass, BTU/h per sq ft for an SHGC of 1, with the
// usual blinds or drapes: by the way the glass faces (N, NE, E, ... NW).
double solarFactor(int octant)
{
    static const double f[8] = {20, 50, 75, 60, 45, 60, 75, 50};
    return f[((octant % 8) + 8) % 8];
}
int octantOf(Vec2 outward, double northAngle)
{
    double deg = std::atan2(outward.x, outward.y) * 180.0 / M_PI - northAngle;
    deg = std::fmod(deg + 720.0, 360.0);
    return int(std::floor((deg + 22.5) / 45.0)) % 8;
}
const char *octantName(int o)
{
    static const char *n[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    return n[((o % 8) + 8) % 8];
}

bool livingSpace(const Room &r)
{
    const RoomType t = roomTypeOf(r);
    const QString n = r.name.toLower();
    return t == RoomType::Living || t == RoomType::Kitchen || t == RoomType::Dining || t == RoomType::Office ||
           n.contains(QLatin1String("family")) || n.contains(QLatin1String("great"));
}

QString thousands(double v) { return QLocale(QLocale::English).toString(qlonglong(std::llround(v))); }
} // namespace

DesignConditions designConditions(const Project &p)
{
    DesignConditions d;
    bool marine = false;
    d.zone = energyClimateZone(p, &marine);
    const QChar letter = zoneLetter(p, marine);
    d.zoneText = QString::number(d.zone) + (d.zone >= 7 ? QString() : QString(letter));
    struct T {
        double heat, cool, grains;
    };
    static const std::map<QString, T> table = {
        {"1A", {50, 91, 50}}, {"2A", {35, 94, 50}}, {"3A", {25, 95, 40}}, {"4A", {15, 92, 30}}, {"5A", {4, 90, 20}},
        {"6A", {-6, 87, 15}}, {"2B", {35, 108, 0}}, {"3B", {30, 104, 0}}, {"4B", {20, 96, 0}}, {"5B", {5, 93, 0}},
        {"6B", {-5, 91, 0}},  {"3C", {42, 85, 10}}, {"4C", {28, 84, 10}}, {"5C", {22, 82, 10}}, {"7", {-15, 84, 10}},
        {"8", {-30, 80, 5}},
    };
    auto it = table.find(d.zoneText);
    if (it == table.end())
        it = table.find(QString::number(d.zone) + QLatin1Char('A'));
    if (it == table.end())
        it = table.find(QStringLiteral("5A"));
    d.heatingOutdoor = it->second.heat;
    d.coolingOutdoor = it->second.cool;
    d.grains = it->second.grains;
    const EnergySettings &e = p.contract.energy;
    if (e.heatingDesignF != EnergySettings::kNoDesignTemp)
        d.heatingOutdoor = e.heatingDesignF, d.fromZone = false;
    if (e.coolingDesignF != EnergySettings::kNoDesignTemp)
        d.coolingOutdoor = e.coolingDesignF, d.fromZone = false;
    return d;
}

namespace {
LoadReport computeManualJ(const Project &p);
}

// Cached by the saved plan: the HVAC plan, its sheet and the plan set ask often.
LoadReport manualJ(const Project &p)
{
    const QByteArray key =
        QCryptographicHash::hash(QJsonDocument(toJson(p)).toJson(QJsonDocument::Compact), QCryptographicHash::Sha1);
    thread_local std::deque<std::pair<QByteArray, LoadReport>> cache;
    for (const auto &[k, rep] : cache)
        if (k == key)
            return rep;
    LoadReport rep = computeManualJ(p);
    cache.emplace_front(key, rep);
    if (cache.size() > 3)
        cache.pop_back();
    return rep;
}

namespace {
LoadReport computeManualJ(const Project &p)
{
    LoadReport rep;
    const DesignConditions d = designConditions(p);
    rep.design = d;
    const EnergySettings &e = p.contract.energy;
    const double dtH = std::max(0.0, d.heatingIndoor - d.heatingOutdoor);
    const double dtC = std::max(0.0, d.coolingOutdoor - d.coolingIndoor);
    const bool twoBySix = p.defaults.exteriorWallThickness >= in(6);
    const double wallU = frameWallU(e.wallCavityR > 0 ? e.wallCavityR : (twoBySix ? 21.0 : 13.0), e.wallContinuousR, twoBySix ? 5.5 : 3.5);
    const double ceilU = ceilingU(e.ceilingR);
    const FoundationSettings &f = p.foundation;
    const Id base = foundationLevel(p);
    const bool slab = isSlabFoundation(f.kind);
    const bool multi = p.levels().size() > 1;

    // Bedrooms set the people and the ventilation air.
    int bedrooms = 0;
    double conditionedArea = 0, livingArea = 0;
    for (const Room &r : p.rooms())
        if (conditionedRoom(r)) {
            conditionedArea += r.area() / kSqFt;
            bedrooms += roomTypeOf(r) == RoomType::Bedroom || r.name.contains(QLatin1String("bed"), Qt::CaseInsensitive);
            if (livingSpace(r))
                livingArea += r.area() / kSqFt;
        }
    if (conditionedArea <= 0)
        return rep;
    const int people = bedrooms + 1;
    const double ventCfm = 0.03 * conditionedArea + 7.5 * people;  // ASHRAE 62.2 whole-house ventilation

    struct Work {
        RoomLoad load;
        double exposedWall = 0;  // gross sq ft, for sharing out the air leakage
        double volume = 0;       // cu ft
    };
    std::vector<Work> work;
    double totalExposed = 0, totalVolume = 0;
    for (const Room &r : p.rooms()) {
        if (!conditionedRoom(r) || r.boundary.size() < 3)
            continue;
        const Level *lvl = p.level(r.level);
        if (!lvl)
            continue;
        Work w;
        RoomLoad &L = w.load;
        L.room = r.id, L.level = r.level, L.name = r.name, L.area = r.area() / kSqFt;
        auto part = [&](const QString &name, double heat, double cool) {
            if (heat <= 0.5 && cool <= 0.5)
                return;
            for (RoomLoad::Part &q : L.parts)
                if (q.name == name) {
                    q.heating += heat, q.cooling += cool;
                    return;
                }
            L.parts.push_back({name, heat, cool});
        };
        Polygon poly = r.boundary;
        if (signedArea(poly) < 0)
            std::reverse(poly.begin(), poly.end());
        const Polygon outline = exteriorOutline(p, r.level);
        const bool belowGrade = lvl->elevation < -1;
        double height = p.defaults.wallHeight, perimeter = 0, wallGross = 0, bufferGross = 0;
        // Exposed edges: outdoors (or a garage) just past the wall.
        for (size_t i = 0; i < poly.size(); ++i) {
            const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
            const double len = distance(a, b);
            if (len < in(6))
                continue;
            const Vec2 dir = (b - a) * (1.0 / len), out{dir.y, -dir.x};
            const Vec2 mid = (a + b) * 0.5;
            const Vec2 probe = mid + out * (p.defaults.exteriorWallThickness + in(12));
            const Wall *near = nullptr;
            double best = 1e18;
            for (const Wall &wl : p.walls())
                if (wl.level == r.level) {
                    const double dd = distance(closestPointOnSegment(mid, wl.start, wl.end), mid);
                    if (dd < best)
                        best = dd, near = &wl;
                }
            if (!near || near->kind != WallKind::Exterior || best > near->thickness + in(6))
                continue;
            height = near->height > 0 ? near->height : height;
            const Room *other = roomAt(p, r.level, probe);
            const bool outside = !other && (outline.size() < 3 || !containsPoint(outline, probe));
            if (outside) {
                wallGross += len * near->height / kSqFt;
                perimeter += len / kFt;
            } else if (other && !conditionedRoom(*other)) {
                bufferGross += len * near->height / kSqFt;
            }
        }
        // Doors and windows in this room's exterior walls.
        double openingArea = 0;
        for (const Opening &o : p.openings()) {
            const Wall *wl = p.wall(o.wallId);
            if (!wl || wl->level != r.level || wl->kind != WallKind::Exterior || o.phase == Phase::Demolish)
                continue;
            const Vec2 dir = (wl->end - wl->start).normalized(), n = dir.perpendicular();
            const Vec2 c = wl->start + dir * o.offset;
            Vec2 outward;
            bool mine = false;
            for (double s : {1.0, -1.0})
                if (containsPoint(r.boundary, c + n * (s * (wl->thickness / 2 + in(12))))) {
                    mine = true;
                    outward = n * -s;
                }
            if (!mine)
                continue;
            if (const Room *other = roomAt(p, r.level, c + outward * (wl->thickness / 2 + in(12))); other && conditionedRoom(*other))
                continue;  // between two heated rooms
            const double a = o.width * o.height / kSqFt;
            openingArea += a;
            const auto own = e.openingU.find(o.id);
            const bool glass = o.kind == OpeningKind::Window || o.doorStyle == DoorStyle::Sliding;
            const double u = own != e.openingU.end() ? own->second : glass ? e.windowU : e.doorU;
            if (glass) {
                const int oct = octantOf(outward, p.site.northAngle);
                part(QObject::tr("Windows"), u * a * dtH, u * a * dtC + a * e.windowSHGC * solarFactor(oct));
            } else {
                part(QObject::tr("Doors"), u * a * dtH, u * a * (dtC + 10));
            }
        }
        if (belowGrade) {
            const double ub = belowGradeWallU(e.basementWallR);
            part(QObject::tr("Walls"), ub * std::max(0.0, wallGross - openingArea) * std::max(0.0, d.heatingIndoor - 50), 0);
        } else {
            part(QObject::tr("Walls"), wallU * std::max(0.0, wallGross - openingArea) * dtH, wallU * std::max(0.0, wallGross - openingArea) * (dtC + 8));
            part(QObject::tr("Walls to the garage"), wallU * bufferGross * dtH * 0.5, wallU * bufferGross * dtC * 0.5);
        }
        // Ceiling: nothing heated above.
        const Vec2 c = centroid(r.boundary);
        const Level *up = nullptr;
        for (const Level &l : p.levels())
            if (l.elevation > lvl->elevation + 1 && (!up || l.elevation < up->elevation))
                up = &l;
        const Room *over = up ? roomAt(p, up->id, c) : nullptr;
        const bool underRoof = !over || !conditionedRoom(*over);
        if (underRoof)
            part(QObject::tr("Ceiling"), ceilU * L.area * dtH, ceilU * L.area * (dtC + 40));  // a hot attic above
        // Floor.
        const Level *down = p.levelBelow(r.level);
        const Room *under = down ? roomAt(p, down->id, c) : nullptr;
        if (r.level == base && !belowGrade) {
            if (slab) {
                const double fFactor = e.slabEdgeR >= 10 ? 0.45 : e.slabEdgeR >= 5 ? 0.55 : 0.73;  // BTU/h per ft of edge per °F
                part(QObject::tr("Floor"), fFactor * perimeter * dtH, 0);
            } else if (f.kind == FoundationKind::Crawlspace) {
                const double uf = e.crawlWallR > 0 ? framedFloorU(0) * 0.25 : framedFloorU(e.floorR);
                part(QObject::tr("Floor"), uf * L.area * dtH * 0.5, 0);  // the crawlspace sits halfway
            }
        } else if (under && !conditionedRoom(*under)) {
            part(QObject::tr("Floor"), framedFloorU(e.floorR) * L.area * dtH * 0.6, framedFloorU(e.floorR) * L.area * dtC * 0.5);
        }
        // Kitchen appliances.
        if (roomTypeOf(r) == RoomType::Kitchen)
            part(QObject::tr("Kitchen"), 0, 1200);
        // Ducts in the attic over a top floor, unless the house is on a basement.
        L.registerSize.clear();
        w.exposedWall = wallGross;
        w.volume = L.area * height / kFt;
        totalExposed += wallGross;
        totalVolume += w.volume;
        work.push_back(w);
        (void)multi;
    }
    if (work.empty())
        return rep;

    // Air leakage (blower door target / 20) shared by exposed wall, ventilation by floor area.
    const double achNatural = std::max(0.1, e.ach50 / 20.0);
    rep.infiltrationCfm = totalVolume * achNatural / 60.0;
    for (Work &w : work) {
        RoomLoad &L = w.load;
        const double share = totalExposed > 0 ? w.exposedWall / totalExposed : L.area / conditionedArea;
        const double leak = rep.infiltrationCfm * share;
        const double vent = ventCfm * L.area / conditionedArea;
        auto add = [&](const QString &name, double heat, double cool) {
            for (RoomLoad::Part &q : L.parts)
                if (q.name == name) {
                    q.heating += heat, q.cooling += cool;
                    return;
                }
            L.parts.push_back({name, heat, cool});
        };
        add(QObject::tr("Air leakage"), 1.08 * leak * dtH, 1.08 * leak * dtC);
        add(QObject::tr("Fresh air"), 1.08 * vent * dtH, 1.08 * vent * dtC);
        L.coolingLatent += 0.68 * (leak + vent) * d.grains;
        // People: in the living spaces at the cooling peak.
        const Room *r = p.room(L.room);
        const double peopleShare = livingArea > 0 ? (r && livingSpace(*r) ? L.area / livingArea : 0) : L.area / conditionedArea;
        if (peopleShare > 0) {
            add(QObject::tr("People"), 0, 230 * people * peopleShare);
            L.coolingLatent += 200 * people * peopleShare;
        }
        for (const RoomLoad::Part &q : L.parts)
            L.heating += q.heating, L.coolingSensible += q.cooling;
        // Ducts: in the attic over the top floor of a house without a basement.
        const bool topFloor = !p.levels().empty() && p.levels().back().id == L.level;
        if (topFloor && f.kind != FoundationKind::Basement) {
            const double h = L.heating * 0.10, cs = L.coolingSensible * 0.15;
            L.parts.push_back({QObject::tr("Ducts in the attic"), h, cs});
            L.heating += h, L.coolingSensible += cs;
        }
        rep.heating += L.heating;
        rep.coolingSensible += L.coolingSensible;
        rep.coolingLatent += L.coolingLatent;
    }

    // Equipment: the next half ton up (Manual S), heat output rounded up.
    rep.coolingTons = std::max(1.5, std::ceil(rep.cooling() / 12000.0 * 2 - 1e-9) / 2);
    rep.heatingBtu = int(std::ceil(rep.heating / 1000.0 - 1e-9)) * 1000;
    const double cfmPerTon = d.grains <= 0 ? 450 : d.grains >= 40 ? 350 : 400;
    rep.blowerCfm = rep.coolingTons * cfmPerTon;

    // Each room's air: the larger of its heating and cooling shares.
    double sum = 0;
    for (Work &w : work) {
        RoomLoad &L = w.load;
        const double hs = rep.heating > 0 ? L.heating / rep.heating : 0, cs = rep.coolingSensible > 0 ? L.coolingSensible / rep.coolingSensible : 0;
        L.cfm = rep.blowerCfm * std::max(hs, cs);
        sum += L.cfm;
    }
    for (Work &w : work) {
        RoomLoad &L = w.load;
        if (sum > 0)
            L.cfm *= rep.blowerCfm / sum;
        L.registers = L.cfm < 15 ? 0 : std::max(1, int(std::ceil(L.cfm / 130.0 - 1e-9)));
        const double each = L.registers ? L.cfm / L.registers : 0;
        L.registerSize = each <= 70 ? QStringLiteral("4x10") : each <= 110 ? QStringLiteral("4x12") : QStringLiteral("6x12");
        L.branch = each <= 70 ? QStringLiteral("6\"") : each <= 110 ? QStringLiteral("7\"") : QStringLiteral("8\"");
        rep.rooms.push_back(L);
    }
    rep.notes << QObject::tr("Design %1°F winter, %2°F summer outdoors (%3); 70°F heating and 75°F cooling inside")
                     .arg(d.heatingOutdoor)
                     .arg(d.coolingOutdoor)
                     .arg(d.fromZone ? QObject::tr("typical for climate zone %1").arg(d.zoneText) : QObject::tr("set by hand"))
              << QObject::tr("Envelope from the energy settings: walls U-%1, ceiling R-%2, windows U-%3 SHGC %4, %5 ACH50")
                     .arg(wallU, 0, 'f', 3)
                     .arg(e.ceilingR)
                     .arg(e.windowU, 0, 'f', 2)
                     .arg(e.windowSHGC, 0, 'f', 2)
                     .arg(e.ach50)
              << QObject::tr("%1 people, %2 cfm fresh air (ASHRAE 62.2), %3 cfm air leakage")
                     .arg(people)
                     .arg(std::round(ventCfm))
                     .arg(std::round(rep.infiltrationCfm))
              << QObject::tr("An estimate in the manner of ACCA Manual J; the HVAC contractor's Manual J, S and D govern");
    return rep;
}
} // namespace

QString loadReportHtml(const Project &p, const LoadReport &r)
{
    QString h;
    h += QStringLiteral("<html><body style='font-family: sans-serif'><h2>%1</h2>").arg(QObject::tr("Heating and cooling loads"));
    h += QStringLiteral("<p>%1</p>").arg(p.info.projectName.isEmpty() ? p.planSet.projectName.toHtmlEscaped() : p.info.projectName.toHtmlEscaped());
    h += QStringLiteral("<p><b>%1</b><br>%2<br>%3</p>")
             .arg(QObject::tr("Heating %1 BTU/h &nbsp; Cooling %2 BTU/h (%3 sensible, %4 latent)")
                      .arg(thousands(r.heating), thousands(r.cooling()), thousands(r.coolingSensible), thousands(r.coolingLatent)),
                  QObject::tr("Equipment: %1 ton cooling, %2 BTU/h heating output, %3 cfm blower")
                      .arg(r.coolingTons, 0, 'g', 2)
                      .arg(thousands(r.heatingBtu))
                      .arg(std::round(r.blowerCfm)),
                  r.notes.value(0).toHtmlEscaped());
    h += QStringLiteral("<table border='1' cellspacing='0' cellpadding='4'><tr><th>%1</th><th>%2</th><th>%3</th><th>%4</th><th>%5</th><th>%6</th><th>%7</th></tr>")
             .arg(QObject::tr("Room"), QObject::tr("Sq ft"), QObject::tr("Heating BTU/h"), QObject::tr("Cooling sensible"),
                  QObject::tr("Cooling latent"), QObject::tr("Supply cfm"), QObject::tr("Registers"));
    for (const RoomLoad &l : r.rooms) {
        const Level *lvl = p.level(l.level);
        h += QStringLiteral("<tr><td>%1</td><td align='right'>%2</td><td align='right'>%3</td><td align='right'>%4</td><td align='right'>%5</td>"
                            "<td align='right'>%6</td><td>%7</td></tr>")
                 .arg((lvl && p.levels().size() > 1 ? lvl->name + QStringLiteral(": ") : QString()) + l.name.toHtmlEscaped())
                 .arg(std::round(l.area))
                 .arg(thousands(l.heating), thousands(l.coolingSensible), thousands(l.coolingLatent))
                 .arg(std::round(l.cfm))
                 .arg(l.registers ? QStringLiteral("%1 × %2, %3 flex").arg(l.registers).arg(l.registerSize, l.branch) : QStringLiteral("none"));
    }
    h += QStringLiteral("</table><ul>");
    for (const QString &n : r.notes)
        h += QStringLiteral("<li>%1</li>").arg(n.toHtmlEscaped());
    h += QStringLiteral("</ul></body></html>");
    return h;
}

QString loadReportCsv(const LoadReport &r)
{
    QString c = QStringLiteral("Room,Sq ft,Heating BTU/h,Cooling sensible BTU/h,Cooling latent BTU/h,Supply cfm,Registers,Register size\n");
    for (const RoomLoad &l : r.rooms) {
        QString name = l.name;
        name.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        c += QStringLiteral("\"%1\",%2,%3,%4,%5,%6,%7,%8\n")
                 .arg(name)
                 .arg(std::round(l.area))
                 .arg(std::round(l.heating))
                 .arg(std::round(l.coolingSensible))
                 .arg(std::round(l.coolingLatent))
                 .arg(std::round(l.cfm))
                 .arg(l.registers)
                 .arg(l.registerSize);
    }
    c += QStringLiteral("Total,,%1,%2,%3,%4,,\n")
             .arg(std::round(r.heating))
             .arg(std::round(r.coolingSensible))
             .arg(std::round(r.coolingLatent))
             .arg(std::round(r.blowerCfm));
    return c;
}

} // namespace hewn
