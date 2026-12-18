#include "planimport.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>

#include <cmath>

using namespace hewn;

GrayImage toGrayImage(const QImage &image)
{
    GrayImage g;
    if (image.isNull())
        return g;
    // Transparent PDF pages and screenshots sit on white paper.
    QImage paper(image.size(), QImage::Format_RGB32);
    paper.fill(Qt::white);
    QPainter(&paper).drawImage(0, 0, image);
    const QImage grey = paper.convertToFormat(QImage::Format_Grayscale8);
    g.width = grey.width();
    g.height = grey.height();
    g.pixels.resize(size_t(g.width) * size_t(g.height));
    for (int y = 0; y < g.height; ++y)
        std::copy_n(grey.constScanLine(y), g.width, g.pixels.begin() + long(y) * g.width);
    return g;
}

QImage straightenPlanImage(const QImage &image, double *turnedDegrees)
{
    const double skew = planSkewDegrees(toGrayImage(image));
    if (turnedDegrees)
        *turnedDegrees = 0;
    if (std::abs(skew) < 0.3)
        return image;
    const QTransform turn = QTransform().rotate(-skew);
    const QRect box = turn.mapRect(image.rect());
    QImage out(box.size(), QImage::Format_RGB32);
    out.fill(Qt::white);
    QPainter p(&out);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.translate(box.width() / 2.0, box.height() / 2.0);
    p.rotate(-skew);
    p.drawImage(QPointF(-image.width() / 2.0, -image.height() / 2.0), image);
    p.end();
    if (turnedDegrees)
        *turnedDegrees = -skew;
    return out;
}

QImage drawPlanReading(const QImage &image, const PlanReading &reading)
{
    QImage out(image.size(), QImage::Format_RGB32);
    out.fill(Qt::white);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setOpacity(0.35);
    p.drawImage(0, 0, image);
    p.setOpacity(1);
    for (const ReadWall &w : reading.walls) {
        QPen pen(w.exterior ? QColor(170, 30, 40) : QColor(40, 90, 200), std::max(2.0, w.thickness * 0.8));
        pen.setCapStyle(Qt::SquareCap);
        p.setPen(pen);
        p.drawLine(QPointF(w.a.x, w.a.y), QPointF(w.b.x, w.b.y));
    }
    for (const ReadOpening &o : reading.openings) {
        const ReadWall &w = reading.walls[size_t(o.wall)];
        const Vec2 d = (w.b - w.a).normalized();
        const Vec2 a = w.a + d * o.from, b = w.a + d * o.to;
        QPen pen(o.window ? QColor(0, 170, 200) : QColor(240, 140, 0), std::max(2.0, w.thickness * 1.1));
        pen.setCapStyle(Qt::FlatCap);
        p.setPen(pen);
        p.drawLine(QPointF(a.x, a.y), QPointF(b.x, b.y));
        if (!o.window && (o.swing.x != 0 || o.swing.y != 0)) {
            // The swing, so it can be checked: a quarter circle from the hinge.
            const Vec2 hinge = o.hingeAtB ? b : a, latch = o.hingeAtB ? a : b;
            const double r = (latch - hinge).length();
            const Vec2 open = hinge + o.swing * r;
            QPen arc(QColor(240, 140, 0), std::max(1.5, w.thickness * 0.25));
            p.setPen(arc);
            p.drawLine(QPointF(hinge.x, hinge.y), QPointF(open.x, open.y));
            QPainterPath path(QPointF(open.x, open.y));
            path.quadTo(QPointF(latch.x + (open.x - hinge.x), latch.y + (open.y - hinge.y)), QPointF(latch.x, latch.y));
            p.drawPath(path);
        }
    }
    return out;
}

PlanImportDialog::PlanImportDialog(const QImage &image, const PlanReading &reading, const Project &project,
                                   bool floorHasWalls, QWidget *parent)
    : QDialog(parent), m_reading(reading), m_system(project.unitSystem), m_floorHasWalls(floorHasWalls)
{
    setWindowTitle(tr("Build a plan from a picture"));
    auto *layout = new QVBoxLayout(this);

    auto *preview = new QLabel(this);
    preview->setAlignment(Qt::AlignCenter);
    const QPixmap shown = QPixmap::fromImage(drawPlanReading(image, reading).scaled(720, 480, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    preview->setPixmap(shown);
    preview->setMinimumSize(shown.size());
    layout->addWidget(preview);

    int outside = 0, doors = 0, windows = 0;
    for (const ReadWall &w : reading.walls)
        outside += w.exterior;
    for (const ReadOpening &o : reading.openings)
        ++(o.window ? windows : doors);
    auto *found = new QLabel(tr("Found %1 walls (%2 outside), %3 doors or openings and %4 windows. "
                                "Outside walls are red, inside walls blue, doors orange and windows light blue.")
                                 .arg(reading.walls.size()).arg(outside).arg(doors).arg(windows), this);
    found->setWordWrap(true);
    layout->addWidget(found);

    auto *form = new QFormLayout;
    const double guess = guessPlanScale(reading, project) * reading.width();
    // Round the guess to a whole foot (or 10 cm) so it reads like a real size.
    const double step = m_system == units::System::Metric ? 100.0 : units::feet(1);
    m_width = new QLineEdit(units::formatLength(std::max(step, std::round(guess / step) * step), m_system), this);
    m_width->setToolTip(tr("Type the house's real width from the drawing's dimensions, like 56' or 17.1m"));
    form->addRow(tr("Overall width, outside to outside:"), m_width);
    m_depth = new QLabel(this);
    form->addRow(tr("Depth, front to back:"), m_depth);
    layout->addLayout(form);
    auto *hint = new QLabel(tr("The width is a guess from how thick the walls are drawn. "
                               "Type the real width from the drawing to set the scale."), this);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: palette(mid);"));
    layout->addWidget(hint);

    m_openings = new QCheckBox(tr("Add the doors and windows"), this);
    m_openings->setChecked(true);
    m_rooms = new QCheckBox(tr("Add the rooms the walls close in"), this);
    m_rooms->setChecked(true);
    m_keep = new QCheckBox(tr("Keep the picture under the plan to check against"), this);
    m_keep->setChecked(true);
    m_replace = new QCheckBox(tr("Replace what's already drawn on this floor"), this);
    m_replace->setChecked(true);
    m_replace->setVisible(floorHasWalls);
    for (QCheckBox *c : {m_openings, m_rooms, m_keep, m_replace})
        layout->addWidget(c);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Build plan"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    connect(m_width, &QLineEdit::textChanged, this, [this, buttons] {
        updateDepth();
        buttons->button(QDialogButtonBox::Ok)->setEnabled(mmPerPixel() > 0);
    });
    updateDepth();
}

double PlanImportDialog::mmPerPixel() const
{
    const auto width = units::parseLength(m_width->text(), m_system);
    if (!width || *width <= units::feet(2) || m_reading.width() <= 0)
        return 0;
    return *width / m_reading.width();
}

void PlanImportDialog::updateDepth()
{
    const double s = mmPerPixel();
    m_depth->setText(s > 0 ? units::formatLength(m_reading.depth() * s, m_system, 1) : tr("(type the width)"));
}

bool PlanImportDialog::openings() const { return m_openings->isChecked(); }
bool PlanImportDialog::rooms() const { return m_rooms->isChecked(); }
bool PlanImportDialog::keepPicture() const { return m_keep->isChecked(); }
bool PlanImportDialog::replaceFloor() const { return m_floorHasWalls && m_replace->isChecked(); }
