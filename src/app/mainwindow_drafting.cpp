// MainWindow's drafting helpers: the Split room and Connect rooms tools, wall
// join cleanup, evenly spaced openings, the plan checker panel and its status
// bar button, a live cost total, the 3D preview in the plan's corner, the
// interactive tutorial, hover tips on the toolbar and repeat-last-command.
#include "mainwindow.h"
#include "icons.h"

#include "checkerpanel.h"
#include "costs.h"
#include "document.h"
#include "drafting.h"
#include "hovertips.h"
#include "planassist.h"
#include "planscene.h"
#include "planview.h"
#include "theme.h"
#include "tutorial.h"
#include "view3d.h"

#include <QAction>
#include <QDateTime>
#include <QEvent>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QSettings>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>

using namespace hewn;

namespace {

QMenu *menuNamed(QMenuBar *bar, const QString &title)
{
    for (QAction *a : bar->actions())
        if (a->menu() && a->text() == title)
            return a->menu();
    return nullptr;
}

// Calls `f` when the watched widget is resized, shown or hidden.
class GeometryWatcher : public QObject {
public:
    GeometryWatcher(QObject *parent, std::function<void()> f) : QObject(parent), m_f(std::move(f)) {}

protected:
    bool eventFilter(QObject *, QEvent *e) override
    {
        if (e->type() == QEvent::Resize || e->type() == QEvent::Show || e->type() == QEvent::Hide)
            QTimer::singleShot(0, this, [this] { m_f(); });
        return false;
    }

private:
    std::function<void()> m_f;
};

qint64 now() { return QDateTime::currentMSecsSinceEpoch(); }

} // namespace

void MainWindow::createDraftingTools()
{
    QMenu *draw = menuNamed(menuBar(), tr("&Draw"));
    QMenu *edit = menuNamed(menuBar(), tr("&Edit"));

    // --- Split room and Connect rooms: two more versions of the Room tool.
    auto *split = new QAction(tr("Split room"), this);
    split->setCheckable(true);
    split->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_S));
    split->setShortcutContext(Qt::WindowShortcut);
    split->setToolTip(tr("Drop a wall across a room at a distance you type from one of its sides (Shift+S)"));
    connect(split, &QAction::triggered, this, [this] { m_view->setTool(Tool::SplitRoom); });
    split->setIcon(toolIcon(QStringLiteral("room-split")));
    auto *connectRooms = new QAction(tr("Connect rooms"), this);
    connectRooms->setCheckable(true);
    connectRooms->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_D));
    connectRooms->setShortcutContext(Qt::WindowShortcut);
    connectRooms->setToolTip(tr("Click two rooms side by side for a door between them, sized for the rooms (Shift+D)"));
    connect(connectRooms, &QAction::triggered, this, [this] { m_view->setTool(Tool::ConnectRooms); });
    connectRooms->setIcon(toolIcon(QStringLiteral("room-connect")));
    addAction(split);
    addAction(connectRooms);
    connect(m_view, &PlanView::toolChanged, this, [split, connectRooms](Tool t) {
        split->setChecked(t == Tool::SplitRoom);
        connectRooms->setChecked(t == Tool::ConnectRooms);
    });
    if (draw) {
        draw->addSeparator();
        draw->addAction(split);
        draw->addAction(connectRooms);
    }
    auto &roomOptions = m_options[Tool::Room];
    roomOptions.push_back(nullptr);
    roomOptions.push_back(split);
    roomOptions.push_back(connectRooms);
    m_options[Tool::CustomRoom] = roomOptions;
    m_options[Tool::Preset] = roomOptions;
    m_options[Tool::SplitRoom] = roomOptions;
    m_options[Tool::ConnectRooms] = roomOptions;

    // --- Edit menu: clean up joins, space evenly, repeat.
    auto *cleanup = new QAction(tr("Clean up wall joins"), this);
    cleanup->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_J));
    cleanup->setToolTip(tr("Close small gaps, join T and L corners to the wall's centre line, merge overlapping walls and remove slivers on this floor"));
    connect(cleanup, &QAction::triggered, m_view, &PlanView::cleanupWallJoinsOnFloor);
    auto *spaceEvenly = new QAction(tr("Space evenly on wall…"), this);
    spaceEvenly->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_W));
    spaceEvenly->setToolTip(tr("Put a number of windows or doors along the selected wall with equal gaps between them"));
    connect(spaceEvenly, &QAction::triggered, m_view, &PlanView::spaceOpeningsOnSelectedWall);
    auto *repeat = new QAction(tr("Repeat last command"), this);
    repeat->setToolTip(tr("Pick up the last tool or command again. Also Space or Return with nothing selected in Select."));
    connect(repeat, &QAction::triggered, this, &MainWindow::repeatLastCommand);
    connect(m_view, &PlanView::repeatRequested, this, &MainWindow::repeatLastCommand);
    if (edit) {
        edit->addSeparator();
        edit->addAction(cleanup);
        edit->addAction(spaceEvenly);
        edit->addAction(repeat);
        // Commands from the Edit menu can be repeated (not undo, redo and the clipboard).
        std::function<void(QMenu *)> watch = [&](QMenu *m) {
            for (QAction *a : m->actions()) {
                if (a->menu()) {
                    watch(a->menu());
                    continue;
                }
                const QString t = a->text().toLower();
                if (a == repeat || a->isSeparator() || t.contains(QLatin1String("undo")) || t.contains(QLatin1String("redo")) ||
                    t.contains(QLatin1String("copy")) || t.contains(QLatin1String("paste")) || t.contains(QLatin1String("cut")) ||
                    t.contains(QLatin1String("select all")) || t.contains(QLatin1String("delete")))
                    continue;
                connect(a, &QAction::triggered, this, [this, a] {
                    m_lastCommand = a;
                    m_lastCommandAt = now();
                });
            }
        };
        watch(edit);
    }
    connect(m_view, &PlanView::toolChanged, this, [this](Tool t) {
        if (t != Tool::Select)
            m_lastToolAt = now();
    });
    addAction(cleanup);
    addAction(spaceEvenly);

    // --- The plan checker panel and its button in the status bar.
    m_checker = new CheckerPanel(m_doc, [](const Project &p) { return checkPlan(p); },
                                 [](Project &p, const PlanIssue &i) { return fixPlanIssue(p, i); }, this);
    addDockWidget(Qt::RightDockWidgetArea, m_checker);
    m_checker->hide();
    connect(m_checker, &CheckerPanel::showRequested, this, [this](Id level, Vec2 at, const std::vector<Id> &ids) {
        if (level && level != m_doc->project().activeLevel() && m_doc->project().level(level)) {
            m_doc->project().setActiveLevel(level);
            m_doc->notifyChanged();
        }
        m_view->setTool(Tool::Select);
        m_view->focusOn(at, ids);
    });
    QAction *checkerAction = m_checker->toggleViewAction();
    checkerAction->setText(tr("Plan checker"));
    checkerAction->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_H));
    checkerAction->setToolTip(tr("Problems on the plan as you draw: gaps, unclosed rooms, headers, overlaps; click to go there, Fix to repair"));
    connect(checkerAction, &QAction::toggled, m_checker, [this](bool on) {
        if (on)
            m_checker->refreshNow();
    });
    addAction(checkerAction);
    if (m_viewMenu) {
        m_viewMenu->addSeparator();
        m_viewMenu->addAction(checkerAction);
    }
    m_issueButton = new QToolButton(this);
    m_issueButton->setAutoRaise(true);
    m_issueButton->setToolTip(tr("Open the plan checker"));
    connect(m_issueButton, &QToolButton::clicked, this, [this] {
        m_checker->show();
        m_checker->raise();
        m_checker->refreshNow();
    });
    connect(m_checker, &CheckerPanel::countChanged, this, [this](int errors, int warnings) {
        if (errors)
            m_issueButton->setText(tr("⚠ %n problem(s)", nullptr, errors));
        else if (warnings)
            m_issueButton->setText(tr("○ %n suggestion(s)", nullptr, warnings));
        else
            m_issueButton->setText(tr("✓ No problems"));
        m_issueButton->setStyleSheet(errors ? QStringLiteral("color: #d95d39;") : QString());
    });
    // Problems on the plan: a badge at each one, kept up to date with the checker.
    connect(m_checker, &CheckerPanel::countChanged, this, [this] { m_view->setIssueMarkers(m_checker->issues()); });
    {
        QSettings settings;
        m_view->setShowIssues(settings.value(QStringLiteral("plan/showIssues"), true).toBool());
        QAction *showIssues = new QAction(tr("Problems on the plan"), this);
        showIssues->setCheckable(true);
        showIssues->setChecked(m_view->showIssues());
        showIssues->setToolTip(tr("A red badge on the plan where the plan checker finds a problem; click one to pick what it is about"));
        connect(showIssues, &QAction::toggled, this, [this](bool on) {
            QSettings().setValue(QStringLiteral("plan/showIssues"), on);
            m_view->setShowIssues(on);
            if (on)
                m_view->setIssueMarkers(m_checker->issues());
        });
        addAction(showIssues);
        if (m_viewMenu)
            m_viewMenu->addAction(showIssues);
    }
    statusBar()->addPermanentWidget(m_issueButton);
    m_checker->refreshNow();

    // --- Live cost next to the square footage, worked out a moment after each change.
    m_costLabel = new QLabel(this);
    m_costLabel->setContentsMargins(4, 0, 8, 0);
    m_costLabel->setToolTip(tr("Rough budget for the plan as drawn: materials, labour and allowances (File > Materials and costs for the detail)"));
    statusBar()->addPermanentWidget(m_costLabel);
    m_costTimer = new QTimer(this);
    m_costTimer->setSingleShot(true);
    m_costTimer->setInterval(600);
    connect(m_costTimer, &QTimer::timeout, this, [this] {
        const Project &p = m_doc->project();
        if (p.walls().empty()) {
            m_costLabel->clear();
            return;
        }
        const CostEstimate est = estimateCost(p);
        m_costLabel->setText(tr("≈ %1 (%2/sq ft)").arg(formatMoney(est.total), formatMoney(est.perSquareFoot())));
    });
    connect(m_doc, &Document::changed, m_costTimer, qOverload<>(&QTimer::start));
    m_costTimer->start();

    // --- 3D preview in the plan's corner, while the 3D side isn't showing.
    m_ghost3d = new View3D(m_doc, m_view);
    m_ghost3d->setObjectName(QStringLiteral("ghost3d"));
    m_ghost3d->setFixedSize(280, 190);
    m_ghost3d->setToolTip(tr("3D preview: drag to turn it. View > 3D preview in the plan corner hides it."));
    m_ghost3d->hide();
    m_ghostAction = new QAction(tr("3D preview in the plan corner"), this);
    m_ghostAction->setCheckable(true);
    m_ghostAction->setChecked(QSettings().value(QStringLiteral("ghost3d"), true).toBool());
    m_ghostAction->setToolTip(tr("A small 3D view of the house in the corner of the plan that updates as you draw"));
    connect(m_ghostAction, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(QStringLiteral("ghost3d"), on);
        placeGhost3d();
    });
    if (m_viewMenu)
        m_viewMenu->addAction(m_ghostAction);
    auto *watcher = new GeometryWatcher(this, [this] { placeGhost3d(); });
    m_view->installEventFilter(watcher);
    m_view3dPane->installEventFilter(watcher);
    connect(m_doc, &Document::changed, this, [this] {
        if (m_ghost3d->isVisible() && m_doc->project().walls().size() <= 4)
            m_ghost3d->resetCamera();  // keep a new house in frame while it's being started
    });
    QTimer::singleShot(0, this, [this] { placeGhost3d(); });

    // --- Interactive tutorial (Help menu) and hover tips on the toolbar.
    m_tutorial = new TutorialPanel(m_doc, this);
    addDockWidget(Qt::LeftDockWidgetArea, m_tutorial);
    m_tutorial->hide();
    connect(m_tutorial, &TutorialPanel::blankPlanRequested, this, [this] { newPlan(); });
    QMenu *help = menuNamed(menuBar(), tr("&Help"));
    if (!help)
        help = menuBar()->addMenu(tr("&Help"));
    QAction *tutorial = help->addAction(tr("Interactive tutorial"), this, [this] {
        m_tutorial->show();
        m_tutorial->raise();
    });
    tutorial->setToolTip(tr("Draw a small house step by step; each step ticks off when you've done it"));
    if (m_toolsBar)
        HoverTips::install(m_toolsBar);
    if (m_optionsBar)
        HoverTips::install(m_optionsBar);
    // The first time HewnHome opens, offer the tutorial.
    if (!QSettings().value(QStringLiteral("tutorialOffered"), false).toBool()) {
        QSettings().setValue(QStringLiteral("tutorialOffered"), true);
        QTimer::singleShot(0, this, [this] {
            if (m_doc->project().walls().empty())
                m_tutorial->show();
        });
    }
}

void MainWindow::placeGhost3d()
{
    if (!m_ghost3d)
        return;
    const bool want = m_ghostAction && m_ghostAction->isChecked() && !m_barnMode &&
                      !(m_view3dPane && m_view3dPane->isVisible()) && m_view->isVisible() && m_view->width() > 600;
    if (!want) {
        m_ghost3d->hide();
        return;
    }
    const int margin = 12;
    m_ghost3d->move(m_view->width() - m_ghost3d->width() - margin, m_view->height() - m_ghost3d->height() - margin);
    if (!m_ghost3d->isVisible()) {
        m_ghost3d->show();
        m_ghost3d->resetCamera();
    }
    m_ghost3d->raise();
}

void MainWindow::repeatLastCommand()
{
    if (m_lastCommand && m_lastCommandAt > m_lastToolAt) {
        statusBar()->showMessage(tr("Repeat: %1").arg(m_lastCommand->text().remove(QLatin1Char('&'))), 3000);
        m_lastCommand->trigger();
        return;
    }
    const Tool t = m_view->lastTool();
    switch (t) {
    case Tool::Wall:
        m_view->setWallType(m_view->wallType());
        break;
    case Tool::Door:
        m_view->setDoorStyle(m_view->doorStyle());
        break;
    case Tool::Window:
        m_view->setWindowStyle(m_view->windowStyle());
        break;
    case Tool::Fixture:
        m_view->setFixtureKind(m_view->fixtureKind());
        break;
    default:
        m_view->setTool(t);
        break;
    }
    statusBar()->showMessage(tr("Repeat the last tool. Space goes back to Select."), 3000);
}
