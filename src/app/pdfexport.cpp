#include "pdfexport.h"
#include "plumbingdiagramview.h"
#include "layersets.h"
#include "details.h"
#include "sectionview.h"
#include "site.h"
#include "remodel.h"
#include "theme.h"
#include "sectionview.h"
#include "interiorview.h"
#include "deckframingview.h"
#include "wallframingview.h"

#include "model.h"
#include "planscene.h"

#include <QDate>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QImage>
#include <algorithm>
#include "elevation.h"
#include "materialsdialog.h"
#include "materials.h"
#include "schedule.h"
#include "foundation.h"
#include "mep.h"
#include "planset.h"
#include "roof.h"
#include "finishes.h"
#include "geometry.h"
#include <tuple>
#include <optional>
#include <QTextDocument>
#include <QAbstractTextDocumentLayout>
#include <vector>

namespace {

QRectF modelBounds(PlanScene *scene)
{
    QRectF bounds;
    for (QGraphicsItem *item : scene->items())
        if (item->isVisible() && !(item->flags() & QGraphicsItem::ItemIgnoresTransformations) &&
            (!item->data(kIdRole).isNull() || item->data(kKindRole).toString() == QLatin1String("sectionmark") ||
             // Worked-out drawings (foundation, framing) have no selectable items: take all but tool previews.
             (scene->mode() != PlanMode::Floor && item->data(kKindRole).toString() != QLatin1String("preview"))))
            bounds |= item->sceneBoundingRect();
        else if (const QString key = item->data(kAutoDimRole).toString();
                 item->isVisible() && (key.startsWith(QLatin1String("ext:")) || key.startsWith(QLatin1String("wall:"))))
            bounds |= item->sceneBoundingRect();  // the outside dimension strings, whole
        else if (item->isVisible() && item->data(kAutoDimRole).toString() == QLatin1String("roofnote"))
            // The roof note, beside the plan: its words run about 5' each way at 1/8" = 1'-0".
            bounds |= QRectF(item->scenePos(), QSizeF(0, 0)).adjusted(-hewn::units::feet(3), 0, hewn::units::feet(3), 0);
    return bounds;
}

} // namespace

namespace {
// While a plan set prints: its settings (paper, title block) and a plan sheet's chosen scale.
const hewn::PlanSetSettings *g_planSet = nullptr;
int g_forcedScale = -1;

void paintRichTitleBlock(QPainter &painter, const QRectF &printable, const QStringList &captions, const QStringList &values)
{
    const QRectF block(printable.left(), printable.bottom() - kTitleBlockHeight, printable.width(), kTitleBlockHeight);
    const QString sheetField = values.value(1);
    const int split = sheetField.indexOf(QStringLiteral("  "));
    const QString number = split > 0 ? sheetField.left(split) : sheetField;
    const QString sheetTitle = split > 0 ? sheetField.mid(split + 2) : QString();
    paintPlanSetTitleBlock(painter, block, *g_planSet, values.value(0), number, sheetTitle, captions.value(2), values.value(2));
}
} // namespace

void paintPlanSetTitleBlock(QPainter &painter, const QRectF &block, const hewn::PlanSetSettings &ps, const QString &jobTitle,
                            const QString &number, const QString &sheetTitle, const QString &scaleCaption, const QString &scale)
{
    const QString date = ps.date.trimmed().isEmpty() ? QDate::currentDate().toString(QStringLiteral("MMM d, yyyy")) : ps.date.trimmed();
    const double widths[] = {0.22, 0.30, 0.22, 0.15, 0.11};
    // Laid out for a block 72 points high; a block of another height scales it all.
    const double k = block.height() / kTitleBlockHeight;
    painter.save();
    painter.translate(block.topLeft());
    painter.scale(k, k);
    const QRectF b(0, 0, block.width() / k, kTitleBlockHeight);
    painter.setPen(QPen(Qt::black, 1.2));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(b);
    double x = b.left();
    std::vector<QRectF> cells;
    for (double w : widths) {
        cells.emplace_back(x, b.top(), b.width() * w, b.height());
        x += b.width() * w;
        if (x < b.right() - 1)
            painter.drawLine(QPointF(x, b.top()), QPointF(x, b.bottom()));
    }
    auto text = [&](const QRectF &cell, double top, double size, bool bold, const QString &t, Qt::Alignment align = Qt::AlignLeft) {
        QFont f = painter.font();
        f.setPointSizeF(size);
        f.setBold(bold);
        painter.setFont(f);
        const QFontMetricsF fm(f);
        painter.drawText(QRectF(cell.left() + 8, cell.top() + top, cell.width() - 16, size * 1.5), align | Qt::AlignVCenter,
                         fm.elidedText(t, Qt::ElideRight, cell.width() - 16));
    };
    // Who drew it.
    text(cells[0], 5, 6.5, false, QObject::tr("DRAWN BY"));
    text(cells[0], 15, 11, true, ps.company.isEmpty() ? QObject::tr("HewnHome") : ps.company);
    text(cells[0], 33, 8, false, ps.designer);
    text(cells[0], 46, 8, false, ps.contact);
    // The job.
    text(cells[1], 5, 6.5, false, QObject::tr("PROJECT"));
    text(cells[1], 15, 11, true, ps.projectName.isEmpty() ? jobTitle : ps.projectName);
    text(cells[1], 33, 8, false, ps.address);
    text(cells[1], 46, 8, false, ps.client.isEmpty() ? QString() : QObject::tr("For %1").arg(ps.client));
    // This sheet.
    text(cells[2], 5, 6.5, false, QObject::tr("SHEET"));
    text(cells[2], 17, 11, true, sheetTitle);
    text(cells[2], 40, 6.5, false, scaleCaption.toUpper());
    text(cells[2], 50, 8, false, scale);
    // Date and revision.
    text(cells[3], 5, 6.5, false, QObject::tr("DATE"));
    text(cells[3], 15, 9, true, date);
    text(cells[3], 36, 6.5, false, QObject::tr("REVISION"));
    text(cells[3], 46, 9, true, ps.revision.isEmpty() ? QObject::tr("Issued") : ps.revision);
    // The sheet number, big, where it is found when flipping through a set.
    text(cells[4], 5, 6.5, false, QObject::tr("SHEET NO."));
    QFont big = painter.font();
    big.setPointSizeF(number.size() > 5 ? 13 : 22);
    big.setBold(true);
    painter.setFont(big);
    painter.drawText(cells[4].adjusted(4, 14, -4, -4), Qt::AlignCenter, number);
    painter.restore();
}

namespace {
void setUpPlanSetDocument(QTextDocument &doc, const QString &html)
{
    doc.setDocumentMargin(0);
    doc.setDefaultStyleSheet(QStringLiteral("body, div, table, td, th, li, p, h2, h3, b { color: #000000; }"));
    doc.setHtml(html);
}
} // namespace

int htmlPageCount(const QString &html, QSizeF pageSize)
{
    if (pageSize.width() <= 1 || pageSize.height() <= 1)
        return 1;
    QTextDocument doc;
    setUpPlanSetDocument(doc, html);
    doc.setPageSize(pageSize);
    return std::max(1, doc.pageCount());
}

void paintHtmlPage(QPainter &painter, const QRectF &frame, const QString &html, QSizeF pageSize, int page, double scale)
{
    if (pageSize.width() <= 1 || pageSize.height() <= 1)
        return;
    QTextDocument doc;
    setUpPlanSetDocument(doc, html);
    doc.setPageSize(pageSize);
    page = std::clamp(page, 0, std::max(0, doc.pageCount() - 1));
    painter.save();
    painter.translate(frame.topLeft());
    painter.scale(scale, scale);
    painter.translate(0, -page * pageSize.height());
    doc.drawContents(&painter, QRectF(0, page * pageSize.height(), pageSize.width(), pageSize.height()));
    painter.restore();
}

double paintTitleBlock(QPainter &painter, const QRectF &printable, const QStringList &captions, const QStringList &values)
{
    if (g_planSet) {
        paintRichTitleBlock(painter, printable, captions, values);
        return kTitleBlockHeight;
    }
    const QRectF block(printable.left(), printable.bottom() - kTitleBlockHeight, printable.width(), kTitleBlockHeight);
    painter.save();
    painter.setPen(QPen(Qt::black, 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(block);
    const int n = int(captions.size());
    const double col = block.width() / n;
    for (int i = 1; i < n; ++i)
        painter.drawLine(QPointF(block.left() + col * i, block.top()), QPointF(block.left() + col * i, block.bottom()));
    for (int i = 0; i < n; ++i) {
        const QRectF r(block.left() + col * i + 10, block.top() + 8, col - 20, block.height() - 16);
        QFont f = painter.font();
        f.setBold(false);
        f.setPointSizeF(8);
        painter.setFont(f);
        painter.drawText(r, Qt::AlignLeft | Qt::AlignTop, captions[i].toUpper());
        f.setPointSizeF(14);
        f.setBold(true);
        painter.setFont(f);
        painter.drawText(r, Qt::AlignLeft | Qt::AlignBottom, values.value(i));
    }
    painter.restore();
    return kTitleBlockHeight;
}

std::vector<DrawingScale> drawingScales(hewn::units::System system)
{
    if (system == hewn::units::System::Metric) {
        std::vector<DrawingScale> out;
        for (int ratio : {20, 50, 100, 200, 500, 1000})
            out.push_back({72.0 / 25.4 / ratio, QStringLiteral("1:%1").arg(ratio)});
        return out;
    }
    std::vector<DrawingScale> out;
    const std::pair<double, const char *> imperial[] = {
        {0.5, "1/2\" = 1'-0\""}, {0.25, "1/4\" = 1'-0\""}, {3.0 / 16.0, "3/16\" = 1'-0\""},
        {0.125, "1/8\" = 1'-0\""}, {3.0 / 32.0, "3/32\" = 1'-0\""}, {1.0 / 16.0, "1/16\" = 1'-0\""},
        // Engineering scales, for site plans of big lots.
        {1.0 / 20.0, "1\" = 20'"}, {1.0 / 30.0, "1\" = 30'"}, {1.0 / 50.0, "1\" = 50'"}, {1.0 / 100.0, "1\" = 100'"},
    };
    for (const auto &[inchesPerFoot, label] : imperial)
        out.push_back({inchesPerFoot * 72.0 / hewn::units::kMmPerFoot, QString::fromLatin1(label)});
    return out;
}

QPageSize sheetSize(hewn::units::System system)
{
    if (g_planSet) {
        switch (g_planSet->paper) {
        case hewn::PaperSize::Tabloid: return QPageSize(QPageSize::Tabloid);
        case hewn::PaperSize::ArchC: return QPageSize(QPageSize::ArchC);
        case hewn::PaperSize::ArchD: return QPageSize(QPageSize::ArchD);
        case hewn::PaperSize::Letter: return QPageSize(QPageSize::Letter);
        case hewn::PaperSize::A3: return QPageSize(QPageSize::A3);
        case hewn::PaperSize::A1: return QPageSize(QPageSize::A1);
        }
    }
    return QPageSize(system == hewn::units::System::Metric ? QPageSize::A3 : QPageSize::Tabloid);
}

bool paintPlanSheet(QPainter &painter, const QRectF &printable, PlanScene *scene, const hewn::Project &project,
                    const QString &title, const QString &sheet, const QString &sheetName)
{
    const QRectF bounds = modelBounds(scene);
    if (bounds.isEmpty())
        return false;
    // Room for dimensions and labels around the drawing.
    const QRectF source = bounds.adjusted(-hewn::units::feet(1), -hewn::units::feet(1), hewn::units::feet(1),
                                          hewn::units::feet(1));
    // Remodel floor plans carry a legend and notes under the drawing.
    const QStringList remodel = scene->mode() == PlanMode::Floor ? hewn::remodelNotes(project) : QStringList{};
    const double legendHeight = remodel.isEmpty() ? 0.0 : 14.0 + 10.0 * remodel.size() + 6.0;
    const QRectF drawingArea = printable.adjusted(0, 0, 0, -kTitleBlockHeight - 12 - legendHeight);

    const auto scales = drawingScales(project.unitSystem);
    const DrawingScale *chosen = &scales.back();
    for (const DrawingScale &s : scales)
        if (source.width() * s.ptPerMm <= drawingArea.width() && source.height() * s.ptPerMm <= drawingArea.height()) {
            chosen = &s;
            break;
        }
    if (g_forcedScale >= 0 && g_forcedScale < int(scales.size()))
        chosen = &scales[size_t(g_forcedScale)];  // the plan set asked for this scale; the drawing may run to the edges
    const double ptPerMm = chosen->ptPerMm;
    QRectF target(QPointF(0, 0), source.size() * ptPerMm);
    target.moveCenter(drawingArea.center());

    // Hide selection highlights and in-progress tool previews while printing.
    scene->setPrintMode(true);
    const auto selection = scene->selectedItems();
    scene->clearSelection();
    std::vector<QGraphicsItem *> hidden;
    for (QGraphicsItem *item : scene->items())
        if (item->isVisible() && item->data(kKindRole).toString() == QLatin1String("preview")) {
            item->setVisible(false);
            hidden.push_back(item);
        }
    scene->render(&painter, target, source, Qt::KeepAspectRatio);
    for (QGraphicsItem *item : hidden)
        item->setVisible(true);
    for (QGraphicsItem *item : selection)
        item->setSelected(true);
    scene->setPrintMode(false);

    if (!remodel.isEmpty()) {
        const QRectF box(printable.left(), drawingArea.bottom() + 6, printable.width(), legendHeight - 6);
        painter.save();
        QFont font = painter.font();
        font.setPointSizeF(7);
        painter.setFont(font);
        double x = box.left();
        const double y = box.top();
        auto swatch = [&](const QBrush &fill, Qt::PenStyle style, const QString &label) {
            painter.setPen(QPen(Qt::black, 0.6, style));
            painter.setBrush(fill);
            painter.drawRect(QRectF(x, y + 2, 22, 6));
            painter.setPen(Qt::black);
            painter.drawText(QRectF(x + 26, y, 140, 10), Qt::AlignLeft | Qt::AlignVCenter, label);
            x += 26 + painter.fontMetrics().horizontalAdvance(label) + 18;
        };
        swatch(theme().wallFill, Qt::SolidLine, QObject::tr("New wall"));
        swatch(theme().existingWallFill, Qt::SolidLine, QObject::tr("Existing wall to remain"));
        swatch(Qt::NoBrush, Qt::DashLine, QObject::tr("Existing to be removed"));
        painter.setPen(Qt::black);
        for (int i = 1; i < remodel.size(); ++i)
            painter.drawText(QRectF(box.left(), y + 4 + 10.0 * i, box.width(), 10), Qt::AlignLeft | Qt::AlignVCenter,
                             QStringLiteral("%1. %2").arg(i).arg(remodel[i]));
        painter.restore();
    }

    const hewn::Level *level = project.level(project.activeLevel());
    const QString area = project.levels().size() > 1
                             ? QStringLiteral("%1 here, %2 total")
                                   .arg(hewn::units::formatArea(project.roomAreaOnLevel(project.activeLevel()), project.unitSystem),
                                        hewn::units::formatArea(project.totalRoomArea(), project.unitSystem))
                             : hewn::units::formatArea(project.totalRoomArea(), project.unitSystem);
    paintTitleBlock(painter, printable,
                    {QObject::tr("Project"), QObject::tr("Sheet"), QObject::tr("Scale"), QObject::tr("Living area / date")},
                    {title,
                     QStringLiteral("%1  %2").arg(sheet, !sheetName.isEmpty() ? sheetName
                                                         : level && project.levels().size() > 1 ? level->name + QObject::tr(" plan")
                                                                                                 : QObject::tr("Floor plan")),
                     chosen->label,
                     QStringLiteral("%1  ·  %2").arg(area, QDate::currentDate().toString(Qt::ISODate))});
    return true;
}

namespace {
bool beginSheetPdf(QPdfWriter &pdf, QPainter &painter, const QString &title, const QString &path, QString *error,
                   hewn::units::System system)
{
    pdf.setResolution(72);  // 1 unit = 1 point; keeps on-screen label sizes sensible on paper
    pdf.setPageLayout(QPageLayout(sheetSize(system), QPageLayout::Landscape, QMarginsF(36, 36, 36, 36)));
    pdf.setTitle(title);
    pdf.setCreator(QStringLiteral("HewnHome"));
    if (!painter.begin(&pdf)) {
        if (error)
            *error = QObject::tr("Could not write the PDF to %1.").arg(path);
        return false;
    }
    return true;
}
QRectF printableOf(const QPdfWriter &pdf)
{
    const QRectF page = pdf.pageLayout().paintRect(QPageLayout::Point);
    return QRectF(0, 0, page.width(), page.height());
}
} // namespace

bool exportPlanPdf(PlanScene *scene, const hewn::Project &project, const QString &title, const QString &path,
                   QString *error)
{
    if (modelBounds(scene).isEmpty()) {
        if (error)
            *error = QObject::tr("There is nothing to export yet. Draw some walls or rooms first.");
        return false;
    }
    QPdfWriter pdf(path);
    QPainter painter;
    if (!beginSheetPdf(pdf, painter, title, path, error, project.unitSystem))
        return false;
    {
        // Paper colours for printing, whatever the screen uses.
        PrintColors light;
        scene->rebuild(project);
        paintPlanSheet(painter, printableOf(pdf), scene, project, title, QStringLiteral("A-1"));
    }
    scene->rebuild(project);
    painter.end();
    return true;
}

namespace {
QString esc(const QString &s) { return s.toHtmlEscaped(); }
} // namespace

QString coverProjectDataHtml(const hewn::Project &p)
{
    QString html = QStringLiteral("<h3>PROJECT DATA</h3><table cellspacing='0' cellpadding='3' width='100%'>");
    auto row = [&](const QString &k, const QString &v) {
        if (!v.isEmpty())
            html += QStringLiteral("<tr><td width='50%'>%1</td><td><b>%2</b></td></tr>").arg(esc(k), esc(v));
    };
    double living = 0, garage = 0;
    for (const hewn::Room &r : p.rooms()) {
        const auto t = hewn::roomTypeOf(r);
        if (t == hewn::RoomType::Garage)
            garage += r.area();
        else if (t != hewn::RoomType::Porch)
            living += r.area();
    }
    for (const hewn::Level &l : p.levels())
        if (p.roomAreaOnLevel(l.id) > 0)
            row(QObject::tr("%1 area").arg(l.name), hewn::units::formatArea(p.roomAreaOnLevel(l.id), p.unitSystem));
    row(QObject::tr("Living area"), hewn::units::formatArea(living, p.unitSystem));
    if (garage > 0)
        row(QObject::tr("Garage"), hewn::units::formatArea(garage, p.unitSystem));
    row(QObject::tr("Bedrooms"), [&] {
        int n = 0;
        for (const hewn::Room &r : p.rooms())
            n += hewn::roomTypeOf(r) == hewn::RoomType::Bedroom;
        return n ? QString::number(n) : QString();
    }());
    row(QObject::tr("Foundation"), hewn::foundationKindName(p.foundation.kind));
    if (p.roof.enabled)
        row(QObject::tr("Roof"), QObject::tr("%1, %2 in 12, %3").arg(hewn::roofStyleName(p.roof.style)).arg(p.roof.pitch)
                                     .arg(p.roof.framing == hewn::RoofFraming::Trusses ? QObject::tr("trusses") : QObject::tr("rafters")));
    if (p.site.placed) {
        const double lot = p.site.lotWidth * p.site.lotDepth;
        row(QObject::tr("Lot area"), hewn::units::formatArea(lot, p.unitSystem));
        const hewn::SitePlan plan = hewn::sitePlan(p);
        if (lot > 0 && plan.footprint.size() >= 3)
            row(QObject::tr("Lot coverage"), QStringLiteral("%1%").arg(std::abs(hewn::area(plan.footprint)) / lot * 100, 0, 'f', 1));
    }
    return html + QStringLiteral("</table>");
}

namespace {

// An HTML document across as many sheets as it needs, each with the title block.
void paintHtmlPages(QPainter &painter, QPdfWriter &pdf, const QRectF &printable, const QString &html, const QString &title,
                    const QString &sheet, const QString &name)
{
    QTextDocument doc;
    doc.setDocumentMargin(0);
    doc.setDefaultStyleSheet(QStringLiteral("body, div, table, td, th, li, p, h2, h3, b { color: #000000; }"));
    doc.setHtml(html);
    const QSizeF pageSize(printable.width(), printable.height() - kTitleBlockHeight - 18);
    doc.setPageSize(pageSize);
    const int pages = doc.pageCount();
    for (int i = 0; i < pages; ++i) {
        if (i > 0)
            pdf.newPage();
        painter.save();
        painter.translate(printable.left(), printable.top() - i * pageSize.height());
        doc.drawContents(&painter, QRectF(0, i * pageSize.height(), pageSize.width(), pageSize.height()));
        painter.restore();
        paintTitleBlock(painter, printable, {QObject::tr("Project"), QObject::tr("Sheet"), QObject::tr("Page"), QObject::tr("Date")},
                        {title, QStringLiteral("%1  %2").arg(sheet, name), QObject::tr("%1 of %2").arg(i + 1).arg(pages),
                         QDate::currentDate().toString(Qt::ISODate)});
    }
}

// The cover: the job, a picture, the sheet index, project data and general notes.
void paintCoverSheet(QPainter &painter, const QRectF &printable, const hewn::Project &p, const QString &title,
                     const std::vector<hewn::NumberedSheet> &index, const QImage &picture)
{
    const hewn::PlanSetSettings &ps = p.planSet;
    const QRectF area = printable.adjusted(0, 0, 0, -kTitleBlockHeight - 14);
    const double left = area.width() * 0.36;
    painter.save();
    // Job name across the top.
    QFont f = painter.font();
    f.setPointSizeF(std::clamp(area.height() / 22, 18.0, 40.0));
    f.setBold(true);
    painter.setFont(f);
    painter.setPen(Qt::black);
    const double titleH = f.pointSizeF() * 1.6;
    painter.drawText(QRectF(area.left(), area.top(), area.width(), titleH), Qt::AlignLeft | Qt::AlignVCenter,
                     (ps.projectName.isEmpty() ? title : ps.projectName).toUpper());
    f.setPointSizeF(f.pointSizeF() * 0.45);
    f.setBold(false);
    painter.setFont(f);
    QStringList sub;
    if (!ps.address.isEmpty())
        sub << ps.address;
    if (!ps.client.isEmpty())
        sub << QObject::tr("for %1").arg(ps.client);
    painter.drawText(QRectF(area.left(), area.top() + titleH, area.width(), f.pointSizeF() * 1.6), Qt::AlignLeft | Qt::AlignVCenter,
                     sub.join(QStringLiteral("  ·  ")));
    const double top = area.top() + titleH + f.pointSizeF() * 2.2;
    painter.setPen(QPen(Qt::black, 1.5));
    painter.drawLine(QPointF(area.left(), top - 6), QPointF(area.right(), top - 6));

    // Left column: sheet index, project data. Right: picture and notes.
    QString html = QStringLiteral("<div style='font-family: sans-serif; font-size: 9pt'><h3>SHEET INDEX</h3>"
                                  "<table cellspacing='0' cellpadding='3' width='100%'>");
    for (const hewn::NumberedSheet &n : index)
        html += QStringLiteral("<tr><td width='28%'><b>%1</b></td><td>%2</td></tr>").arg(esc(n.number), esc(n.name));
    html += QStringLiteral("</table>") + coverProjectDataHtml(p) + QStringLiteral("</div>");
    QTextDocument doc;
    doc.setDocumentMargin(0);
    doc.setDefaultStyleSheet(QStringLiteral("body, div, table, td, th, li, p, h2, h3, b { color: #000000; }"));
    doc.setHtml(html);
    doc.setTextWidth(left - 20);
    painter.save();
    painter.translate(area.left(), top);
    doc.drawContents(&painter, QRectF(0, 0, left - 20, area.bottom() - top));
    painter.restore();
    painter.setPen(QPen(Qt::black, 0.8));
    painter.drawLine(QPointF(area.left() + left - 8, top), QPointF(area.left() + left - 8, area.bottom()));

    const QRectF right(area.left() + left + 8, top, area.width() - left - 8, area.bottom() - top);
    double notesTop = right.top();
    if (!picture.isNull()) {
        QRectF pic(right.left(), right.top(), right.width(), right.height() * 0.58);
        const QSizeF fitted = QSizeF(picture.size()).scaled(pic.size(), Qt::KeepAspectRatio);
        pic = QRectF(pic.left() + (pic.width() - fitted.width()) / 2, pic.top(), fitted.width(), fitted.height());
        painter.drawImage(pic, picture);
        notesTop = pic.bottom() + 12;
    }
    QString notes = QStringLiteral("<div style='font-family: sans-serif; font-size: 8.5pt'><h3>GENERAL NOTES</h3><ol>");
    for (const QString &n : hewn::generalNotes(p))
        notes += QStringLiteral("<li>%1</li>").arg(esc(n));
    notes += QStringLiteral("</ol></div>");
    QTextDocument notesDoc;
    notesDoc.setDocumentMargin(0);
    notesDoc.setDefaultStyleSheet(QStringLiteral("body, div, table, td, th, li, p, h2, h3, b { color: #000000; }"));
    notesDoc.setHtml(notes);
    notesDoc.setTextWidth(right.width());
    painter.translate(right.left(), notesTop);
    notesDoc.drawContents(&painter, QRectF(0, 0, right.width(), right.bottom() - notesTop));
    painter.restore();
    paintTitleBlock(painter, printable, {QObject::tr("Project"), QObject::tr("Sheet"), QObject::tr("Scale"), QObject::tr("Date")},
                    {title, QStringLiteral("%1  %2").arg(index.empty() ? QStringLiteral("G-0") : index.front().number, QObject::tr("Cover sheet")),
                     QObject::tr("None"), QString()});
}

void paintPicturesSheet(QPainter &painter, const QRectF &printable, const std::vector<QImage> &pictures, const QString &title,
                        const QString &number, const QString &name)
{
    const QRectF area = printable.adjusted(0, 0, 0, -kTitleBlockHeight - 14);
    const int n = int(pictures.size());
    const double w = (area.width() - 16.0 * (n - 1)) / std::max(1, n);
    for (int i = 0; i < n; ++i) {
        const QRectF cell(area.left() + i * (w + 16), area.top(), w, area.height());
        const QSizeF fitted = QSizeF(pictures[size_t(i)].size()).scaled(cell.size(), Qt::KeepAspectRatio);
        painter.drawImage(QRectF(cell.center().x() - fitted.width() / 2, cell.center().y() - fitted.height() / 2, fitted.width(),
                                 fitted.height()),
                          pictures[size_t(i)]);
    }
    paintTitleBlock(painter, printable, {QObject::tr("Project"), QObject::tr("Sheet"), QObject::tr("Scale"), QObject::tr("Date")},
                    {title, QStringLiteral("%1  %2").arg(number, name), QObject::tr("Not to scale"), QString()});
}

} // namespace

bool exportPlanSet(PlanScene *scene, hewn::Project &project, const QString &title, const QString &path, QString *error,
                   const std::vector<QImage> &pictures)
{
    if (project.walls().empty()) {
        if (error)
            *error = QObject::tr("There is nothing to export yet. Draw some walls or rooms first.");
        return false;
    }
    std::vector<hewn::NumberedSheet> sheets = hewn::numberedSheets(project);
    if (pictures.empty())
        sheets.erase(std::remove_if(sheets.begin(), sheets.end(),
                                    [](const hewn::NumberedSheet &n) { return n.sheet.kind == hewn::SheetKind::Picture3D; }),
                     sheets.end());
    if (sheets.empty()) {
        if (error)
            *error = QObject::tr("Every sheet is turned off. Turn some on in the plan set's sheet list.");
        return false;
    }
    g_planSet = &project.planSet;
    struct Reset {
        ~Reset()
        {
            g_planSet = nullptr;
            g_forcedScale = -1;
        }
    } reset;
    QPdfWriter pdf(path);
    QPainter painter;
    if (!beginSheetPdf(pdf, painter, title, path, error, project.unitSystem))
        return false;
    const QRectF printable = printableOf(pdf);
    std::optional<PrintColors> light(std::in_place);  // paper colours while the sheets are drawn
    const hewn::Id active = project.activeLevel();
    const PlanMode mode = scene->mode();
    bool first = true;
    auto plan = [&](PlanMode m, hewn::Id level, const hewn::NumberedSheet &n) {
        scene->setMode(m);
        if (level)
            project.setActiveLevel(level);
        // The sheet's own layer set, put back after so the screen keeps its layers.
        const std::vector<hewn::Id> shown = hewn::hiddenLayers(project);
        const bool ownSet = hewn::applyLayerSet(project, n.sheet.layerSet);
        scene->rebuild(project);
        g_forcedScale = n.sheet.scale;
        paintPlanSheet(painter, printable, scene, project, title, n.number, n.name);
        g_forcedScale = -1;
        if (ownSet)
            hewn::restoreHiddenLayers(project, shown);
    };
    for (const hewn::NumberedSheet &n : sheets) {
        if (!first)
            pdf.newPage();
        first = false;
        switch (n.sheet.kind) {
        case hewn::SheetKind::Cover: paintCoverSheet(painter, printable, project, title, sheets, pictures.empty() ? QImage() : pictures.front()); break;
        case hewn::SheetKind::Site: plan(PlanMode::Site, 0, n); break;
        case hewn::SheetKind::Floor: plan(PlanMode::Floor, n.sheet.level, n); break;
        case hewn::SheetKind::Foundation: plan(PlanMode::Foundation, 0, n); break;
        case hewn::SheetKind::Framing: plan(PlanMode::Framing, n.sheet.level, n); break;
        case hewn::SheetKind::Plumbing: plan(PlanMode::Plumbing, n.sheet.level, n); break;
        case hewn::SheetKind::PlumbingRiser: paintPlumbingDiagramSheet(painter, printable, project, title, n.number); break;
        case hewn::SheetKind::Hvac: plan(PlanMode::Hvac, n.sheet.level, n); break;
        case hewn::SheetKind::Ceiling: plan(PlanMode::Ceiling, n.sheet.level, n); break;
        case hewn::SheetKind::Elevations: paintElevationsSheet(painter, printable, project, title, n.number); break;
        case hewn::SheetKind::Sections: {
            const QString prefix = n.number.left(2);
            const int start = n.number.mid(2).section(QLatin1Char(' '), 0, 0).toInt();
            for (int i = 0; i < n.pages; ++i) {
                if (i > 0)
                    pdf.newPage();
                paintSectionsSheet(painter, printable, project, title, prefix + QString::number(start + i), i);
            }
            break;
        }
        case hewn::SheetKind::Interiors: {
            const auto interiors = hewn::interiorElevations(project);
            const QString prefix = n.number.left(2);
            const int start = n.number.mid(2).section(QLatin1Char(' '), 0, 0).toInt();
            for (size_t i = 0; i < interiors.size(); i += kInteriorPerSheet) {
                if (i > 0)
                    pdf.newPage();
                const std::vector<hewn::InteriorElevation> part(interiors.begin() + i,
                                                                 interiors.begin() + std::min(interiors.size(), i + kInteriorPerSheet));
                paintInteriorSheet(painter, printable, project, part, int(i) + 1, title,
                                   prefix + QString::number(start + int(i / kInteriorPerSheet)));
            }
            break;
        }
        case hewn::SheetKind::Schedules:
            paintHtmlPages(painter, pdf, printable, hewn::schedulesHtml(project, title), title, n.number, n.name);
            break;
        case hewn::SheetKind::Picture3D: paintPicturesSheet(painter, printable, pictures, title, n.number, n.name); break;
        case hewn::SheetKind::Materials: paintMaterialsPages(painter, pdf, printable, project, title, n.number); break;
        case hewn::SheetKind::WallFraming: {
            const auto walls = hewn::wallFramingElevations(project);
            const QString prefix = n.number.left(2);
            const int start = n.number.mid(2).section(QLatin1Char(' '), 0, 0).toInt();
            for (size_t i = 0; i < walls.size(); i += kWallFramingPerSheet) {
                if (i > 0)
                    pdf.newPage();
                const std::vector<hewn::WallFramingElevation> part(walls.begin() + i,
                                                                   walls.begin() + std::min(walls.size(), i + kWallFramingPerSheet));
                paintWallFramingSheet(painter, printable, project, part, title,
                                      prefix + QString::number(start + int(i / kWallFramingPerSheet)));
            }
            break;
        }
        case hewn::SheetKind::DeckFraming: {
            const auto decks = hewn::framedDecks(project);
            const QString prefix = n.number.left(2);
            const int start = n.number.mid(2).section(QLatin1Char(' '), 0, 0).toInt();
            for (size_t i = 0; i < decks.size(); ++i) {
                if (i > 0)
                    pdf.newPage();
                paintDeckFramingSheet(painter, printable, project, *project.deck(decks[i]), title, prefix + QString::number(start + int(i)));
            }
            break;
        }
        case hewn::SheetKind::Details: {
            const QStringList ids = hewn::detailsOnSheets(project);
            const QString prefix = n.number.left(2);
            const int start = n.number.mid(2).section(QLatin1Char(' '), 0, 0).toInt();
            for (int i = 0; i < ids.size(); i += hewn::kDetailsPerSheet) {
                if (i > 0)
                    pdf.newPage();
                paintDetailsSheet(painter, printable, project, ids.mid(i, hewn::kDetailsPerSheet), i + 1, title,
                                  prefix + QString::number(start + i / hewn::kDetailsPerSheet));
            }
            break;
        }
        }
    }
    scene->setMode(PlanMode::Floor);
    project.setActiveLevel(active);
    scene->setMode(mode);
    light.reset();
    scene->rebuild(project);
    painter.end();
    return true;
}
