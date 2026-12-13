#include "wallframingview.h"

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
#include <QPdfWriter>
#include <QPushButton>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <memory>

using namespace hewn;

namespace {

constexpr double kTopRoom = 14;     // above the top plate, for header labels that do not fit inside
constexpr double kDimRoom = 34;     // below the plate: opening chain and overall length
constexpr double kSideRoom = 64;    // right: heights
constexpr double kCaptionRoom = 24;
constexpr int kCutColumns = 3;
constexpr double kCutLine = 8.5;

QFont uiFont(double pt, bool bold = false)
{
    QFont f(QStringLiteral("Helvetica"));
    f.setPointSizeF(std::max(4.0, pt));
    f.setBold(bold);
    return f;
}

QColor fillOf(FramePiece::Kind kind)
{
    using K = FramePiece::Kind;
    switch (kind) {
    case K::BottomPlate:
    case K::TopPlate: return QColor(0xe6, 0xd3, 0xa8);
    case K::Stud: return QColor(0xf6, 0xec, 0xd2);
    case K::King: return QColor(0xec, 0xd8, 0xa6);
    case K::Jack: return QColor(0xdc, 0xbb, 0x7c);
    case K::Header: return QColor(0xc9, 0xa0, 0x62);
    case K::Cripple: return QColor(0xf6, 0xec, 0xd2);
    case K::Sill: return QColor(0xdc, 0xbb, 0x7c);
    case K::CornerBacker:
    case K::TBacker: return QColor(0xbf, 0xd8, 0xea);
    case K::FireBlock: return QColor(0xf2, 0xae, 0x96);
    }
    return Qt::white;
}

std::vector<QString> cutLines(const WallFramingElevation &e, units::System system)
{
    std::vector<WallFramingElevation::Cut> cuts = e.cutList;
    std::stable_sort(cuts.begin(), cuts.end(), [](const WallFramingElevation::Cut &a, const WallFramingElevation::Cut &b) {
        return a.part != b.part ? a.part < b.part : a.length > b.length;
    });
    std::vector<QString> out;
    for (const WallFramingElevation::Cut &c : cuts)
        out.push_back(c.total ? QStringLiteral("%1  %2 %3, cut to fit, %4 total").arg(c.count).arg(c.part, c.stock, units::formatLength(c.length, system))
                              : QStringLiteral("%1  %2 %3 × %4").arg(c.count).arg(c.part, c.stock, units::formatLength(c.length, system)));
    return out;
}

std::vector<DrawingScale> framingScales(units::System system)
{
    std::vector<DrawingScale> out;
    if (system == units::System::Metric) {
        for (int ratio : {25, 50, 75, 100, 150, 200})
            out.push_back({72.0 / 25.4 / ratio, QStringLiteral("1:%1").arg(ratio)});
        return out;
    }
    const std::pair<double, const char *> imperial[] = {{0.5, "1/2\" = 1'-0\""},     {0.375, "3/8\" = 1'-0\""},
                                                        {0.25, "1/4\" = 1'-0\""},    {3.0 / 16.0, "3/16\" = 1'-0\""},
                                                        {0.125, "1/8\" = 1'-0\""},   {3.0 / 32.0, "3/32\" = 1'-0\""},
                                                        {1.0 / 16.0, "1/16\" = 1'-0\""}};
    for (const auto &[inchesPerFoot, label] : imperial)
        out.push_back({inchesPerFoot * 72.0 / units::kMmPerFoot, QString::fromLatin1(label)});
    return out;
}

double cutHeight(const WallFramingElevation &e, units::System system)
{
    const size_t n = cutLines(e, system).size();
    return std::ceil(double(n) / kCutColumns) * kCutLine + 4;
}

double cutWidth() { return 3 * 120.0; }

} // namespace

QSizeF wallFramingSize(const WallFramingElevation &e, double k, units::System system)
{
    return {std::max(e.length * k + kSideRoom, cutWidth()), kTopRoom + e.height * k + kDimRoom + kCaptionRoom + cutHeight(e, system)};
}

void paintWallFraming(QPainter &painter, QPointF topLeft, const WallFramingElevation &e, double k, const QString &scaleLabel,
                      units::System system)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const double ox = topLeft.x(), oy = topLeft.y() + kTopRoom + e.height * k;  // bottom of the bottom plate
    auto map = [&](double x, double z) { return QPointF(ox + x * k, oy - z * k); };
    auto rect = [&](double x0, double x1, double z0, double z1) { return QRectF(map(x0, z1), map(x1, z0)); };

    // Rough openings first, so the framing draws over their edges.
    for (const WallFramingElevation::Rough &r : e.openings) {
        const QRectF q = rect(r.x0, r.x1, r.z0, r.z1);
        painter.setPen(QPen(QColor(0x80, 0x80, 0x80), 0.4, Qt::DashLine));
        painter.setBrush(Qt::NoBrush);
        painter.drawLine(q.topLeft(), q.bottomRight());
        painter.drawLine(q.bottomLeft(), q.topRight());
    }
    for (const FramePiece &pc : e.pieces) {
        painter.setPen(QPen(Qt::black, 0.35));
        painter.setBrush(fillOf(pc.kind));
        const QRectF q = rect(pc.from, pc.to, pc.z0, pc.z1);
        painter.drawRect(q);
        if (pc.kind == FramePiece::Kind::Header) {
            // Built-up headers: a line between the plies isn't shown; an X marks it as a beam.
            painter.setPen(QPen(Qt::black, 0.25));
            painter.drawLine(q.topLeft(), q.bottomRight());
        }
    }
    // Header sizes: inside the header if they fit, else just above it.
    painter.setFont(uiFont(5.2, true));
    QFontMetricsF lfm(painter.font());
    painter.setPen(Qt::black);
    for (const WallFramingElevation::Label &l : e.labels) {
        const QPointF c = map((l.x0 + l.x1) / 2, l.z);
        const double w = lfm.horizontalAdvance(l.text);
        QRectF box(c.x() - w / 2 - 2, c.y() - lfm.height() - 1, w + 4, lfm.height());
        painter.fillRect(box, Qt::white);
        painter.drawText(box, Qt::AlignCenter, l.text);
    }

    // Dimensions: rough opening edges along the bottom, then the overall plate length.
    painter.setFont(uiFont(5.5));
    const QFontMetricsF fm(painter.font());
    auto hdim = [&](double x0, double x1, double y) {
        const QPointF a = map(x0, 0) + QPointF(0, y), b = map(x1, 0) + QPointF(0, y);
        painter.setPen(QPen(Qt::black, 0.4));
        painter.drawLine(a, b);
        for (QPointF p : {a, b}) {
            painter.drawLine(p + QPointF(-2, 2), p + QPointF(2, -2));
            painter.drawLine(p + QPointF(0, -4), p + QPointF(0, 3));
        }
        const QString text = units::formatLength(x1 - x0, system);
        const double w = fm.horizontalAdvance(text);
        if (w + 2 < b.x() - a.x())
            painter.drawText(QRectF((a.x() + b.x()) / 2 - w / 2, a.y() - fm.height() - 0.5, w, fm.height()), Qt::AlignCenter, text);
    };
    std::vector<double> breaks{0.0, e.length};
    for (const WallFramingElevation::Rough &r : e.openings) {
        breaks.push_back(r.x0);
        breaks.push_back(r.x1);
    }
    std::sort(breaks.begin(), breaks.end());
    breaks.erase(std::unique(breaks.begin(), breaks.end(), [](double a, double b) { return std::abs(a - b) < 1.0; }), breaks.end());
    if (breaks.size() > 2)
        for (size_t i = 0; i + 1 < breaks.size(); ++i)
            hdim(breaks[i], breaks[i + 1], 12);
    hdim(0, e.length, 26);

    // Heights at the right: rough sills and heads, the plate.
    const double vx = map(e.length, 0).x() + 12;
    painter.setPen(QPen(Qt::black, 0.4));
    painter.drawLine(QPointF(vx, map(0, 0).y()), QPointF(vx, map(0, e.height).y()));
    std::vector<double> hs{e.height};
    for (const WallFramingElevation::Rough &r : e.openings) {
        hs.push_back(r.z1);
        if (!r.door)
            hs.push_back(r.z0);
    }
    std::sort(hs.begin(), hs.end());
    hs.erase(std::unique(hs.begin(), hs.end(), [](double a, double b) { return std::abs(a - b) < 6.0; }), hs.end());
    double lastY = 1e9;
    {
        const double y = map(0, 0).y();
        painter.drawLine(QPointF(vx - 2, y + 2), QPointF(vx + 2, y - 2));
        painter.drawLine(QPointF(vx - 4, y), QPointF(vx + 3, y));
    }
    for (double h : hs) {
        const double y = map(0, h).y();
        painter.drawLine(QPointF(vx - 2, y + 2), QPointF(vx + 2, y - 2));
        painter.drawLine(QPointF(vx - 4, y), QPointF(vx + 3, y));
        if (lastY - y > fm.height() * 0.9) {
            painter.drawText(QRectF(vx + 4, y - fm.height() / 2, kSideRoom - 8, fm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                             units::formatLength(h, system));
            lastY = y;
        }
    }

    // Caption: mark, title, stud and scale.
    const double capY = oy + kDimRoom;
    const QPointF bubble(ox + 10, capY + 9);
    painter.setPen(QPen(Qt::black, 0.8));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(bubble, 9.5, 9.5);
    painter.setFont(uiFont(7, true));
    painter.drawText(QRectF(bubble.x() - 9.5, bubble.y() - 9.5, 19, 19), Qt::AlignCenter, e.mark);
    painter.setFont(uiFont(8.5, true));
    painter.drawText(QPointF(ox + 24, capY + 8), e.title.toUpper());
    painter.setFont(uiFont(6));
    painter.drawText(QPointF(ox + 24, capY + 17), QStringLiteral("%1 studs at 16\" o.c.   ·   %2 long, %3 to the top plate   ·   %4")
                                                      .arg(e.stud, units::formatLength(e.length, system), units::formatLength(e.height, system),
                                                           scaleLabel));
    // Cut list, in columns.
    painter.setFont(uiFont(5.5));
    const std::vector<QString> lines = cutLines(e, system);
    const int rows = int(std::ceil(double(lines.size()) / kCutColumns));
    const double colW = cutWidth() / kCutColumns;
    for (size_t i = 0; i < lines.size(); ++i) {
        const int col = int(i) / std::max(1, rows), row = int(i) % std::max(1, rows);
        painter.drawText(QRectF(ox + col * colW, capY + kCaptionRoom + row * kCutLine, colW - 4, kCutLine),
                         Qt::AlignLeft | Qt::AlignVCenter, lines[i]);
    }
    painter.restore();
}

void paintWallFramingSheet(QPainter &painter, const QRectF &printable, const Project &project, const std::vector<WallFramingElevation> &walls,
                           const QString &title, const QString &sheet)
{
    const QRectF area = printable.adjusted(0, 0, 0, -kTitleBlockHeight - 12);
    const int cols = 2, rows = 3;
    const QSizeF cell(area.width() / cols, area.height() / rows);
    const auto scales = framingScales(project.unitSystem);
    const DrawingScale *chosen = &scales.back();
    for (const DrawingScale &s : scales) {
        bool fits = true;
        for (const WallFramingElevation &e : walls) {
            const QSizeF size = wallFramingSize(e, s.ptPerMm, project.unitSystem);
            fits &= size.width() <= cell.width() - 16 && size.height() <= cell.height() - 8;
        }
        if (fits) {
            chosen = &s;
            break;
        }
    }
    for (size_t i = 0; i < walls.size() && i < size_t(cols * rows); ++i) {
        const QSizeF size = wallFramingSize(walls[i], chosen->ptPerMm, project.unitSystem);
        const QPointF cellTop(area.left() + (i % cols) * cell.width(), area.top() + (i / cols) * cell.height());
        const QPointF at(cellTop.x() + 8, cellTop.y() + (cell.height() - size.height()) / 2);
        paintWallFraming(painter, at, walls[i], chosen->ptPerMm, chosen->label, project.unitSystem);
    }
    paintTitleBlock(painter, printable, {QObject::tr("Project"), QObject::tr("Sheet"), QObject::tr("Scale"), QObject::tr("Date")},
                    {title, QStringLiteral("%1  %2").arg(sheet, QObject::tr("Wall framing elevations")), chosen->label,
                     QDate::currentDate().toString(Qt::ISODate)});
}

namespace {

bool exportWallFramingPdf(const Project &project, const QString &title, const QString &path, QString *error)
{
    const auto walls = wallFramingElevations(project);
    if (walls.empty()) {
        *error = QObject::tr("There are no walls to frame yet.");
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
    for (size_t i = 0; i < walls.size(); i += kWallFramingPerSheet) {
        if (i > 0)
            pdf.newPage();
        const std::vector<WallFramingElevation> part(walls.begin() + i, walls.begin() + std::min(walls.size(), i + kWallFramingPerSheet));
        paintWallFramingSheet(painter, QRectF(0, 0, page.width(), page.height()), project, part, title,
                              QStringLiteral("S-W%1").arg(1 + i / kWallFramingPerSheet));
    }
    painter.end();
    return true;
}

QString legendHtml()
{
    using K = FramePiece::Kind;
    QString html = QStringLiteral("<p>");
    for (K kind : {K::Stud, K::King, K::Jack, K::Header, K::Cripple, K::Sill, K::CornerBacker, K::TBacker, K::FireBlock}) {
        if (kind == K::TBacker)
            continue;  // same colour as the corner backer
        const QString name = kind == K::CornerBacker ? QObject::tr("Corner and T backers") : framePieceName(kind);
        html += QStringLiteral("<span style='background:%1'>&nbsp;&nbsp;&nbsp;&nbsp;</span> %2&nbsp;&nbsp; ").arg(fillOf(kind).name(), name);
    }
    return html + QStringLiteral("</p>");
}

} // namespace

WallFramingDialog::WallFramingDialog(const Project &project, const QString &planName, Id wall, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Wall framing elevations"));
    resize(1200, 760);
    auto *layout = new QVBoxLayout(this);
    auto *row = new QHBoxLayout;
    layout->addLayout(row, 1);
    auto *list = new QListWidget(this);
    list->setFixedWidth(260);
    row->addWidget(list);
    auto *right = new QVBoxLayout;
    row->addLayout(right, 1);
    auto *view = new QLabel(this);
    view->setAlignment(Qt::AlignCenter);
    view->setStyleSheet(QStringLiteral("background: white; color: black;"));
    view->setMinimumSize(880, 520);
    right->addWidget(view, 1);
    auto *legend = new QLabel(legendHtml(), this);
    legend->setWordWrap(true);
    right->addWidget(legend);

    const auto walls = std::make_shared<std::vector<WallFramingElevation>>(wallFramingElevations(project));
    const units::System system = project.unitSystem;
    int pick = 0;
    for (size_t i = 0; i < walls->size(); ++i) {
        const WallFramingElevation &e = (*walls)[i];
        list->addItem(QStringLiteral("%1  %2, %3").arg(e.mark, e.title, units::formatLength(e.length, system)));
        if (e.wall == wall)
            pick = int(i);
    }
    if (walls->empty())
        view->setText(tr("Draw some walls and their framing appears here."));
    connect(list, &QListWidget::currentRowChanged, this, [this, view, walls, system](int r) {
        if (r < 0 || r >= int(walls->size()))
            return;
        const WallFramingElevation &e = (*walls)[size_t(r)];
        const QSize size(880, 520);
        const double k = std::min((size.width() - 40 - kSideRoom) / std::max(1.0, e.length),
                                  (size.height() - 40 - kTopRoom - kDimRoom - kCaptionRoom - cutHeight(e, system)) / std::max(1.0, e.height));
        const qreal dpr = devicePixelRatioF();
        QPixmap pm(size * dpr);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::white);
        QPainter p(&pm);
        const QSizeF s = wallFramingSize(e, k, system);
        paintWallFraming(p, QPointF((size.width() - s.width()) / 2, (size.height() - s.height()) / 2), e, k, tr("Not to scale on screen"), system);
        p.end();
        view->setPixmap(pm);
    });
    if (!walls->empty())
        list->setCurrentRow(pick);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton *pdf = buttons->addButton(tr("Save all as PDF…"), QDialogButtonBox::ActionRole);
    pdf->setEnabled(!walls->empty());
    connect(pdf, &QPushButton::clicked, this, [this, &project, planName] {
        const QString path = QFileDialog::getSaveFileName(
            this, tr("Save wall framing elevations"),
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') + planName + tr(" wall framing.pdf"),
            tr("PDF (*.pdf)"));
        if (path.isEmpty())
            return;
        QString error;
        if (!exportWallFramingPdf(project, planName, path, &error))
            QMessageBox::warning(this, tr("Save wall framing elevations"), error);
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}
