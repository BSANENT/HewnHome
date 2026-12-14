#include "layout.h"
#include "wallsections.h"
#include "schedule.h"

#include "details.h"
#include "framing.h"
#include "interior.h"
#include "units.h"

#include <QJsonArray>
#include <QRegularExpression>

namespace hewn {

const std::vector<LayoutPaper> &layoutPapers()
{
    static const std::vector<LayoutPaper> list = {
        {QStringLiteral("archA"), QStringLiteral("ARCH A  9 x 12"), 9, 12},
        {QStringLiteral("archB"), QStringLiteral("ARCH B  12 x 18"), 12, 18},
        {QStringLiteral("archC"), QStringLiteral("ARCH C  18 x 24"), 18, 24},
        {QStringLiteral("archD"), QStringLiteral("ARCH D  24 x 36"), 24, 36},
        {QStringLiteral("archE1"), QStringLiteral("ARCH E1  30 x 42"), 30, 42},
        {QStringLiteral("archE"), QStringLiteral("ARCH E  36 x 48"), 36, 48},
        {QStringLiteral("letter"), QStringLiteral("Letter (ANSI A)  8.5 x 11"), 8.5, 11},
        {QStringLiteral("legal"), QStringLiteral("Legal  8.5 x 14"), 8.5, 14},
        {QStringLiteral("ansiB"), QStringLiteral("Tabloid (ANSI B)  11 x 17"), 11, 17},
        {QStringLiteral("ansiC"), QStringLiteral("ANSI C  17 x 22"), 17, 22},
        {QStringLiteral("ansiD"), QStringLiteral("ANSI D  22 x 34"), 22, 34},
        {QStringLiteral("ansiE"), QStringLiteral("ANSI E  34 x 44"), 34, 44},
        {QStringLiteral("a3"), QStringLiteral("A3  297 x 420 mm"), 297 / 25.4, 420 / 25.4},
        {QStringLiteral("a1"), QStringLiteral("A1  594 x 841 mm"), 594 / 25.4, 841 / 25.4},
    };
    return list;
}

const LayoutPaper &layoutPaper(const QString &key)
{
    for (const LayoutPaper &p : layoutPapers())
        if (p.key == key)
            return p;
    return layoutPapers()[3];
}

std::pair<double, double> layoutSheetSize(const LayoutSettings &s)
{
    const LayoutPaper &p = layoutPaper(s.paper);
    return s.landscape ? std::pair{p.height, p.width} : std::pair{p.width, p.height};
}

namespace {
struct KindInfo {
    LayoutViewKind kind;
    const char *key;
    const char *name;
};
const KindInfo kKinds[] = {
    {LayoutViewKind::Plan, "plan", "Floor plan"},           {LayoutViewKind::Site, "site", "Site plan"},
    {LayoutViewKind::Foundation, "foundation", "Foundation plan"}, {LayoutViewKind::Framing, "framing", "Framing plan"},
    {LayoutViewKind::Plumbing, "plumbing", "Plumbing plan"}, {LayoutViewKind::Hvac, "hvac", "Heating and cooling plan"},
    {LayoutViewKind::Elevation, "elevation", "Elevation"},  {LayoutViewKind::Section, "section", "Building section"},
    {LayoutViewKind::WallSection, "wallSection", "Typical wall section"}, {LayoutViewKind::Detail, "detail", "Construction detail"},
    {LayoutViewKind::Picture3D, "picture3d", "3D view"},    {LayoutViewKind::Schedules, "schedules", "Schedules"},
    {LayoutViewKind::Notes, "notes", "General notes"},      {LayoutViewKind::SheetList, "sheetList", "Sheet index"},
    {LayoutViewKind::Text, "text", "Text"},                 {LayoutViewKind::Image, "image", "Picture or drawing"},
    {LayoutViewKind::ProjectInfo, "projectInfo", "Project information"},
    {LayoutViewKind::Electrical, "electrical", "Electrical plan"},
    {LayoutViewKind::Interior, "interior", "Kitchen or bath elevation"},
    {LayoutViewKind::WallFraming, "wallFraming", "Wall framing elevation"},
    {LayoutViewKind::Materials, "materials", "Materials list"},
    {LayoutViewKind::JobTitle, "jobTitle", "Job name and address"},
    {LayoutViewKind::ProjectData, "projectData", "Project data"},
    {LayoutViewKind::PlumbingRiser, "plumbingRiser", "Plumbing riser diagram"},
    {LayoutViewKind::RoomSizes, "roomSizes", "Room sizes"},
};
} // namespace

QString layoutViewKindName(LayoutViewKind kind)
{
    for (const KindInfo &k : kKinds)
        if (k.kind == kind)
            return QObject::tr(k.name);
    return {};
}

QString layoutViewKindKey(LayoutViewKind kind)
{
    for (const KindInfo &k : kKinds)
        if (k.kind == kind)
            return QString::fromLatin1(k.key);
    return QStringLiteral("plan");
}

LayoutViewKind layoutViewKindFromKey(const QString &key)
{
    for (const KindInfo &k : kKinds)
        if (key == QLatin1String(k.key))
            return k.kind;
    return LayoutViewKind::Plan;
}

QString layoutViewTitle(const Project &p, const LayoutView &v)
{
    if (!v.title.trimmed().isEmpty())
        return v.title.trimmed();
    auto levelName = [&](const QString &what) {
        const Level *l = p.level(v.level ? v.level : (p.levels().empty() ? 0 : p.levels().front().id));
        if (!(p.levels().size() > 1 && l))
            return what;
        // "First floor" and "floor plan" make "First floor plan", not "First floor floor plan".
        if (l->name.endsWith(QLatin1String("floor"), Qt::CaseInsensitive) && what.startsWith(QLatin1String("floor "), Qt::CaseInsensitive))
            return QStringLiteral("%1 %2").arg(l->name, what.mid(6));
        return QStringLiteral("%1 %2").arg(l->name, what);
    };
    switch (v.kind) {
    case LayoutViewKind::Plan: return levelName(QObject::tr("floor plan"));
    case LayoutViewKind::Framing: return levelName(QObject::tr("framing plan"));
    case LayoutViewKind::Plumbing: return levelName(QObject::tr("plumbing plan"));
    case LayoutViewKind::Hvac: return levelName(QObject::tr("heating and cooling plan"));
    case LayoutViewKind::Electrical: return levelName(QObject::tr("electrical plan"));
    case LayoutViewKind::Elevation: {
        const QString f = v.arg.toUpper();
        return f == QLatin1String("N") ? QObject::tr("Back elevation") : f == QLatin1String("E") ? QObject::tr("Right elevation")
               : f == QLatin1String("W") ? QObject::tr("Left elevation") : QObject::tr("Front elevation");
    }
    case LayoutViewKind::Detail: {
        for (const DetailInfo &d : detailCatalog())
            if (d.id == v.arg)
                return QStringLiteral("%1  %2").arg(d.id, d.title);
        return v.arg;
    }
    case LayoutViewKind::WallSection: {
        const std::vector<WallSectionType> types = wallSectionTypes(p);
        for (size_t i = 0; i < types.size(); ++i)
            if (types[i].key == v.arg || (v.arg.isEmpty() && i == 0))
                return QStringLiteral("%1  %2").arg(wallSectionLetter(int(i)), types[i].title);
        return layoutViewKindName(v.kind);
    }
    case LayoutViewKind::Schedules:
        for (const auto &[key, name] : schedulePartNames())
            if (key == v.arg)
                return name;
        return QObject::tr("Schedules");
    case LayoutViewKind::Interior: {
        const auto all = interiorElevations(p);
        const size_t i = size_t(std::max(0, v.arg.toInt()));
        return i < all.size() ? all[i].title : layoutViewKindName(v.kind);
    }
    case LayoutViewKind::WallFraming: {
        const auto all = wallFramingElevations(p);
        const size_t i = size_t(std::max(0, v.arg.toInt()));
        return i < all.size() ? all[i].title : layoutViewKindName(v.kind);
    }
    case LayoutViewKind::PlumbingRiser:  // the diagram draws its own title
    case LayoutViewKind::Text:
    case LayoutViewKind::Image:
    case LayoutViewKind::Materials:
    case LayoutViewKind::JobTitle:
    case LayoutViewKind::ProjectData: return {};
    default: return layoutViewKindName(v.kind);
    }
}

bool layoutSameDrawing(const Project &p, const LayoutView &a, const LayoutView &b)
{
    if (a.kind != b.kind || a.kind == LayoutViewKind::Text || a.kind == LayoutViewKind::Image)
        return false;
    switch (a.kind) {
    case LayoutViewKind::Plan:
    case LayoutViewKind::Framing:
    case LayoutViewKind::Plumbing:
    case LayoutViewKind::Hvac:
    case LayoutViewKind::Electrical: {
        // Floor 0 means the first floor.
        const Id first = p.levels().empty() ? 0 : p.levels().front().id;
        return (a.level ? a.level : first) == (b.level ? b.level : first) && a.arg == b.arg;
    }
    case LayoutViewKind::Elevation: return a.arg.toUpper() == b.arg.toUpper();
    case LayoutViewKind::WallSection: {
        // No key means the first wall section.
        if (a.arg == b.arg)
            return true;
        const std::vector<WallSectionType> types = wallSectionTypes(p);
        const QString first = types.empty() ? QString() : types.front().key;
        return (a.arg.isEmpty() ? first : a.arg) == (b.arg.isEmpty() ? first : b.arg);
    }
    case LayoutViewKind::Interior:
    case LayoutViewKind::WallFraming: return std::max(0, a.arg.toInt()) == std::max(0, b.arg.toInt());
    case LayoutViewKind::Materials: return true;  // its pages are one list
    default: return a.arg == b.arg;
    }
}

std::vector<std::pair<int, int>> layoutFindDrawing(const Project &p, const LayoutView &v)
{
    std::vector<std::pair<int, int>> found;
    const auto &sheets = p.layout.sheets;
    for (size_t s = 0; s < sheets.size(); ++s)
        for (size_t i = 0; i < sheets[s].views.size(); ++i)
            if (layoutSameDrawing(p, sheets[s].views[i], v))
                found.emplace_back(int(s), int(i));
    return found;
}

QString layoutDrawingSheets(const Project &p, const LayoutView &v)
{
    QStringList numbers;
    for (const auto &[sheet, view] : layoutFindDrawing(p, v)) {
        const LayoutSheet &sh = p.layout.sheets[size_t(sheet)];
        const QString n = sh.number.trimmed().isEmpty() ? sh.title : sh.number;
        if (!numbers.contains(n))
            numbers << n;
    }
    return numbers.join(QStringLiteral(", "));
}

LayoutRect layoutTitleBlockArea(const LayoutSettings &s)
{
    const auto [W, H] = layoutSheetSize(s);
    const double m = s.tmpl.margin, t = s.tmpl.titleBlockSize;
    switch (s.tmpl.style) {
    case TitleBlockStyle::Right: return {W - m - t, m, t, H - 2 * m};
    case TitleBlockStyle::Bottom: return {m, H - m - t, W - 2 * m, t};
    case TitleBlockStyle::Header: return {m, m, W - 2 * m, t};
    case TitleBlockStyle::PlanSet: return {m, H - m - t, W - 2 * m, t};
    }
    return {W - m - t, m, t, H - 2 * m};
}

LayoutRect layoutDrawingArea(const LayoutSettings &s)
{
    const auto [W, H] = layoutSheetSize(s);
    const double m = s.tmpl.margin + 0.25, t = s.tmpl.titleBlockSize;
    switch (s.tmpl.style) {
    case TitleBlockStyle::Right: return {m, m, W - 2 * m - t, H - 2 * m};
    case TitleBlockStyle::Bottom: return {m, m, W - 2 * m, H - 2 * m - t};
    case TitleBlockStyle::Header: return {m, m + t, W - 2 * m - 0.9, H - 2 * m - t};  // the sheet number sits bottom right
    case TitleBlockStyle::PlanSet: {
        // Like the plan set's sheets: the drawings run out to the margin, a sixth of an inch above the title block.
        const double e = s.tmpl.margin;
        return {e, e, W - 2 * e, H - 2 * e - t - 1.0 / 6.0};
    }
    }
    return {m, m, W - 2 * m - t, H - 2 * m};
}

void refitLayoutViews(LayoutSettings &s, const LayoutSettings &before)
{
    const LayoutRect a = layoutDrawingArea(before), b = layoutDrawingArea(s);
    if (a.w <= 0 || a.h <= 0 || (a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h))
        return;
    const double kx = b.w / a.w, ky = b.h / a.h;
    for (LayoutSheet &sheet : s.sheets)
        for (LayoutView &v : sheet.views) {
            v.x = b.x + (v.x - a.x) * kx, v.y = b.y + (v.y - a.y) * ky;
            v.w *= kx, v.h *= ky;
            v.panX *= kx, v.panY *= ky;
        }
}

std::vector<LayoutSheet> defaultLayoutSheets(const Project &p, const LayoutSettings &s)
{
    std::vector<LayoutSheet> out;
    const LayoutRect a = layoutDrawingArea(s);
    auto full = [&](LayoutViewKind kind, Id level = 0, const QString &arg = {}) {
        LayoutView v;
        v.kind = kind, v.level = level, v.arg = arg;
        v.x = a.x, v.y = a.y, v.w = a.w, v.h = a.h - 0.6;
        return v;
    };
    // Cells of a grid in the drawing area.
    auto cell = [&](LayoutViewKind kind, int col, int row, int cols, int rows, const QString &arg = {}) {
        LayoutView v;
        v.kind = kind, v.arg = arg;
        const double cw = a.w / cols, ch = a.h / rows;
        v.x = a.x + col * cw + 0.15, v.y = a.y + row * ch + 0.15, v.w = cw - 0.3, v.h = ch - 0.75;
        return v;
    };
    int n = 0;
    auto sheet = [&](const QString &prefix, const QString &title, std::vector<LayoutView> views) {
        int count = 1;
        for (const LayoutSheet &sh : out)
            if (sh.number.startsWith(prefix))
                ++count;
        out.push_back({QStringLiteral("%1%2").arg(prefix).arg(count, s.tmpl.numberDigits, 10, QLatin1Char('0')), title, std::move(views)});
        ++n;
    };
    {
        // Like a builder's cover: notes and the job's information down the left, the house large.
        LayoutView notes = cell(LayoutViewKind::Notes, 0, 0, 3, 2);
        LayoutView info = cell(LayoutViewKind::ProjectInfo, 0, 1, 3, 2);
        LayoutView v = cell(LayoutViewKind::Picture3D, 1, 0, 3, 1);
        v.w = a.w * 2 / 3 - 0.3;
        notes.showTitle = info.showTitle = false;
        sheet(QStringLiteral("G"), QObject::tr("Project summary"), {notes, info, v});
    }
    sheet(QStringLiteral("C"), QObject::tr("Site plan"), {full(LayoutViewKind::Site)});
    for (const Level &l : p.levels())
        sheet(QStringLiteral("A"), p.levels().size() > 1 ? QObject::tr("%1 floor plan").arg(l.name) : QObject::tr("Floor plan"),
              {full(LayoutViewKind::Plan, l.id)});
    sheet(QStringLiteral("A"), QObject::tr("Elevations"),
          {cell(LayoutViewKind::Elevation, 0, 0, 2, 2, QStringLiteral("S")), cell(LayoutViewKind::Elevation, 1, 0, 2, 2, QStringLiteral("N")),
           cell(LayoutViewKind::Elevation, 0, 1, 2, 2, QStringLiteral("W")), cell(LayoutViewKind::Elevation, 1, 1, 2, 2, QStringLiteral("E"))});
    const std::vector<WallSectionType> wallSections = wallSectionTypes(p);
    sheet(QStringLiteral("A"), QObject::tr("Sections"), {cell(LayoutViewKind::Section, 0, 0, 3, 1), [&] {
              LayoutView v = cell(LayoutViewKind::WallSection, 2, 0, 3, 1);
              if (!wallSections.empty())
                  v.arg = wallSections.front().key;
              return v;
          }()});
    {
        // The building section across two thirds, the wall section in the last third.
        LayoutSheet &sh = out.back();
        sh.views[0].w = a.w * 2 / 3 - 0.3;
    }
    // The house's other wall assemblies, three to a sheet.
    for (size_t i = kWallSectionsOnFirstSheet; i < wallSections.size(); i += kWallSectionsPerSheet) {
        std::vector<LayoutView> views;
        for (size_t j = 0; j < size_t(kWallSectionsPerSheet) && i + j < wallSections.size(); ++j)
            views.push_back(cell(LayoutViewKind::WallSection, int(j), 0, 3, 1, wallSections[i + j].key));
        sheet(QStringLiteral("A"), QObject::tr("Wall sections"), std::move(views));
    }
    // Doors and windows side by side over the room finishes.
    sheet(QStringLiteral("A"), QObject::tr("Schedules"),
          {cell(LayoutViewKind::Schedules, 0, 0, 2, 2, QStringLiteral("doors")), cell(LayoutViewKind::Schedules, 1, 0, 2, 2, QStringLiteral("windows")),
           [&] {
               LayoutView v = cell(LayoutViewKind::Schedules, 0, 1, 1, 2, QStringLiteral("rooms"));
               return v;
           }()});
    sheet(QStringLiteral("S"), QObject::tr("Foundation plan"), {full(LayoutViewKind::Foundation)});
    for (const Level &l : p.levels())
        sheet(QStringLiteral("S"), p.levels().size() > 1 ? QObject::tr("%1 framing plan").arg(l.name) : QObject::tr("Framing plan"),
              {full(LayoutViewKind::Framing, l.id)});
    const QStringList details = detailsOnSheets(p);
    for (int i = 0; i < details.size(); i += 6) {
        std::vector<LayoutView> views;
        for (int j = 0; j < 6 && i + j < details.size(); ++j)
            views.push_back(cell(LayoutViewKind::Detail, j % 3, j / 3, 3, 2, details[i + j]));
        sheet(QStringLiteral("S"), QObject::tr("Construction details"), std::move(views));
    }
    for (const Level &l : p.levels()) {
        // The plan with the electrical notes down the right side.
        LayoutView el = full(LayoutViewKind::Electrical, l.id);
        el.w = a.w * 0.78 - 0.3;
        LayoutView notes = cell(LayoutViewKind::Notes, 0, 0, 1, 1, QStringLiteral("electrical"));
        notes.x = a.x + a.w * 0.78 + 0.15, notes.w = a.w * 0.22 - 0.3;
        notes.showTitle = false;
        sheet(QStringLiteral("E"), p.levels().size() > 1 ? QObject::tr("%1 electrical plan").arg(l.name) : QObject::tr("Electrical plan"), {el, notes});
    }
    for (const Level &l : p.levels()) {
        LayoutView pl = full(LayoutViewKind::Plumbing, l.id);
        sheet(QStringLiteral("P"), p.levels().size() > 1 ? QObject::tr("%1 plumbing plan").arg(l.name) : QObject::tr("Plumbing plan"), {pl});
    }
    for (const Level &l : p.levels()) {
        LayoutView hv = full(LayoutViewKind::Hvac, l.id);
        sheet(QStringLiteral("M"), p.levels().size() > 1 ? QObject::tr("%1 heating and cooling plan").arg(l.name)
                                                         : QObject::tr("Heating and cooling plan"), {hv});
    }
    (void)n;
    return out;
}

namespace {
QJsonObject viewToJson(const LayoutView &v)
{
    QJsonObject o{{"kind", layoutViewKindKey(v.kind)}, {"x", v.x}, {"y", v.y}, {"w", v.w}, {"h", v.h}, {"scale", v.scale}};
    if (v.level)
        o.insert("level", QString::number(v.level));
    if (!v.arg.isEmpty())
        o.insert("arg", v.arg);
    if (v.panX != 0 || v.panY != 0)
        o.insert("pan", QJsonArray{v.panX, v.panY});
    if (!v.title.isEmpty())
        o.insert("title", v.title);
    if (!v.showTitle)
        o.insert("showTitle", false);
    if (v.page >= 0)
        o.insert("page", v.page);
    if (!v.customScale.isEmpty())
        o.insert("customScale", v.customScale);
    if (!v.layerSet.isEmpty())
        o.insert("layerSet", v.layerSet);
    if (v.clientColour)
        o.insert("clientColour", true);
    return o;
}
LayoutView viewFromJson(const QJsonObject &o)
{
    LayoutView v;
    v.kind = layoutViewKindFromKey(o["kind"].toString());
    v.level = o["level"].toString().toULongLong();
    v.arg = o["arg"].toString();
    v.x = o["x"].toDouble(1), v.y = o["y"].toDouble(1), v.w = o["w"].toDouble(10), v.h = o["h"].toDouble(8);
    v.scale = o["scale"].toInt(-1);
    const QJsonArray pan = o["pan"].toArray();
    if (pan.size() == 2)
        v.panX = pan[0].toDouble(), v.panY = pan[1].toDouble();
    v.title = o["title"].toString();
    v.showTitle = o["showTitle"].toBool(true);
    v.page = std::max(-1, o["page"].toInt(-1));
    v.customScale = o["customScale"].toString();
    v.layerSet = o["layerSet"].toString();
    v.clientColour = o["clientColour"].toBool(false);
    return v;
}
} // namespace

QJsonObject layoutTemplateToJson(const LayoutTemplate &t, const QString &paper, bool landscape)
{
    static const char *styles[] = {"right", "bottom", "header", "planSet"};
    static const char *borders[] = {"none", "single", "double", "crossed"};
    QJsonObject o{{"name", t.name}, {"borderStyle", borders[int(t.border)]}, {"margin", t.margin}, {"style", styles[int(t.style)]},
                  {"titleBlockSize", t.titleBlockSize}, {"firmName", t.firmName}, {"firmLine2", t.firmLine2},
                  {"showSheetList", t.showSheetList}, {"paper", paper}, {"landscape", landscape}, {"watermark", t.watermark},
                  {"watermarkOpacity", t.watermarkOpacity}, {"titleFont", t.titleFont}, {"bodyFont", t.bodyFont},
                  {"textScale", t.textScale}, {"lineColor", t.lineColor}, {"accentColor", t.accentColor}, {"lineWeight", t.lineWeight},
                  {"numberDigits", t.numberDigits}, {"dimensionColor", t.dimensionColor}, {"titleBubbles", t.titleBubbles},
                  {"drafterWeights", t.drafterWeights}, {"wallPoche", t.wallPoche}, {"dimensionMark", t.dimensionMark},
                  {"dimensionTextAbove", t.dimensionTextAbove}, {"fixedTextHeights", t.fixedTextHeights},
                  {"materialCallouts", t.materialCallouts}, {"pdfLayers", t.pdfLayers}};
    if (!t.logo.isEmpty())
        o.insert("logo", QString::fromLatin1(t.logo.toBase64()));
    return o;
}

LayoutTemplate layoutTemplateFromJson(const QJsonObject &o, QString *paper, bool *landscape)
{
    LayoutTemplate t;
    t.name = o["name"].toString(t.name);
    const QString border = o["borderStyle"].toString();
    t.border = border == QLatin1String("none") ? BorderStyle::None : border == QLatin1String("double") ? BorderStyle::Double
               : border == QLatin1String("crossed") ? BorderStyle::Crossed : BorderStyle::Single;
    if (border.isEmpty() && !o["border"].toBool(true))
        t.border = BorderStyle::None;  // older templates
    t.margin = std::clamp(o["margin"].toDouble(0.5), 0.0, 3.0);
    const QString style = o["style"].toString();
    t.style = style == QLatin1String("planSet") ? TitleBlockStyle::PlanSet
              : style == QLatin1String("header") ? TitleBlockStyle::Header
              : style == QLatin1String("bottom") || (style.isEmpty() && !o["titleBlockRight"].toBool(true)) ? TitleBlockStyle::Bottom
                                                                                                          : TitleBlockStyle::Right;
    t.titleBlockSize = std::clamp(o["titleBlockSize"].toDouble(2.75), 0.5, 8.0);
    t.firmName = o["firmName"].toString();
    t.firmLine2 = o["firmLine2"].toString();
    t.showSheetList = o["showSheetList"].toBool(false);
    t.logo = QByteArray::fromBase64(o["logo"].toString().toLatin1());
    t.watermark = o["watermark"].toBool(false);
    t.watermarkOpacity = std::clamp(o["watermarkOpacity"].toDouble(0.06), 0.01, 0.5);
    t.titleFont = o["titleFont"].toString();
    t.bodyFont = o["bodyFont"].toString();
    t.textScale = std::clamp(o["textScale"].toDouble(1.0), 0.5, 3.0);
    t.lineColor = o["lineColor"].toString(t.lineColor);
    t.accentColor = o["accentColor"].toString(t.accentColor);
    t.dimensionColor = o["dimensionColor"].toString();
    static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    if (!hex.match(t.dimensionColor).hasMatch())
        t.dimensionColor.clear();
    t.lineWeight = std::clamp(o["lineWeight"].toDouble(1.0), 0.25, 4.0);
    t.numberDigits = std::clamp(o["numberDigits"].toInt(1), 1, 3);
    t.titleBubbles = o["titleBubbles"].toBool(true);
    t.drafterWeights = o["drafterWeights"].toBool(true);
    t.wallPoche = o["wallPoche"].toBool(true);
    t.dimensionMark = std::clamp(o["dimensionMark"].toInt(0), 0, 2);
    t.dimensionTextAbove = o["dimensionTextAbove"].toBool(true);
    t.fixedTextHeights = o["fixedTextHeights"].toBool(true);
    t.materialCallouts = o["materialCallouts"].toBool(true);
    t.pdfLayers = o["pdfLayers"].toBool(true);
    if (paper && o.contains("paper"))
        *paper = o["paper"].toString();
    if (landscape && o.contains("landscape"))
        *landscape = o["landscape"].toBool(true);
    return t;
}

QJsonObject layoutSheetToJson(const LayoutSheet &sh)
{
    QJsonArray views;
    for (const LayoutView &v : sh.views)
        views.append(viewToJson(v));
    QJsonObject o{{"number", sh.number}, {"title", sh.title}, {"views", views}};
    if (!sh.autoKey.isEmpty())
        o.insert("autoKey", sh.autoKey);
    return o;
}

LayoutSheet layoutSheetFromJson(const QJsonObject &so)
{
    LayoutSheet sh;
    sh.number = so["number"].toString();
    sh.title = so["title"].toString();
    sh.autoKey = so["autoKey"].toString();
    for (const QJsonValue &vv : so["views"].toArray())
        sh.views.push_back(viewFromJson(vv.toObject()));
    return sh;
}

QJsonObject layoutToJson(const LayoutSettings &s)
{
    QJsonArray sheets;
    for (const LayoutSheet &sh : s.sheets)
        sheets.append(layoutSheetToJson(sh));
    QJsonObject o{{"template", layoutTemplateToJson(s.tmpl, s.paper, s.landscape)}, {"sheets", sheets}};
    if (!s.name.isEmpty())
        o.insert("name", s.name);
    if (!s.autoBase.sheets.empty()) {
        QJsonArray base;
        for (const LayoutSheet &sh : s.autoBase.sheets)
            base.append(layoutSheetToJson(sh));
        o.insert("autoBase", QJsonObject{{"sheets", base}, {"area", QJsonArray{s.autoBase.x, s.autoBase.y, s.autoBase.w, s.autoBase.h}}});
    }
    return o;
}

LayoutSettings layoutFromJson(const QJsonObject &o)
{
    LayoutSettings s;
    s.tmpl = layoutTemplateFromJson(o["template"].toObject(), &s.paper, &s.landscape);
    for (const QJsonValue &sv : o["sheets"].toArray())
        s.sheets.push_back(layoutSheetFromJson(sv.toObject()));
    s.name = o["name"].toString();
    const QJsonObject base = o["autoBase"].toObject();
    for (const QJsonValue &sv : base["sheets"].toArray())
        s.autoBase.sheets.push_back(layoutSheetFromJson(sv.toObject()));
    const QJsonArray area = base["area"].toArray();
    if (area.size() == 4)
        s.autoBase.x = area[0].toDouble(), s.autoBase.y = area[1].toDouble(), s.autoBase.w = area[2].toDouble(), s.autoBase.h = area[3].toDouble();
    return s;
}

} // namespace hewn
