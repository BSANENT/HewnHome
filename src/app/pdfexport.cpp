#include "pdfexport.h"
#include "site.h"
#include "remodel.h"
#include "theme.h"
#include "sectionview.h"
#include "interiorview.h"

#include "model.h"
#include "planscene.h"

#include <QDate>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include "elevation.h"
#include "materialsdialog.h"
#include "materials.h"
#include "schedule.h"
#include "foundation.h"
#include "mep.h"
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
    return bounds;
}

} // namespace

double paintTitleBlock(QPainter &painter, const QRectF &printable, const QStringList &captions, const QStringList &values)
{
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
    return QPageSize(system == hewn::units::System::Metric ? QPageSize::A3 : QPageSize::Tabloid);
}

bool paintPlanSheet(QPainter &painter, const QRectF &printable, PlanScene *scene, const hewn::Project &project,
                    const QString &title, const QString &sheet, const QString &sheetName)
{
    const QRectF bounds = modelBounds(scene);
    if (bounds.isEmpty())
        return false;
    // Room for dimensions and labels around the drawing.
    const QRectF source = bounds.adjusted(-hewn::units::feet(4), -hewn::units::feet(4), hewn::units::feet(4),
                                          hewn::units::feet(4));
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

bool exportPlanSet(PlanScene *scene, hewn::Project &project, const QString &title, const QString &path, QString *error)
{
    if (project.walls().empty()) {
        if (error)
            *error = QObject::tr("There is nothing to export yet. Draw some walls or rooms first.");
        return false;
    }
    QPdfWriter pdf(path);
    QPainter painter;
    if (!beginSheetPdf(pdf, painter, title, path, error, project.unitSystem))
        return false;
    const QRectF printable = printableOf(pdf);
    std::optional<PrintColors> light(std::in_place);  // paper colours while the sheets are drawn
    const hewn::Id active = project.activeLevel();
    const PlanMode mode = scene->mode();
    bool first = true;
    // The site plan leads the set once the real lot has been entered.
    if (project.site.placed && !hewn::sitePlan(project).empty()) {
        scene->setMode(PlanMode::Site);
        scene->rebuild(project);
        paintPlanSheet(painter, printable, scene, project, title, QStringLiteral("A-0"), QObject::tr("Site plan"));
        first = false;
    }
    scene->setMode(PlanMode::Floor);
    int sheet = 1;
    for (const hewn::Level &l : std::vector<hewn::Level>(project.levels())) {
        project.setActiveLevel(l.id);
        scene->rebuild(project);
        if (modelBounds(scene).isEmpty())
            continue;
        if (!first)
            pdf.newPage();
        first = false;
        paintPlanSheet(painter, printable, scene, project, title, QStringLiteral("A-%1").arg(sheet++));
    }
    if (!first)
        pdf.newPage();
    paintElevationsSheet(painter, printable, project, title, QStringLiteral("A-%1").arg(sheet++));
    if (!hewn::buildingSection(project, hewn::defaultSectionCut(project)).empty()) {
        pdf.newPage();
        paintSectionsSheet(painter, printable, project, title, QStringLiteral("A-%1").arg(sheet++));
    }
    // Kitchen, bath and laundry walls, six to a sheet.
    {
        const auto interiors = hewn::interiorElevations(project);
        for (size_t i = 0; i < interiors.size(); i += kInteriorPerSheet) {
            pdf.newPage();
            const std::vector<hewn::InteriorElevation> part(interiors.begin() + i,
                                                             interiors.begin() + std::min(interiors.size(), i + kInteriorPerSheet));
            paintInteriorSheet(painter, printable, project, part, int(i) + 1, title, QStringLiteral("A-%1").arg(sheet++));
        }
    }
    // Door and window schedules.
    if (!hewn::doorSchedule(project).empty() || !hewn::windowSchedule(project).empty()) {
        pdf.newPage();
        QTextDocument doc;
        doc.setDocumentMargin(0);
        doc.setHtml(hewn::schedulesHtml(project, title));
        const QSizeF pageSize(printable.width(), printable.height() - kTitleBlockHeight - 18);
        doc.setPageSize(pageSize);
        const QString sheetNo = QStringLiteral("A-%1").arg(sheet++);
        const int pages = doc.pageCount();
        for (int i = 0; i < pages; ++i) {
            if (i > 0)
                pdf.newPage();
            painter.save();
            painter.translate(printable.left(), printable.top() - i * pageSize.height());
            doc.drawContents(&painter, QRectF(0, i * pageSize.height(), pageSize.width(), pageSize.height()));
            painter.restore();
            paintTitleBlock(painter, printable, {QObject::tr("Project"), QObject::tr("Sheet"), QObject::tr("Page"), QObject::tr("Date")},
                            {title, QStringLiteral("%1  %2").arg(sheetNo, QObject::tr("Door and window schedules")),
                             QObject::tr("%1 of %2").arg(i + 1).arg(pages), QDate::currentDate().toString(Qt::ISODate)});
        }
    }
    // The foundation plan, on its own structural sheet.
    if (!hewn::foundationPlan(project).empty()) {
        scene->setMode(PlanMode::Foundation);
        scene->rebuild(project);
        pdf.newPage();
        paintPlanSheet(painter, printable, scene, project, title, QStringLiteral("S-1"), QObject::tr("Foundation plan"));
        scene->setMode(PlanMode::Floor);
    }
    // A framing plan for every floor.
    int structural = hewn::foundationPlan(project).empty() ? 1 : 2;
    scene->setMode(PlanMode::Framing);
    for (const hewn::Level &l : std::vector<hewn::Level>(project.levels())) {
        project.setActiveLevel(l.id);
        scene->rebuild(project);
        if (modelBounds(scene).isEmpty())
            continue;
        pdf.newPage();
        paintPlanSheet(painter, printable, scene, project, title, QStringLiteral("S-%1").arg(structural++),
                       QObject::tr("%1 framing").arg(l.name));
    }
    // Plumbing (P) and heating and cooling (M) sheets for every floor that has any.
    for (const auto &[sheetMode, prefix, name] : {std::tuple{PlanMode::Plumbing, QStringLiteral("P"), QObject::tr("%1 plumbing")},
                                             std::tuple{PlanMode::Hvac, QStringLiteral("M"), QObject::tr("%1 heating and cooling")}}) {
        int n = 1;
        scene->setMode(sheetMode);
        for (const hewn::Level &l : std::vector<hewn::Level>(project.levels())) {
            const bool any = sheetMode == PlanMode::Plumbing ? !hewn::plumbingPlan(project, l.id).empty() : !hewn::hvacPlan(project, l.id).empty();
            if (!any)
                continue;
            project.setActiveLevel(l.id);
            scene->rebuild(project);
            pdf.newPage();
            paintPlanSheet(painter, printable, scene, project, title, QStringLiteral("%1-%2").arg(prefix).arg(n++), name.arg(l.name));
        }
    }
    scene->setMode(PlanMode::Floor);
    project.setActiveLevel(active);
    scene->setMode(mode);
    light.reset();
    scene->rebuild(project);


    pdf.newPage();
    paintMaterialsPages(painter, pdf, printable, project, title, QStringLiteral("A-%1").arg(sheet));
    painter.end();
    return true;
}
