#include "changeorder.h"

#include "decks.h"
#include "fixtures.h"
#include "roof.h"
#include "serialization.h"
#include "stairs.h"

#include <QJsonDocument>
#include <QLocale>
#include <cmath>
#include <map>
#include <set>

namespace hewn {

namespace {

QString len(const Project &p, double mm) { return units::formatLength(mm, p.unitSystem); }

QString levelName(const Project &p, Id level)
{
    if (p.levels().size() < 2)
        return {};
    const Level *l = p.level(level);
    return l ? QStringLiteral(" on the %1").arg(l->name) : QString();
}

QString roomOf(const Project &p, Id level, Vec2 at)
{
    for (const Room &r : p.rooms())
        if (r.level == level && containsPoint(r.boundary, at) && !r.name.isEmpty())
            return QStringLiteral(" in the %1").arg(r.name);
    return {};
}

QString openingText(const Project &p, const Opening &o)
{
    const QString kind = o.kind == OpeningKind::Door ? doorStyleName(o.doorStyle).toLower() + QStringLiteral(" door")
                                                     : windowStyleName(o.windowStyle).toLower() + QStringLiteral(" window");
    QString where;
    if (const Wall *w = p.wall(o.wallId)) {
        const Vec2 dir = (w->end - w->start).normalized();
        const Vec2 c = w->start + dir * o.offset;
        where = roomOf(p, w->level, c + dir.perpendicular() * (w->thickness / 2 + 300));
        if (where.isEmpty())
            where = roomOf(p, w->level, c - dir.perpendicular() * (w->thickness / 2 + 300));
        where += levelName(p, w->level);
    }
    return QStringLiteral("a %1 x %2 %3%4").arg(len(p, o.width), len(p, o.height), kind, where);
}

template <class T, class DescribeA, class DescribeB, class Same>
void diffById(const std::vector<T> &before, const std::vector<T> &after, QStringList &out, DescribeA describeBefore, DescribeB describeAfter, Same same,
              const QString &changedWord)
{
    std::map<Id, const T *> old;
    for (const T &x : before)
        old[x.id] = &x;
    std::set<Id> seen;
    for (const T &x : after) {
        auto it = old.find(x.id);
        if (it == old.end()) {
            out << QStringLiteral("Added ") + describeAfter(x);
            continue;
        }
        seen.insert(x.id);
        if (!same(*it->second, x))
            out << changedWord.arg(describeBefore(*it->second), describeAfter(x));
    }
    for (const T &x : before)
        if (!seen.count(x.id))
            out << QStringLiteral("Removed ") + describeBefore(x);
}

} // namespace

ChangeOrder compareProjects(const Project &a, const Project &b)
{
    ChangeOrder co;
    QStringList &ch = co.changes;

    diffById(a.rooms(), b.rooms(), ch,
             [&](const Room &r) { return QStringLiteral("the %1 (%2 sq ft)%3").arg(r.name.isEmpty() ? QStringLiteral("room") : r.name).arg(std::round(r.area() / (304.8 * 304.8))).arg(levelName(a, r.level)); },
             [&](const Room &r) { return QStringLiteral("the %1 (%2 sq ft)%3").arg(r.name.isEmpty() ? QStringLiteral("room") : r.name).arg(std::round(r.area() / (304.8 * 304.8))).arg(levelName(b, r.level)); },
             [](const Room &x, const Room &y) {
                 return x.name == y.name && x.boundary == y.boundary && x.floor == y.floor && x.ceiling == y.ceiling && x.wallColor == y.wallColor &&
                        x.floorColor == y.floorColor;
             },
             QStringLiteral("Changed %1 to %2"));
    // Walls: only count them; the rooms and openings say what they mean.
    {
        std::set<Id> ids;
        for (const Wall &w : a.walls())
            ids.insert(w.id);
        int added = 0, removed = 0, moved = 0;
        double addedLen = 0, removedLen = 0;
        for (const Wall &w : b.walls()) {
            const Wall *old = a.wall(w.id);
            if (!old) {
                ++added;
                addedLen += w.length();
            } else if (old->start != w.start || old->end != w.end || old->thickness != w.thickness || old->height != w.height || old->kind != w.kind) {
                ++moved;
            }
        }
        for (const Wall &w : a.walls())
            if (!b.wall(w.id)) {
                ++removed;
                removedLen += w.length();
            }
        if (added)
            ch << QStringLiteral("Added %1 wall%2, %3 in all").arg(added).arg(added == 1 ? "" : "s").arg(len(b, addedLen));
        if (removed)
            ch << QStringLiteral("Took out %1 wall%2, %3 in all").arg(removed).arg(removed == 1 ? "" : "s").arg(len(a, removedLen));
        if (moved)
            ch << QStringLiteral("Moved or resized %1 wall%2").arg(moved).arg(moved == 1 ? "" : "s");
    }
    diffById(a.openings(), b.openings(), ch, [&](const Opening &o) { return openingText(a, o); }, [&](const Opening &o) { return openingText(b, o); },
             [](const Opening &x, const Opening &y) {
                 return x.wallId == y.wallId && std::abs(x.offset - y.offset) < 1 && x.width == y.width && x.height == y.height && x.sill == y.sill &&
                        x.doorStyle == y.doorStyle && x.windowStyle == y.windowStyle && x.kind == y.kind;
             },
             QStringLiteral("Changed %1 to %2"));
    diffById(a.fixtures(), b.fixtures(), ch,
             [&](const Fixture &f) { return QStringLiteral("a %1%2%3").arg(fixtureSpec(f.kind).name.toLower(), roomOf(a, f.level, f.position), levelName(a, f.level)); },
             [&](const Fixture &f) { return QStringLiteral("a %1%2%3").arg(fixtureSpec(f.kind).name.toLower(), roomOf(b, f.level, f.position), levelName(b, f.level)); },
             [](const Fixture &x, const Fixture &y) { return x.kind == y.kind && x.width == y.width && x.depth == y.depth && x.height == y.height; },
             QStringLiteral("Changed %1 to %2"));
    diffById(a.stairs(), b.stairs(), ch, [&](const Stair &s) { return QStringLiteral("a %1 stair%2").arg(shapeName(s.shape).toLower(), levelName(a, s.level)); },
             [&](const Stair &s) { return QStringLiteral("a %1 stair%2").arg(shapeName(s.shape).toLower(), levelName(b, s.level)); },
             [](const Stair &x, const Stair &y) { return x.shape == y.shape && x.width == y.width && x.start == y.start && x.direction == y.direction; },
             QStringLiteral("Changed %1 to %2"));
    diffById(a.decks(), b.decks(), ch,
             [&](const Deck &d) { return QStringLiteral("a %1 sq ft %2").arg(std::round(d.area() / (304.8 * 304.8))).arg(outdoorKindName(d.kind).toLower()); },
             [&](const Deck &d) { return QStringLiteral("a %1 sq ft %2").arg(std::round(d.area() / (304.8 * 304.8))).arg(outdoorKindName(d.kind).toLower()); },
             [](const Deck &x, const Deck &y) { return x.boundary == y.boundary && x.kind == y.kind && x.height == y.height; },
             QStringLiteral("Changed %1 to %2"));
    if (a.levels().size() != b.levels().size())
        ch << QStringLiteral("Floors: %1 to %2").arg(a.levels().size()).arg(b.levels().size());
    if (a.roof.enabled != b.roof.enabled || a.roof.style != b.roof.style || a.roof.pitch != b.roof.pitch ||
        a.roof.overhang != b.roof.overhang || a.roof.framing != b.roof.framing)
        ch << (b.roof.enabled ? QStringLiteral("Changed the roof to a %1/12 %2").arg(b.roof.pitch, 0, 'g', 3).arg(roofStyleName(b.roof.style).toLower())
                              : QStringLiteral("Took the roof off the plan"));
    if (a.exterior.siding != b.exterior.siding || a.exterior.roofing != b.exterior.roofing || a.exterior.sidingProduct != b.exterior.sidingProduct ||
        a.exterior.roofProduct != b.exterior.roofProduct)
        ch << QStringLiteral("Changed the siding or roofing");
    if (!(a.foundation == b.foundation))
        ch << QStringLiteral("Changed the foundation");

    // Price both the same way, with the current plan's prices and settings.
    Project priced = a;
    priced.costs = b.costs;
    const CostEstimate eb = estimateCost(priced), ea = estimateCost(b);
    struct Sum {
        QString unit;
        double before = 0, after = 0, mb = 0, ma = 0, lb = 0, la = 0;
        bool allowance = false;
    };
    std::map<std::pair<QString, QString>, Sum> sums;
    std::vector<std::pair<QString, QString>> order;
    auto take = [&](const CostEstimate &e, bool after) {
        for (const CostLine &c : e.lines) {
            const auto key = std::make_pair(c.line.category, c.line.item);
            auto [it, fresh] = sums.try_emplace(key);
            if (fresh)
                order.push_back(key);
            Sum &s = it->second;
            s.unit = c.line.unit;
            s.allowance = c.labor == 0 && c.line.category.startsWith(QLatin1String("Allowances"));
            (after ? s.after : s.before) += c.line.quantity;
            (after ? s.ma : s.mb) += c.material;
            (after ? s.la : s.lb) += c.labor;
        }
    };
    take(eb, false);
    take(ea, true);
    for (const auto &key : order) {
        const Sum &s = sums[key];
        if (std::abs(s.after - s.before) < 1e-6 && std::abs(s.ma - s.mb) < 0.005)
            continue;
        ChangeOrderLine l{key.first, key.second, s.unit, s.before, s.after, s.ma - s.mb, s.la - s.lb};
        if (s.allowance)
            co.allowances += l.material;
        else {
            co.material += l.material;
            co.labor += l.labor;
        }
        co.lines.push_back(l);
    }
    co.tax = co.material * b.costs.salesTax / 100.0;
    co.overheadProfit = (co.material + co.labor + co.allowances) * b.costs.overheadProfit / 100.0;
    co.total = co.material + co.labor + co.allowances + co.tax + co.overheadProfit;
    return co;
}

void setContractBaseline(Project &p, const QString &label, QDate date, double amount)
{
    Project copy = p;
    copy.contract.baseline = {};
    ContractBaseline &c = p.contract.baseline;
    const auto orders = c.changeOrders;
    c.json = QJsonDocument(toJson(copy)).toJson(QJsonDocument::Compact);
    c.label = label;
    c.date = date.toString(Qt::ISODate);
    c.amount = amount;
    c.changeOrders = orders;
}

bool contractBaseline(const Project &p, Project &out)
{
    if (p.contract.baseline.empty())
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(p.contract.baseline.json);
    return doc.isObject() && fromJson(doc.object(), out);
}

QString changeOrderHtml(const Project &p, const ChangeOrder &co, int number, const QString &description, QDate date)
{
    auto esc = [](const QString &s) { return s.toHtmlEscaped(); };
    const QLocale us(QLocale::English, QLocale::UnitedStates);
    const QString project = !p.info.projectName.isEmpty() ? p.info.projectName : p.planSet.projectName;
    const QString client = !p.info.owner.isEmpty() ? p.info.owner : p.planSet.client;
    QString h = QStringLiteral("<html><head><meta charset='utf-8'><style>body{font-family:sans-serif;font-size:10pt}"
                               "table{border-collapse:collapse;width:100%}td,th{border-bottom:1px solid #bbb;padding:3px 6px}"
                               "th{text-align:left;background:#f0ede6}.num{text-align:right}.total td{font-weight:bold;border-top:2px solid #333}"
                               ".sign td{border:none;padding-top:36px}</style></head><body>");
    h += QStringLiteral("<h2>Change order %1</h2><p>%2%3<br>%4</p>")
             .arg(number)
             .arg(esc(project), client.isEmpty() ? QString() : QStringLiteral(" for ") + esc(client), us.toString(date, QStringLiteral("MMMM d, yyyy")));
    if (!description.isEmpty())
        h += QStringLiteral("<p>%1</p>").arg(esc(description));
    if (!p.contract.baseline.empty())
        h += QStringLiteral("<p>Compared with %1 of %2.</p>").arg(esc(p.contract.baseline.label.isEmpty() ? QStringLiteral("the contract plan") : p.contract.baseline.label),
                                                                esc(p.contract.baseline.date));
    h += QStringLiteral("<h3>What changes</h3><ul>");
    for (const QString &c : co.changes)
        h += QStringLiteral("<li>%1</li>").arg(esc(c));
    h += QStringLiteral("</ul><h3>Cost</h3><table width='100%' cellspacing='0'><tr><th>Item</th><th class='num'>Was</th><th class='num'>Now</th><th>Unit</th>"
                        "<th class='num'>Material</th><th class='num'>Labor</th></tr>");
    for (const ChangeOrderLine &l : co.lines)
        h += QStringLiteral("<tr><td>%1</td><td class='num'>%2</td><td class='num'>%3</td><td>%4</td><td class='num'>%5</td><td class='num'>%6</td></tr>")
                 .arg(esc(l.item), formatQuantity(l.before), formatQuantity(l.after), esc(l.unit), formatMoney(l.material), formatMoney(l.labor));
    auto row = [&](const QString &what, double v, bool total = false) {
        h += QStringLiteral("<tr%1><td colspan='5'>%2</td><td class='num'>%3</td></tr>").arg(total ? QStringLiteral(" class='total'") : QString(), esc(what), formatMoney(v));
    };
    row(QStringLiteral("Materials"), co.material);
    row(QStringLiteral("Labor"), co.labor);
    if (co.allowances != 0)
        row(QStringLiteral("Allowances (installed)"), co.allowances);
    if (co.tax != 0)
        row(QStringLiteral("Sales tax"), co.tax);
    row(QStringLiteral("Overhead and profit"), co.overheadProfit);
    row(co.total >= 0 ? QStringLiteral("Added to the contract") : QStringLiteral("Credit to the client"), co.total, true);
    h += QStringLiteral("</table>");
    const ContractBaseline &c = p.contract.baseline;
    if (c.amount > 0) {
        double before = c.amount;
        for (const ChangeOrderRecord &r : c.changeOrders)
            if (r.number < number)
                before += r.amount;
        h += QStringLiteral("<p>Contract %1, with earlier change orders %2, with this one %3.</p>")
                 .arg(formatMoney(c.amount), formatMoney(before), formatMoney(before + co.total));
    }
    h += QStringLiteral("<table class='sign' width='100%'><tr><td>Client: ______________________________</td><td>Date: ____________</td></tr>"
                        "<tr><td>Builder: _____________________________</td><td>Date: ____________</td></tr></table></body></html>");
    return h;
}

QString changeOrderCsv(const ChangeOrder &co)
{
    auto field = [](QString s) {
        if (s.contains(QLatin1Char(',')) || s.contains(QLatin1Char('"')))
            s = QLatin1Char('"') + s.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"');
        return s;
    };
    QString out = QStringLiteral("Change\n");
    for (const QString &c : co.changes)
        out += field(c) + QLatin1Char('\n');
    out += QStringLiteral("\nCategory,Item,Was,Now,Unit,Material,Labor\n");
    for (const ChangeOrderLine &l : co.lines)
        out += QStringLiteral("%1,%2,%3,%4,%5,%6,%7\n").arg(field(l.category), field(l.item), formatQuantity(l.before), formatQuantity(l.after), field(l.unit))
                   .arg(l.material, 0, 'f', 2).arg(l.labor, 0, 'f', 2);
    out += QStringLiteral("Total,,,,,%1,\n").arg(co.total, 0, 'f', 2);
    return out;
}

} // namespace hewn
