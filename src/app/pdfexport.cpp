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
#include "projectinfo.h"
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

QStringList planSetStatuses()
{
    return {QObject::tr("PRELIMINARY - NOT FOR CONSTRUCTION"), QObject::tr("FOR REVIEW"), QObject::tr("ISSUED FOR PERMIT"),
            QObject::tr("ISSUED FOR BID"), QObject::tr("ISSUED FOR CONSTRUCTION"), QObject::tr("AS BUILT")};
}

void paintPlanSetTitleBlock(QPainter &painter, const QRectF &block, const hewn::PlanSetSettings &ps, const QString &jobTitle,
                            const QString &number, const QString &sheetTitle, const QString &scaleCaption, const QString &scale,
                            const TitleBlockExtras &extras)
{
    const QString date = ps.date.trimmed().isEmpty() ? QDate::currentDate().toString(QStringLiteral("MMM d, yyyy")) : ps.date.trimmed();
    // Laid out for a block 72 points high; a block of another height scales it all.
    const double k = block.height() / kTitleBlockHeight;
    painter.save();
    painter.translate(block.topLeft());
    painter.scale(k, k);
    const QRectF b(0, 0, block.width() / k, kTitleBlockHeight);
    const QPen heavy(Qt::black, 1.4), light(Qt::black, 0.5);
    // Columns: firm, project, revisions, key plan, stamp, sheet, number. The key plan and
    // the stamp box are square; the rest share what is left.
    const bool key = ps.keyPlan && bool(extras.keyPlan);
    const double square = kTitleBlockHeight;
    const double flex = b.width() - (key ? square : 0) - (ps.stampBox ? square : 0);
    double x = 0;
    auto take = [&](double w) {
        const QRectF r(x, 0, w, b.height());
        x += w;
        return r;
    };
    const QRectF firmC = take(flex * 0.17), projC = take(flex * 0.28), revC = take(flex * 0.21);
    const QRectF keyC = key ? take(square) : QRectF(x, 0, 0, b.height());
    const QRectF stampC = ps.stampBox ? take(square) : QRectF(x, 0, 0, b.height());
    const QRectF sheetC = take(flex * 0.21), numC = QRectF(x, 0, b.right() - x, b.height());
    painter.setBrush(Qt::NoBrush);
    painter.setPen(light);
    for (const QRectF &c : {firmC, projC, revC, keyC, stampC, sheetC})
        if (c.width() > 0)
            painter.drawLine(c.topRight(), c.bottomRight());
    painter.setPen(heavy);
    painter.drawRect(b);
    painter.drawLine(numC.topLeft(), numC.bottomLeft());

    QFont base = painter.font();
    auto font = [&](double size, bool bold) {
        QFont f = base;
        f.setPointSizeF(size);
        f.setBold(bold);
        return f;
    };
    // Text in a cell from `top`, `size` points, shrunk down to `minSize` to fit the width before it is cut short.
    auto text = [&](const QRectF &cell, double top, double size, bool bold, const QString &t, Qt::Alignment align = Qt::AlignLeft,
                    double minSize = 0) {
        const double w = cell.width() - 12;
        double sz = size;
        if (minSize > 0)
            while (sz > minSize && QFontMetricsF(font(sz, bold)).horizontalAdvance(t) > w)
                sz -= 0.5;
        const QFont f = font(sz, bold);
        painter.setFont(f);
        painter.setPen(Qt::black);
        painter.drawText(QRectF(cell.left() + 6, cell.top() + top, w, sz * 1.45), align | Qt::AlignVCenter,
                         QFontMetricsF(f).elidedText(t, Qt::ElideRight, w));
    };
    auto caption = [&](const QRectF &cell, double top, const QString &t) {
        const QFont f = font(5.2, false);
        painter.setFont(f);
        painter.setPen(QColor(70, 70, 70));
        painter.drawText(QRectF(cell.left() + 6, cell.top() + top, cell.width() - 12, 8), Qt::AlignLeft | Qt::AlignVCenter, t);
    };

    // The firm.
    caption(firmC, 4, QObject::tr("DRAWN BY"));
    text(firmC, 13, 12, true, ps.company.isEmpty() ? QObject::tr("HewnHome") : ps.company, Qt::AlignLeft, 7);
    text(firmC, 33, 7.5, false, ps.designer);
    text(firmC, 45, 7.5, false, ps.contact);
    // The job, large.
    caption(projC, 4, QObject::tr("PROJECT"));
    text(projC, 12, 17, true, (ps.projectName.isEmpty() ? jobTitle : ps.projectName).toUpper(), Qt::AlignLeft, 9);
    text(projC, 37, 8, false, ps.address);
    text(projC, 49, 8, false, ps.client.isEmpty() ? QString() : QObject::tr("For %1").arg(ps.client));
    // Revisions: the latest four, with blank lines below for the ones to come.
    caption(revC, 4, QObject::tr("REVISIONS"));
    {
        std::vector<hewn::Revision> revs;
        if (extras.project)
            revs = extras.project->info.revisions;
        if (revs.empty() && !ps.revision.trimmed().isEmpty())
            revs.push_back({ps.revision.trimmed(), ps.date.trimmed(), QString()});
        if (revs.size() > 4)
            revs.erase(revs.begin(), revs.end() - 4);
        const double top = 13, rowH = 11.4, noW = 20, dateW = std::min(54.0, revC.width() * 0.3);
        painter.setPen(light);
        for (int i = 0; i <= 4; ++i)
            painter.drawLine(QPointF(revC.left() + 4, top + rowH * (i + 1) - 1), QPointF(revC.right() - 4, top + rowH * (i + 1) - 1));
        painter.drawLine(QPointF(revC.left() + 4 + noW, top + 1), QPointF(revC.left() + 4 + noW, b.bottom() - 4));
        painter.drawLine(QPointF(revC.left() + 4 + noW + dateW, top + 1), QPointF(revC.left() + 4 + noW + dateW, b.bottom() - 4));
        auto cellText = [&](double cx, double w, int row, const QString &t, bool head) {
            const QFont f = font(head ? 5 : 6.5, head);
            painter.setFont(f);
            painter.setPen(Qt::black);
            painter.drawText(QRectF(cx + 2, top + rowH * row, w - 4, rowH - 1), Qt::AlignLeft | Qt::AlignVCenter,
                             QFontMetricsF(f).elidedText(t, Qt::ElideRight, w - 4));
        };
        const double x0 = revC.left() + 4, descW = revC.right() - 4 - (x0 + noW + dateW);
        cellText(x0, noW, 0, QObject::tr("NO."), true);
        cellText(x0 + noW, dateW, 0, QObject::tr("DATE"), true);
        cellText(x0 + noW + dateW, descW, 0, QObject::tr("DESCRIPTION"), true);
        for (size_t i = 0; i < revs.size(); ++i) {
            const hewn::Revision &r = revs[revs.size() - 1 - i];  // newest at the top
            cellText(x0, noW, int(i) + 1, r.number, false);
            cellText(x0 + noW, dateW, int(i) + 1, r.date, false);
            cellText(x0 + noW + dateW, descW, int(i) + 1, r.description, false);
        }
    }
    // Key plan.
    if (key) {
        caption(keyC, 4, QObject::tr("KEY PLAN"));
        painter.save();
        extras.keyPlan(painter, keyC.adjusted(8, 14, -8, -6));
        painter.restore();
    }
    // A box for an engineer's or architect's stamp.
    if (ps.stampBox) {
        const QRectF box = stampC.adjusted(5, 5, -5, -5);
        QPen dash(QColor(150, 150, 150), 0.5, Qt::DashLine);
        painter.setPen(dash);
        painter.drawRect(box);
        const QFont f = font(4.8, false);
        painter.setFont(f);
        painter.setPen(QColor(140, 140, 140));
        painter.drawText(box, Qt::AlignCenter | Qt::TextWordWrap, QObject::tr("ENGINEER /\nARCHITECT\nSTAMP"));
    }
    // This sheet.
    caption(sheetC, 4, QObject::tr("SHEET TITLE"));
    {
        double sz = 11;
        QFont f = font(sz, true);
        const QRectF titleBox(sheetC.left() + 6, 12, sheetC.width() - 12, 26);
        while (sz > 7 && QFontMetricsF(f).boundingRect(titleBox, Qt::TextWordWrap, sheetTitle.toUpper()).height() > titleBox.height()) {
            sz -= 0.5;
            f = font(sz, true);
        }
        painter.setFont(f);
        painter.setPen(Qt::black);
        painter.drawText(titleBox, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, sheetTitle.toUpper());
        painter.setPen(light);
        painter.drawLine(QPointF(sheetC.left(), 41), QPointF(sheetC.right(), 41));
        const double half = sheetC.width() / 2;
        const QRectF left(sheetC.left(), 41, half, 31), right(sheetC.left() + half, 41, half, 31);
        painter.drawLine(QPointF(right.left(), 41), QPointF(right.left(), b.bottom()));
        caption(left, 3, scaleCaption.toUpper());
        text(left, 12, 7.5, true, scale, Qt::AlignLeft, 5.5);
        caption(right, 3, QObject::tr("DATE"));
        text(right, 12, 7.5, true, date, Qt::AlignLeft, 5.5);
    }
    // The sheet number, big, where it is found when flipping through a set.
    caption(numC, 4, QObject::tr("SHEET"));
    {
        double sz = 30;
        QFont f = font(sz, true);
        while (sz > 11 && QFontMetricsF(f).horizontalAdvance(number) > numC.width() - 10) {
            sz -= 1;
            f = font(sz, true);
        }
        painter.setFont(f);
        painter.setPen(Qt::black);
        painter.drawText(QRectF(numC.left() + 3, 11, numC.width() - 6, 46), Qt::AlignCenter, number);
        if (extras.sheets > 0) {
            painter.setFont(font(6, false));
            painter.drawText(QRectF(numC.left(), 56, numC.width(), 12), Qt::AlignCenter,
                             QObject::tr("%1 OF %2").arg(extras.sheet).arg(extras.sheets));
        }
    }
    // The status, in a band just above the block over the sheet's title and number.
    if (!ps.status.trimmed().isEmpty()) {
        const QRectF band(sheetC.left(), -12.5, numC.right() - sheetC.left(), 11);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        painter.drawRect(band);
        QFont f = font(7.5, true);
        f.setLetterSpacing(QFont::AbsoluteSpacing, 0.8);
        while (f.pointSizeF() > 4.5 && QFontMetricsF(f).horizontalAdvance(ps.status.trimmed().toUpper()) > band.width() - 8)
            f.setPointSizeF(f.pointSizeF() - 0.25);
        painter.setFont(f);
        painter.setPen(Qt::white);
        painter.drawText(band, Qt::AlignCenter, ps.status.trimmed().toUpper());
    }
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

QString coverDataBlockHtml(const hewn::Project &p)
{
    const QString blank = QStringLiteral("________________");
    QString html = QStringLiteral("<div style='font-size: 7.5pt'>");
    auto heading = [&](const QString &h) {
        html += QStringLiteral("<p style='font-size: 9pt; margin-top: 8px; margin-bottom: 3px'><b>%1</b></p>"
                               "<table cellspacing='0' cellpadding='1.5' width='100%' style='border-top: 1px solid #000'>")
                    .arg(esc(h));
    };
    auto row = [&](const QString &k, const QString &v, bool showBlank = false) {
        if (v.isEmpty() && !showBlank)
            return;
        html += QStringLiteral("<tr><td width='48%'>%1</td><td><b>%2</b></td></tr>").arg(esc(k.toUpper()), v.isEmpty() ? blank : esc(v));
    };
    auto info = [&](const char *key) {
        for (const hewn::InfoField &f : hewn::projectInfoFields())
            if (qstrcmp(f.key, key) == 0)
                return hewn::projectInfoValue(p, f);
        return QString();
    };
    // The job.
    heading(QObject::tr("PROJECT DATA"));
    row(QObject::tr("Owner"), !p.planSet.client.isEmpty() ? p.planSet.client : info("owner"), true);
    row(QObject::tr("Site address"), (info("address") + QLatin1Char(' ') + info("cityStateZip")).trimmed(), true);
    row(QObject::tr("Parcel / APN"), info("parcel"), true);
    row(QObject::tr("Jurisdiction"), info("jurisdiction"), true);
    int beds = 0;
    double baths = 0;
    for (const hewn::Room &r : p.rooms()) {
        const auto t = hewn::roomTypeOf(r);
        beds += t == hewn::RoomType::Bedroom;
        if (t == hewn::RoomType::Bathroom)
            baths += r.name.contains(QLatin1String("powder"), Qt::CaseInsensitive) || r.name.contains(QLatin1String("half"), Qt::CaseInsensitive)
                         ? 0.5 : 1.0;
    }
    if (beds)
        row(QObject::tr("Bedrooms / baths"), QStringLiteral("%1 / %2").arg(beds).arg(baths));
    row(QObject::tr("Stories"), QString::number(std::max<size_t>(1, p.levels().size())));
    row(QObject::tr("Foundation"), hewn::foundationKindName(p.foundation.kind));
    if (p.roof.enabled)
        row(QObject::tr("Roof"), QObject::tr("%1, %2 in 12, %3").arg(hewn::roofStyleName(p.roof.style)).arg(p.roof.pitch)
                                     .arg(p.roof.framing == hewn::RoofFraming::Trusses ? QObject::tr("trusses") : QObject::tr("rafters")));
    html += QStringLiteral("</table>");
    // The code and the loads it is designed for.
    heading(QObject::tr("CODE AND DESIGN LOADS"));
    row(QObject::tr("Code"), info("codeEdition"), true);
    row(QObject::tr("Occupancy"), info("occupancy"), true);
    row(QObject::tr("Construction type"), info("constructionType"), true);
    row(QObject::tr("Climate zone"), info("climateZone"), true);
    row(QObject::tr("Floor live load"), QObject::tr("40 psf (30 psf sleeping rooms)"));
    row(QObject::tr("Roof dead load"), QObject::tr("15 psf"));
    row(QObject::tr("Ground snow load"), info("snowLoad"), true);
    row(QObject::tr("Wind speed"), info("windSpeed"), true);
    row(QObject::tr("Seismic design category"), info("seismicCategory"), true);
    row(QObject::tr("Frost depth"), info("frostDepth"), true);
    row(QObject::tr("Framing lumber"), info("lumber"));
    html += QStringLiteral("</table>");
    // Areas.
    heading(QObject::tr("AREA TABLE"));
    const hewn::AreaSummary areas = hewn::areaSummary(p);
    auto sq = [&](double mm2) { return hewn::units::formatArea(mm2, p.unitSystem); };
    for (const hewn::AreaLine &a : areas.floors)
        row(QObject::tr("%1 (heated)").arg(a.name), sq(a.area));
    row(QObject::tr("Total heated area"), sq(areas.living));
    if (areas.garage > 0)
        row(QObject::tr("Garage"), sq(areas.garage));
    if (areas.porches > 0)
        row(QObject::tr("Covered porches"), sq(areas.porches));
    if (areas.decks > 0)
        row(QObject::tr("Decks"), sq(areas.decks));
    row(QObject::tr("Total"), sq(areas.living + areas.garage + areas.porches + areas.decks));
    if (p.site.placed) {
        const double lot = p.site.lotWidth * p.site.lotDepth;
        row(QObject::tr("Lot area"), sq(lot));
        const hewn::SitePlan plan = hewn::sitePlan(p);
        if (lot > 0 && plan.footprint.size() >= 3)
            row(QObject::tr("Lot coverage"), QStringLiteral("%1%").arg(std::abs(hewn::area(plan.footprint)) / lot * 100, 0, 'f', 1));
    }
    return html + QStringLiteral("</table></div>");
}

QString notesInColumnsHtml(const QString &heading, const QStringList &notes, int columns, double fontPt)
{
    columns = std::clamp(columns, 1, 4);
    // Split by length, so the columns come out about even.
    int total = 0;
    for (const QString &n : notes)
        total += int(n.size()) + 40;
    QString html = QStringLiteral("<div style='font-size: %1pt'><p style='font-size: %2pt; margin-bottom: 4px'><b>%3</b></p>"
                                  "<table cellspacing='0' cellpadding='0' width='100%'><tr>")
                       .arg(fontPt)
                       .arg(fontPt * 1.25)
                       .arg(esc(heading));
    int i = 0;
    for (int c = 0; c < columns; ++c) {
        html += QStringLiteral("<td width='%1%' valign='top' style='padding-right: 10px'>").arg(100 / columns);
        int used = 0;
        while (i < notes.size() && (c == columns - 1 || used < total / columns)) {
            used += int(notes[i].size()) + 40;
            html += QStringLiteral("<p style='margin-left: 16px; text-indent: -16px; margin-bottom: 3px'>%1.&nbsp;&nbsp;%2</p>")
                        .arg(i + 1)
                        .arg(esc(notes[i]));
            ++i;
        }
        html += QStringLiteral("</td>");
    }
    return html + QStringLiteral("</tr></table></div>");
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
