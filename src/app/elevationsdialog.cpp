#include "elevationsdialog.h"

#include "elevation.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QStandardPaths>
#include <QTabWidget>
#include <QVBoxLayout>

using namespace hewn;

ElevationsDialog::ElevationsDialog(const Project &project, const QString &planName, QWidget *parent)
    : QDialog(parent), m_project(project), m_planName(planName)
{
    setWindowTitle(tr("Elevations"));
    resize(1000, 640);
    auto *layout = new QVBoxLayout(this);
    auto *tabs = new QTabWidget(this);
    layout->addWidget(tabs, 1);

    // One scale for all four views, so they compare at a glance.
    const QSize view(940, 500);
    double maxW = 0, maxH = 0;
    for (Facing f : {Facing::South, Facing::North, Facing::East, Facing::West}) {
        const Elevation probe = renderElevation(project, f, 0.002);
        maxW = std::max(maxW, probe.width());
        maxH = std::max(maxH, probe.height());
    }
    const double ground = units::feet(3);
    const double k = maxW > 0 ? std::min((view.width() - 190) / (maxW + 2 * ground), (view.height() - 40) / maxH) : 0;

    for (Facing f : {Facing::South, Facing::North, Facing::East, Facing::West}) {
        auto *label = new QLabel(tabs);
        label->setAlignment(Qt::AlignCenter);
        label->setStyleSheet(QStringLiteral("background: white;"));
        if (k > 0) {
            const qreal dpr = devicePixelRatioF();
            const Elevation e = renderElevation(project, f, k * dpr);
            QPixmap pm(view * dpr);
            pm.setDevicePixelRatio(dpr);
            pm.fill(Qt::white);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing);
            const double drawW = (e.width() + 2 * ground) * k + 170;
            const QPointF origin((view.width() - drawW) / 2 + ground * k, view.height() - 30 - e.height() * k);
            paintElevation(p, origin, k, e, project, 9);
            p.end();
            label->setPixmap(pm);
        } else {
            label->setText(tr("Draw some walls first, and the elevations appear here."));
        }
        tabs->addTab(label, facingName(f));
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton *pdf = buttons->addButton(tr("Save as PDF…"), QDialogButtonBox::ActionRole);
    pdf->setEnabled(k > 0);
    connect(pdf, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(
            this, tr("Save elevations"),
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') + m_planName +
                tr(" elevations.pdf"),
            tr("PDF (*.pdf)"));
        if (path.isEmpty())
            return;
        QString error;
        if (!exportElevationsPdf(m_project, m_planName, path, &error))
            QMessageBox::warning(this, tr("Save elevations"), error);
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}
