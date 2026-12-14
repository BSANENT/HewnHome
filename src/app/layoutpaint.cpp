#include "layoutpaint.h"
#include "layersets.h"
#include "electrical.h"

#include "elevation.h"
#include "layout.h"
#include "library.h"
#include "projectinfo.h"
#include "planscene.h"
#include "planset.h"
#include "schedule.h"
#include "section.h"
#include "wallsections.h"
#include "details.h"
#include "sectionview.h"
#include "theme.h"
#include "interior.h"
#include "interiorview.h"
#include "framing.h"
#include "wallframingview.h"
#include "materials.h"
#include "materialsdialog.h"
#include "plumbingdiagram.h"
#include "plumbingdiagramview.h"
#include "finishes.h"
#include "pdflinks.h"
#include "pdfnav.h"
#include "sheettools.h"
#include "sheetstyle.h"
#include "pdflayers.h"
#include <QDir>
#include <QFile>
#include "keyplan.h"

#include <QDate>
#include <QRegularExpression>
#include <QFontMetricsF>
#include <functional>
#include <QGuiApplication>
#include <QGraphicsItem>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QAbstractTextDocumentLayout>
#include <QTextDocument>

using namespace hewn;

std::vector<DrawingScale> layoutScales(units::System system)
{
    std::vector<DrawingScale> out;
    if (system == units::System::Metric) {
        for (int ratio : {5, 10, 20, 25, 50, 75, 100, 200, 500, 1000})
            out.push_back({72.0 / 25.4 / ratio, QStringLiteral("1:%1").arg(ratio)});
        return out;
    }
    const std::pair<double, const char *> imperial[] = {
        {3.0, "3\" = 1'-0\""}, {1.5, "1 1/2\" = 1'-0\""}, {1.0, "1\" = 1'-0\""}, {0.75, "3/4\" = 1'-0\""},
        {0.5, "1/2\" = 1'-0\""}, {0.375, "3/8\" = 1'-0\""}, {0.25, "1/4\" = 1'-0\""}, {3.0 / 16.0, "3/16\" = 1'-0\""},
        {0.125, "1/8\" = 1'-0\""}, {3.0 / 32.0, "3/32\" = 1'-0\""}, {1.0 / 16.0, "1/16\" = 1'-0\""},
        {1.0 / 20.0, "1\" = 20'"}, {1.0 / 30.0, "1\" = 30'"}, {1.0 / 50.0, "1\" = 50'"}, {1.0 / 100.0, "1\" = 100'"},
    };
    for (const auto &[inchesPerFoot, label] : imperial)
        out.push_back({inchesPerFoot * 72.0 / units::kMmPerFoot, QString::fromLatin1(label)});
    return out;
}

bool parseDrawingScale(const QString &text, DrawingScale *out)
{
    QString t = text.trimmed();
    t.replace(QStringLiteral("”"), QStringLiteral("\"")).replace(QStringLiteral("’"), QStringLiteral("'"));
    if (t.contains(QLatin1Char(':'))) {
        bool okA = false, okB = false;
        const double a = t.section(QLatin1Char(':'), 0, 0).trimmed().toDouble(&okA);
        const double b = t.section(QLatin1Char(':'), 1).trimmed().toDouble(&okB);
        if (!okA || !okB || a <= 0 || b <= 0 || b / a > 100000)
            return false;
        *out = {72.0 / 25.4 * a / b, a == 1 ? QStringLiteral("1:%1").arg(b) : QStringLiteral("%1:%2").arg(a).arg(b)};
        return true;
    }
    // A number of inches: "1 1/2", "3/16", "0.25".
    auto inches = [](QString s, bool *ok) {
        s.remove(QLatin1Char('"')).replace(QLatin1Char('-'), QLatin1Char(' '));
        double total = 0;
        *ok = false;
        for (const QString &part : s.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
            bool good = false;
            if (part.contains(QLatin1Char('/'))) {
                const double n = part.section(QLatin1Char('/'), 0, 0).toDouble(&good);
                bool g2 = false;
                const double d = part.section(QLatin1Char('/'), 1).toDouble(&g2);
                if (!good || !g2 || d == 0)
                    return 0.0;
                total += n / d;
            } else {
                total += part.toDouble(&good);
                if (!good)
                    return 0.0;
            }
            *ok = true;
        }
        return total;
    };
    bool ok = false;
    const double paper = inches(t.section(QLatin1Char('='), 0, 0).trimmed(), &ok);
    if (!ok || paper <= 0)
        return false;
    double feet = 1;
    if (t.contains(QLatin1Char('='))) {
        QString right = t.section(QLatin1Char('='), 1).trimmed();
        const int tick = right.indexOf(QLatin1Char('\''));
        if (tick >= 0)
            right = right.left(tick);
        bool okF = false;
        feet = right.trimmed().toDouble(&okF);
        if (!okF || feet <= 0)
            return false;
    }
    const double perFoot = paper / feet;
    if (perFoot > 12 || perFoot < 1.0 / 2000)
        return false;
    // The label as written on drawings.
    auto fraction = [](double v) {
        const int whole = int(std::floor(v + 1e-9));
        const double rest = v - whole;
        for (int d : {2, 4, 8, 16, 32, 64}) {
            const double n = rest * d;
            if (std::abs(n - std::round(n)) < 1e-6) {
                const int ni = int(std::round(n));
                if (ni == 0)
                    return QString::number(whole);
                return whole ? QStringLiteral("%1 %2/%3").arg(whole).arg(ni).arg(d) : QStringLiteral("%1/%2").arg(ni).arg(d);
            }
        }
        return QString::number(v, 'g', 4);
    };
    const QString label = feet == 1 ? QStringLiteral("%1\" = 1'-0\"").arg(fraction(paper))
                                     : QStringLiteral("%1\" = %2'").arg(fraction(paper), QString::number(feet, 'g', 6));
    *out = {perFoot * 72.0 / units::kMmPerFoot, label};
    return true;
}

double layoutInteriorLargestScale(units::System system)
{
    return system == units::System::Metric ? 72.0 / 25.4 / 20 : 0.5 * 72.0 / units::kMmPerFoot;
}

namespace {

// The paper scale of the last plan view painted (points per mm), for its scale bar.
double g_planPaperScale = 0;

// The scale for a drawing `size` (model mm) in a frame of `frame` points.
LayoutViewScale chooseScale(const LayoutView &v, QSizeF size, QSizeF frame, units::System system, double ptPerInch)
{
    const auto scales = layoutScales(system);
    const double unit = ptPerInch / 72.0;  // points on this painter per paper point
    if (DrawingScale custom; !v.customScale.isEmpty() && parseDrawingScale(v.customScale, &custom))
        return {custom.ptPerMm * unit, custom.label};
    if (v.scale >= 0 && v.scale < int(scales.size()))
        return {scales[size_t(v.scale)].ptPerMm * unit, scales[size_t(v.scale)].label};
    if (size.width() <= 0 || size.height() <= 0)
        return {unit * 72.0 / units::kMmPerFoot * 0.25, QString()};
    if (v.scale == -2) {
        const double k = std::min(frame.width() / size.width(), frame.height() / size.height());
        return {k, QObject::tr("Not to scale")};
    }
    for (const DrawingScale &s : scales)
        if (size.width() * s.ptPerMm * unit <= frame.width() && size.height() * s.ptPerMm * unit <= frame.height())
            return {s.ptPerMm * unit, s.label};
    return {scales.back().ptPerMm * unit, scales.back().label};
}

QRectF planBounds(PlanScene *scene)
{
    QRectF bounds;
    for (QGraphicsItem *item : scene->items())
        if (item->isVisible() && !(item->flags() & QGraphicsItem::ItemIgnoresTransformations) &&
            item->data(kKindRole).toString() != QLatin1String("preview") &&
            (!item->data(kIdRole).isNull() || scene->mode() != PlanMode::Floor ||
             item->data(kKindRole).toString() == QLatin1String("sectionmark")))
            bounds |= item->sceneBoundingRect();
    return bounds;
}

PlanMode planModeOf(LayoutViewKind k)
{
    switch (k) {
    case LayoutViewKind::Site: return PlanMode::Site;
    case LayoutViewKind::Foundation: return PlanMode::Foundation;
    case LayoutViewKind::Framing: return PlanMode::Framing;
    case LayoutViewKind::Plumbing: return PlanMode::Plumbing;
    case LayoutViewKind::Hvac: return PlanMode::Hvac;
    default: return PlanMode::Floor;
    }
}

bool isPlanKind(LayoutViewKind k)
{
    return k == LayoutViewKind::Plan || k == LayoutViewKind::Site || k == LayoutViewKind::Foundation || k == LayoutViewKind::Framing ||
           k == LayoutViewKind::Plumbing || k == LayoutViewKind::Hvac || k == LayoutViewKind::Electrical;
}

// Rich text fitted to the frame's width, shrunk if it runs too long.
void paintHtml(QPainter &painter, const QRectF &frame, const QString &html, double fontPt, const QString &family = {})
{
    QTextDocument doc;
    QFont font = painter.font();
    if (!family.isEmpty())
        font.setFamily(family);
    font.setPointSizeF(fontPt);
    doc.setDefaultFont(font);
    doc.setDocumentMargin(2);
    doc.setHtml(html);
    doc.setTextWidth(frame.width());
    double k = 1;
    if (doc.size().height() > frame.height()) {
        k = std::max(0.3, frame.height() / doc.size().height());
        doc.setTextWidth(frame.width() / k);
    }
    painter.save();
    painter.translate(frame.topLeft());
    painter.scale(k, k);
    QAbstractTextDocumentLayout::PaintContext pc;
    pc.palette.setColor(QPalette::Text, Qt::black);  // not the app's theme
    pc.clip = QRectF(0, 0, frame.width() / k, frame.height() / k);
    doc.documentLayout()->draw(&painter, pc);
    painter.restore();
}

// HTML laid out in paper points (so sizes written in the HTML hold at any
// zoom), shrunk to fit the frame if it runs too long.
void paintHtmlFitted(QPainter &painter, const QRectF &frame, const QString &html, double u)
{
    QTextDocument doc;
    doc.setDocumentMargin(0);
    doc.setDefaultStyleSheet(QStringLiteral("body, div, table, td, th, li, p, h2, h3, b { color: #000000; }"));
    doc.setHtml(html);
    const QSizeF box = frame.size() / u;
    doc.setTextWidth(box.width());
    double k = 1;
    if (doc.size().height() > box.height()) {
        k = std::max(0.3, box.height() / doc.size().height());
        doc.setTextWidth(box.width() / k);
    }
    painter.save();
    painter.translate(frame.topLeft());
    painter.scale(u * k, u * k);
    doc.drawContents(&painter, QRectF(0, 0, box.width() / k, box.height() / k));
    painter.restore();
}

// A scale for a drawing whose size at k points per mm is `size(k)`: the
// view's own, or the largest standard one up to `largest` that fits `box`
// (paper points).
DrawingScale pickScale(const LayoutView &v, units::System system, double largest, QSizeF box, const std::function<QSizeF(double)> &size)
{
    const auto scales = layoutScales(system);
    if (DrawingScale custom; !v.customScale.isEmpty() && parseDrawingScale(v.customScale, &custom))
        return custom;
    if (v.scale >= 0 && v.scale < int(scales.size()))
        return scales[size_t(v.scale)];
    for (const DrawingScale &s : scales) {
        if (s.ptPerMm > largest * 1.0001)
            continue;
        const QSizeF sz = size(s.ptPerMm);
        if (sz.width() <= box.width() && sz.height() <= box.height())
            return s;
    }
    return scales.back();
}

bool planSetLook(const Project &p) { return p.layout.tmpl.style == TitleBlockStyle::PlanSet; }

// Words in a sheet index that jump to their sheet in the PDF (see core/pdfnav.h); plain black text on screen.
QString sheetLink(const QString &number, const QString &html)
{
    if (number.trimmed().isEmpty())
        return html;
    return QStringLiteral("<a href=\"%1\" style=\"color: #000000; text-decoration: none\">%2</a>").arg(pdfSheetUri(number).toHtmlEscaped(), html);
}

// In a PDF: where the plan's section marks were drawn, as links to the sheets they name.
void notePlanLinks(QPainter &painter, PlanScene *scene, const QRectF &frame, const QRectF &source)
{
    if (!pdflinks::active() || source.isEmpty())
        return;
    const double kx = frame.width() / source.width(), ky = frame.height() / source.height();
    for (QGraphicsItem *item : scene->items(source)) {
        const QString sheet = item->data(kSheetLinkRole).toString();
        if (sheet.isEmpty() || !item->isVisible())
            continue;
        const QRectF r = item->sceneBoundingRect();
        const QRectF on(frame.left() + (r.left() - source.left()) * kx, frame.top() + (r.top() - source.top()) * ky, r.width() * kx, r.height() * ky);
        pdflinks::add(painter, on.intersected(frame), sheet);
    }
}

// Paints one view's drawing into `frame`; returns the scale label.
QString paintView(QPainter &painter, const QRectF &frame, const LayoutView &v, const LayoutPaintContext &ctx, double ptPerInch)
{
    const Project &p = *ctx.project;
    const double fontPt = 7 * ptPerInch / 72.0;
    if (isPlanKind(v.kind)) {
        if (!ctx.scene || p.levels().empty())
            return {};
        Project copy = p;
        copy.setActiveLevel(v.level && p.level(v.level) ? v.level : p.levels().front().id);
        const bool electrical = v.kind == LayoutViewKind::Electrical;
        // The view's own layer set, or the usual one for its kind; with neither, the layers showing on screen.
        if (!applyLayerSet(copy, v.layerSet) && !(v.clientColour && applyLayerSet(copy, QStringLiteral("*client"))))
            applyLayerSet(copy, defaultSheetLayerSet(v.kind));
        if (electrical)
            copy.setLayerVisible(copy.electricalLayer(), true);
        ctx.scene->setMode(planModeOf(v.kind));
        ctx.scene->setShowWiring(electrical);
        // The sheet's drafting style, with this view's colours; marks and text are sized
        // once the scale is known, so the plan is built again at it.
        SheetStyle style = sheetStyle();
        style.clientColour = v.clientColour;
        style.ptPerMm = 0;
        const SheetStyleScope scope(style);
        ctx.scene->rebuild(copy);
        const QRectF bounds = planBounds(ctx.scene);
        if (bounds.isEmpty()) {
            ctx.scene->setShowWiring(false);
            return {};
        }
        const double margin = units::feet(3);
        const LayoutViewScale s = chooseScale(v, bounds.adjusted(-margin, -margin, margin, margin).size(), frame.size(), p.unitSystem, ptPerInch);
        if (style.on) {
            SheetStyleScope::setPtPerMm(s.ptPerMm / (ptPerInch / 72.0));
            ctx.scene->rebuild(copy);
        }
        ctx.scene->setShowWiring(false);
        QRectF source(QPointF(), frame.size() / s.ptPerMm);
        source.moveCenter(bounds.center() - QPointF(v.panX, v.panY) * (ptPerInch / s.ptPerMm));
        // Labels on the plan keep a fixed size in device units, so they are
        // drawn as if on paper (72 to the inch). On paper that is direct; on
        // screen through a picture whose pixel ratio carries the zoom.
        const double u = ptPerInch / 72.0;
        // Printing one PDF layer: the plan's drawing is on the layers after the first.
        const int pdfLayer = currentPdfLayer();
        if (pdfLayer == int(PdfLayer::Sheet)) {
            g_planPaperScale = s.label == QObject::tr("Not to scale") ? 0 : s.ptPerMm / u;
            return s.label;
        }
        ctx.scene->setPrintMode(true);
        ctx.scene->showPdfLayer(pdfLayer);
        if (std::abs(u - 1.0) < 1e-6) {
            ctx.scene->render(&painter, frame, source, Qt::IgnoreAspectRatio);
            notePlanLinks(painter, ctx.scene, frame, source);
        } else {
            const qreal dpr = painter.device() ? painter.device()->devicePixelRatioF() : 1.0;
            // Device pixels per paper point; below one, a picture's pixel ratio would be under 1,
            // which Qt does not honour, so draw at paper size and shrink it into the frame.
            const double k = std::max(1.0, u * dpr);
            QImage img((frame.size() / u * k).toSize(), QImage::Format_ARGB32_Premultiplied);
            if (!img.isNull()) {
                img.setDevicePixelRatio(k);
                img.fill(Qt::transparent);
                QPainter ip(&img);
                ip.setRenderHint(QPainter::Antialiasing);
                ctx.scene->render(&ip, QRectF(QPointF(), frame.size() / u), source, Qt::IgnoreAspectRatio);
                ip.end();
                painter.save();
                painter.setRenderHint(QPainter::SmoothPixmapTransform);
                painter.drawImage(frame, img, QRectF(0, 0, img.width(), img.height()));
                painter.restore();
            }
        }
        ctx.scene->showPdfLayer(-1);
        ctx.scene->setPrintMode(false);
        g_planPaperScale = s.label == QObject::tr("Not to scale") ? 0 : s.ptPerMm / u;
        return s.label;
    }
    switch (v.kind) {
    case LayoutViewKind::Elevation: {
        const QString f = v.arg.toUpper();
        const Facing facing = f == QLatin1String("N") ? Facing::North : f == QLatin1String("E") ? Facing::East
                              : f == QLatin1String("W") ? Facing::West : Facing::South;
        const Elevation probe = renderElevation(p, facing, 0.002);
        if (probe.width() <= 0)
            return {};
        const double ground = units::feet(3);
        const SheetStyle &style = sheetStyle();
        const double u = ptPerInch / 72.0;
        const double marks = 170 * u;  // the height marks to the right, in points
        // Material callouts in a column to the left, when the frame has room for them.
        const double calloutW = style.on && style.callouts && frame.width() > 5.5 * ptPerInch ? 96 * u : 0;
        const LayoutViewScale s = chooseScale(v, QSizeF(probe.width() + 2 * ground, probe.height() + units::feet(2)),
                                              QSizeF(frame.width() - marks - calloutW, frame.height()), p.unitSystem, ptPerInch);
        const double res = std::min(0.06, s.ptPerMm * 3);  // pixels per mm, sharp enough to print
        const Elevation e = renderElevation(p, facing, std::max(res, 0.004));
        const double drawW = (e.width() + 2 * ground) * s.ptPerMm + marks + calloutW;
        const QPointF origin(frame.center().x() - drawW / 2 + calloutW + ground * s.ptPerMm + v.panX * ptPerInch,
                             frame.center().y() - e.height() * s.ptPerMm / 2 + v.panY * ptPerInch);
        const double textPt = style.on && style.fixedText ? SheetStyle::kNotePt * u : fontPt * 1.2;
        paintElevation(painter, origin, s.ptPerMm, e, p, textPt);
        if (calloutW > 0)
            paintElevationCallouts(painter, origin, s.ptPerMm, e, p, textPt, calloutW - 8 * u);
        return s.label;
    }
    case LayoutViewKind::Section:
    case LayoutViewKind::WallSection:
    case LayoutViewKind::Detail: {
        SectionDrawing d;
        if (v.kind == LayoutViewKind::Section) {
            const SectionCut cut = defaultSectionCut(p);
            if (!cut.valid())
                return {};
            d = buildingSection(p, cut);
        } else if (v.kind == LayoutViewKind::WallSection) {
            // A wall assembly by its key; an empty key is the house's most common one.
            const std::vector<WallSectionType> types = wallSectionTypes(p);
            const auto it = std::find_if(types.begin(), types.end(), [&](const WallSectionType &t) { return t.key == v.arg; });
            if (it != types.end())
                d = wallSectionDrawing(p, *it);
            else if (v.arg.isEmpty() && !types.empty())
                d = wallSectionDrawing(p, types.front());
            else
                d = wallSectionDetail(p);
            addDetailReferences(d, detailRefs(p));
        } else {
            d = buildDetail(p, v.arg);
        }
        if (d.empty())
            return {};
        const SectionLayout probe = layoutSection(d, 1.0, fontPt);
        const double cols = probe.size().width() - probe.drawing.width();
        const LayoutViewScale s = chooseScale(v, QSizeF(d.xMax - d.xMin, d.yMax - d.yMin),
                                              QSizeF(frame.width() - cols - 10, frame.height() - 20), p.unitSystem, ptPerInch);
        const SectionLayout l = layoutSection(d, s.ptPerMm, fontPt);
        const QPointF at(frame.center().x() - l.size().width() / 2 + v.panX * ptPerInch,
                         frame.center().y() - l.size().height() / 2 + v.panY * ptPerInch);
        paintSection(painter, at, d, l);
        return s.label;
    }
    case LayoutViewKind::Picture3D: {
        if (ctx.pictures.empty()) {
            painter.drawText(frame, Qt::AlignCenter, QObject::tr("3D view (drawn when the 3D view has been opened)"));
            return {};
        }
        // One picture, or (arg "all") every one side by side as on the plan set's 3D sheet.
        const int n = v.arg == QLatin1String("all") ? int(ctx.pictures.size()) : 1;
        const double gap = 16 * ptPerInch / 72.0, w = (frame.width() - gap * (n - 1)) / n;
        for (int i = 0; i < n; ++i) {
            const QImage &img = ctx.pictures[size_t(i)];
            const QRectF cell(frame.left() + i * (w + gap), frame.top(), w, frame.height());
            QSizeF sz = img.size();
            sz.scale(cell.size(), Qt::KeepAspectRatio);
            QRectF r(QPointF(), sz);
            r.moveCenter(cell.center());
            painter.drawImage(r, img);
        }
        return {};
    }
    case LayoutViewKind::Schedules: {
        const QString html = v.arg.isEmpty() ? schedulesHtml(p, ctx.title) : scheduleHtml(p, v.arg);
        if (v.page >= 0)
            paintHtmlPage(painter, frame, html, frame.size() / (ptPerInch / 72.0), v.page, ptPerInch / 72.0);
        else
            paintHtml(painter, frame, html, fontPt);
        return {};
    }
    case LayoutViewKind::Notes: {
        if (v.arg == QLatin1String("finishes") || v.arg == QLatin1String("details")) {
            // One line under the elevations, or the details' note to check them against the local code.
            const bool finishes = v.arg == QLatin1String("finishes");
            const double u = ptPerInch / 72.0;
            painter.save();
            painter.translate(frame.topLeft());
            painter.scale(u, u);
            QFont f = QGuiApplication::font();
            f.setPointSizeF(finishes ? 9 : 7.5);
            painter.setFont(f);
            painter.setPen(Qt::black);
            const QRectF box(QPointF(), frame.size() / u);
            if (finishes)
                painter.drawText(box, Qt::AlignLeft | Qt::AlignVCenter, QObject::tr("FINISHES   %1").arg(exteriorFinishSummary(p.exterior)));
            else
                painter.drawText(box, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, QObject::tr("NOTE: %1").arg(detailNote(p)));
            painter.restore();
            return {};
        }
        const bool elec = v.arg == QLatin1String("electrical");
        QString html = QStringLiteral("<b><u>%1</u></b><ol>").arg(elec ? QObject::tr("Electrical Notes") : QObject::tr("General Notes"));
        if (elec) {
            for (const QString &n : electricalNotes(p))
                html += QStringLiteral("<li>%1</li>").arg(n.toHtmlEscaped());
            html += QStringLiteral("</ol><p><b>%1</b><br>%2</p>")
                        .arg(QObject::tr("Legend"),
                             QObject::tr("Duplex outlet: circle with two lines. GFI: ground-fault outlet. S: switch. S3: 3-way switch. "
                                         "Dashed arc: switch leg. Dash-dot arc: 3-way traveller. SD: smoke alarm. Fan: bath exhaust fan."));
            paintHtml(painter, frame, html, fontPt * 1.1, p.layout.tmpl.bodyFont);
            return {};
        }
        if (planSetLook(p)) {
            // As on a drafted cover: numbered notes in as many columns as the frame is wide for.
            const double widthIn = frame.width() / ptPerInch;
            const int columns = std::clamp(int(widthIn / 3.6), 1, 3);
            QString notes = notesInColumnsHtml(QObject::tr("GENERAL NOTES"), generalNotes(p), columns, 7.5);
            if (!p.info.disclaimer.trimmed().isEmpty())
                notes += QStringLiteral("<p style='font-size: 7.5pt'><b>%1</b></p>")
                             .arg(p.info.disclaimer.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>")));
            paintHtmlFitted(painter, frame, QStringLiteral("<div style='font-family: %1'>%2</div>").arg(sheetStyle().font, notes),
                            ptPerInch / 72.0);
            return {};
        }
        for (const QString &n : generalNotes(p))
            html += QStringLiteral("<li>%1</li>").arg(n.toHtmlEscaped());
        html += QStringLiteral("</ol>");
        if (!p.info.disclaimer.trimmed().isEmpty())
            html += QStringLiteral("<p><b>%1</b></p>").arg(p.info.disclaimer.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("</b></p><p><b>")));
        paintHtml(painter, frame, html, fontPt * 1.1, p.layout.tmpl.bodyFont);
        return {};
    }
    case LayoutViewKind::ProjectInfo: {
        // The job's name, its details, the areas and the sheet index.
        QString job;
        for (const InfoField &f : projectInfoFields())
            if (qstrcmp(f.key, "projectName") == 0)
                job = projectInfoValue(p, f);
        if (job.isEmpty())
            job = ctx.title;
        const QString titleFamily = p.layout.tmpl.titleFont.isEmpty() ? QString() : QStringLiteral(" face=\"%1\"").arg(p.layout.tmpl.titleFont);
        QString html = QStringLiteral("<p><font size=6%1 color=\"%2\">%3</font></p><table cellpadding=1>")
                           .arg(titleFamily, p.layout.tmpl.accentColor, job.toHtmlEscaped());
        QString group;
        for (const InfoField &f : projectInfoFields()) {
            if (QString::fromLatin1(f.group) != group) {
                if (!group.isEmpty())
                    html += QStringLiteral("<tr><td colspan=2>&nbsp;</td></tr>");
                group = QString::fromLatin1(f.group);
            }
            const QString v = projectInfoValue(p, f);
            const bool blankLine = QString::fromLatin1(f.group) == QLatin1String("Permits and utilities") || QString::fromLatin1(f.group) == QLatin1String("Team");
            if (v.isEmpty() && !blankLine)
                continue;
            html += QStringLiteral("<tr><td><b>%1:</b>&nbsp;&nbsp;</td><td><b>%2</b></td></tr>")
                        .arg(QObject::tr(f.label).toUpper(), v.isEmpty() ? QStringLiteral("_____________________") : v.toHtmlEscaped());
        }
        const AreaSummary areas = areaSummary(p);
        auto sq = [&](double mm2) { return units::formatArea(mm2, p.unitSystem); };
        html += QStringLiteral("<tr><td colspan=2>&nbsp;</td></tr>");
        for (const AreaLine &a : areas.floors)
            html += QStringLiteral("<tr><td><b>%1:</b></td><td><b>%2</b></td></tr>").arg(a.name.toUpper().toHtmlEscaped(), sq(a.area));
        if (areas.floors.size() > 1)
            html += QStringLiteral("<tr><td><b>%1:</b></td><td><b>%2</b></td></tr>").arg(QObject::tr("TOTAL LIVING"), sq(areas.living));
        if (areas.garage > 0)
            html += QStringLiteral("<tr><td><b>%1:</b></td><td><b>%2</b></td></tr>").arg(QObject::tr("GARAGE"), sq(areas.garage));
        if (areas.porches + areas.decks > 0)
            html += QStringLiteral("<tr><td><b>%1:</b></td><td><b>%2</b></td></tr>").arg(QObject::tr("PORCHES AND DECKS"), sq(areas.porches + areas.decks));
        html += QStringLiteral("<tr><td colspan=2>&nbsp;</td></tr>");
        int n = 0;
        for (const LayoutSheet &sh : p.layout.sheets)
            html += QStringLiteral("<tr><td><b>%1</b></td><td><b>%2</b></td></tr>").arg(sh.title.toUpper().toHtmlEscaped(), sh.number.isEmpty() ? QString::number(++n) : sh.number);
        paintHtml(painter, frame, html + QStringLiteral("</table>"), fontPt * 1.1, p.layout.tmpl.bodyFont);
        return {};
    }
    case LayoutViewKind::SheetList: {
        if (planSetLook(p)) {
            // As on the plan set's cover; a run of pages under one number is listed once.
            QString list = QStringLiteral("<div style='font-family: %2; font-size: 7.5pt'>"
                                          "<p style='font-size: 9pt; margin-bottom: 3px'><b>%1</b></p>"
                                          "<table cellspacing='0' cellpadding='1.5' width='100%' style='border-top: 1px solid #000'>")
                               .arg(QObject::tr("SHEET INDEX"), sheetStyle().font);
            QString last;
            for (const LayoutSheet &sh : p.layout.sheets) {
                if (!sh.number.isEmpty() && sh.number == last)
                    continue;
                last = sh.number;
                // A run of pages ("Schedules (1 of 3)") is listed once, by its name.
                QString title = sh.title;
                title.remove(QRegularExpression(QStringLiteral("\\s*\\(\\d+ of \\d+\\)$")));
                list += QStringLiteral("<tr><td width='22%'><b>%1</b></td><td>%2</td></tr>")
                            .arg(sheetLink(sh.number, sh.number.toHtmlEscaped()), sheetLink(sh.number, title.toUpper().toHtmlEscaped()));
            }
            paintHtmlFitted(painter, frame, list + QStringLiteral("</table></div>"), ptPerInch / 72.0);
            return {};
        }
        QString html = QStringLiteral("<b>%1</b><table cellpadding=2>").arg(QObject::tr("SHEET INDEX"));
        for (const LayoutSheet &sh : p.layout.sheets)
            html += QStringLiteral("<tr><td><b>%1</b></td><td>%2</td></tr>")
                        .arg(sheetLink(sh.number, sh.number.toHtmlEscaped()), sheetLink(sh.number, sh.title.toHtmlEscaped()));
        paintHtml(painter, frame, html + QStringLiteral("</table>"), fontPt * 1.2);
        return {};
    }
    case LayoutViewKind::Text:
        paintHtml(painter, frame, v.arg.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>")), fontPt * 1.2);
        return {};
    case LayoutViewKind::Image: {
        QImage img;
        img.loadFromData(QByteArray::fromBase64(v.arg.toLatin1()));
        if (img.isNull())
            return {};
        QSizeF sz = img.size();
        sz.scale(frame.size(), v.scale == -2 ? Qt::IgnoreAspectRatio : Qt::KeepAspectRatio);
        QRectF r(QPointF(), sz);
        r.moveCenter(frame.center() + QPointF(v.panX, v.panY) * ptPerInch);
        painter.drawImage(r, img);
        return {};
    }
    case LayoutViewKind::Interior: {
        const auto all = interiorElevations(p);
        const int i = v.arg.toInt();
        if (i < 0 || i >= int(all.size()))
            return {};
        const InteriorElevation &e = all[size_t(i)];
        const double u = ptPerInch / 72.0;
        const QSizeF box = frame.size() / u;
        const DrawingScale s = pickScale(v, p.unitSystem, layoutInteriorLargestScale(p.unitSystem), box - QSizeF(16, 8),
                                         [&](double k) { return interiorElevationSize(e, k); });
        const QSizeF size = interiorElevationSize(e, s.ptPerMm);
        painter.save();
        painter.translate(frame.topLeft());
        painter.scale(u, u);
        paintInteriorElevation(painter, QPointF((box.width() - size.width()) / 2 + v.panX * 72, (box.height() - size.height()) / 2 + v.panY * 72), e,
                               s.ptPerMm, i + 1, s.label, p.unitSystem);
        painter.restore();
        return s.label;
    }
    case LayoutViewKind::WallFraming: {
        const auto all = wallFramingElevations(p);
        const int i = v.arg.toInt();
        if (i < 0 || i >= int(all.size()))
            return {};
        const WallFramingElevation &e = all[size_t(i)];
        const double u = ptPerInch / 72.0;
        const QSizeF box = frame.size() / u;
        const DrawingScale s = pickScale(v, p.unitSystem, layoutInteriorLargestScale(p.unitSystem), box - QSizeF(16, 8),
                                         [&](double k) { return wallFramingSize(e, k, p.unitSystem); });
        const QSizeF size = wallFramingSize(e, s.ptPerMm, p.unitSystem);
        painter.save();
        painter.translate(frame.topLeft());
        painter.scale(u, u);
        paintWallFraming(painter, QPointF(8 + v.panX * 72, (box.height() - size.height()) / 2 + v.panY * 72), e, s.ptPerMm, s.label,
                         p.unitSystem);
        painter.restore();
        return s.label;
    }
    case LayoutViewKind::PlumbingRiser: {
        const double u = ptPerInch / 72.0;
        painter.save();
        painter.translate(frame.topLeft());
        painter.scale(u, u);
        paintIsoDiagram(painter, QRectF(QPointF(0, 0), frame.size() / u),
                        v.arg == QLatin1String("water") ? waterDiagram(p) : dwvDiagram(p));
        painter.restore();
        return QObject::tr("Not to scale");
    }
    case LayoutViewKind::Materials: {
        const double u = ptPerInch / 72.0;
        const QString html = MaterialsDialog::html(materialsList(p), ctx.title);
        if (v.page < 0)
            paintHtmlFitted(painter, frame, html, u);
        else
            paintHtmlPage(painter, frame, html, frame.size() / u, v.page, u);
        return {};
    }
    case LayoutViewKind::JobTitle: {
        // The job's name large, the address and client under it, a rule across.
        const double u = ptPerInch / 72.0;
        const PlanSetSettings &ps = p.planSet;
        QString job = ps.projectName;
        if (job.isEmpty())
            for (const InfoField &f : projectInfoFields())
                if (qstrcmp(f.key, "projectName") == 0)
                    job = projectInfoValue(p, f);
        if (job.isEmpty())
            job = ctx.title;
        const QString address = !ps.address.isEmpty() ? ps.address : p.info.address;
        const QString client = !ps.client.isEmpty() ? ps.client : p.info.owner;
        QStringList sub;
        if (!address.isEmpty())
            sub << address;
        if (!client.isEmpty())
            sub << QObject::tr("for %1").arg(client);
        const QSizeF box = frame.size() / u;
        const double pt = std::clamp(box.height() / 2.6, 6.0, 40.0);
        painter.save();
        painter.translate(frame.topLeft());
        painter.scale(u, u);
        QFont f = QGuiApplication::font();
        f.setPointSizeF(pt);
        f.setBold(true);
        painter.setFont(f);
        painter.setPen(Qt::black);
        const double titleH = pt * 1.6;
        painter.drawText(QRectF(0, 0, box.width(), titleH), Qt::AlignLeft | Qt::AlignVCenter, job.toUpper());
        f.setPointSizeF(pt * 0.45);
        f.setBold(false);
        painter.setFont(f);
        painter.drawText(QRectF(0, titleH, box.width(), pt * 0.45 * 1.6), Qt::AlignLeft | Qt::AlignVCenter, sub.join(QStringLiteral("  ·  ")));
        painter.setPen(QPen(Qt::black, 1.5));
        const double y = std::min(box.height() - 1, titleH + pt * 0.45 * 2.2 - 6);
        painter.drawLine(QPointF(0, y), QPointF(box.width(), y));
        painter.restore();
        return {};
    }
    case LayoutViewKind::RoomSizes: {
        QString html;
        if (v.arg == QLatin1String("summary")) {
            // The house in a line, then its areas, for a client cover.
            const LibraryPlan d = describePlan(p);
            html = QStringLiteral("<div style='font-family: sans-serif; font-size: 12pt'><p><b>%1</b></p>").arg(d.summary().toHtmlEscaped());
            html += QStringLiteral("<div style='font-size: 9.5pt'>%1</div></div>").arg(coverProjectDataHtml(p));
        } else {
            html = roomSizesHtml(p, v.level);
        }
        paintHtmlFitted(painter, frame, html, ptPerInch / 72.0);
        return {};
    }
    case LayoutViewKind::ProjectData:
        paintHtmlFitted(painter, frame,
                        planSetLook(p) ? QStringLiteral("<div style='font-family: %1'>%2</div>").arg(sheetStyle().font, coverDataBlockHtml(p))
                                       : QStringLiteral("<div style='font-family: sans-serif; font-size: 9pt'>%1</div>").arg(coverProjectDataHtml(p)),
                        ptPerInch / 72.0);
        return {};
    default:
        return {};
    }
}

// Text in the template's fonts and colours.
struct TemplateText {
    QPainter &painter;
    const LayoutTemplate &t;
    double u;  // painter units per paper point
    QFont font(bool title, double pt, bool bold) const
    {
        QFont f = QGuiApplication::font();  // not whatever was set last
        const QString family = title ? t.titleFont : t.bodyFont;
        if (!family.isEmpty())
            f.setFamily(family);
        f.setPointSizeF(pt * u * t.textScale);
        f.setBold(bold);
        return f;
    }
    void draw(QRectF box, const QString &text, double pt, bool bold, int align = Qt::AlignLeft | Qt::AlignTop, bool title = false,
              bool accent = false) const
    {
        painter.setFont(font(title, pt, bold));
        painter.setPen(accent ? QColor(t.accentColor) : QColor(Qt::black));
        painter.drawText(box, align | Qt::TextWordWrap, text);
    }
    QPen line(double w) const { return QPen(QColor(t.lineColor), w * u * t.lineWeight); }
};

QImage templateLogo(const LayoutTemplate &t)
{
    QImage img;
    if (!t.logo.isEmpty())
        img.loadFromData(t.logo);
    return img;
}

// The logo fitted into `box`, against `align` (left or right).
QRectF paintLogo(QPainter &painter, const QImage &logo, const QRectF &box, Qt::Alignment align)
{
    if (logo.isNull() || box.width() <= 0 || box.height() <= 0)
        return {};
    QSizeF sz = logo.size();
    sz.scale(box.size(), Qt::KeepAspectRatio);
    QRectF r(QPointF(), sz);
    r.moveCenter(box.center());
    if (align & Qt::AlignRight)
        r.moveRight(box.right());
    else if (align & Qt::AlignLeft)
        r.moveLeft(box.left());
    if (align & Qt::AlignTop)
        r.moveTop(box.top());
    painter.drawImage(r, logo);
    return r;
}

struct TitleField { QString caption, value; };
std::vector<TitleField> titleFields(const LayoutPaintContext &ctx)
{
    const Project &p = *ctx.project;
    const PlanSetSettings &ps = p.planSet;
    auto info = [&](const char *key) {
        for (const InfoField &f : projectInfoFields())
            if (qstrcmp(f.key, key) == 0)
                return projectInfoValue(p, f);
        return QString();
    };
    const QString date = ps.date.isEmpty() ? QDate::currentDate().toString(Qt::ISODate) : ps.date;
    QString revision = ps.revision;
    if (!p.info.revisions.empty())
        revision = p.info.revisions.back().number + QStringLiteral("  ") + p.info.revisions.back().date;
    const QString project = info("projectName").isEmpty() ? ctx.title : info("projectName");
    return {
        {QObject::tr("PROJECT"), project},
        {QObject::tr("ADDRESS"), (info("address") + QLatin1Char(' ') + info("cityStateZip")).trimmed()},
        {QObject::tr("OWNER"), info("owner")},
        {QObject::tr("DESIGNER"), info("designer").isEmpty() ? ps.designer : info("designer")},
        {QObject::tr("CONTACT / LICENCE"), ps.contact},
        {QObject::tr("REVISION"), revision},
        {QObject::tr("DATE"), date},
    };
}

void paintTitleBlockStrip(QPainter &painter, const QRectF &r, const LayoutPaintContext &ctx, int index, double ptPerInch)
{
    const Project &p = *ctx.project;
    const LayoutSettings &s = p.layout;
    const LayoutSheet &sheet = s.sheets[size_t(index)];
    const PlanSetSettings &ps = p.planSet;
    const double u = ptPerInch / 72.0;
    const TemplateText T{painter, s.tmpl, u};
    painter.save();
    painter.setPen(T.line(1.2));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(r);
    auto text = [&](QRectF box, const QString &t, double pt, bool bold, int align = Qt::AlignLeft | Qt::AlignTop) {
        T.draw(box, t, pt, bold, align);
    };
    auto rule = [&](QPointF a, QPointF b) {
        painter.setPen(T.line(1.2));
        painter.drawLine(a, b);
    };
    const bool tall = r.height() > r.width();
    const double pad = 6 * u;
    QRectF inner = r.adjusted(pad, pad, -pad, -pad);
    const std::vector<TitleField> fields = titleFields(ctx);
    const QString firm = s.tmpl.firmName.isEmpty() ? ps.company : s.tmpl.firmName;
    const QImage logo = templateLogo(s.tmpl);
    if (tall) {
        double y = inner.top();
        if (!logo.isNull()) {
            const QRectF lr = paintLogo(painter, logo, QRectF(inner.left(), y, inner.width(), inner.width() * 0.5), Qt::AlignHCenter | Qt::AlignTop);
            y = lr.bottom() + 6 * u;
        }
        if (!firm.isEmpty()) {
            T.draw(QRectF(inner.left(), y, inner.width(), 30 * u), firm, 13, true, Qt::AlignLeft | Qt::AlignTop, true, true);
            y += 30 * u * s.tmpl.textScale;
        }
        if (!s.tmpl.firmLine2.isEmpty()) {
            text(QRectF(inner.left(), y, inner.width(), 24 * u), s.tmpl.firmLine2, 8, false);
            y += 24 * u * s.tmpl.textScale;
        }
        rule(QPointF(r.left(), y), QPointF(r.right(), y));
        y += 6 * u;
        for (const TitleField &f : fields) {
            text(QRectF(inner.left(), y, inner.width(), 10 * u), f.caption, 6, false);
            y += 9 * u * s.tmpl.textScale;
            text(QRectF(inner.left(), y, inner.width(), 26 * u), f.value, 9, true);
            y += 26 * u * s.tmpl.textScale;
        }
        if (s.tmpl.showSheetList) {
            rule(QPointF(r.left(), y), QPointF(r.right(), y));
            y += 6 * u;
            text(QRectF(inner.left(), y, inner.width(), 10 * u), QObject::tr("SHEET INDEX"), 6, false);
            y += 11 * u;
            for (const LayoutSheet &sh : s.sheets) {
                if (y > r.bottom() - 120 * u)
                    break;
                text(QRectF(inner.left(), y, inner.width(), 10 * u), QStringLiteral("%1   %2").arg(sh.number, sh.title), 6.5, false);
                y += 10 * u * s.tmpl.textScale;
            }
        }
        // Sheet title and number at the foot of the strip.
        const double foot = r.bottom() - 110 * u;
        rule(QPointF(r.left(), foot), QPointF(r.right(), foot));
        T.draw(QRectF(inner.left(), foot + 6 * u, inner.width(), 34 * u), sheet.title.toUpper(), 10, true, Qt::AlignLeft | Qt::AlignTop, true);
        rule(QPointF(r.left(), foot + 44 * u), QPointF(r.right(), foot + 44 * u));
        text(QRectF(inner.left(), foot + 48 * u, inner.width(), 10 * u), QObject::tr("SHEET"), 6, false);
        T.draw(QRectF(inner.left(), foot + 56 * u, inner.width(), 40 * u), sheet.number, 28, true, Qt::AlignHCenter | Qt::AlignTop, true, true);
        text(QRectF(inner.left(), r.bottom() - 14 * u, inner.width(), 10 * u),
             QObject::tr("%1 of %2").arg(index + 1).arg(s.sheets.size()), 6.5, false, Qt::AlignRight | Qt::AlignTop);
    } else {
        // Across the bottom: logo and firm, the fields in columns, then title and number.
        const double numW = std::min(inner.width() * 0.16, 120 * u), firmW = std::min(inner.width() * 0.2, 160 * u);
        double fx0 = inner.left();
        if (!logo.isNull()) {
            const QRectF lr = paintLogo(painter, logo, QRectF(fx0, inner.top(), firmW * 0.8, inner.height()), Qt::AlignLeft | Qt::AlignVCenter);
            fx0 = lr.right() + pad;
        }
        T.draw(QRectF(fx0, inner.top(), firmW, inner.height() * 0.5), firm, 11, true, Qt::AlignLeft | Qt::AlignTop, true, true);
        text(QRectF(fx0, inner.top() + inner.height() * 0.5, firmW, inner.height() * 0.5), s.tmpl.firmLine2, 7, false);
        const double fx = fx0 + firmW + pad, fw = inner.right() - fx - numW - pad - inner.width() * 0.22;
        const int cols = 4;
        for (size_t i = 0; i < fields.size(); ++i) {
            const double cx = fx + fw / cols * double(i % cols), cy = inner.top() + inner.height() / 2 * double(i / cols);
            text(QRectF(cx, cy, fw / cols - 4 * u, 9 * u), fields[i].caption, 5.5, false);
            text(QRectF(cx, cy + 8 * u, fw / cols - 4 * u, inner.height() / 2 - 8 * u), fields[i].value, 7.5, true);
        }
        const double tx = fx + fw + pad;
        T.draw(QRectF(tx, inner.top(), inner.width() * 0.22, inner.height()), sheet.title.toUpper(), 9, true,
               Qt::AlignLeft | Qt::AlignVCenter, true);
        rule(QPointF(r.right() - numW - pad, r.top()), QPointF(r.right() - numW - pad, r.bottom()));
        T.draw(QRectF(r.right() - numW, inner.top(), numW - pad, inner.height() * 0.75), sheet.number, 22, true, Qt::AlignCenter, true, true);
        text(QRectF(r.right() - numW, inner.top() + inner.height() * 0.7, numW - pad, inner.height() * 0.3),
             QObject::tr("%1 of %2").arg(index + 1).arg(s.sheets.size()), 6, false, Qt::AlignCenter);
    }
    painter.restore();
}

// A header across the top: the job's name large with a double rule under it
// and the sheet's title, the logo and firm details to the right; the sheet
// number large in the bottom right corner.
void paintTitleBlockHeader(QPainter &painter, const QRectF &r, const QRectF &sheetInside, const LayoutPaintContext &ctx, int index,
                           double ptPerInch)
{
    const Project &p = *ctx.project;
    const LayoutSettings &s = p.layout;
    const LayoutSheet &sheet = s.sheets[size_t(index)];
    const double u = ptPerInch / 72.0;
    const TemplateText T{painter, s.tmpl, u};
    painter.save();
    const std::vector<TitleField> fields = titleFields(ctx);
    const QString job = fields.front().value;
    const double pad = 0.15 * ptPerInch;
    // The job's name.
    const QFont jobFont = T.font(true, 34, false);
    painter.setFont(jobFont);
    painter.setPen(QColor(s.tmpl.accentColor));
    const QFontMetricsF fm(jobFont);
    const QRectF jobBox(r.left() + pad, r.top() + pad * 0.6, r.width() * 0.6, fm.height());
    painter.drawText(jobBox, Qt::AlignLeft | Qt::AlignVCenter, job);
    const double ruleY = jobBox.bottom() + 2 * u, ruleW = std::min(r.width() * 0.45, fm.horizontalAdvance(job) + 1.8 * ptPerInch);
    painter.setPen(T.line(0.8));
    painter.drawLine(QPointF(r.left() + pad, ruleY), QPointF(r.left() + pad + ruleW, ruleY));
    painter.drawLine(QPointF(r.left() + pad * 0.3, ruleY + 3 * u), QPointF(r.left() + pad + ruleW * 0.98, ruleY + 3 * u));
    // The sheet's title under it.
    T.draw(QRectF(r.left() + pad, ruleY + 10 * u, r.width() * 0.6, 20 * u), sheet.title.toUpper(), 11, false,
           Qt::AlignLeft | Qt::AlignTop, true);
    // Logo and firm to the right.
    const QImage logo = templateLogo(s.tmpl);
    const double rightW = std::min(3.4 * ptPerInch, r.width() * 0.3);
    QRectF right(r.right() - rightW - pad * 0.3, r.top() + pad * 0.3, rightW, r.height() - pad * 0.6);
    double y = right.top();
    if (!logo.isNull()) {
        const QRectF lr = paintLogo(painter, logo, QRectF(right.left(), y, right.width(), right.height() * 0.62), Qt::AlignRight | Qt::AlignTop);
        y = lr.bottom() + 3 * u;
    } else {
        const QString firm = s.tmpl.firmName.isEmpty() ? p.planSet.company : s.tmpl.firmName;
        T.draw(QRectF(right.left(), y, right.width(), right.height() * 0.5), firm, 14, true, Qt::AlignRight | Qt::AlignTop, true, true);
        y += right.height() * 0.5;
    }
    T.draw(QRectF(right.left(), y, right.width(), right.bottom() - y), s.tmpl.firmLine2, 6.5, true, Qt::AlignRight | Qt::AlignTop);
    // Sheet number, bottom right.
    const QFont numFont = T.font(false, 30, false);
    painter.setFont(numFont);
    painter.setPen(QColor(s.tmpl.accentColor));
    const QRectF numBox(sheetInside.right() - 1.6 * ptPerInch, sheetInside.bottom() - 0.75 * ptPerInch, 1.5 * ptPerInch, 0.7 * ptPerInch);
    painter.drawText(numBox, Qt::AlignRight | Qt::AlignVCenter, sheet.number);
    painter.restore();
}

// The border: one line, two, or two that run past the corners.
void paintBorder(QPainter &painter, const QRectF &r, const LayoutTemplate &t, double ptPerInch)
{
    const double u = ptPerInch / 72.0;
    const QPen pen(QColor(t.lineColor), 1.6 * u * t.lineWeight);
    painter.save();
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    switch (t.border) {
    case BorderStyle::None: break;
    case BorderStyle::Single: painter.drawRect(r); break;
    case BorderStyle::Double: {
        painter.drawRect(r);
        const double g = 0.08 * ptPerInch;
        painter.setPen(QPen(QColor(t.lineColor), 0.7 * u * t.lineWeight));
        painter.drawRect(r.adjusted(g, g, -g, -g));
        break;
    }
    case BorderStyle::Crossed: {
        // Each side two lines, running on past the corners like a drafted sheet.
        const double g = 0.07 * ptPerInch, over = 0.35 * ptPerInch;
        painter.setPen(QPen(QColor(t.lineColor), 0.9 * u * t.lineWeight));
        for (double k : {0.0, g}) {
            painter.drawLine(QPointF(r.left() - over + k * 3, r.top() + k), QPointF(r.right() - r.width() * 0.25, r.top() + k));
            painter.drawLine(QPointF(r.left() + r.width() * 0.25, r.bottom() - k), QPointF(r.right() + over - k * 3, r.bottom() - k));
            painter.drawLine(QPointF(r.left() + k, r.top() - over + k * 3), QPointF(r.left() + k, r.top() + r.height() * 0.75));
            painter.drawLine(QPointF(r.right() - k, r.top() + r.height() * 0.25), QPointF(r.right() - k, r.bottom() + over - k * 3));
        }
        break;
    }
    }
    painter.restore();
}

// The logo, faint, repeated over the sheet.
void paintWatermark(QPainter &painter, const QRectF &r, const LayoutTemplate &t, double ptPerInch)
{
    const QImage logo = templateLogo(t);
    if (!t.watermark || logo.isNull())
        return;
    painter.save();
    painter.setClipRect(r);
    painter.setOpacity(t.watermarkOpacity);
    const double w = 3.6 * ptPerInch;
    QSizeF sz = logo.size();
    sz.scale(QSizeF(w, w), Qt::KeepAspectRatio);
    const double stepX = w * 1.25, stepY = sz.height() * 3.2;
    int row = 0;
    for (double y = r.top() + stepY * 0.2; y < r.bottom(); y += stepY, ++row)
        for (double x = r.left() - (row % 2) * stepX / 2; x < r.right(); x += stepX)
            painter.drawImage(QRectF(QPointF(x, y), sz), logo);
    painter.restore();
}

// The key plan: the house's rooms in outline, what the sheet covers filled in, and
// heavy marks for an elevation's side or a section's cut, fitted into `box`.
void paintKeyPlan(QPainter &painter, const QRectF &box, const KeyPlan &k)
{
    if (k.empty() || box.width() <= 4 || box.height() <= 4)
        return;
    auto pathOf = [](const std::vector<Polygon> &polys) {
        QPainterPath all;
        for (const Polygon &poly : polys) {
            QPainterPath one;
            QPolygonF q;
            for (Vec2 v : poly)
                q << ::toScene(v);
            one.addPolygon(q);
            one.closeSubpath();
            all = all.united(one);
        }
        return all.simplified();
    };
    const QPainterPath outline = pathOf(k.outline);
    QRectF r = outline.boundingRect();
    for (const auto &[a, b] : k.marks)
        r |= QRectF(::toScene(a), ::toScene(b)).normalized();
    if (r.width() <= 0 || r.height() <= 0)
        return;
    const double s = std::min(box.width() / r.width(), box.height() / r.height()) * 0.92;
    QTransform t;
    t.translate(box.center().x(), box.center().y());
    t.scale(s, s);
    t.translate(-r.center().x(), -r.center().y());
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(Qt::black, 0.6));
    painter.setBrush(k.whole ? QColor(150, 150, 150) : QColor(Qt::white));
    painter.drawPath(t.map(outline));
    if (!k.covered.empty()) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(110, 110, 110));
        painter.drawPath(t.map(pathOf(k.covered)));
        // The rooms' own lines, faint, so it reads as a plan.
        painter.setPen(QPen(QColor(235, 235, 235), 0.35));
        painter.setBrush(Qt::NoBrush);
        for (const Polygon &poly : k.covered) {
            QPolygonF q;
            for (Vec2 v : poly)
                q << t.map(::toScene(v));
            painter.drawPolygon(q);
        }
        painter.setPen(QPen(Qt::black, 0.6));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(t.map(outline));
    }
    painter.setPen(QPen(Qt::black, 2.0, Qt::SolidLine, Qt::FlatCap));
    for (const auto &[a, b] : k.marks)
        painter.drawLine(t.map(::toScene(a)), t.map(::toScene(b)));
    painter.restore();
}

// A graphic scale: alternate black and white blocks with their lengths, so a
// sheet printed at another size can still be measured. `left` is its bottom-left.
// Returns its width.
double paintScaleBar(QPainter &painter, QPointF left, double ptPerMm, units::System system, double u, double maxWidth)
{
    if (ptPerMm <= 0)
        return 0;
    // A step of a round length, four steps at most `maxWidth` long.
    const bool metric = system == units::System::Metric;
    const std::vector<double> stepsFt{1, 2, 4, 5, 10, 20, 25, 50, 100}, stepsM{0.5, 1, 2, 5, 10, 20, 50};
    double step = 0;
    for (double v : metric ? stepsM : stepsFt) {
        const double mm = metric ? v * 1000 : units::feet(v);
        step = mm;
        if (mm * ptPerMm * 4 >= std::min(maxWidth, 140.0 * u) * 0.55)
            break;
    }
    const int n = 4;
    const double w = step * ptPerMm, h = 3.2 * u;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    QFont f = sheetStyle().draftingFont(5.5 * u);
    painter.setFont(f);
    painter.setPen(QPen(Qt::black, 0.5 * u));
    for (int i = 0; i < n; ++i) {
        painter.setBrush(i % 2 ? Qt::white : Qt::black);
        painter.drawRect(QRectF(left.x() + i * w, left.y() - h, w, h));
    }
    auto label = [&](double mm) {
        if (metric)
            return QStringLiteral("%1 m").arg(mm / 1000, 0, 'g', 3);
        return QStringLiteral("%1'").arg(int(std::round(mm / units::kMmPerFoot)));
    };
    for (int i = 0; i <= n; ++i) {
        if (i == 3)
            continue;  // 0, 1, 2 and 4 steps: room for the numbers
        const QString t = i == 0 ? QStringLiteral("0") : label(step * i);
        painter.drawText(QRectF(left.x() + i * w - 20 * u, left.y() - h - 9 * u, 40 * u, 8 * u), Qt::AlignHCenter | Qt::AlignBottom, t);
    }
    painter.restore();
    return w * n;
}

// A north arrow: a circle with a half-filled arrow and N, turned to the site's north.
void paintNorthArrow(QPainter &painter, QPointF c, double r, double degrees, double u)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(c);
    painter.setPen(QPen(Qt::black, 0.6 * u));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(QPointF(), r, r);
    painter.rotate(degrees);
    QPolygonF leftHalf, rightHalf;
    leftHalf << QPointF(0, -r * 1.15) << QPointF(-r * 0.42, r * 0.6) << QPointF(0, r * 0.3);
    rightHalf << QPointF(0, -r * 1.15) << QPointF(r * 0.42, r * 0.6) << QPointF(0, r * 0.3);
    painter.setBrush(Qt::black);
    painter.drawPolygon(leftHalf);
    painter.setBrush(Qt::white);
    painter.drawPolygon(rightHalf);
    painter.setFont(sheetStyle().draftingFont(6.5 * u, true));
    painter.setPen(Qt::black);
    painter.drawText(QRectF(-r, -r * 2.25, 2 * r, r * 1.0), Qt::AlignCenter, QStringLiteral("N"));
    painter.restore();
}

} // namespace

std::vector<QRectF> paintLayoutSheet(QPainter &painter, QPointF origin, double ptPerInch, const LayoutPaintContext &ctx, int index,
                                     std::vector<QString> *drawnScales)
{
    std::vector<QRectF> frames;
    const Project &p = *ctx.project;
    const LayoutSettings &s = p.layout;
    if (index < 0 || index >= int(s.sheets.size()))
        return frames;
    const auto [W, H] = layoutSheetSize(s);
    auto R = [&](double x, double y, double w, double h) {
        return QRectF(origin.x() + x * ptPerInch, origin.y() + y * ptPerInch, w * ptPerInch, h * ptPerInch);
    };
    const double u = ptPerInch / 72.0;
    PrintColors light;
    DimensionColor dims(s.tmpl.dimensionColor.isEmpty() ? QColor() : QColor(s.tmpl.dimensionColor));
    const SheetStyleScope sheetScope(sheetStyleFor(s.tmpl));
    const SheetStyle &style = sheetStyle();
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    if (style.fixedText) {
        QFont f = painter.font();
        f.setFamily(style.font);
        painter.setFont(f);
    }
    // Printing one PDF layer: the paper, title block and the drawings that are not plans go on the
    // first; the plans' parts on the others.
    const int pdfLayer = currentPdfLayer();
    const bool sheetParts = pdfLayer < 0 || pdfLayer == int(PdfLayer::Sheet);
    const QRectF inside = R(s.tmpl.margin, s.tmpl.margin, W - 2 * s.tmpl.margin, H - 2 * s.tmpl.margin);
    const LayoutRect tb = layoutTitleBlockArea(s);
    if (sheetParts) {
        painter.fillRect(R(0, 0, W, H), Qt::white);
        paintWatermark(painter, inside, s.tmpl, ptPerInch);
        paintBorder(painter, inside, s.tmpl, ptPerInch);
        if (s.tmpl.style == TitleBlockStyle::Header)
            paintTitleBlockHeader(painter, R(tb.x, tb.y, tb.w, tb.h), inside, ctx, index, ptPerInch);
        else if (s.tmpl.style != TitleBlockStyle::PlanSet)
            paintTitleBlockStrip(painter, R(tb.x, tb.y, tb.w, tb.h), ctx, index, ptPerInch);
    }
    QStringList scales;  // each scaled view's scale, for the plan set's title block
    int titled = 0;      // views with a title so far: their bubble numbers
    for (const LayoutView &v : s.sheets[size_t(index)].views) {
        const QRectF frame = R(v.x, v.y, v.w, v.h);
        frames.push_back(frame);
        painter.save();
        painter.setClipRect(frame);
        painter.setPen(Qt::black);
        g_planPaperScale = 0;
        if (!sheetParts && !isPlanKind(v.kind)) {
            painter.restore();
            continue;
        }
        const QString scale = paintView(painter, frame, v, ctx, ptPerInch);
        const double planScale = isPlanKind(v.kind) ? g_planPaperScale : 0;  // paper points per mm, for the scale bar
        painter.restore();
        if (!sheetParts)
            continue;
        // A scale bar and north arrow with every plan: beside its title, or in the frame's corner.
        auto planMarks = [&](QPointF barLeft, double room) {
            if (planScale <= 0)
                return;
            const bool north = v.kind != LayoutViewKind::Site;  // the site plan has its own
            const double arrowR = 9 * u;
            const double bar = paintScaleBar(painter, barLeft, planScale * u, p.unitSystem, u, room - (north ? 3 * arrowR : 0));
            if (north && bar > 0)
                paintNorthArrow(painter, QPointF(barLeft.x() + bar + 10 * u + arrowR, barLeft.y() - arrowR * 0.55), arrowR,
                                p.site.northAngle, u);
        };
        if (!scale.isEmpty() && !scales.contains(scale))
            scales << scale;
        if (drawnScales)
            drawnScales->push_back(scale);
        const QString title = layoutViewTitle(p, v);
        if (v.showTitle && !title.isEmpty()) {
            ++titled;
            painter.save();
            QFont font = painter.font();
            if (!s.tmpl.bodyFont.isEmpty())
                font.setFamily(s.tmpl.bodyFont);
            const QColor ink(s.tmpl.lineColor);
            if (s.tmpl.titleBubbles) {
                // A drafting title: a bubble with the view's number over the sheet's, the name on a
                // heavy rule, the scale under it.
                // On a sheet with fixed text heights the title is 1/4" where the drawing is wide enough for it.
                const double titlePt = style.fixedText ? (frame.width() >= 6 * ptPerInch ? SheetStyle::kTitlePt : 11.0) : 10.0;
                const double r = (style.fixedText ? std::max(13.0, titlePt * 0.85) : 13.0) * u * s.tmpl.textScale;
                const QPointF c(frame.left() + r + 1 * u, frame.bottom() + 4 * u + r);
                painter.setPen(QPen(ink, 1.0 * u * s.tmpl.lineWeight));
                painter.setBrush(Qt::white);
                painter.drawEllipse(c, r, r);
                painter.drawLine(QPointF(c.x() - r, c.y()), QPointF(c.x() + r, c.y()));
                font.setBold(true);
                font.setPointSizeF(9 * u * s.tmpl.textScale);
                painter.setFont(font);
                painter.setPen(QColor(s.tmpl.accentColor));
                painter.drawText(QRectF(c.x() - r, c.y() - r, 2 * r, r), Qt::AlignCenter, QString::number(titled));
                font.setPointSizeF(5.5 * u * s.tmpl.textScale);
                font.setBold(false);
                painter.setFont(font);
                painter.drawText(QRectF(c.x() - r, c.y(), 2 * r, r * 0.9), Qt::AlignCenter, s.sheets[size_t(index)].number);
                font.setPointSizeF(titlePt * u * s.tmpl.textScale);
                font.setBold(true);
                painter.setFont(font);
                painter.setPen(Qt::black);
                const double tx = c.x() + r + 5 * u, maxW = std::max(10 * u, frame.right() - tx);
                const QString upper = QFontMetricsF(font).elidedText(title.toUpper(), Qt::ElideRight, maxW);
                const double th = std::max(r, QFontMetricsF(font).height());
                const QRectF t(tx, c.y() - th, maxW, th - 1 * u);
                painter.drawText(t, Qt::AlignLeft | Qt::AlignBottom, upper);
                const double tw = QFontMetricsF(font).horizontalAdvance(upper);
                painter.setPen(QPen(ink, 1.8 * u * s.tmpl.lineWeight));
                painter.drawLine(QPointF(c.x() + r, c.y()), QPointF(tx + std::min(maxW, std::max(tw + 18 * u, 1.6 * ptPerInch)), c.y()));
                double used = tw;
                if (!scale.isEmpty()) {
                    font.setPointSizeF(7 * u * s.tmpl.textScale);
                    font.setBold(false);
                    painter.setFont(font);
                    painter.setPen(Qt::black);
                    painter.drawText(QRectF(tx, c.y() + 1.5 * u, maxW, r), Qt::AlignLeft | Qt::AlignTop, QObject::tr("SCALE: %1").arg(scale));
                    used = std::max(used, QFontMetricsF(font).horizontalAdvance(QObject::tr("SCALE: %1").arg(scale)));
                }
                const double barX = tx + std::max(used + 18 * u, 1.6 * ptPerInch + 12 * u);
                planMarks(QPointF(barX, c.y() + r * 0.55), frame.right() - barX);
            } else {
                planMarks(QPointF(frame.right() - 2.6 * ptPerInch, frame.bottom() - 4 * u), 2.5 * ptPerInch);
                font.setPointSizeF(9 * u * s.tmpl.textScale);
                font.setBold(true);
                painter.setFont(font);
                painter.setPen(QPen(Qt::black, 1.0 * u));
                const QRectF t(frame.left(), frame.bottom() + 3 * u, frame.width(), 14 * u);
                painter.drawText(t, Qt::AlignLeft | Qt::AlignVCenter, title.toUpper());
                const double tw = painter.fontMetrics().horizontalAdvance(title.toUpper());
                painter.drawLine(QPointF(t.left(), t.bottom() + 1 * u), QPointF(t.left() + std::min(tw, t.width()), t.bottom() + 1 * u));
                if (!scale.isEmpty()) {
                    font.setPointSizeF(7 * u * s.tmpl.textScale);
                    font.setBold(false);
                    painter.setFont(font);
                    painter.drawText(QRectF(t.left(), t.bottom() + 2 * u, t.width(), 10 * u), Qt::AlignLeft | Qt::AlignVCenter,
                                     QObject::tr("SCALE: %1").arg(scale));
                }
            }
            painter.restore();
        } else {
            planMarks(QPointF(frame.right() - 2.6 * ptPerInch, frame.bottom() - 4 * u), 2.5 * ptPerInch);
        }
    }
    if (s.tmpl.style == TitleBlockStyle::PlanSet && sheetParts) {
        const LayoutSheet &sheet = s.sheets[size_t(index)];
        const QString scale = scales.isEmpty() ? QObject::tr("None") : scales.size() == 1 ? scales.front() : QObject::tr("As noted");
        painter.setPen(Qt::black);
        TitleBlockExtras extras;
        extras.project = &p;
        extras.sheet = index + 1;
        extras.sheets = int(s.sheets.size());
        const KeyPlan key = keyPlanFor(p, sheet);
        if (!key.empty())
            extras.keyPlan = [&key](QPainter &kp, const QRectF &box) { paintKeyPlan(kp, box, key); };
        paintPlanSetTitleBlock(painter, R(tb.x, tb.y, tb.w, tb.h), p.planSet, ctx.title, sheet.number, sheet.title, QObject::tr("Scale"), scale,
                               extras);
    }
    painter.restore();
    return frames;
}

bool exportLayoutPdf(const LayoutPaintContext &ctx, const QString &path, QString *error, const std::vector<int> &only)
{
    const Project &p = *ctx.project;
    if (p.layout.sheets.empty()) {
        if (error)
            *error = QObject::tr("There are no sheets in the layout yet.");
        return false;
    }
    // Every sheet, or the ones picked, in the set's order.
    std::vector<int> sheets;
    for (int i = 0; i < int(p.layout.sheets.size()); ++i)
        if (only.empty() || std::find(only.begin(), only.end(), i) != only.end())
            sheets.push_back(i);
    if (sheets.empty()) {
        if (error)
            *error = QObject::tr("None of the sheets picked are in the set.");
        return false;
    }
    const auto [W, H] = layoutSheetSize(p.layout);
    // With PDF layers each sheet is printed once a layer, then the pages are folded together.
    const bool layered = p.layout.tmpl.pdfLayers;
    const QString writePath = layered ? path + QStringLiteral(".layers.tmp") : path;
    QPdfWriter pdf(writePath);
    pdf.setResolution(72);
    pdf.setPageSize(QPageSize(QSizeF(W, H), QPageSize::Inch, layoutPaper(p.layout.paper).name, QPageSize::ExactMatch));
    pdf.setPageOrientation(QPageLayout::Portrait);
    pdf.setPageMargins(QMarginsF(0, 0, 0, 0));
    pdf.setTitle(QStringLiteral("%1 - %2").arg(jobNameForFiles(p, ctx.title), layoutSetName(p.layout)));
    pdf.setCreator(QStringLiteral("HewnHome"));
    QPainter painter;
    if (!painter.begin(&pdf)) {
        if (error)
            *error = QObject::tr("Could not write %1.").arg(path);
        return false;
    }
    pdflinks::start();
    bool first = true;
    for (size_t page = 0; page < sheets.size(); ++page) {
        const int i = sheets[page];
        pdflinks::setPage(int(page));  // the sheet's page in the finished PDF, layers folded together
        if (!layered) {
            if (!first)
                pdf.newPage();
            first = false;
            paintLayoutSheet(painter, QPointF(0, 0), 72.0, ctx, i);
            continue;
        }
        const bool plans = std::any_of(p.layout.sheets[size_t(i)].views.begin(), p.layout.sheets[size_t(i)].views.end(),
                                       [](const LayoutView &v) { return isPlanKind(v.kind); });
        for (int layer = 0; layer < kPdfLayerCount; ++layer) {
            if (!first)
                pdf.newPage();
            first = false;
            if (layer > 0 && !plans)
                continue;  // nothing on it: an empty page
            const PdfLayerScope scope(layer);
            paintLayoutSheet(painter, QPointF(0, 0), 72.0, ctx, i);
        }
    }
    painter.end();
    const std::vector<pdflinks::Link> found = pdflinks::finish();
    if (layered) {
        const bool ok = addPdfLayers(writePath, path, error);
        QFile::remove(writePath);
        if (!ok)
            return false;
    }
    // Clickable: a bookmark a sheet, and the sheet index and callouts jump to their sheets.
    std::vector<PdfBookmark> bookmarks;
    std::map<QString, int> pages;
    for (size_t page = 0; page < sheets.size(); ++page) {
        const LayoutSheet &sh = p.layout.sheets[size_t(sheets[page])];
        bookmarks.push_back({sh.number.isEmpty() ? sh.title : QStringLiteral("%1  %2").arg(sh.number, sh.title), int(page)});
        if (!sh.number.trimmed().isEmpty() && !pages.count(sh.number.trimmed()))
            pages[sh.number.trimmed()] = int(page);
        // "view:section" finds the first sheet with that kind of view.
        for (const LayoutView &v : sh.views) {
            const QString key = QStringLiteral("view:") + layoutViewKindKey(v.kind);
            if (!pages.count(key))
                pages[key] = int(page);
        }
    }
    std::vector<PdfLink> links;
    for (const pdflinks::Link &l : found)
        if (const auto t = pages.find(l.sheet); t != pages.end() && t->second != l.page &&
            std::none_of(links.begin(), links.end(), [&](const PdfLink &o) { return o.page == l.page && o.rect == l.rect; }))
            links.push_back({l.page, l.rect, t->second});  // once, if a sheet is painted more than once
    QString navError;
    if (!addPdfNavigation(path, bookmarks, links, pages, &navError))
        qWarning("PDF bookmarks and links not added: %s", qPrintable(navError));
    return true;
}

bool addPdfLayers(const QString &layeredPath, const QString &path, QString *error)
{
    return mergePdfLayers(layeredPath, path, pdfLayerNames(), error);
}
