#include "schedule.h"
#include "landscape.h"

#include "cabinets.h"
#include "ceiling.h"
#include "finishes.h"
#include "fixtures.h"
#include "framing.h"
#include "units.h"

#include <QObject>
#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

namespace hewn {

namespace {

const Room *roomAt(const Project &p, Id level, Vec2 at)
{
    for (const Room &r : p.rooms())
        if (r.level == level && containsPoint(r.boundary, at))
            return &r;
    return nullptr;
}

std::vector<ScheduleEntry> schedule(const Project &p, OpeningKind kind)
{
    // Group by everything that makes a different product to order.
    std::map<QString, ScheduleEntry> groups;
    std::vector<QString> order;
    for (const Level &level : p.levels()) {
        for (const Opening &o : p.openings()) {
            if (o.kind != kind || o.phase == Phase::Demolish || (o.kind == OpeningKind::Door && isDoorless(o.doorStyle)))
                continue;  // cased openings, pass-throughs and niches aren't ordered: see the materials list
            const Wall *w = p.wall(o.wallId);
            if (!w || w->level != level.id || w->phase == Phase::Demolish)
                continue;
            const bool exterior = w->kind == WallKind::Exterior;
            const QString type = kind == OpeningKind::Door ? doorStyleName(o.doorStyle) + QStringLiteral(" door")
                                                           : windowStyleName(o.windowStyle) + QStringLiteral(" window");
            const QString header = headerFor(p, o);
            const QString key = QStringLiteral("%1|%2|%3|%4|%5|%6|%7")
                                    .arg(type)
                                    .arg(std::lround(o.width))
                                    .arg(std::lround(o.height))
                                    .arg(kind == OpeningKind::Window ? std::lround(o.sill) : 0)
                                    .arg(exterior)
                                    .arg(header)
                                    .arg(o.phase == Phase::Existing);
            auto [it, fresh] = groups.try_emplace(key);
            ScheduleEntry &e = it->second;
            if (fresh) {
                order.push_back(key);
                e.kind = kind;
                e.type = type[0].toUpper() + type.mid(1);
                e.width = o.width;
                e.height = o.height;
                e.sill = o.sill;
                e.exterior = exterior;
                e.header = header;
                if (o.phase == Phase::Existing)
                    e.notes = QStringLiteral("Existing, stays");
            }
            ++e.count;
            e.openings.push_back(o.id);
            // The rooms on each side.
            const Vec2 dir = (w->end - w->start).normalized();
            const Vec2 n = dir.perpendicular();
            const Vec2 c = w->start + dir * o.offset;
            QStringList sides;
            std::vector<const Room *> sideRooms;
            for (double s : {1.0, -1.0})
                if (const Room *r = roomAt(p, level.id, c + n * (s * (w->thickness / 2 + units::inches(12))))) {
                    sides << r->name;
                    sideRooms.push_back(r);
                }
            QString where = sides.isEmpty() ? QStringLiteral("Outside") : sides.join(QStringLiteral(" / "));
            if (exterior && sides.size() == 1)
                where = sides.front();
            if (p.levels().size() > 1)
                where = level.name + QStringLiteral(": ") + where;
            if (!e.locations.contains(where))
                e.locations << where;
            // Notes contractors and inspectors look for.
            QStringList notes;
            if (!e.notes.isEmpty())
                notes << e.notes;
            bool garage = false, wet = false, sleeping = false;
            for (const Room *r : sideRooms) {
                const RoomType t = roomTypeOf(*r);
                garage |= t == RoomType::Garage;
                wet |= t == RoomType::Bathroom;
                sleeping |= t == RoomType::Bedroom;
            }
            if (kind == OpeningKind::Door) {
                if (garage && sides.size() == 2)
                    notes << QStringLiteral("House to garage: solid core or 20 min fire-rated, self-closing");
                else if (exterior && o.doorStyle == DoorStyle::Garage)
                    notes << QStringLiteral("Insulated overhead door with opener");
                else if (exterior)
                    notes << QStringLiteral("Exterior, insulated, weatherstripped, keyed lock");
                if (doorHasGlass(o) && o.doorStyle != DoorStyle::Garage)
                    notes << QStringLiteral("Tempered glass");
                if (isBarnDoor(o.doorStyle))
                    notes << QStringLiteral("Barn door track and hardware; blocking in the wall above for the track");
                if (o.doorStyle == DoorStyle::FoldingPatio)
                    notes << QStringLiteral("Folding panels stack to one side; level sill and header must not deflect");
            } else {
                if (o.sill < units::inches(18) || wet)
                    notes << QStringLiteral("Tempered glass");
                if (sleeping && exterior)
                    notes << QStringLiteral("Bedroom egress: 5.7 sq ft clear opening, sill 44\" max");
            }
            for (const QString &note : notes)
                if (!e.notes.contains(note))
                    e.notes = e.notes.isEmpty() ? note : e.notes + QStringLiteral("; ") + note;
        }
    }
    std::vector<ScheduleEntry> out;
    for (const QString &key : order)
        out.push_back(groups[key]);
    // Biggest first reads naturally on a schedule; marks follow that order.
    std::stable_sort(out.begin(), out.end(), [](const ScheduleEntry &a, const ScheduleEntry &b) {
        if (a.exterior != b.exterior)
            return a.exterior;
        return a.width * a.height > b.width * b.height + 1;
    });
    const QString prefix = kind == OpeningKind::Door ? QStringLiteral("D") : QStringLiteral("W");
    for (size_t i = 0; i < out.size(); ++i)
        out[i].mark = prefix + QString::number(i + 1);
    return out;
}

QString size(double w, double h)
{
    return units::formatLength(w) + QStringLiteral(" x ") + units::formatLength(h);
}

QString escape(QString s) { return s.toHtmlEscaped(); }

QString csvField(QString s)
{
    if (s.contains(QLatin1Char(',')) || s.contains(QLatin1Char('"')))
        s = QLatin1Char('"') + s.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"');
    return s;
}

} // namespace

std::vector<ScheduleEntry> doorSchedule(const Project &p) { return schedule(p, OpeningKind::Door); }
std::vector<ScheduleEntry> windowSchedule(const Project &p) { return schedule(p, OpeningKind::Window); }

QString scheduleMark(const Project &p, Id opening)
{
    const Opening *o = p.opening(opening);
    if (!o)
        return {};
    for (const ScheduleEntry &e : schedule(p, o->kind))
        if (std::find(e.openings.begin(), e.openings.end(), opening) != e.openings.end())
            return e.mark;
    return {};
}

std::vector<CabinetEntry> cabinetSchedule(const Project &p)
{
    std::map<QString, CabinetEntry> groups;
    std::vector<QString> order;
    for (const Fixture &f : p.fixtures()) {
        if (!isCabinet(f.kind) || f.phase == Phase::Demolish)
            continue;
        CabinetEntry e;
        e.code = cabinetCode(f);
        e.name = fixtureSpec(f.kind).name;
        e.width = f.width;
        e.depth = f.depth;
        e.height = f.height;
        e.doors = cabinetStyleName(f.cabinetStyle);
        if (hasCountertop(f.kind)) {
            e.top = counterName(f.counter);
            if (f.kind != FixtureKind::Island && f.backsplash == Backsplash::Short)
                e.top += QStringLiteral(", 4\" splash");
            else if (f.kind != FixtureKind::Island && f.backsplash == Backsplash::FullHeight)
                e.top += QStringLiteral(", tile backsplash");
        }
        QStringList notes;
        const CabinetSides sides = cabinetSides(p, f);
        if (sides.panel[0] && sides.panel[1])
            notes << QStringLiteral("End panels both sides");
        else if (sides.panel[0] || sides.panel[1])
            notes << QStringLiteral("End panel %1").arg(sides.panel[0] ? QStringLiteral("left") : QStringLiteral("right"));
        if (f.crown && takesCrown(f.kind))
            notes << QStringLiteral("crown");
        if (f.lightRail && isWallHung(f.kind))
            notes << QStringLiteral("light rail");
        if (f.phase == Phase::Existing)
            notes << QStringLiteral("existing");
        e.notes = notes.join(QStringLiteral(", "));
        if (!notes.isEmpty())
            e.notes[0] = e.notes[0].toUpper();
        const QString key = QStringLiteral("%1|%2|%3|%4|%5|%6").arg(e.code, e.doors, e.top, e.notes).arg(std::lround(f.depth)).arg(int(f.kind));
        auto it = groups.find(key);
        if (it == groups.end()) {
            it = groups.emplace(key, e).first;
            order.push_back(key);
        }
        ++it->second.count;
        if (const Room *r = roomAt(p, f.level, f.position)) {
            const QString name = r->name.isEmpty() ? QStringLiteral("Room") : r->name;
            if (!it->second.rooms.contains(name))
                it->second.rooms << name;
        }
    }
    std::vector<CabinetEntry> out;
    for (const QString &k : order)
        out.push_back(groups[k]);
    // Base, wall, then tall, each by code.
    auto rank = [](const CabinetEntry &e) {
        return e.code.startsWith(QLatin1Char('W')) ? 1 : (e.code.startsWith(QLatin1Char('P')) || e.code.startsWith(QStringLiteral("OV")) ||
                                                        e.code.startsWith(QStringLiteral("LC")) || e.code.startsWith(QStringLiteral("TF")))
                                                           ? 2 : e.code.startsWith(QLatin1Char('V')) ? 3 : 0;
    };
    std::stable_sort(out.begin(), out.end(), [&](const CabinetEntry &a, const CabinetEntry &b) {
        return rank(a) != rank(b) ? rank(a) < rank(b) : a.code < b.code;
    });
    return out;
}

QString schedulesCsv(const Project &p)
{
    QString out = QStringLiteral("Mark,Type,Width x height,Sill,Count,Where,Header,Notes\n");
    for (const auto &list : {doorSchedule(p), windowSchedule(p)})
        for (const ScheduleEntry &e : list) {
            QStringList f{e.mark, e.type, size(e.width, e.height),
                          e.kind == OpeningKind::Window ? units::formatLength(e.sill) : QString(),
                          QString::number(e.count), e.locations.join(QStringLiteral("; ")), e.header, e.notes};
            for (QString &field : f)
                field = csvField(field);
            out += f.join(QLatin1Char(',')) + QLatin1Char('\n');
        }
    const auto cabinets = cabinetSchedule(p);
    if (!cabinets.empty()) {
        out += QStringLiteral("\nCode,Cabinet,Width x depth x height,Doors,Top,Count,Where,Notes\n");
        for (const CabinetEntry &e : cabinets) {
            QStringList f{e.code, e.name, size(e.width, e.depth) + QStringLiteral(" x ") + units::formatLength(e.height), e.doors, e.top,
                          QString::number(e.count), e.rooms.join(QStringLiteral("; ")), e.notes};
            for (QString &field : f)
                field = csvField(field);
            out += f.join(QLatin1Char(',')) + QLatin1Char('\n');
        }
    }
    return out;
}

std::pair<double, double> roughOpening(const Opening &o, bool exterior)
{
    const double in = units::inches(1);
    if (o.kind == OpeningKind::Window)
        return {o.width + in / 2, o.height + in / 2};
    switch (o.doorStyle) {
    case DoorStyle::Hinged: return {o.width + (exterior ? 2.5 : 2) * in, o.height + 2.5 * in};
    case DoorStyle::Double: return {o.width + 3 * in, o.height + 2.5 * in};
    case DoorStyle::Pocket: return {2 * o.width + in, o.height + 4.5 * in};
    case DoorStyle::Bifold: return {o.width + in / 2, o.height + 1.5 * in};
    case DoorStyle::Sliding: return {o.width + in / 2, o.height + in / 2};
    case DoorStyle::Garage: return {o.width, o.height + 1.5 * in};
    case DoorStyle::Dutch: return {o.width + (exterior ? 2.5 : 2) * in, o.height + 2.5 * in};
    case DoorStyle::EntrySidelights: return {o.width + 2 * in, o.height + 2.5 * in};
    case DoorStyle::DoublePocket: return {2 * o.width + in, o.height + 4.5 * in};
    case DoorStyle::MultiSlide:
    case DoorStyle::FoldingPatio: return {o.width + in / 2, o.height + in / 2};
    // A barn door hangs on the wall face: the opening is a cased opening.
    case DoorStyle::Barn:
    case DoorStyle::DoubleBarn: return {o.width + 2 * in, o.height + 2 * in};
    default: return {o.width + 2 * in, o.height + 2.5 * in};
    }
}

QString doorHanding(const Project &p, const Opening &o)
{
    if (o.kind != OpeningKind::Door || !isSwingDoor(o.doorStyle))
        return {};
    const Wall *w = p.wall(o.wallId);
    if (!w)
        return {};
    const Vec2 dir = (w->end - w->start).normalized();
    const Vec2 out = o.swingFlipped ? dir.perpendicular() * -1.0 : dir.perpendicular();  // the side it swings toward
    // Standing on the push side, facing the way it swings.
    const Vec2 right{out.y, -out.x};
    const Vec2 hingeDir = o.hingeAtEnd ? dir : dir * -1.0;  // from the middle toward the hinge
    const bool rh = dot(hingeDir, right) > 0;
    if (o.doorStyle == DoorStyle::Double)
        return rh ? QStringLiteral("RH active pair") : QStringLiteral("LH active pair");
    return rh ? QStringLiteral("RH") : QStringLiteral("LH");
}

std::vector<OrderLine> openingOrder(const Project &p)
{
    std::vector<OrderLine> out;
    for (const auto &list : {doorSchedule(p), windowSchedule(p)})
        for (const ScheduleEntry &e : list) {
            if (e.notes.startsWith(QStringLiteral("Existing")))
                continue;
            std::map<QString, size_t> split;  // supplier|handing|model -> line
            for (Id id : e.openings) {
                const Opening *o = p.opening(id);
                if (!o)
                    continue;
                QString supplier = o->supplier.trimmed();
                if (supplier.isEmpty())
                    supplier = (e.kind == OpeningKind::Door ? p.info.doorSupplier : p.info.windowSupplier).trimmed();
                if (supplier.isEmpty())
                    supplier = QStringLiteral("Unassigned");
                const QString hand = doorHanding(p, *o);
                const QString key = supplier + QLatin1Char('|') + hand + QLatin1Char('|') + o->model + QLatin1Char('|') + QString::number(o->grids);
                auto it = split.find(key);
                if (it == split.end()) {
                    OrderLine l;
                    l.supplier = supplier;
                    l.mark = e.mark;
                    l.kind = e.kind;
                    l.product = e.type;
                    l.model = o->model;
                    l.width = e.width;
                    l.height = e.height;
                    std::tie(l.roWidth, l.roHeight) = roughOpening(*o, e.exterior);
                    l.handing = hand;
                    l.exterior = e.exterior;
                    l.grids = o->grids;
                    l.locations = e.locations;
                    l.notes = e.notes;
                    out.push_back(l);
                    it = split.emplace(key, out.size() - 1).first;
                }
                ++out[it->second].count;
            }
        }
    std::stable_sort(out.begin(), out.end(), [](const OrderLine &a, const OrderLine &b) {
        if (a.supplier != b.supplier)
            return a.supplier == QLatin1String("Unassigned") ? false : b.supplier == QLatin1String("Unassigned") ? true : a.supplier < b.supplier;
        return a.kind != b.kind && a.kind == OpeningKind::Window;
    });
    return out;
}

QString openingOrderCsv(const Project &p)
{
    auto q = [](QString s) {
        s.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        return QLatin1Char('"') + s + QLatin1Char('"');
    };
    auto inches = [](double mm) { return QString::number(mm / 25.4, 'f', 2); };
    QString csv = QStringLiteral("Supplier,Mark,Qty,Product,Model,Unit width (in),Unit height (in),Rough opening width (in),Rough opening height (in),Handing,Exterior,Grilles,Where,Notes\n");
    for (const OrderLine &l : openingOrder(p))
        csv += QStringList{q(l.supplier), l.mark, QString::number(l.count), q(l.product), q(l.model), inches(l.width), inches(l.height),
                           inches(l.roWidth), inches(l.roHeight), l.handing, l.exterior ? QStringLiteral("Yes") : QStringLiteral("No"),
                           l.grids ? QStringLiteral("Yes") : QStringLiteral("No"), q(l.locations.join(QStringLiteral("; "))), q(l.notes)}
                   .join(QLatin1Char(',')) +
               QLatin1Char('\n');
    return csv;
}

std::vector<RoomFinishEntry> roomFinishSchedule(const Project &p)
{
    std::vector<RoomFinishEntry> out;
    std::vector<const Level *> levels;
    for (const Level &l : p.levels())
        levels.push_back(&l);
    std::sort(levels.begin(), levels.end(), [](const Level *a, const Level *b) { return a->elevation < b->elevation; });
    int floorNo = 1;
    for (const Level *l : levels) {
        std::vector<const Room *> rooms;
        for (const Room &r : p.rooms())
            if (r.level == l->id && r.boundary.size() >= 3)
                rooms.push_back(&r);
        // Front to back, left to right, as a reader walks the plan.
        std::sort(rooms.begin(), rooms.end(), [](const Room *a, const Room *b) {
            const Vec2 ca = centroid(a->boundary), cb = centroid(b->boundary);
            if (std::abs(ca.y - cb.y) > units::feet(6))
                return ca.y > cb.y;
            return ca.x < cb.x;
        });
        int n = 1;
        for (const Room *r : rooms) {
            RoomFinishEntry e;
            e.number = QString::number(floorNo * 100 + n++);
            e.name = r->name.isEmpty() ? QObject::tr("Room") : r->name;
            e.level = l->name;
            e.area = r->area();
            e.floor = r->phase == Phase::Existing ? QObject::tr("Existing") : floorFinishName(r->floor);
            const bool wet = r->floor == FloorFinish::Tile;
            e.base = r->phase == Phase::Existing ? QObject::tr("Existing") : wet ? QObject::tr("Tile cove base") : QObject::tr("Painted base");
            e.walls = r->phase == Phase::Existing ? QObject::tr("Existing") : QObject::tr("GWB, %1").arg(wallPaintName(r->wallColor));
            const CeilingShape c = roomCeiling(p, *r);
            e.ceiling = r->phase == Phase::Existing ? QObject::tr("Existing") : QObject::tr("GWB, %1").arg(ceilingKindName(r->ceiling).toLower());
            e.ceilingHeight = c.low > 0 ? c.low : (r->ceilingHeight > 0 ? r->ceilingHeight : p.defaults.wallHeight);
            e.notes = ceilingNote(p, *r);
            out.push_back(e);
        }
        ++floorNo;
    }
    return out;
}

std::vector<std::pair<QString, QString>> schedulePartNames()
{
    return {{QStringLiteral("doors"), QObject::tr("Door schedule")},
            {QStringLiteral("windows"), QObject::tr("Window schedule")},
            {QStringLiteral("rooms"), QObject::tr("Room finish schedule")},
            {QStringLiteral("cabinets"), QObject::tr("Cabinet schedule")},
            {QStringLiteral("countertops"), QObject::tr("Countertop schedule")},
            {QStringLiteral("order"), QObject::tr("Window and door order")},
            {QStringLiteral("revisions"), QObject::tr("Revision table")},
            {QStringLiteral("plants"), QObject::tr("Plant and landscape lighting schedule")}};
}

namespace {

const QString kTable = QStringLiteral("<table cellspacing='0' cellpadding='4' border='1' style='border-collapse: collapse' width='100%'>");
const QString kHead = QStringLiteral("<tr style='background: #e8e4dc'>");

QString openingTable(const QString &name, const std::vector<ScheduleEntry> &list)
{
    QString html = QStringLiteral("<h3>%1</h3>").arg(name);
    if (list.empty())
        return html + QStringLiteral("<p>None drawn.</p>");
    const bool windows = list.front().kind == OpeningKind::Window;
    html += kTable + kHead + QStringLiteral("<th>Mark</th><th>Type</th><th>Width x height</th>%1<th>Qty</th><th>Where</th><th>Header</th><th>Notes</th></tr>")
                                 .arg(windows ? QStringLiteral("<th>Sill</th>") : QString());
    int total = 0;
    for (const ScheduleEntry &e : list) {
        total += e.count;
        html += QStringLiteral("<tr><td><b>%1</b></td><td>%2</td><td>%3</td>%4<td align='center'>%5</td><td>%6</td><td>%7</td><td>%8</td></tr>")
                    .arg(e.mark, escape(e.type), escape(size(e.width, e.height)),
                         windows ? QStringLiteral("<td>%1</td>").arg(escape(units::formatLength(e.sill))) : QString())
                    .arg(e.count)
                    .arg(escape(e.locations.join(QStringLiteral("; "))), escape(e.header), escape(e.notes));
    }
    return html + QStringLiteral("</table><p>%1 %2 in all. Sizes are the unit sizes drawn; confirm rough openings with the supplier.</p>").arg(total).arg(name.toLower());
}

QString cabinetTable(const Project &p)
{
    const auto cabinets = cabinetSchedule(p);
    QString html = QStringLiteral("<h3>Cabinets</h3>");
    if (cabinets.empty())
        return html + QStringLiteral("<p>None drawn.</p>");
    html += kTable + kHead + QStringLiteral("<th>Code</th><th>Cabinet</th><th>W x D x H</th><th>Doors</th><th>Top</th><th>Qty</th><th>Where</th><th>Notes</th></tr>");
    int total = 0;
    for (const CabinetEntry &e : cabinets) {
        total += e.count;
        html += QStringLiteral("<tr><td><b>%1</b></td><td>%2</td><td>%3</td><td>%4</td><td>%5</td><td align='center'>%6</td><td>%7</td><td>%8</td></tr>")
                    .arg(escape(e.code), escape(e.name),
                         escape(size(e.width, e.depth) + QStringLiteral(" x ") + units::formatLength(e.height)), escape(e.doors), escape(e.top))
                    .arg(e.count)
                    .arg(escape(e.rooms.join(QStringLiteral("; "))), escape(e.notes));
    }
    return html + QStringLiteral("</table><p>%1 cabinets and fillers in all. Codes follow the usual stock naming; check them against your cabinet line.</p>").arg(total);
}

QString countertopTable(const Project &p)
{
    const auto pieces = countertopTakeoff(p);
    QString html = QStringLiteral("<h3>Countertops</h3>");
    if (pieces.empty())
        return html + QStringLiteral("<p>None drawn.</p>");
    html += kTable + kHead + QStringLiteral("<th>Top</th><th>Room</th><th>Material</th><th>Edge</th><th>Area</th><th>Finished edge</th><th>4\" splash</th><th>Sink cutouts</th><th>Seats</th></tr>");
    int n = 1;
    double total = 0;
    for (const CountertopPiece &c : pieces) {
        const double sf = c.area / (304.8 * 304.8);
        total += sf;
        html += QStringLiteral("<tr><td><b>%1%2</b></td><td>%3</td><td>%4</td><td>%5</td><td align='right'>%6 sf</td><td align='right'>%7 lf</td><td align='right'>%8</td><td align='center'>%9</td><td align='center'>%10</td></tr>")
                    .arg(c.vanity ? QStringLiteral("V") : QStringLiteral("CT"))
                    .arg(n++)
                    .arg(escape(c.room), escape(counterName(c.material)), escape(counterEdgeName(c.edge)))
                    .arg(sf, 0, 'f', 1)
                    .arg(c.finishedEdge / 304.8, 0, 'f', 1)
                    .arg(c.splashLength > 0 ? QStringLiteral("%1 lf").arg(c.splashLength / 304.8, 0, 'f', 1) : QStringLiteral("-"))
                    .arg(c.sinkCutouts)
                    .arg(c.seats ? QString::number(c.seats) : QStringLiteral("-"));
    }
    return html + QStringLiteral("</table><p>%1 sq ft of tops in all. Fabricator to template on site after the cabinets are set.</p>").arg(total, 0, 'f', 1);
}

QString orderTable(const Project &p)
{
    const auto lines = openingOrder(p);
    QString html = QStringLiteral("<h3>Window and door order</h3>");
    if (lines.empty())
        return html + QStringLiteral("<p>None drawn.</p>");
    QString supplier;
    for (const OrderLine &l : lines) {
        if (l.supplier != supplier) {
            if (!supplier.isEmpty())
                html += QStringLiteral("</table>");
            supplier = l.supplier;
            html += QStringLiteral("<p><b>%1</b></p>").arg(escape(supplier)) + kTable + kHead +
                    QStringLiteral("<th>Mark</th><th>Qty</th><th>Product</th><th>Unit size</th><th>Rough opening</th><th>Hand</th><th>Where</th><th>Notes</th></tr>");
        }
        QString product = l.product;
        if (!l.model.isEmpty())
            product += QStringLiteral(", ") + l.model;
        if (l.grids)
            product += QStringLiteral(", grilles");
        html += QStringLiteral("<tr><td><b>%1</b></td><td align='center'>%2</td><td>%3</td><td>%4</td><td>%5</td><td>%6</td><td>%7</td><td>%8</td></tr>")
                    .arg(l.mark)
                    .arg(l.count)
                    .arg(escape(product), escape(size(l.width, l.height)), escape(size(l.roWidth, l.roHeight)), l.handing,
                         escape(l.locations.join(QStringLiteral("; "))), escape(l.notes));
    }
    return html + QStringLiteral("</table><p>Handing seen from the push side: hinges on the right = RH. Rough openings are typical; "
                                 "confirm with each manufacturer's installation guide.</p>");
}

QString plantTable(const Project &p)
{
    QString html = QStringLiteral("<h3>Plant schedule</h3>");
    const auto rows = plantSchedule(p);
    if (rows.empty())
        return html + QStringLiteral("<p>No planting yet. Terrain > Landscape places trees, shrubs and lights.</p>");
    html += kTable + kHead + QStringLiteral("<th>Key</th><th>Type</th><th>Plant or fixture</th><th>Size</th><th>Mature spread</th><th>Qty</th></tr>");
    for (const PlantRow &r : rows)
        html += QStringLiteral("<tr><td align='center'><b>%1</b></td><td>%2</td><td>%3</td><td>%4</td><td>%5</td><td align='right'>%6</td></tr>")
                    .arg(escape(r.key), landscapeKindName(r.kind), escape(r.name), escape(r.size),
                         r.spread > 0 ? units::formatLength(r.spread, p.unitSystem) : QString())
                    .arg(r.count);
    html += QStringLiteral("</table>");
    for (const QString &n : landscapeNotes(p))
        html += QStringLiteral("<p>%1</p>").arg(escape(n));
    return html;
}

QString revisionTable(const Project &p)
{
    QString html = QStringLiteral("<h3>Revisions</h3>");
    if (p.info.revisions.empty())
        return html + QStringLiteral("<p>None yet. Draw > Revisions > New revision adds one.</p>");
    html += kTable + kHead + QStringLiteral("<th>Rev</th><th>Date</th><th>Description</th></tr>");
    for (const Revision &r : p.info.revisions)
        html += QStringLiteral("<tr><td align='center'><b>%1</b></td><td>%2</td><td>%3</td></tr>").arg(escape(r.number), escape(r.date), escape(r.description));
    return html + QStringLiteral("</table>");
}

QString roomTable(const Project &p)
{
    const auto rooms = roomFinishSchedule(p);
    QString html = QStringLiteral("<h3>Room finishes</h3>");
    if (rooms.empty())
        return html + QStringLiteral("<p>No rooms drawn.</p>");
    html += kTable + kHead + QStringLiteral("<th>No.</th><th>Room</th><th>Area</th><th>Floor</th><th>Base</th><th>Walls</th><th>Ceiling</th><th>Clg ht</th><th>Notes</th></tr>");
    QString level;
    for (const RoomFinishEntry &e : rooms) {
        if (e.level != level && p.levels().size() > 1) {
            level = e.level;
            html += QStringLiteral("<tr><td colspan='9'><b>%1</b></td></tr>").arg(escape(level));
        }
        html += QStringLiteral("<tr><td><b>%1</b></td><td>%2</td><td align='right'>%3 sf</td><td>%4</td><td>%5</td><td>%6</td><td>%7</td><td>%8</td><td>%9</td></tr>")
                    .arg(e.number, escape(e.name))
                    .arg(std::lround(e.area / (304.8 * 304.8)))
                    .arg(escape(e.floor), escape(e.base), escape(e.walls), escape(e.ceiling), escape(units::formatLength(e.ceilingHeight)), escape(e.notes));
    }
    return html + QStringLiteral("</table><p>GWB: gypsum wallboard, level 4 finish unless noted. Paint names are the colours picked; confirm sheen with the owner.</p>");
}

} // namespace

QString scheduleHtml(const Project &p, const QString &part)
{
    QString body;
    if (part == QLatin1String("doors"))
        body = openingTable(QStringLiteral("Doors"), doorSchedule(p));
    else if (part == QLatin1String("windows"))
        body = openingTable(QStringLiteral("Windows"), windowSchedule(p));
    else if (part == QLatin1String("cabinets"))
        body = cabinetTable(p);
    else if (part == QLatin1String("rooms"))
        body = roomTable(p);
    else if (part == QLatin1String("countertops"))
        body = countertopTable(p);
    else if (part == QLatin1String("order"))
        body = orderTable(p);
    else if (part == QLatin1String("revisions"))
        body = revisionTable(p);
    else if (part == QLatin1String("plants"))
        body = plantTable(p);
    return QStringLiteral("<html><body style='font-family: sans-serif; font-size: 9pt'>") + body + QStringLiteral("</body></html>");
}

QString schedulesHtml(const Project &p, const QString &title)
{
    QString html = QStringLiteral("<html><body style='font-family: sans-serif; font-size: 9pt'>");
    html += QStringLiteral("<h2>%1: schedules</h2>").arg(escape(title));
    html += openingTable(QStringLiteral("Doors"), doorSchedule(p));
    html += openingTable(QStringLiteral("Windows"), windowSchedule(p));
    html += roomTable(p);
    if (!cabinetSchedule(p).empty()) {
        html += cabinetTable(p);
        html += countertopTable(p);
    }
    html += QStringLiteral("</body></html>");
    return html;
}

} // namespace hewn
