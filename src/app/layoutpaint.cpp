#include "layoutpaint.h"

#include "elevation.h"
#include "layout.h"
#include "planscene.h"
#include "planset.h"
#include "schedule.h"
#include "section.h"
#include "details.h"
#include "sectionview.h"
#include "theme.h"

#include <QDate>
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

namespace {

// The scale for a drawing `size` (model mm) in a frame of `frame` points.
LayoutViewScale chooseScale(const LayoutView &v, QSizeF size, QSizeF frame, units::System system, double ptPerInch)
{
    const auto scales = layoutScales(system);
    const double unit = ptPerInch / 72.0;  // points on this painter per paper point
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
           k == LayoutViewKind::Plumbing || k == LayoutViewKind::Hvac;
}

// Rich text fitted to the frame's width, shrunk if it runs too long.
void paintHtml(QPainter &painter, const QRectF &frame, const QString &html, double fontPt)
{
    QTextDocument doc;
    QFont font = painter.font();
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
        ctx.scene->setMode(planModeOf(v.kind));
        ctx.scene->rebuild(copy);
        const QRectF bounds = planBounds(ctx.scene);
        if (bounds.isEmpty())
            return {};
        const double margin = units::feet(3);
        const LayoutViewScale s = chooseScale(v, bounds.adjusted(-margin, -margin, margin, margin).size(), frame.size(), p.unitSystem, ptPerInch);
        QRectF source(QPointF(), frame.size() / s.ptPerMm);
        source.moveCenter(bounds.center() - QPointF(v.panX, v.panY) * (ptPerInch / s.ptPerMm));
        // Labels on the plan keep a fixed size in device units, so they are
        // drawn as if on paper (72 to the inch). On paper that is direct; on
        // screen through a picture whose pixel ratio carries the zoom.
        const double u = ptPerInch / 72.0;
        ctx.scene->setPrintMode(true);
        if (std::abs(u - 1.0) < 1e-6) {
            ctx.scene->render(&painter, frame, source, Qt::IgnoreAspectRatio);
        } else {
            const qreal dpr = painter.device() ? painter.device()->devicePixelRatioF() : 1.0;
            QImage img((frame.size() * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
            if (!img.isNull()) {
                img.setDevicePixelRatio(u * dpr);
                img.fill(Qt::transparent);
                QPainter ip(&img);
                ip.setRenderHint(QPainter::Antialiasing);
                ctx.scene->render(&ip, QRectF(QPointF(), frame.size() / u), source, Qt::IgnoreAspectRatio);
                ip.end();
                painter.drawImage(frame, img);
            }
        }
        ctx.scene->setPrintMode(false);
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
        const double marks = 170 * ptPerInch / 72.0;  // the height marks to the right, in points
        const LayoutViewScale s = chooseScale(v, QSizeF(probe.width() + 2 * ground, probe.height() + units::feet(2)),
                                              QSizeF(frame.width() - marks, frame.height()), p.unitSystem, ptPerInch);
        const double res = std::min(0.06, s.ptPerMm * 3);  // pixels per mm, sharp enough to print
        const Elevation e = renderElevation(p, facing, std::max(res, 0.004));
        const double drawW = (e.width() + 2 * ground) * s.ptPerMm + marks;
        const QPointF origin(frame.center().x() - drawW / 2 + ground * s.ptPerMm + v.panX * ptPerInch,
                             frame.center().y() - e.height() * s.ptPerMm / 2 + v.panY * ptPerInch);
        paintElevation(painter, origin, s.ptPerMm, e, p, fontPt * 1.2);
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
            d = wallSectionDetail(p);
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
        const QImage &img = ctx.pictures.front();
        QSizeF sz = img.size();
        sz.scale(frame.size(), Qt::KeepAspectRatio);
        QRectF r(QPointF(), sz);
        r.moveCenter(frame.center());
        painter.drawImage(r, img);
        return {};
    }
    case LayoutViewKind::Schedules:
        paintHtml(painter, frame, schedulesHtml(p, ctx.title), fontPt);
        return {};
    case LayoutViewKind::Notes: {
        QString html = QStringLiteral("<b>%1</b><ol>").arg(QObject::tr("GENERAL NOTES"));
        for (const QString &n : generalNotes(p))
            html += QStringLiteral("<li>%1</li>").arg(n.toHtmlEscaped());
        paintHtml(painter, frame, html + QStringLiteral("</ol>"), fontPt * 1.1);
        return {};
    }
    case LayoutViewKind::SheetList: {
        QString html = QStringLiteral("<b>%1</b><table cellpadding=2>").arg(QObject::tr("SHEET INDEX"));
        for (const LayoutSheet &sh : p.layout.sheets)
            html += QStringLiteral("<tr><td><b>%1</b></td><td>%2</td></tr>").arg(sh.number.toHtmlEscaped(), sh.title.toHtmlEscaped());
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
    default:
        return {};
    }
}

void paintTitleBlockStrip(QPainter &painter, const QRectF &r, const LayoutPaintContext &ctx, int index, double ptPerInch)
{
    const Project &p = *ctx.project;
    const LayoutSettings &s = p.layout;
    const LayoutSheet &sheet = s.sheets[size_t(index)];
    const PlanSetSettings &ps = p.planSet;
    const double u = ptPerInch / 72.0;
    painter.save();
    painter.setPen(QPen(Qt::black, 1.2 * u));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(r);
    QFont font = painter.font();
    auto text = [&](QRectF box, const QString &t, double pt, bool bold, int align = Qt::AlignLeft | Qt::AlignTop) {
        font.setPointSizeF(pt * u);
        font.setBold(bold);
        painter.setFont(font);
        painter.drawText(box, align | Qt::TextWordWrap, t);
    };
    const bool tall = r.height() > r.width();
    const double pad = 6 * u;
    QRectF inner = r.adjusted(pad, pad, -pad, -pad);
    struct Field { QString caption, value; };
    const QString date = ps.date.isEmpty() ? QDate::currentDate().toString(Qt::ISODate) : ps.date;
    const std::vector<Field> fields = {
        {QObject::tr("PROJECT"), ps.projectName.isEmpty() ? ctx.title : ps.projectName},
        {QObject::tr("ADDRESS"), ps.address},
        {QObject::tr("CLIENT"), ps.client},
        {QObject::tr("DESIGNER"), ps.designer.isEmpty() ? ps.company : ps.designer},
        {QObject::tr("CONTACT / LICENCE"), ps.contact},
        {QObject::tr("REVISION"), ps.revision},
        {QObject::tr("DATE"), date},
    };
    const QString firm = s.tmpl.firmName.isEmpty() ? ps.company : s.tmpl.firmName;
    if (tall) {
        double y = inner.top();
        if (!firm.isEmpty()) {
            text(QRectF(inner.left(), y, inner.width(), 30 * u), firm, 13, true);
            y += 30 * u;
        }
        if (!s.tmpl.firmLine2.isEmpty()) {
            text(QRectF(inner.left(), y, inner.width(), 24 * u), s.tmpl.firmLine2, 8, false);
            y += 24 * u;
        }
        painter.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
        y += 6 * u;
        for (const Field &f : fields) {
            text(QRectF(inner.left(), y, inner.width(), 10 * u), f.caption, 6, false);
            y += 9 * u;
            text(QRectF(inner.left(), y, inner.width(), 26 * u), f.value, 9, true);
            y += 26 * u;
        }
        if (s.tmpl.showSheetList) {
            painter.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
            y += 6 * u;
            text(QRectF(inner.left(), y, inner.width(), 10 * u), QObject::tr("SHEET INDEX"), 6, false);
            y += 11 * u;
            for (const LayoutSheet &sh : s.sheets) {
                if (y > r.bottom() - 120 * u)
                    break;
                text(QRectF(inner.left(), y, inner.width(), 10 * u), QStringLiteral("%1   %2").arg(sh.number, sh.title), 6.5, false);
                y += 10 * u;
            }
        }
        // Sheet title and number at the foot of the strip.
        const double foot = r.bottom() - 110 * u;
        painter.drawLine(QPointF(r.left(), foot), QPointF(r.right(), foot));
        text(QRectF(inner.left(), foot + 6 * u, inner.width(), 34 * u), sheet.title.toUpper(), 10, true);
        painter.drawLine(QPointF(r.left(), foot + 44 * u), QPointF(r.right(), foot + 44 * u));
        text(QRectF(inner.left(), foot + 48 * u, inner.width(), 10 * u), QObject::tr("SHEET"), 6, false);
        text(QRectF(inner.left(), foot + 56 * u, inner.width(), 40 * u), sheet.number, 28, true, Qt::AlignHCenter | Qt::AlignTop);
        text(QRectF(inner.left(), r.bottom() - 14 * u, inner.width(), 10 * u),
             QObject::tr("%1 of %2").arg(index + 1).arg(s.sheets.size()), 6.5, false, Qt::AlignRight | Qt::AlignTop);
    } else {
        // Across the bottom: firm, the fields in columns, then title and number.
        const double numW = std::min(inner.width() * 0.16, 120 * u), firmW = std::min(inner.width() * 0.2, 160 * u);
        text(QRectF(inner.left(), inner.top(), firmW, inner.height() * 0.5), firm, 11, true);
        text(QRectF(inner.left(), inner.top() + inner.height() * 0.5, firmW, inner.height() * 0.5), s.tmpl.firmLine2, 7, false);
        const double fx = inner.left() + firmW + pad, fw = inner.width() - firmW - numW - 2 * pad - inner.width() * 0.22;
        const int cols = 4;
        for (size_t i = 0; i < fields.size(); ++i) {
            const double cx = fx + fw / cols * double(i % cols), cy = inner.top() + inner.height() / 2 * double(i / cols);
            text(QRectF(cx, cy, fw / cols - 4 * u, 9 * u), fields[i].caption, 5.5, false);
            text(QRectF(cx, cy + 8 * u, fw / cols - 4 * u, inner.height() / 2 - 8 * u), fields[i].value, 7.5, true);
        }
        const double tx = fx + fw + pad;
        text(QRectF(tx, inner.top(), inner.width() * 0.22, inner.height()), sheet.title.toUpper(), 9, true, Qt::AlignLeft | Qt::AlignVCenter);
        painter.drawLine(QPointF(r.right() - numW - pad, r.top()), QPointF(r.right() - numW - pad, r.bottom()));
        text(QRectF(r.right() - numW, inner.top(), numW - pad, inner.height() * 0.75), sheet.number, 22, true, Qt::AlignCenter);
        text(QRectF(r.right() - numW, inner.top() + inner.height() * 0.7, numW - pad, inner.height() * 0.3),
             QObject::tr("%1 of %2").arg(index + 1).arg(s.sheets.size()), 6, false, Qt::AlignCenter);
    }
    painter.restore();
}

} // namespace

std::vector<QRectF> paintLayoutSheet(QPainter &painter, QPointF origin, double ptPerInch, const LayoutPaintContext &ctx, int index)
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
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(R(0, 0, W, H), Qt::white);
    if (s.tmpl.border) {
        painter.setPen(QPen(Qt::black, 1.6 * u));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(R(s.tmpl.margin, s.tmpl.margin, W - 2 * s.tmpl.margin, H - 2 * s.tmpl.margin));
    }
    const LayoutRect tb = layoutTitleBlockArea(s);
    paintTitleBlockStrip(painter, R(tb.x, tb.y, tb.w, tb.h), ctx, index, ptPerInch);
    for (const LayoutView &v : s.sheets[size_t(index)].views) {
        const QRectF frame = R(v.x, v.y, v.w, v.h);
        frames.push_back(frame);
        painter.save();
        painter.setClipRect(frame);
        painter.setPen(Qt::black);
        const QString scale = paintView(painter, frame, v, ctx, ptPerInch);
        painter.restore();
        const QString title = layoutViewTitle(p, v);
        if (v.showTitle && !title.isEmpty()) {
            painter.save();
            QFont font = painter.font();
            font.setPointSizeF(9 * u);
            font.setBold(true);
            painter.setFont(font);
            painter.setPen(QPen(Qt::black, 1.0 * u));
            const QRectF t(frame.left(), frame.bottom() + 3 * u, frame.width(), 14 * u);
            painter.drawText(t, Qt::AlignLeft | Qt::AlignVCenter, title.toUpper());
            const double tw = painter.fontMetrics().horizontalAdvance(title.toUpper());
            painter.drawLine(QPointF(t.left(), t.bottom() + 1 * u), QPointF(t.left() + std::min(tw, t.width()), t.bottom() + 1 * u));
            if (!scale.isEmpty()) {
                font.setPointSizeF(7 * u);
                font.setBold(false);
                painter.setFont(font);
                painter.drawText(QRectF(t.left(), t.bottom() + 2 * u, t.width(), 10 * u), Qt::AlignLeft | Qt::AlignVCenter,
                                 QObject::tr("SCALE: %1").arg(scale));
            }
            painter.restore();
        }
    }
    painter.restore();
    return frames;
}

bool exportLayoutPdf(const LayoutPaintContext &ctx, const QString &path, QString *error)
{
    const Project &p = *ctx.project;
    if (p.layout.sheets.empty()) {
        if (error)
            *error = QObject::tr("There are no sheets in the layout yet.");
        return false;
    }
    const auto [W, H] = layoutSheetSize(p.layout);
    QPdfWriter pdf(path);
    pdf.setResolution(72);
    pdf.setPageSize(QPageSize(QSizeF(W, H), QPageSize::Inch, layoutPaper(p.layout.paper).name, QPageSize::ExactMatch));
    pdf.setPageOrientation(QPageLayout::Portrait);
    pdf.setPageMargins(QMarginsF(0, 0, 0, 0));
    pdf.setTitle(ctx.title);
    pdf.setCreator(QStringLiteral("HewnHome"));
    QPainter painter;
    if (!painter.begin(&pdf)) {
        if (error)
            *error = QObject::tr("Could not write %1.").arg(path);
        return false;
    }
    for (int i = 0; i < int(p.layout.sheets.size()); ++i) {
        if (i > 0)
            pdf.newPage();
        paintLayoutSheet(painter, QPointF(0, 0), 72.0, ctx, i);
    }
    painter.end();
    return true;
}
