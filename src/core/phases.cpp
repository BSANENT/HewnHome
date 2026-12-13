#include "phases.h"

#include <algorithm>

namespace hewn {

namespace {

const QString kAllowances = QStringLiteral("Allowances (installed)");

bool has(const QString &item, const char *text) { return item.contains(QLatin1String(text), Qt::CaseInsensitive); }

QString csvField(QString s)
{
    if (s.contains(QLatin1Char(',')) || s.contains(QLatin1Char('"')) || s.contains(QLatin1Char('\n')))
        s = QLatin1Char('"') + s.replace(QLatin1String("\""), QLatin1String("\"\"")) + QLatin1Char('"');
    return s;
}

} // namespace

QString buildPhaseName(BuildPhase phase)
{
    switch (phase) {
    case BuildPhase::Foundation: return QStringLiteral("Foundation");
    case BuildPhase::Framing: return QStringLiteral("Framing");
    case BuildPhase::DryIn: return QStringLiteral("Dry-in");
    case BuildPhase::Finish: return QStringLiteral("Finish");
    }
    return {};
}

QString buildPhaseDescription(BuildPhase phase)
{
    switch (phase) {
    case BuildPhase::Foundation: return QStringLiteral("Permits, site work, footings, walls or slab, girders and piers");
    case BuildPhase::Framing: return QStringLiteral("Floor, wall and roof framing, trusses, wall and roof sheathing, stair stringers");
    case BuildPhase::DryIn:
        return QStringLiteral("Roofing, windows and exterior doors, house wrap, and the rough-in pipe, wire boxes and duct before the walls close");
    case BuildPhase::Finish:
        return QStringLiteral("Insulation, drywall and paint, siding, trim, flooring, cabinets, fixtures and devices, decks, flatwork and landscaping");
    }
    return {};
}

BuildPhase defaultBuildPhase(const MaterialLine &l)
{
    using P = BuildPhase;
    const QString &c = l.category;
    const QString &i = l.item;
    auto is = [&](const char *name) { return c == QLatin1String(name); };
    if (is("Allowances (installed)")) {
        if (has(i, "Foundation") || has(i, "Permit"))
            return P::Foundation;
        return P::DryIn;  // plumbing, heating and cooling, wiring rough-in
    }
    if (is("Demolition") || is("Site work"))
        return P::Foundation;
    if (is("Foundation"))
        return has(i, "joist") || has(i, "subfloor") || has(i, "rim board") ? P::Framing : P::Foundation;
    if (is("Framing") || is("Roof framing") || is("Covered porches"))
        return P::Framing;
    if (is("Sheathing and insulation")) {
        if (has(i, "insulation"))
            return P::Finish;
        return has(i, "wrap") ? P::DryIn : P::Framing;
    }
    if (is("Roofing")) {
        if (has(i, "insulation"))
            return P::Finish;
        return has(i, "sheathing") ? P::Framing : P::DryIn;
    }
    if (is("Stairs"))
        return has(i, "stringer") || has(i, "header and trimmer") ? P::Framing : P::Finish;
    if (is("Doors and windows")) {
        if (has(i, "window") || has(i, "patio") || has(i, "garage") || has(i, "entry") || has(i, "exterior"))
            return P::DryIn;
        if (i.startsWith(QLatin1String("Hinged door, 36")) || i.startsWith(QLatin1String("Double door")))
            return P::DryIn;  // the entry doors
        return P::Finish;
    }
    if (is("Plumbing"))
        return P::DryIn;
    if (is("Heating and cooling"))
        return has(i, "duct") || has(i, "boot") || has(i, "mastic") ? P::DryIn : P::Finish;
    if (is("Electrical"))
        return has(i, " box") ? P::DryIn : P::Finish;
    return P::Finish;
}

BuildPhase buildPhase(const MaterialLine &line, const CostSettings &s)
{
    if (auto it = s.phases.find(line.item); it != s.phases.end() && it->second >= 0 && it->second < kBuildPhaseCount)
        return BuildPhase(it->second);
    return defaultBuildPhase(line);
}

PhasedTakeoff phasedTakeoff(const CostEstimate &e, const CostSettings &s)
{
    PhasedTakeoff t;
    for (int k = 0; k < kBuildPhaseCount; ++k)
        t.phases.push_back({BuildPhase(k)});
    for (const CostLine &c : e.lines) {
        PhaseGroup &g = t.phases[size_t(buildPhase(c.line, s))];
        if (c.line.category == kAllowances)
            g.allowances += c.material;
        else {
            g.material += c.material;
            g.labor += c.labor;
        }
        g.lines.push_back(c);
    }
    // Markups the way the estimate adds them, phase by phase, so the draws add up to its total.
    for (PhaseGroup &g : t.phases) {
        const double tax = g.material * s.salesTax / 100.0;
        const double ohp = (g.material + g.labor + g.allowances) * s.overheadProfit / 100.0;
        const double sub = g.material + g.labor + g.allowances + tax + ohp;
        const double cont = sub * s.contingency / 100.0;
        g.markups = tax + ohp + cont;
        g.total = sub + cont;
        t.total += g.total;
    }
    for (PhaseGroup &g : t.phases)
        g.share = t.total > 0 ? g.total / t.total : 0.0;
    return t;
}

PhasedTakeoff phasedTakeoff(const Project &project) { return phasedTakeoff(estimateCost(project), project.costs); }

QString phasedTakeoffCsv(const PhasedTakeoff &t, bool prices)
{
    auto money = [](double v) { return QString::number(v, 'f', 2); };
    QString out = prices ? QStringLiteral("Phase,Category,Item,Quantity,Unit,Unit price,Material,Labor,Note\n")
                         : QStringLiteral("Phase,Category,Item,Quantity,Unit,Note\n");
    for (const PhaseGroup &g : t.phases)
        for (const CostLine &c : g.lines) {
            QStringList row{buildPhaseName(g.phase), csvField(c.line.category), csvField(c.line.item),
                            formatQuantity(c.line.quantity).remove(QLatin1Char(',')), csvField(c.line.unit)};
            if (prices)
                row << money(c.unitPrice) << money(c.material) << money(c.labor);
            row << csvField(c.line.note);
            out += row.join(QLatin1Char(',')) + QLatin1Char('\n');
        }
    if (prices) {
        out += QStringLiteral("\nDraw schedule\nPhase,Materials,Labor,Allowances,Tax markups and contingency,Draw,Share\n");
        for (const PhaseGroup &g : t.phases)
            out += QStringLiteral("%1,%2,%3,%4,%5,%6,%7%\n")
                       .arg(buildPhaseName(g.phase), money(g.material), money(g.labor), money(g.allowances), money(g.markups), money(g.total),
                            QString::number(g.share * 100, 'f', 1));
        out += QStringLiteral("Total,,,,,%1,100%\n").arg(money(t.total));
    }
    return out;
}

QString phasedTakeoffHtml(const PhasedTakeoff &t, const QString &title, bool prices)
{
    QString html = QStringLiteral("<html><body style='font-family: Helvetica, Arial, sans-serif'>");
    html += QStringLiteral("<h2>Takeoff by phase: %1</h2>").arg(title.toHtmlEscaped());
    if (prices) {
        html += QStringLiteral("<h3>Draw schedule</h3><table border='1' cellspacing='0' cellpadding='4' style='border-collapse: collapse'>"
                               "<tr style='background:#eee'><th>Phase</th><th>Materials</th><th>Labor</th><th>Allowances</th>"
                               "<th>Tax, overhead, profit, contingency</th><th>Draw</th><th>Share</th></tr>");
        double cumulative = 0;
        for (const PhaseGroup &g : t.phases) {
            cumulative += g.share;
            html += QStringLiteral("<tr><td><b>%1</b></td><td align='right'>%2</td><td align='right'>%3</td><td align='right'>%4</td>"
                                   "<td align='right'>%5</td><td align='right'><b>%6</b></td><td align='right'>%7% (%8% to date)</td></tr>")
                        .arg(buildPhaseName(g.phase), formatMoney(g.material), formatMoney(g.labor), formatMoney(g.allowances), formatMoney(g.markups),
                             formatMoney(g.total), QString::number(g.share * 100, 'f', 1), QString::number(cumulative * 100, 'f', 0));
        }
        html += QStringLiteral("<tr><td><b>Total</b></td><td colspan='4'></td><td align='right'><b>%1</b></td><td align='right'>100%</td></tr></table>")
                    .arg(formatMoney(t.total));
    }
    for (const PhaseGroup &g : t.phases) {
        html += QStringLiteral("<h3>%1</h3><p style='color:#555'>%2</p>").arg(buildPhaseName(g.phase), buildPhaseDescription(g.phase).toHtmlEscaped());
        if (g.lines.empty()) {
            html += QStringLiteral("<p>Nothing in this phase.</p>");
            continue;
        }
        html += QStringLiteral("<table border='1' cellspacing='0' cellpadding='3' style='border-collapse: collapse'><tr style='background:#eee'>"
                               "<th>Item</th><th>Qty</th><th>Unit</th>");
        if (prices)
            html += QStringLiteral("<th>Unit price</th><th>Material</th><th>Labor</th>");
        html += QStringLiteral("<th>Trade</th></tr>");
        for (const CostLine &c : g.lines) {
            html += QStringLiteral("<tr><td>%1</td><td align='right'>%2</td><td>%3</td>")
                        .arg(c.line.item.toHtmlEscaped(), formatQuantity(c.line.quantity), c.line.unit.toHtmlEscaped());
            if (prices)
                html += QStringLiteral("<td align='right'>%1</td><td align='right'>%2</td><td align='right'>%3</td>")
                            .arg(c.unitPrice > 0 ? formatMoney(c.unitPrice, true) : QStringLiteral("—"), formatMoney(c.material), formatMoney(c.labor));
            html += QStringLiteral("<td>%1</td></tr>").arg(c.line.category.toHtmlEscaped());
        }
        if (prices)
            html += QStringLiteral("<tr><td colspan='4'><b>%1 total, with markups</b></td><td colspan='3' align='right'><b>%2</b></td></tr>")
                        .arg(buildPhaseName(g.phase), formatMoney(g.total));
        html += QStringLiteral("</table>");
    }
    return html + QStringLiteral("</body></html>");
}

} // namespace hewn
