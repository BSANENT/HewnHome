#include "bid.h"

#include "finishes.h"
#include "roof.h"

#include <QLocale>
#include <algorithm>
#include <cmath>

namespace hewn {

namespace {

QString csvField(QString s)
{
    if (s.contains(QLatin1Char(',')) || s.contains(QLatin1Char('"')) || s.contains(QLatin1Char('\n')))
        s = QLatin1Char('"') + s.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"');
    return s;
}

QString foundationName(FoundationKind k)
{
    switch (k) {
    case FoundationKind::Slab: return QStringLiteral("a slab on grade");
    case FoundationKind::Crawlspace: return QStringLiteral("a crawlspace");
    case FoundationKind::StemWallSlab: return QStringLiteral("a slab inside a stem wall");
    case FoundationKind::Basement: return QStringLiteral("a full basement");
    }
    return {};
}

} // namespace

QString describeScope(const Project &p)
{
    int bedrooms = 0, fullBaths = 0, halfBaths = 0;
    bool garage = false;
    double heated = 0;
    for (const Room &r : p.rooms()) {
        switch (roomTypeOf(r)) {
        case RoomType::Bedroom: ++bedrooms; break;
        case RoomType::Bathroom: {
            bool tub = false;
            for (const Fixture &f : p.fixtures())
                if (f.level == r.level && containsPoint(r.boundary, f.position) &&
                    (f.kind == FixtureKind::Bathtub || f.kind == FixtureKind::Shower))
                    tub = true;
            ++(tub ? fullBaths : halfBaths);
            break;
        }
        case RoomType::Garage: garage = true; break;
        default: break;
        }
        const RoomType t = roomTypeOf(r);
        if (t != RoomType::Garage && t != RoomType::Porch)
            heated += r.area() / (304.8 * 304.8);
    }
    int floors = 0;
    for (const Level &l : p.levels())
        if (std::any_of(p.walls().begin(), p.walls().end(), [&](const Wall &w) { return w.level == l.id; }) && l.elevation >= 0)
            ++floors;
    const QLocale us(QLocale::English, QLocale::UnitedStates);
    QStringList parts;
    QString house = QStringLiteral("Build a %1 sq ft %2 house").arg(us.toString(std::round(heated), 'f', 0),
                                                                     floors >= 3 ? QStringLiteral("three-story") : floors == 2 ? QStringLiteral("two-story") : QStringLiteral("one-story"));
    QStringList rooms;
    if (bedrooms)
        rooms << QStringLiteral("%1 bedroom%2").arg(bedrooms).arg(bedrooms == 1 ? "" : "s");
    if (fullBaths || halfBaths) {
        const double baths = fullBaths + 0.5 * halfBaths;
        rooms << QStringLiteral("%1 bath%2").arg(baths, 0, 'g', 3).arg(baths == 1 ? "" : "s");
    }
    if (garage)
        rooms << QStringLiteral("an attached garage");
    if (!rooms.isEmpty())
        house += QStringLiteral(" with ") + (rooms.size() > 1 ? rooms.mid(0, rooms.size() - 1).join(QStringLiteral(", ")) + QStringLiteral(" and ") + rooms.last()
                                                              : rooms.front());
    parts << house + QStringLiteral(", as drawn on the plans.");
    QString shell = QStringLiteral("On %1, framed with %2 exterior walls").arg(foundationName(p.foundation.kind),
                                                                               p.defaults.exteriorWallThickness >= units::inches(6) ? QStringLiteral("2x6") : QStringLiteral("2x4"));
    if (p.roof.enabled)
        shell += QStringLiteral(", a %1/12 %2 roof of %3").arg(p.roof.pitch, 0, 'g', 3).arg(roofStyleName(p.roof.style).toLower(),
                                                                                           roofingName(p.exterior.roofing).toLower());
    shell += QStringLiteral(", and %1.").arg(sidingName(p.exterior.siding).toLower());
    parts << shell;
    int windows = 0, doors = 0;
    for (const Opening &o : p.openings())
        ++(o.kind == OpeningKind::Window ? windows : doors);
    parts << QStringLiteral("Includes %1 windows, %2 doors, cabinets and fixtures shown, insulation, drywall, paint, trim and "
                            "flooring, plumbing, electrical and heating and cooling, permits and cleanup.")
                 .arg(windows)
                 .arg(doors);
    return parts.join(QLatin1Char(' '));
}

QString defaultExclusions()
{
    return QStringLiteral("Land, survey and engineering fees; utility connection and impact fees; well and septic; "
                          "rock removal or poor soil; landscaping, fencing and irrigation; appliances and furniture "
                          "unless listed; window coverings; work not shown on the plans.");
}

QString defaultTerms(int validDays)
{
    return QStringLiteral("This price holds for %1 days. Changes after signing are priced as written change orders before the "
                          "work is done. Allowances are reconciled against actual cost. Payments are due within 7 days of "
                          "each stage. Work is warranted for one year from completion.")
        .arg(validDays);
}

BidPackage bidPackage(const Project &p, QDate date)
{
    BidPackage b;
    const BidSettings &s = p.contract.bid;
    b.estimate = estimateCost(p);
    b.price = b.estimate.total;
    b.date = date;
    b.validUntil = date.addDays(s.validDays);
    const double base = b.estimate.material + b.estimate.labor + b.estimate.allowances;
    const double factor = base > 0 ? b.estimate.total / base : 1.0;
    for (const CostCategory &c : b.estimate.categories) {
        BidTrade t;
        t.name = c.name;
        t.material = c.material;
        t.labor = c.labor;
        t.hours = s.laborRate > 0 ? c.labor / s.laborRate : 0;
        t.price = (c.material + c.labor) * factor;
        b.laborHours += t.hours;
        b.trades.push_back(t);
    }
    const std::vector<PaymentDraw> draws = s.draws.empty() ? defaultDraws() : s.draws;
    double total = 0;
    for (const PaymentDraw &d : draws)
        total += d.percent;
    for (const PaymentDraw &d : draws) {
        const double share = total > 0 ? d.percent / total : 0;
        b.payments.push_back({d.name, share * 100, b.price * share});
    }
    b.scope = s.scope.isEmpty() ? describeScope(p) : s.scope;
    b.exclusions = s.exclusions.isEmpty() ? defaultExclusions() : s.exclusions;
    b.terms = s.terms.isEmpty() ? defaultTerms(s.validDays) : s.terms;
    return b;
}

QString proposalHtml(const Project &p, const BidPackage &b)
{
    auto esc = [](const QString &s) { return s.toHtmlEscaped(); };
    const QLocale us(QLocale::English, QLocale::UnitedStates);
    const QString builder = !p.info.builder.isEmpty() ? p.info.builder : p.planSet.company;
    const QString client = !p.info.owner.isEmpty() ? p.info.owner : p.planSet.client;
    const QString project = !p.info.projectName.isEmpty() ? p.info.projectName : p.planSet.projectName;
    const QString address = !p.info.address.isEmpty() ? p.info.address + (p.info.cityStateZip.isEmpty() ? QString() : QStringLiteral(", ") + p.info.cityStateZip)
                                                      : p.planSet.address;
    QString h = QStringLiteral("<html><head><meta charset='utf-8'><style>body{font-family:sans-serif;font-size:10pt}"
                               "h1{font-size:18pt;margin-bottom:0}table{border-collapse:collapse;width:100%}"
                               "td,th{border-bottom:1px solid #bbb;padding:4px 6px}th{text-align:left;background:#f0ede6}"
                               ".num{text-align:right}.total td{font-weight:bold;border-top:2px solid #333}"
                               ".sign td{border:none;padding-top:36px}</style></head><body>");
    h += QStringLiteral("<h1>Proposal</h1><p>%1</p>").arg(esc(builder.isEmpty() ? QStringLiteral("Builder") : builder));
    h += QStringLiteral("<table width='100%' cellspacing='0'><tr><td><b>For</b><br>%1</td><td><b>Project</b><br>%2<br>%3</td><td><b>Date</b><br>%4<br>"
                        "<b>Good until</b><br>%5</td></tr></table>")
             .arg(esc(client.isEmpty() ? QStringLiteral("Client") : client), esc(project), esc(address),
                  us.toString(b.date, QStringLiteral("MMMM d, yyyy")), us.toString(b.validUntil, QStringLiteral("MMMM d, yyyy")));
    h += QStringLiteral("<h3>Scope of work</h3><p>%1</p>").arg(esc(b.scope));
    h += QStringLiteral("<h3>Price by trade</h3><table width='100%' cellspacing='0'><tr><th>Trade</th><th class='num'>Labor hours</th><th class='num'>Price</th></tr>");
    for (const BidTrade &t : b.trades)
        h += QStringLiteral("<tr><td>%1</td><td class='num'>%2</td><td class='num'>%3</td></tr>")
                 .arg(esc(t.name), t.hours > 0 ? us.toString(std::round(t.hours), 'f', 0) : QStringLiteral("installed"), formatMoney(t.price));
    h += QStringLiteral("<tr class='total'><td>Total</td><td class='num'>%1</td><td class='num'>%2</td></tr></table>")
             .arg(us.toString(std::round(b.laborHours), 'f', 0), formatMoney(b.price));
    h += QStringLiteral("<p>Includes overhead and profit, sales tax on materials and a %1% contingency. %2 sq ft, %3 a square foot.</p>")
             .arg(p.costs.contingency, 0, 'g', 3)
             .arg(us.toString(std::round(b.estimate.floorArea / (304.8 * 304.8)), 'f', 0), formatMoney(b.estimate.perSquareFoot()));
    h += QStringLiteral("<h3>Payments</h3><table width='100%' cellspacing='0'><tr><th>When</th><th class='num'>Share</th><th class='num'>Amount</th></tr>");
    for (const BidPayment &pay : b.payments)
        h += QStringLiteral("<tr><td>%1</td><td class='num'>%2%</td><td class='num'>%3</td></tr>").arg(esc(pay.name)).arg(pay.percent, 0, 'g', 3).arg(formatMoney(pay.amount));
    h += QStringLiteral("</table><h3>Not included</h3><p>%1</p><h3>Terms</h3><p>%2</p>").arg(esc(b.exclusions), esc(b.terms));
    h += QStringLiteral("<table class='sign' width='100%'><tr><td>Accepted: ______________________________</td><td>Date: ____________</td></tr>"
                        "<tr><td>Builder: _______________________________</td><td>Date: ____________</td></tr></table></body></html>");
    return h;
}

QString bidCsv(const BidPackage &b)
{
    const double base = b.estimate.material + b.estimate.labor + b.estimate.allowances;
    const double factor = base > 0 ? b.price / base : 1.0;
    QString out = QStringLiteral("Trade,Item,Quantity,Unit,Unit price,Material,Labor,Price\n");
    for (const CostLine &c : b.estimate.lines)
        out += QStringLiteral("%1,%2,%3,%4,%5,%6,%7,%8\n")
                   .arg(csvField(c.line.category), csvField(c.line.item), formatQuantity(c.line.quantity), csvField(c.line.unit))
                   .arg(c.unitPrice, 0, 'f', 2)
                   .arg(c.material, 0, 'f', 2)
                   .arg(c.labor, 0, 'f', 2)
                   .arg((c.material + c.labor) * factor, 0, 'f', 2);
    out += QStringLiteral("\nTrade,Labor hours,Material,Labor,Price\n");
    for (const BidTrade &t : b.trades)
        out += QStringLiteral("%1,%2,%3,%4,%5\n").arg(csvField(t.name)).arg(t.hours, 0, 'f', 1).arg(t.material, 0, 'f', 2).arg(t.labor, 0, 'f', 2).arg(t.price, 0, 'f', 2);
    out += QStringLiteral("Total,%1,,,%2\n").arg(b.laborHours, 0, 'f', 1).arg(b.price, 0, 'f', 2);
    return out;
}

} // namespace hewn
