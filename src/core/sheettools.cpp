#include "sheettools.h"

#include "geometry.h"
#include "layout.h"
#include "library.h"
#include "units.h"

#include <QJsonArray>
#include <QObject>
#include <QRegularExpression>
#include <algorithm>
#include <set>

namespace hewn {

// ------------------------------------------------------------ PDF names

QString jobNameForFiles(const Project &p, const QString &fallback)
{
    for (const QString &name : {p.planSet.projectName, p.info.projectName})
        if (!name.trimmed().isEmpty())
            return name.trimmed();
    const QString owner = p.info.owner.trimmed().isEmpty() ? p.planSet.client.trimmed() : p.info.owner.trimmed();
    if (!owner.isEmpty()) {
        // "John and Mary Smith" -> "Smith Residence"
        const QString last = owner.section(QLatin1Char(','), 0, 0).split(QLatin1Char(' '), Qt::SkipEmptyParts).last();
        return QObject::tr("%1 Residence").arg(last);
    }
    return fallback.trimmed().isEmpty() ? QObject::tr("Untitled") : fallback.trimmed();
}

QString revisionLabel(const Project &p)
{
    QString rev = p.planSet.revision.trimmed();
    if (rev.isEmpty() && !p.info.revisions.empty())
        rev = p.info.revisions.back().number.trimmed();
    if (rev.isEmpty())
        return {};
    static const QRegularExpression already(QStringLiteral("^(rev|revision)\\b"), QRegularExpression::CaseInsensitiveOption);
    if (already.match(rev).hasMatch())
        return rev;
    return QObject::tr("Rev %1").arg(rev);
}

QString layoutSetName(const LayoutSettings &s)
{
    return s.name.trimmed().isEmpty() ? QObject::tr("Plan set") : s.name.trimmed();
}

QString planSetPdfName(const Project &p, const QString &fallback, const QString &setName, const QString &part)
{
    QStringList parts{jobNameForFiles(p, fallback), setName.trimmed().isEmpty() ? QObject::tr("Plan set") : setName.trimmed()};
    if (const QString rev = revisionLabel(p); !rev.isEmpty())
        parts << rev;
    if (!part.trimmed().isEmpty())
        parts << part.trimmed();
    QString name = parts.join(QStringLiteral(" - "));
    static const QRegularExpression bad(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]"));
    name.replace(bad, QStringLiteral(" "));
    name = name.simplified();
    while (name.endsWith(QLatin1Char('.')))
        name.chop(1);
    return name + QStringLiteral(".pdf");
}

// ------------------------------------------------------------ sheet ranges

namespace {
QString normalNumber(QString n) { return n.remove(QLatin1Char(' ')).toUpper(); }
}

bool parseSheetRange(const LayoutSettings &s, const QString &text, std::vector<int> *sheets, QString *error)
{
    const int count = int(s.sheets.size());
    // A sheet by its number (the first of that number), else by its place in the set.
    auto find = [&](const QString &token) -> int {
        const QString t = normalNumber(token);
        if (t.isEmpty())
            return -1;
        for (int i = 0; i < count; ++i)
            if (normalNumber(s.sheets[size_t(i)].number) == t)
                return i;
        bool ok = false;
        const int n = t.toInt(&ok);
        return ok && n >= 1 && n <= count ? n - 1 : -1;
    };
    std::vector<int> out;
    std::set<int> seen;
    auto add = [&](int i) {
        if (seen.insert(i).second)
            out.push_back(i);
    };
    const QStringList items = text.split(QRegularExpression(QStringLiteral("[,;]")), Qt::SkipEmptyParts);
    if (items.isEmpty()) {
        if (error)
            *error = QObject::tr("Type the sheets to print, like A-1, A-3 to A-5.");
        return false;
    }
    for (const QString &raw : items) {
        const QString item = raw.trimmed();
        int from = find(item), to = from;
        if (from < 0) {
            // A range: "A-1 to A-4", "A-1 - A-4", "2-4" (but "A-1" alone is a number).
            QStringList ends = item.split(QRegularExpression(QStringLiteral("\\s+(?:to|through|thru)\\s+|\\s*[–—]\\s*|\\s+-\\s+"),
                                                             QRegularExpression::CaseInsensitiveOption));
            if (ends.size() != 2) {
                static const QRegularExpression places(QStringLiteral("^(\\d+)\\s*-\\s*(\\d+)$"));
                if (const auto m = places.match(item); m.hasMatch())
                    ends = {m.captured(1), m.captured(2)};
            }
            if (ends.size() == 2)
                from = find(ends[0]), to = find(ends[1]);
            if (from < 0 || to < 0) {
                if (error)
                    *error = QObject::tr("There is no sheet %1 in this set.").arg(from < 0 && ends.size() == 2 ? ends[0].trimmed()
                                                                               : ends.size() == 2         ? ends[1].trimmed()
                                                                                                          : item);
                return false;
            }
        }
        for (int i = std::min(from, to); i <= std::max(from, to); ++i)
            add(i);
    }
    *sheets = out;
    return true;
}

QString sheetRangeLabel(const LayoutSettings &s, const std::vector<int> &sheets)
{
    if (sheets.empty())
        return {};
    auto name = [&](int i) {
        const QString n = s.sheets[size_t(i)].number.trimmed();
        return n.isEmpty() ? QObject::tr("sheet %1").arg(i + 1) : n;
    };
    if (sheets.size() == 1)
        return name(sheets.front());
    bool run = true;
    for (size_t i = 1; i < sheets.size(); ++i)
        run = run && sheets[i] == sheets[i - 1] + 1;
    if (run)
        return QObject::tr("%1 to %2").arg(name(sheets.front()), name(sheets.back()));
    return QObject::tr("%1 sheets").arg(sheets.size());
}

// ------------------------------------------------------------ favourite sheets

FavouriteSheet makeFavouriteSheet(const LayoutSettings &s, int sheet, const QString &name)
{
    FavouriteSheet f;
    f.name = name.trimmed();
    if (sheet >= 0 && sheet < int(s.sheets.size()))
        f.sheet = s.sheets[size_t(sheet)];
    f.sheet.autoKey.clear();
    const LayoutRect a = layoutDrawingArea(s);
    f.x = a.x, f.y = a.y, f.w = a.w, f.h = a.h;
    return f;
}

QJsonObject favouriteSheetToJson(const FavouriteSheet &f)
{
    return QJsonObject{{"name", f.name}, {"sheet", layoutSheetToJson(f.sheet)}, {"area", QJsonArray{f.x, f.y, f.w, f.h}}};
}

FavouriteSheet favouriteSheetFromJson(const QJsonObject &o)
{
    FavouriteSheet f;
    f.name = o["name"].toString();
    f.sheet = layoutSheetFromJson(o["sheet"].toObject());
    f.sheet.autoKey.clear();
    const QJsonArray a = o["area"].toArray();
    if (a.size() == 4)
        f.x = a[0].toDouble(), f.y = a[1].toDouble(), f.w = a[2].toDouble(), f.h = a[3].toDouble();
    return f;
}

LayoutSheet placeFavouriteSheet(const FavouriteSheet &f, const LayoutSettings &s, const Project &p)
{
    LayoutSheet sh = f.sheet;
    const LayoutRect b = layoutDrawingArea(s);
    const double kx = f.w > 0 ? b.w / f.w : 1, ky = f.h > 0 ? b.h / f.h : 1;
    for (LayoutView &v : sh.views) {
        if (f.w > 0 && f.h > 0) {
            v.x = b.x + (v.x - f.x) * kx, v.y = b.y + (v.y - f.y) * ky;
            v.w *= kx, v.h *= ky;
            v.panX *= kx, v.panY *= ky;
        }
        if (v.level && !p.level(v.level))
            v.level = 0;  // the first floor
    }
    return sh;
}

// ------------------------------------------------------------ template gallery

std::vector<BuiltInTemplate> builtInTemplates()
{
    std::vector<BuiltInTemplate> out;
    auto add = [&](const QString &name, const QString &description, auto fn) {
        BuiltInTemplate b;
        b.name = name;
        b.description = description;
        b.tmpl.name = name;
        fn(b.tmpl);
        out.push_back(b);
    };
    add(QObject::tr("Plan set strip"), QObject::tr("A strip across the bottom with drawn by, project, sheet, scale, date and the sheet number; no border"),
        [](LayoutTemplate &t) {
            t.style = TitleBlockStyle::PlanSet;
            t.border = BorderStyle::None;
            t.margin = 0.5;
            t.titleBlockSize = 1.0;
        });
    add(QObject::tr("Classic right strip"), QObject::tr("A single border with the title block down the right side"), [](LayoutTemplate &t) {
        t.style = TitleBlockStyle::Right;
        t.border = BorderStyle::Single;
        t.titleBlockSize = 2.75;
    });
    add(QObject::tr("Right strip with sheet index"), QObject::tr("A double border, the title block down the right and every sheet listed in it"),
        [](LayoutTemplate &t) {
            t.style = TitleBlockStyle::Right;
            t.border = BorderStyle::Double;
            t.titleBlockSize = 3.0;
            t.showSheetList = true;
            t.lineWeight = 1.25;
        });
    add(QObject::tr("Bottom strip"), QObject::tr("A single border with the title block across the bottom: more room for wide plans"),
        [](LayoutTemplate &t) {
            t.style = TitleBlockStyle::Bottom;
            t.border = BorderStyle::Single;
            t.titleBlockSize = 1.75;
        });
    add(QObject::tr("Header"), QObject::tr("The job and sheet across the top, the sheet number in the bottom corner"), [](LayoutTemplate &t) {
        t.style = TitleBlockStyle::Header;
        t.border = BorderStyle::Single;
        t.titleBlockSize = 1.5;
    });
    add(QObject::tr("Drafting board"), QObject::tr("Double lines that run past the corners and a serif title, like hand-drafted sheets"),
        [](LayoutTemplate &t) {
            t.style = TitleBlockStyle::Right;
            t.border = BorderStyle::Crossed;
            t.titleBlockSize = 2.5;
            t.titleFont = QStringLiteral("Georgia");
            t.titleBubbles = false;
        });
    add(QObject::tr("Bold green"), QObject::tr("A heavier border and a dark green job name and sheet number"), [](LayoutTemplate &t) {
        t.style = TitleBlockStyle::Bottom;
        t.border = BorderStyle::Single;
        t.titleBlockSize = 1.75;
        t.lineWeight = 2.0;
        t.accentColor = QStringLiteral("#1f4e3d");
        t.lineColor = QStringLiteral("#1f2a26");
        t.textScale = 1.15;
    });
    return out;
}

LayoutTemplate withFirmDetails(LayoutTemplate t, const LayoutTemplate &from)
{
    t.firmName = from.firmName;
    t.firmLine2 = from.firmLine2;
    t.logo = from.logo;
    t.watermark = t.watermark || (from.watermark && !from.logo.isEmpty());
    t.watermarkOpacity = from.watermarkOpacity;
    if (t.bodyFont.isEmpty())
        t.bodyFont = from.bodyFont;
    t.numberDigits = from.numberDigits;
    t.dimensionColor = from.dimensionColor;
    return t;
}

// ------------------------------------------------------------ client presentation

QString clientPresentationName() { return QObject::tr("Client presentation"); }

QString roomSizesHtml(const Project &p, Id level)
{
    const Id lv = level ? level : (p.levels().empty() ? 0 : p.levels().front().id);
    struct Row {
        QString name;
        double w, d, area;
    };
    std::vector<Row> rows;
    double total = 0;
    for (const Room &r : p.rooms()) {
        if (r.level != lv || r.boundary.size() < 3 || r.name.trimmed().isEmpty())
            continue;
        double x0 = 1e18, x1 = -1e18, y0 = 1e18, y1 = -1e18;
        for (const Vec2 &v : r.boundary)
            x0 = std::min(x0, v.x), x1 = std::max(x1, v.x), y0 = std::min(y0, v.y), y1 = std::max(y1, v.y);
        const double a = r.area();
        rows.push_back({r.name.trimmed(), std::max(x1 - x0, y1 - y0), std::min(x1 - x0, y1 - y0), a});
        total += a;
    }
    std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) { return a.area > b.area; });
    const units::System sys = p.unitSystem;
    QString html = QStringLiteral("<div style='font-family: sans-serif; font-size: 10pt'><h3>%1</h3>"
                                  "<table cellspacing='0' cellpadding='4' width='100%'>")
                       .arg(QObject::tr("ROOM SIZES"));
    for (const Row &r : rows)
        html += QStringLiteral("<tr><td><b>%1</b></td><td>%2 x %3</td><td align='right'>%4</td></tr>")
                    .arg(r.name.toHtmlEscaped(), units::formatLength(r.w, sys, 1), units::formatLength(r.d, sys, 1), units::formatArea(r.area, sys));
    if (rows.empty())
        html += QStringLiteral("<tr><td>%1</td></tr>").arg(QObject::tr("Name the rooms on this floor to list them here."));
    else
        html += QStringLiteral("<tr><td colspan='2'><b>%1</b></td><td align='right'><b>%2</b></td></tr>")
                    .arg(QObject::tr("Total"), units::formatArea(total, sys));
    return html + QStringLiteral("</table></div>");
}

LayoutSettings clientPresentationLayout(const Project &p, const LayoutSettings &like)
{
    LayoutSettings s;
    s.paper = like.paper;
    s.landscape = like.landscape;
    s.tmpl = like.tmpl;
    s.name = clientPresentationName();
    const LayoutRect a = layoutDrawingArea(s);
    auto view = [](LayoutViewKind kind, double x, double y, double w, double h, const QString &arg = {}, Id level = 0) {
        LayoutView v;
        v.kind = kind, v.arg = arg, v.level = level;
        v.x = x, v.y = y, v.w = w, v.h = h;
        v.showTitle = false;
        return v;
    };
    int n = 0;
    auto add = [&](const QString &title, std::vector<LayoutView> views) {
        s.sheets.push_back({QStringLiteral("C-%1").arg(++n), title, std::move(views), {}});
    };
    // Welcome: the job across the top, the house large, and what it is.
    const double head = std::min(1.2, a.h * 0.16);
    add(QObject::tr("Welcome"), {view(LayoutViewKind::JobTitle, a.x, a.y, a.w, head),
                                 view(LayoutViewKind::Picture3D, a.x, a.y + head, a.w * 0.7, a.h - head),
                                 view(LayoutViewKind::RoomSizes, a.x + a.w * 0.72, a.y + head, a.w * 0.28, a.h - head, QStringLiteral("summary"))});
    // Each floor in colour with its furniture, and its rooms' sizes beside it.
    const QString layers = printPresetLayerSet(PrintPreset::Client);
    for (const Level &l : p.levels()) {
        LayoutView plan = view(LayoutViewKind::Plan, a.x, a.y, a.w * 0.7, a.h - 0.55, {}, l.id);
        plan.layerSet = layers;
        plan.showTitle = true;
        add(p.levels().size() > 1 ? QObject::tr("%1 plan").arg(l.name) : QObject::tr("Floor plan"),
            {plan, view(LayoutViewKind::RoomSizes, a.x + a.w * 0.72, a.y, a.w * 0.28, a.h, {}, l.id)});
    }
    add(QObject::tr("3D views"), {view(LayoutViewKind::Picture3D, a.x, a.y, a.w, a.h, QStringLiteral("all"))});
    LayoutView front = view(LayoutViewKind::Elevation, a.x, a.y, a.w, a.h / 2 - 0.5, QStringLiteral("S"));
    LayoutView back = view(LayoutViewKind::Elevation, a.x, a.y + a.h / 2, a.w, a.h / 2 - 0.5, QStringLiteral("N"));
    front.showTitle = back.showTitle = true;
    add(QObject::tr("Front and back"), {front, back});
    return s;
}

} // namespace hewn
