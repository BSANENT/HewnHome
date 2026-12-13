#include "interiorview.h"

#include "pdfexport.h"

#include <QDate>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPageLayout>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <memory>

using namespace hewn;

namespace {

constexpr double kDimRoom = 34;     // below the floor line, for the width chain and overall
constexpr double kSideRoom = 64;    // right of the wall, for heights
constexpr double kCaptionRoom = 30;

QFont uiFont(double pt, bool bold = false)
{
    QFont f(QStringLiteral("Helvetica"));
    f.setPointSizeF(std::max(4.0, pt));
    f.setBold(bold);
    return f;
}

QString shortLength(double mm, units::System system) { return units::formatLength(mm, system); }

std::vector<DrawingScale> interiorScales(units::System system)
{
    std::vector<DrawingScale> out;
    if (system == units::System::Metric) {
        for (int ratio : {20, 25, 50, 100})
            out.push_back({72.0 / 25.4 / ratio, QStringLiteral("1:%1").arg(ratio)});
        return out;
    }
    const std::pair<double, const char *> imperial[] = {
        {0.5, "1/2\" = 1'-0\""}, {0.375, "3/8\" = 1'-0\""}, {0.25, "1/4\" = 1'-0\""}, {3.0 / 16.0, "3/16\" = 1'-0\""}, {0.125, "1/8\" = 1'-0\""}};
    for (const auto &[inchesPerFoot, label] : imperial)
        out.push_back({inchesPerFoot * 72.0 / units::kMmPerFoot, QString::fromLatin1(label)});
    return out;
}

} // namespace

QSizeF interiorElevationSize(const InteriorElevation &e, double k)
{
    return {e.length * k + kSideRoom, std::max(e.top, e.height) * k + kDimRoom + kCaptionRoom + 6};
}

void paintInteriorElevation(QPainter &painter, QPointF topLeft, const InteriorElevation &e, double k, int number,
                            const QString &scaleLabel, units::System system)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const double ox = topLeft.x(), oy = topLeft.y() + 6 + std::max(e.top, e.height) * k;  // floor line
    auto map = [&](Vec2 v) { return QPointF(ox + v.x * k, oy - v.y * k); };
    auto path = [&](const Polygon &poly) {
        QPolygonF q;
        for (Vec2 v : poly)
            q << map(v);
        QPainterPath p;
        p.addPolygon(q);
        p.closeSubpath();
        return p;
    };
    const double tile = units::inches(12) * k;

    for (const ElevShape &s : e.shapes) {
        const QPainterPath p = path(s.shape);
        QColor fill;
        double pen = 0.6;
        switch (s.part) {
        case ElevPart::Wall: fill = QColor(0xfa, 0xf8, 0xf3); pen = 0.4; break;
        case ElevPart::Opening: fill = Qt::white; break;
        case ElevPart::Glass: fill = QColor(0xd6, 0xe9, 0xf3); break;
        case ElevPart::Cabinet: fill = QColor(0xee, 0xe3, 0xcf); break;
        case ElevPart::Counter: fill = QColor(0x8e, 0x8a, 0x84); break;
        case ElevPart::Backsplash: fill = QColor(0xf1, 0xf0, 0xec); break;
        case ElevPart::Appliance: fill = QColor(0xe2, 0xe5, 0xe8); break;
        case ElevPart::Fixture: fill = Qt::white; break;
        case ElevPart::Tile: fill = QColor(0xee, 0xf1, 0xf2); pen = 0.4; break;
        case ElevPart::Mirror: fill = QColor(0xe3, 0xee, 0xf4); break;
        case ElevPart::Hood: fill = QColor(0xd3, 0xd7, 0xdb); break;
        case ElevPart::Device: fill = Qt::white; pen = 0.4; break;
        }
        painter.setPen(QPen(Qt::black, pen));
        painter.setBrush(fill);
        painter.drawPath(p);
        if (s.part == ElevPart::Tile || s.part == ElevPart::Backsplash) {
            // A tile grid.
            painter.save();
            painter.setClipPath(p);
            painter.setPen(QPen(QColor(0xb8, 0xbc, 0xbe), 0.3));
            const QRectF r = p.boundingRect();
            const double step = s.part == ElevPart::Tile ? tile : tile / 3;
            for (double y = r.bottom(); y > r.top(); y -= step)
                painter.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
            for (double x = r.left(); x < r.right(); x += step * (s.part == ElevPart::Tile ? 2 : 2))
                painter.drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
            painter.restore();
        }
        if (s.part == ElevPart::Mirror) {
            const QRectF r = p.boundingRect();
            painter.setPen(QPen(QColor(0x9a, 0xb6, 0xc6), 0.4));
            painter.drawLine(r.topLeft() + QPointF(r.width() * 0.15, r.height() * 0.15), r.topLeft() + QPointF(r.width() * 0.3, 0.02 * r.height()));
            painter.drawLine(r.topLeft() + QPointF(r.width() * 0.15, r.height() * 0.35), r.topLeft() + QPointF(r.width() * 0.45, 0.05 * r.height()));
        }
    }
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(Qt::black, 0.45));
    for (const auto &[a, b] : e.lines)
        painter.drawLine(map(a), map(b));
    for (const ElevCircle &c : e.circles)
        painter.drawEllipse(map(c.centre), c.radius * k, c.radius * k);

    // Floor and ceiling.
    painter.setPen(QPen(Qt::black, 1.6));
    painter.drawLine(map({0, 0}) - QPointF(6, 0), map({e.length, 0}) + QPointF(6, 0));
    painter.setPen(QPen(Qt::black, 1.0));
    painter.setBrush(Qt::NoBrush);
    if (!e.shapes.empty() && e.shapes.front().part == ElevPart::Wall)
        painter.drawPath(path(e.shapes.front().shape));  // the ceiling line follows a vault
    else
        painter.drawRect(QRectF(map({0, e.height}), map({e.length, 0})));

    for (const ElevText &t : e.texts) {
        painter.setFont(uiFont(t.height * k * 0.9, true));
        const QPointF c = map(t.at);
        const QFontMetricsF fm(painter.font());
        const double w = fm.horizontalAdvance(t.text);
        painter.setPen(Qt::black);
        painter.drawText(QRectF(c.x() - w / 2 - 1, c.y() - fm.height() / 2, w + 2, fm.height()), Qt::AlignCenter, t.text);
    }

    // Widths along the floor, then the overall length.
    painter.setFont(uiFont(5.5));
    const QFontMetricsF fm(painter.font());
    auto hdim = [&](double x0, double x1, double y) {
        const QPointF a = map({x0, 0}) + QPointF(0, y), b = map({x1, 0}) + QPointF(0, y);
        painter.setPen(QPen(Qt::black, 0.4));
        painter.drawLine(a, b);
        for (QPointF p : {a, b}) {
            painter.drawLine(p + QPointF(-2, 2), p + QPointF(2, -2));
            painter.drawLine(p + QPointF(0, -4), p + QPointF(0, 3));
        }
        const QString text = shortLength(x1 - x0, system);
        const double w = fm.horizontalAdvance(text);
        if (w + 2 < b.x() - a.x())
            painter.drawText(QRectF((a.x() + b.x()) / 2 - w / 2, a.y() - fm.height() - 0.5, w, fm.height()), Qt::AlignCenter, text);
    };
    if (e.breaks.size() > 2)
        for (size_t i = 0; i + 1 < e.breaks.size(); ++i)
            hdim(e.breaks[i], e.breaks[i + 1], 12);
    hdim(0, e.length, 26);

    // Heights at the right.
    const double vx = map({e.length, 0}).x() + 12;
    painter.setPen(QPen(Qt::black, 0.4));
    painter.drawLine(QPointF(vx, map({0, 0}).y()), QPointF(vx, map({0, e.height}).y()));
    std::vector<double> hs{0.0};
    hs.insert(hs.end(), e.heights.begin(), e.heights.end());
    for (double h : hs) {
        const double y = map({0, h}).y();
        painter.drawLine(QPointF(vx - 2, y + 2), QPointF(vx + 2, y - 2));
        painter.drawLine(QPointF(vx - 4, y), QPointF(vx + 3, y));
        if (h > 0)
            painter.drawText(QRectF(vx + 4, y - fm.height() / 2, kSideRoom - 16, fm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                             shortLength(h, system));
    }

    // Caption: number, title, scale and finishes.
    const double capY = oy + kDimRoom;
    const QPointF bubble(ox + 9, capY + 9);
    painter.setPen(QPen(Qt::black, 0.8));
    painter.drawEllipse(bubble, 8, 8);
    painter.setFont(uiFont(8, true));
    painter.drawText(QRectF(bubble.x() - 8, bubble.y() - 8, 16, 16), Qt::AlignCenter, QString::number(number));
    painter.setFont(uiFont(8.5, true));
    painter.drawText(QPointF(ox + 22, capY + 8), e.title.toUpper());
    painter.setFont(uiFont(6));
    painter.drawText(QPointF(ox + 22, capY + 17), scaleLabel + QStringLiteral("   ·   ") + e.notes.join(QStringLiteral(" · ")));
    painter.restore();
}

void paintInteriorSheet(QPainter &painter, const QRectF &printable, const Project &project, const std::vector<InteriorElevation> &els,
                        int firstNumber, const QString &title, const QString &sheet)
{
    const QRectF area = printable.adjusted(0, 0, 0, -kTitleBlockHeight - 12);
    const int cols = 3, rows = 2;
    const QSizeF cell(area.width() / cols, area.height() / rows);
    const auto scales = interiorScales(project.unitSystem);
    const DrawingScale *chosen = &scales.back();
    for (const DrawingScale &s : scales) {
        bool fits = true;
        for (const InteriorElevation &e : els) {
            const QSizeF size = interiorElevationSize(e, s.ptPerMm);
            fits &= size.width() <= cell.width() - 16 && size.height() <= cell.height() - 8;
        }
        if (fits) {
            chosen = &s;
            break;
        }
    }
    for (size_t i = 0; i < els.size() && i < size_t(cols * rows); ++i) {
        const QSizeF size = interiorElevationSize(els[i], chosen->ptPerMm);
        const QPointF cellTop(area.left() + (i % cols) * cell.width(), area.top() + (i / cols) * cell.height());
        const QPointF at(cellTop.x() + (cell.width() - size.width()) / 2, cellTop.y() + (cell.height() - size.height()) / 2);
        paintInteriorElevation(painter, at, els[i], chosen->ptPerMm, firstNumber + int(i), chosen->label, project.unitSystem);
    }
    paintTitleBlock(painter, printable, {QObject::tr("Project"), QObject::tr("Sheet"), QObject::tr("Scale"), QObject::tr("Date")},
                    {title, QStringLiteral("%1  %2").arg(sheet, QObject::tr("Interior elevations")), chosen->label,
                     QDate::currentDate().toString(Qt::ISODate)});
}

namespace {

bool exportInteriorPdf(const Project &project, const QString &title, const QString &path, QString *error)
{
    const auto els = interiorElevations(project);
    if (els.empty()) {
        *error = QObject::tr("No room has cabinets or fixtures against its walls yet.");
        return false;
    }
    QPdfWriter pdf(path);
    pdf.setResolution(72);
    pdf.setPageLayout(QPageLayout(sheetSize(project.unitSystem), QPageLayout::Landscape, QMarginsF(36, 36, 36, 36)));
    pdf.setTitle(title);
    pdf.setCreator(QStringLiteral("HewnHome"));
    QPainter painter;
    if (!painter.begin(&pdf)) {
        *error = QObject::tr("Could not write the PDF to %1.").arg(path);
        return false;
    }
    const QRectF page = pdf.pageLayout().paintRect(QPageLayout::Point);
    for (size_t i = 0; i < els.size(); i += kInteriorPerSheet) {
        if (i > 0)
            pdf.newPage();
        const std::vector<InteriorElevation> part(els.begin() + i, els.begin() + std::min(els.size(), i + kInteriorPerSheet));
        paintInteriorSheet(painter, QRectF(0, 0, page.width(), page.height()), project, part, int(i) + 1, title,
                           QStringLiteral("A-%1").arg(5 + i / kInteriorPerSheet));
    }
    painter.end();
    return true;
}

} // namespace

InteriorElevationsDialog::InteriorElevationsDialog(const Project &project, const QString &planName, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Interior elevations"));
    resize(1100, 680);
    auto *layout = new QVBoxLayout(this);
    auto *row = new QHBoxLayout;
    layout->addLayout(row, 1);
    auto *list = new QListWidget(this);
    list->setFixedWidth(240);
    row->addWidget(list);
    auto *view = new QLabel(this);
    view->setAlignment(Qt::AlignCenter);
    view->setStyleSheet(QStringLiteral("background: white; color: black;"));
    view->setMinimumSize(820, 600);
    row->addWidget(view, 1);

    const auto els = std::make_shared<std::vector<InteriorElevation>>(interiorElevations(project));
    for (size_t i = 0; i < els->size(); ++i)
        list->addItem(QStringLiteral("%1. %2").arg(i + 1).arg((*els)[i].title));
    if (els->empty())
        view->setText(tr("Add cabinets, appliances or bath fixtures against a room's walls, and its elevations appear here."));
    const units::System system = project.unitSystem;
    connect(list, &QListWidget::currentRowChanged, this, [this, view, els, system](int r) {
        if (r < 0 || r >= int(els->size()))
            return;
        const InteriorElevation &e = (*els)[size_t(r)];
        const QSize size(820, 600);
        const double k = std::min((size.width() - 40 - kSideRoom) / e.length, (size.height() - 40 - kDimRoom - kCaptionRoom) / std::max(e.top, e.height));
        const qreal dpr = devicePixelRatioF();
        QPixmap pm(size * dpr);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::white);
        QPainter p(&pm);
        const QSizeF s = interiorElevationSize(e, k);
        paintInteriorElevation(p, QPointF((size.width() - s.width()) / 2, (size.height() - s.height()) / 2), e, k, r + 1, tr("Not to scale on screen"),
                               system);
        p.end();
        view->setPixmap(pm);
    });
    if (!els->empty())
        list->setCurrentRow(0);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton *pdf = buttons->addButton(tr("Save as PDF…"), QDialogButtonBox::ActionRole);
    pdf->setEnabled(!els->empty());
    connect(pdf, &QPushButton::clicked, this, [this, &project, planName] {
        const QString path = QFileDialog::getSaveFileName(
            this, tr("Save kitchen and bath elevations"),
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') + planName + tr(" interior elevations.pdf"),
            tr("PDF (*.pdf)"));
        if (path.isEmpty())
            return;
        QString error;
        if (!exportInteriorPdf(project, planName, path, &error))
            QMessageBox::warning(this, tr("Save kitchen and bath elevations"), error);
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}
