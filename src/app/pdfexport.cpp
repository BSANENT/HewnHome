#include "pdfexport.h"

#include "model.h"
#include "planscene.h"

#include <QDate>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <vector>

namespace {

struct Scale {
    double paperInchesPerFoot;
    const char *label;
};

// Common architectural scales, largest first.
constexpr Scale kScales[] = {
    {0.5, "1/2\" = 1'-0\""}, {0.25, "1/4\" = 1'-0\""}, {3.0 / 16.0, "3/16\" = 1'-0\""},
    {0.125, "1/8\" = 1'-0\""}, {1.0 / 16.0, "1/16\" = 1'-0\""},
};

QRectF modelBounds(PlanScene *scene)
{
    QRectF bounds;
    for (QGraphicsItem *item : scene->items())
        if (item->isVisible() && !(item->flags() & QGraphicsItem::ItemIgnoresTransformations) && !item->data(kIdRole).isNull())
            bounds |= item->sceneBoundingRect();
    return bounds;
}

} // namespace

bool exportPlanPdf(PlanScene *scene, const hewn::Project &project, const QString &title, const QString &path,
                   QString *error)
{
    const QRectF bounds = modelBounds(scene);
    if (bounds.isEmpty()) {
        if (error)
            *error = QObject::tr("There is nothing to export yet. Draw some walls or rooms first.");
        return false;
    }
    // Room for dimensions and labels around the drawing.
    const QRectF source = bounds.adjusted(-hewn::units::feet(4), -hewn::units::feet(4), hewn::units::feet(4),
                                          hewn::units::feet(4));

    QPdfWriter pdf(path);
    pdf.setResolution(72);  // 1 unit = 1 point; keeps on-screen label sizes sensible on paper
    pdf.setPageLayout(QPageLayout(QPageSize(QPageSize::Tabloid), QPageLayout::Landscape, QMarginsF(36, 36, 36, 36)));
    pdf.setTitle(title);
    pdf.setCreator(QStringLiteral("HewnHome"));

    QPainter painter;
    if (!painter.begin(&pdf)) {
        if (error)
            *error = QObject::tr("Could not write the PDF to %1.").arg(path);
        return false;
    }

    const QRectF page = pdf.pageLayout().paintRect(QPageLayout::Point);
    const QRectF printable(0, 0, page.width(), page.height());
    const double titleBlockHeight = 72;
    const QRectF drawingArea = printable.adjusted(0, 0, 0, -titleBlockHeight - 12);

    const Scale *chosen = &kScales[std::size(kScales) - 1];
    for (const Scale &s : kScales) {
        const double ptPerMm = s.paperInchesPerFoot * 72.0 / hewn::units::kMmPerFoot;
        if (source.width() * ptPerMm <= drawingArea.width() && source.height() * ptPerMm <= drawingArea.height()) {
            chosen = &s;
            break;
        }
    }
    const double ptPerMm = chosen->paperInchesPerFoot * 72.0 / hewn::units::kMmPerFoot;
    const QSizeF size = source.size() * ptPerMm;
    QRectF target(QPointF(0, 0), size);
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

    // Title block across the bottom of the sheet.
    const QRectF block(0, printable.height() - titleBlockHeight, printable.width(), titleBlockHeight);
    painter.setPen(QPen(Qt::black, 1.0));
    painter.drawRect(block);
    const double col = block.width() / 4;
    for (int i = 1; i < 4; ++i)
        painter.drawLine(QPointF(block.left() + col * i, block.top()), QPointF(block.left() + col * i, block.bottom()));

    auto cell = [&](int i, const QString &caption, const QString &value) {
        const QRectF r(block.left() + col * i + 10, block.top() + 8, col - 20, block.height() - 16);
        QFont f = painter.font();
        f.setPointSizeF(8);
        painter.setFont(f);
        painter.drawText(r, Qt::AlignLeft | Qt::AlignTop, caption.toUpper());
        f.setPointSizeF(14);
        f.setBold(true);
        painter.setFont(f);
        painter.drawText(r, Qt::AlignLeft | Qt::AlignBottom, value);
        f.setBold(false);
        painter.setFont(f);
    };
    cell(0, QObject::tr("Project"), title);
    cell(1, QObject::tr("Sheet"), QObject::tr("A-1  Floor plan"));
    cell(2, QObject::tr("Scale"), QString::fromLatin1(chosen->label));
    cell(3, QObject::tr("Living area / date"),
         QStringLiteral("%1  ·  %2")
             .arg(hewn::units::formatArea(project.totalRoomArea(), project.unitSystem),
                  QDate::currentDate().toString(Qt::ISODate)));

    painter.end();
    return true;
}
