#include "schedule.h"

#include "finishes.h"
#include "framing.h"
#include "units.h"

#include <algorithm>
#include <cmath>
#include <map>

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
            if (o.kind != kind || o.phase == Phase::Demolish)
                continue;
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
            for (double s : {1.0, -1.0})
                if (const Room *r = roomAt(p, level.id, c + n * (s * (w->thickness / 2 + units::inches(12)))))
                    sides << r->name;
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
            for (const QString &name : sides) {
                RoomType t = roomTypeFromName(name);
                for (const Room &r : p.rooms())
                    if (r.name == name && r.level == level.id)
                        t = roomTypeOf(r);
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
                if (o.doorStyle == DoorStyle::Sliding && exterior)
                    notes << QStringLiteral("Tempered glass");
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
    return out;
}

QString schedulesHtml(const Project &p, const QString &title)
{
    QString html = QStringLiteral("<html><body style='font-family: sans-serif; font-size: 9pt'>");
    html += QStringLiteral("<h2>%1: door and window schedules</h2>").arg(escape(title));
    for (const auto &[name, list] : {std::pair{QStringLiteral("Doors"), doorSchedule(p)},
                                     std::pair{QStringLiteral("Windows"), windowSchedule(p)}}) {
        html += QStringLiteral("<h3>%1</h3>").arg(name);
        if (list.empty()) {
            html += QStringLiteral("<p>None drawn.</p>");
            continue;
        }
        const bool windows = list.front().kind == OpeningKind::Window;
        html += QStringLiteral("<table cellspacing='0' cellpadding='4' border='1' style='border-collapse: collapse' width='100%'>"
                               "<tr style='background: #e8e4dc'><th>Mark</th><th>Type</th><th>Width x height</th>%1"
                               "<th>Qty</th><th>Where</th><th>Header</th><th>Notes</th></tr>")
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
        html += QStringLiteral("</table><p>%1 %2 in all. Sizes are the unit sizes drawn; confirm rough openings with the supplier.</p>")
                    .arg(total)
                    .arg(name.toLower());
    }
    html += QStringLiteral("</body></html>");
    return html;
}

} // namespace hewn
