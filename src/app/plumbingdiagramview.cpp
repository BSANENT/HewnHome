#include "plumbingdiagramview.h"

#include "pdfexport.h"

#include <QDate>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

using namespace hewn;

namespace {
QColor colourOf(RunKind k)
{
    switch (k) {
    case RunKind::Drain: return QColor(0x5a, 0x4a, 0x3a);
    case RunKind::Vent: return QColor(0x5a, 0x4a, 0x3a);
    case RunKind::Cold: return QColor(0x2f, 0x6f, 0xb5);
    case RunKind::Hot: return QColor(0xc0, 0x39, 0x2b);
    default: return Qt::black;
    }
}
Qt::PenStyle styleOf(RunKind k)
{
    switch (k) {
    case RunKind::Vent: return Qt::DashLine;
    case RunKind::Cold: return Qt::DashLine;
    case RunKind::Hot: return Qt::DashDotLine;
    default: return Qt::SolidLine;
    }
}
} // namespace

void paintIsoDiagram(QPainter &painter, const QRectF &area, const IsoDiagram &d)
{
    painter.save();
    QFont titleFont = painter.font();
    titleFont.setPointSizeF(11);
    titleFont.setBold(true);
    QFont small = painter.font();
    small.setPointSizeF(6.5);
    small.setBold(false);
    painter.setFont(titleFont);
    painter.setPen(Qt::black);
    painter.drawText(QRectF(area.left(), area.top(), area.width(), 18), Qt::AlignLeft | Qt::AlignVCenter, d.title.toUpper());
    const double notesH = 11.0 * d.notes.size() + 6;
    const QRectF draw = area.adjusted(10, 26, -10, -notesH - 8);
    if (d.empty()) {
        painter.setFont(small);
        painter.drawText(draw, Qt::AlignCenter, QObject::tr("No plumbing fixtures yet: add them with the Cabinets tool."));
        painter.restore();
        return;
    }
    // Fit the projected drawing.
    double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
    auto grow = [&](Vec3 v) {
        const Vec2 q = isoProject(v);
        x0 = std::min(x0, q.x), x1 = std::max(x1, q.x), y0 = std::min(y0, q.y), y1 = std::max(y1, q.y);
    };
    for (const IsoSegment &s : d.segments)
        grow(s.a), grow(s.b);
    const double pad = units::feet(3);
    x0 -= pad, x1 += pad * 2, y0 -= pad, y1 += pad;
    const double k = std::min(draw.width() / std::max(1.0, x1 - x0), draw.height() / std::max(1.0, y1 - y0));
    const QPointF origin(draw.left() + (draw.width() - (x1 - x0) * k) / 2, draw.top() + (draw.height() - (y1 - y0) * k) / 2);
    auto toPage = [&](Vec3 v) {
        const Vec2 q = isoProject(v);
        return QPointF(origin.x() + (q.x - x0) * k, origin.y() + (y1 - q.y) * k);
    };
    painter.setRenderHint(QPainter::Antialiasing);
    for (const IsoSegment &s : d.segments) {
        const bool big = s.kind == RunKind::Drain && (s.size.startsWith(QLatin1Char('3')) || s.size.startsWith(QLatin1Char('4')));
        QPen pen(colourOf(s.kind), s.kind == RunKind::Drain ? (big ? 2.2 : 1.5) : 1.0, styleOf(s.kind));
        pen.setCapStyle(Qt::FlatCap);
        painter.setPen(pen);
        painter.drawLine(toPage(s.a), toPage(s.b));
    }
    painter.setPen(QPen(Qt::black, 0.8));
    painter.setBrush(Qt::white);
    for (const Vec3 &c : d.cleanouts) {
        const QPointF q = toPage(c);
        painter.drawRect(QRectF(q.x() - 2.5, q.y() - 2.5, 5, 5));
    }
    painter.setFont(small);
    const QFontMetricsF fm(small);
    std::vector<QRectF> placed;
    for (const IsoText &t : d.texts) {
        const QPointF q = toPage(t.at);
        QRectF box = fm.boundingRect(t.text).adjusted(-1, 0, 1, 0);
        QPointF at = t.fixture ? q + QPointF(6, -6) : q + QPointF(4, 0);
        // Step labels up until they clear the ones already placed.
        for (int tries = 0; tries < 8; ++tries) {
            const QRectF r = box.translated(at);
            if (std::none_of(placed.begin(), placed.end(), [&](const QRectF &o) { return o.intersects(r); }))
                break;
            at.ry() -= fm.height();
        }
        if (t.fixture) {
            painter.setPen(QPen(QColor(0x55, 0x55, 0x55), 0.5));
            painter.drawLine(q, at + QPointF(0, -fm.height() * 0.3));
        }
        painter.setPen(Qt::black);
        painter.drawText(at, t.text);
        placed.push_back(box.translated(at));
    }
    // Notes and the line legend.
    double y = area.bottom() - notesH;
    for (const QString &n : d.notes) {
        painter.drawText(QPointF(area.left() + 4, y + 8), QStringLiteral("•  ") + n);
        y += 11;
    }
    painter.restore();
}

bool hasPlumbingDiagrams(const Project &project) { return !dwvDiagram(project).empty() || !waterDiagram(project).empty(); }

void paintPlumbingDiagramSheet(QPainter &painter, const QRectF &printable, const Project &project, const QString &title, const QString &sheet)
{
    const QRectF area = printable.adjusted(0, 0, 0, -kTitleBlockHeight - 26);
    const double gap = 18;
    const QRectF left(area.left(), area.top(), (area.width() - gap) / 2, area.height());
    const QRectF right(left.right() + gap, area.top(), left.width(), area.height());
    paintIsoDiagram(painter, left, dwvDiagram(project));
    paintIsoDiagram(painter, right, waterDiagram(project));
    // Legend.
    painter.save();
    QFont small = painter.font();
    small.setPointSizeF(6.5);
    painter.setFont(small);
    double x = area.left();
    const double y = area.bottom() + 14;
    for (const auto &[kind, name] : {std::pair{RunKind::Drain, QObject::tr("Drain and waste")}, std::pair{RunKind::Vent, QObject::tr("Vent")},
                                     std::pair{RunKind::Cold, QObject::tr("Cold water")}, std::pair{RunKind::Hot, QObject::tr("Hot water")}}) {
        painter.setPen(QPen(colourOf(kind), 1.4, styleOf(kind)));
        painter.drawLine(QPointF(x, y - 2.5), QPointF(x + 24, y - 2.5));
        painter.setPen(Qt::black);
        painter.drawText(QPointF(x + 28, y), name);
        x += 40 + QFontMetricsF(small).horizontalAdvance(name);
    }
    painter.drawRect(QRectF(x, y - 5, 5, 5));
    painter.drawText(QPointF(x + 9, y), QObject::tr("Cleanout"));
    painter.restore();
    paintTitleBlock(painter, printable, {QObject::tr("Project"), QObject::tr("Sheet"), QObject::tr("Scale"), QObject::tr("Date")},
                    {title, QStringLiteral("%1  %2").arg(sheet, QObject::tr("Plumbing riser diagrams")), QObject::tr("Not to scale"),
                     QDate::currentDate().toString(Qt::ISODate)});
}

PlumbingDiagramDialog::PlumbingDiagramDialog(const Project &project, const QString &planName, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Plumbing riser diagrams"));
    resize(1200, 800);
    const QSizeF page(1224, 792);  // 17 x 11 in points
    QImage img((page * 1.4).toSize(), QImage::Format_RGB32);
    img.fill(Qt::white);
    {
        QPainter p(&img);
        p.scale(1.4, 1.4);
        paintPlumbingDiagramSheet(p, QRectF(QPointF(24, 24), page - QSizeF(48, 48)), project, planName, QStringLiteral("P"));
    }
    auto *label = new QLabel;
    label->setPixmap(QPixmap::fromImage(img));
    auto *scroll = new QScrollArea;
    scroll->setWidget(label);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *pdf = buttons->addButton(tr("Save PDF…"), QDialogButtonBox::ActionRole);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(pdf, &QPushButton::clicked, this, [this, project, planName] {
        const QString path = QFileDialog::getSaveFileName(this, tr("Save riser diagrams"), planName + tr(" plumbing risers.pdf"), tr("PDF (*.pdf)"));
        if (path.isEmpty())
            return;
        QPdfWriter pdf(path);
        pdf.setResolution(72);
        pdf.setPageLayout(QPageLayout(sheetSize(project.unitSystem), QPageLayout::Landscape, QMarginsF(36, 36, 36, 36)));
        pdf.setCreator(QStringLiteral("HewnHome"));
        QPainter painter;
        if (!painter.begin(&pdf)) {
            QMessageBox::warning(this, tr("Save riser diagrams"), tr("Could not write the PDF to %1.").arg(path));
            return;
        }
        const QRectF r = pdf.pageLayout().paintRect(QPageLayout::Point);
        paintPlumbingDiagramSheet(painter, QRectF(0, 0, r.width(), r.height()), project, planName, QStringLiteral("P"));
    });
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(scroll, 1);
    layout->addWidget(buttons);
}
