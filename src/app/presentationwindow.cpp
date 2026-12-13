#include "presentationwindow.h"

#include "commands.h"
#include "document.h"
#include "presentation.h"
#include "finishes.h"
#include "theme.h"
#include "view3d.h"

#include <QCloseEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

using namespace hewn;

namespace {

QIcon swatchIcon(std::initializer_list<unsigned> colors, QSize size)
{
    QPixmap pm(size * 2);
    pm.setDevicePixelRatio(2);
    pm.fill(Qt::transparent);
    QPainter g(&pm);
    g.setRenderHint(QPainter::Antialiasing);
    const double w = double(size.width()) / double(colors.size());
    int i = 0;
    for (unsigned c : colors) {
        g.setPen(Qt::NoPen);
        g.setBrush(QColor::fromRgb(c));
        g.drawRect(QRectF(i * w, 0, w + 0.5, size.height()));
        ++i;
    }
    g.setPen(QPen(QColor(0, 0, 0, 90), 1));
    g.setBrush(Qt::NoBrush);
    g.drawRect(QRectF(0.5, 0.5, size.width() - 1, size.height() - 1));
    return QIcon(pm);
}

} // namespace

PresentationWindow::PresentationWindow(Document *doc, QWidget *parent)
    : QWidget(parent, Qt::Window), m_doc(doc), m_started(doc->project().exterior)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Present to client"));
    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *left = new QVBoxLayout;
    left->setContentsMargins(0, 0, 0, 0);
    left->setSpacing(0);
    m_view = new View3D(doc, this);
    m_view->setShowGround(true);
    left->addWidget(m_view, 1);

    // Camera views along the bottom.
    auto *bar = new QWidget(this);
    auto *barLayout = new QHBoxLayout(bar);
    barLayout->setContentsMargins(12, 8, 12, 8);
    auto viewButton = [&](const QString &text, float yaw, float pitch, float zoom) {
        auto *b = new QPushButton(text, bar);
        connect(b, &QPushButton::clicked, this, [this, yaw, pitch, zoom] {
            setTour(false);
            view(yaw, pitch, zoom);
        });
        barLayout->addWidget(b);
    };
    viewButton(tr("Front"), -90, 12, 0.75f);
    viewButton(tr("Front corner"), -125, 18, 0.8f);
    viewButton(tr("Back"), 90, 14, 0.75f);
    viewButton(tr("Left"), 180, 12, 0.75f);
    viewButton(tr("Right"), 0, 12, 0.75f);
    viewButton(tr("Aerial"), -120, 55, 1.0f);
    auto *walk = new QPushButton(tr("Walk inside"), bar);
    walk->setToolTip(tr("Walk through the rooms: W A S D or the arrow keys, drag to look around, Esc to stop"));
    connect(walk, &QPushButton::clicked, this, [this] {
        setTour(false);
        m_view->setWalking(true);
        m_view->setFocus();
    });
    barLayout->addWidget(walk);
    auto *tour = new QPushButton(tr("Turntable"), bar);
    tour->setCheckable(true);
    tour->setObjectName(QStringLiteral("tourButton"));
    connect(tour, &QPushButton::toggled, this, &PresentationWindow::setTour);
    barLayout->addWidget(tour);
    barLayout->addSpacing(16);
    barLayout->addWidget(new QLabel(tr("Sun"), bar));
    auto *sun = new QSlider(Qt::Horizontal, bar);
    sun->setRange(7 * 4, 19 * 4);
    sun->setValue(int(m_view->sunHour() * 4));
    sun->setFixedWidth(160);
    sun->setToolTip(tr("Time of day, morning to evening"));
    connect(sun, &QSlider::valueChanged, this, [this](int v) { m_view->setSunHour(v / 4.0); });
    barLayout->addWidget(sun);
    barLayout->addStretch(1);
    auto *done = new QPushButton(tr("Done"), bar);
    done->setToolTip(tr("Close and keep the look on the house (Esc)"));
    connect(done, &QPushButton::clicked, this, &QWidget::close);
    barLayout->addWidget(done);
    left->addWidget(bar);
    root->addLayout(left, 1);

    // The looks and colours down the right.
    auto *side = new QWidget(this);
    side->setFixedWidth(320);
    auto *sideLayout = new QVBoxLayout(side);
    sideLayout->setContentsMargins(14, 14, 14, 14);
    const QString title = doc->project().info.projectName.trimmed();
    auto *heading = new QLabel(QStringLiteral("<h2 style='margin:0'>%1</h2>").arg((title.isEmpty() ? tr("Your new home") : title).toHtmlEscaped()), side);
    heading->setWordWrap(true);
    sideLayout->addWidget(heading);
    m_current = new QLabel(side);
    m_current->setWordWrap(true);
    sideLayout->addWidget(m_current);

    auto *scroll = new QScrollArea(side);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *inner = new QWidget(scroll);
    auto *innerLayout = new QVBoxLayout(inner);
    innerLayout->setContentsMargins(0, 0, 0, 0);
    innerLayout->addWidget(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Looks")), inner));
    auto *looksBox = new QWidget(inner);
    m_looks = new QVBoxLayout(looksBox);
    m_looks->setContentsMargins(0, 0, 0, 0);
    m_looks->setSpacing(4);
    innerLayout->addWidget(looksBox);

    auto partRow = [&](const QString &name, int part, const std::vector<ColorChoice> &colors) {
        innerLayout->addSpacing(8);
        innerLayout->addWidget(new QLabel(QStringLiteral("<b>%1</b>").arg(name), inner));
        auto *grid = new QGridLayout;
        grid->setSpacing(2);
        grid->setContentsMargins(0, 0, 0, 0);
        int i = 0;
        for (const ColorChoice &choice : colors) {
            const QString label = choice.name;
            const unsigned rgb = choice.rgb;
            auto *b = new QToolButton(inner);
            b->setIcon(swatchIcon({rgb}, QSize(30, 22)));
            b->setIconSize(QSize(30, 22));
            b->setToolTip(label);
            b->setAutoRaise(true);
            const unsigned c = rgb;
            connect(b, &QToolButton::clicked, this, [this, part, c] { setPart(part, c); });
            grid->addWidget(b, i / 5, i % 5, Qt::AlignLeft);
            ++i;
        }
        innerLayout->addLayout(grid);
    };
    partRow(tr("Siding colour"), 0, sidingColors());
    partRow(tr("Roof colour"), 1, roofColors());
    partRow(tr("Trim colour"), 2, trimColors());
    innerLayout->addSpacing(10);
    auto *save = new QPushButton(tr("Save this look…"), inner);
    save->setToolTip(tr("Keep the look on screen in this plan's list, to compare with others"));
    connect(save, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Save look"), tr("Name"), QLineEdit::Normal,
                                                   tr("Option %1").arg(m_doc->project().exterior.options.size() + 1), &ok);
        if (!ok || name.trimmed().isEmpty())
            return;
        Project before = m_doc->project();
        m_doc->project().exterior.options.push_back(currentLook(m_doc->project().exterior, name.trimmed()));
        m_doc->notifyChanged();
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Save look"), std::move(before), m_doc->project()));
        rebuildLooks();
    });
    innerLayout->addWidget(save);
    auto *back = new QPushButton(tr("Back to the house's own look"), inner);
    connect(back, &QPushButton::clicked, this, [this] { tryLook(currentLook(m_started, tr("the house's own look")), tr("Back to the house's own look")); });
    innerLayout->addWidget(back);
    innerLayout->addStretch(1);
    scroll->setWidget(inner);
    sideLayout->addWidget(scroll, 1);
    root->addWidget(side);

    m_tour = new QTimer(this);
    m_tour->setInterval(33);
    connect(m_tour, &QTimer::timeout, this, [this] { m_view->setYaw(m_view->yaw() + 0.25f); });

    connect(doc, &Document::changed, this, [this] {
        m_view->markDirty();
        rebuildLooks();
    });
    rebuildLooks();
    resize(1400, 900);
    QTimer::singleShot(0, this, [this] { view(-125, 18, 0.8f); });
}

void PresentationWindow::rebuildLooks()
{
    while (QLayoutItem *item = m_looks->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const ExteriorFinish &f = m_doc->project().exterior;
    std::vector<FinishOption> looks = f.options;  // the plan's own first
    for (const FinishOption &l : presetLooks())
        looks.push_back(l);
    QString now;
    for (size_t i = 0; i < looks.size(); ++i) {
        const FinishOption look = looks[i];
        const bool saved = i < f.options.size();
        auto *b = new QPushButton(look.name, m_looks->parentWidget());
        b->setIcon(swatchIcon({look.sidingColor, look.roofColor, look.trimColor}, QSize(54, 20)));
        b->setIconSize(QSize(54, 20));
        b->setStyleSheet(QStringLiteral("text-align: left; padding: 6px;"));
        b->setCheckable(true);
        b->setChecked(sameLook(f, look));
        if (b->isChecked() && now.isEmpty())
            now = look.name;
        b->setToolTip(saved ? tr("Saved with this plan") : tr("A ready-made look"));
        connect(b, &QPushButton::clicked, this, [this, look] { tryLook(look, tr("Try %1").arg(look.name)); });
        m_looks->addWidget(b);
    }
    m_current->setText(now.isEmpty() ? tr("Showing: a custom look") : tr("Showing: %1").arg(now));
}

void PresentationWindow::tryLook(const FinishOption &look, const QString &undoText)
{
    if (sameLook(m_doc->project().exterior, look))
        return;
    Project before = m_doc->project();
    applyLook(m_doc->project().exterior, look);
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, undoText, std::move(before), m_doc->project()));
}

void PresentationWindow::setPart(int part, unsigned rgb)
{
    FinishOption look = currentLook(m_doc->project().exterior, {});
    (part == 0 ? look.sidingColor : part == 1 ? look.roofColor : look.trimColor) = rgb;
    tryLook(look, part == 0 ? tr("Siding colour") : part == 1 ? tr("Roof colour") : tr("Trim colour"));
}

void PresentationWindow::view(float yaw, float pitch, float zoom)
{
    if (m_view->isWalking())
        m_view->setWalking(false);
    m_view->frameHouse(yaw, pitch, zoom);
}

void PresentationWindow::setTour(bool on)
{
    if (on && m_view->isWalking())
        m_view->setWalking(false);
    on ? m_tour->start() : m_tour->stop();
    if (auto *b = findChild<QPushButton *>(QStringLiteral("tourButton")); b && b->isChecked() != on) {
        const QSignalBlocker block(b);
        b->setChecked(on);
    }
}

void PresentationWindow::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape && !m_view->isWalking()) {
        close();
        return;
    }
    if (event->key() == Qt::Key_F || event->key() == Qt::Key_F11) {
        isFullScreen() ? showNormal() : showFullScreen();
        return;
    }
    QWidget::keyPressEvent(event);
}

void PresentationWindow::closeEvent(QCloseEvent *event)
{
    m_tour->stop();
    QWidget::closeEvent(event);
}
