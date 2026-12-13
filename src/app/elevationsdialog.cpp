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
#include <memory>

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

CameraElevationDialog::CameraElevationDialog(const Project &project, const ElevationCamera &camera, const QString &title,
                                             QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(title);
    resize(1000, 660);
    auto *layout = new QVBoxLayout(this);
    auto *label = new QLabel(this);
    label->setAlignment(Qt::AlignCenter);
    label->setStyleSheet(QStringLiteral("background: white;"));
    layout->addWidget(label, 1);

    const QSize view(960, 580);
    const Elevation probe = renderElevation(project, camera, 0.002);
    const double ground = units::feet(3);
    const double k = probe.width() > 0
                         ? std::min((view.width() - 190) / (probe.width() + 2 * ground), (view.height() - 40) / probe.height())
                         : 0;
    auto picture = std::make_shared<QPixmap>();
    if (k > 0) {
        const qreal dpr = devicePixelRatioF();
        const Elevation e = renderElevation(project, camera, k * dpr);
        *picture = QPixmap(view * dpr);
        picture->setDevicePixelRatio(dpr);
        picture->fill(Qt::white);
        QPainter p(picture.get());
        p.setRenderHint(QPainter::Antialiasing);
        const double drawW = (e.width() + 2 * ground) * k + 170;
        const QPointF origin((view.width() - drawW) / 2 + ground * k, view.height() - 30 - e.height() * k);
        paintElevation(p, origin, k, e, project, 9);
        p.end();
        label->setPixmap(*picture);
    } else {
        label->setText(tr("Nothing to see that way. Stand where you can look at the house, then click the way to look."));
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton *save = buttons->addButton(tr("Save picture…"), QDialogButtonBox::ActionRole);
    save->setEnabled(k > 0);
    connect(save, &QPushButton::clicked, this, [this, picture, title] {
        QString path = QFileDialog::getSaveFileName(
            this, tr("Save elevation"),
            QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + QLatin1Char('/') + title + QStringLiteral(".png"),
            tr("PNG picture (*.png)"));
        if (path.isEmpty())
            return;
        if (!path.endsWith(QLatin1String(".png"), Qt::CaseInsensitive))
            path += QStringLiteral(".png");
        if (!picture->save(path))
            QMessageBox::warning(this, tr("Save elevation"), tr("Could not save the picture to %1.").arg(path));
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}
