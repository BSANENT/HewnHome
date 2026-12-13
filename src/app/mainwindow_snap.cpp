// Snap settings and the ortho lock, on the right of the tool options bar: the Snap button turns
// snapping on and off (Ctrl+Alt+G) and its arrow opens the Snap panel (grid,
// wall ends, midpoints, wall faces, doors and windows, along walls, angles,
// grid size); the Ortho button (Shift+O or F8) holds lines from the last
// point to 90°, 45° or 15° steps, picked from its arrow.
#include "mainwindow.h"

#include "commands.h"
#include "document.h"
#include "planview.h"
#include "snappanel.h"

#include <QAction>
#include <QActionGroup>
#include <QHBoxLayout>
#include <QMenu>
#include <QMenuBar>
#include <QStatusBar>
#include <QToolBar>
#include <QToolButton>
#include <QWidgetAction>

using namespace hewn;

void MainWindow::createSnapControls()
{
    const SnapSettings saved = loadSnapOptions();
    m_view->setSnapOptions(saved);

    auto *holder = new QWidget;
    holder->setObjectName(QStringLiteral("snapControls"));
    auto *row = new QHBoxLayout(holder);
    row->setContentsMargins(8, 0, 0, 0);
    row->setSpacing(2);

    // Snap: click to turn it on or off, the arrow for what it snaps to.
    m_snapPanel = new SnapPanel(holder);
    auto *snapMenu = new QMenu(holder);
    auto *panelAction = new QWidgetAction(snapMenu);
    panelAction->setDefaultWidget(m_snapPanel);
    snapMenu->addAction(panelAction);
    connect(snapMenu, &QMenu::aboutToShow, this, [this] {
        m_snapPanel->setOptions(m_view->snapOptions(), m_doc->project().defaults.gridSpacing, m_doc->project().unitSystem);
    });
    m_snapButton = new QToolButton(holder);
    m_snapButton->setDefaultAction(m_snapAction);
    m_snapButton->setMenu(snapMenu);
    m_snapButton->setPopupMode(QToolButton::MenuButtonPopup);
    m_snapButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_snapAction->setToolTip(tr("Snapping on or off (Ctrl+Alt+G). The arrow picks what it snaps to: grid, wall ends, "
                                "midpoints, wall faces, doors and windows, angles."));
    row->addWidget(m_snapButton);
    connect(m_snapPanel, &SnapPanel::optionsChanged, this, [this](const SnapSettings &o) {
        SnapSettings s = m_view->snapOptions();
        const bool ortho = s.ortho;
        s = o;
        s.ortho = ortho;
        setSnapOptions(s);
    });
    connect(m_snapPanel, &SnapPanel::gridSpacingChosen, this, [this](double spacing) {
        if (std::abs(spacing - m_doc->project().defaults.gridSpacing) < 0.01)
            return;
        Project before = m_doc->project();
        m_doc->project().defaults.gridSpacing = spacing;
        m_doc->notifyChanged();
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Change grid size"), std::move(before), m_doc->project()));
    });

    // Ortho: hold lines to 90° (or 45°, 15°) steps from the last point.
    m_orthoAction = new QAction(tr("Ortho"), this);
    m_orthoAction->setObjectName(QStringLiteral("orthoLock"));
    m_orthoAction->setCheckable(true);
    m_orthoAction->setShortcuts({QKeySequence(Qt::SHIFT | Qt::Key_O), QKeySequence(Qt::Key_F8)});
    m_orthoAction->setShortcutContext(Qt::WindowShortcut);
    addAction(m_orthoAction);
    auto *stepMenu = new QMenu(holder);
    auto *steps = new QActionGroup(this);
    for (double deg : {90.0, 45.0, 15.0}) {
        QAction *a = steps->addAction(deg == 90.0 ? tr("90° (square)") : tr("%1°").arg(deg));
        a->setCheckable(true);
        a->setData(deg);
        stepMenu->addAction(a);
        m_orthoSteps << a;
        connect(a, &QAction::triggered, this, [this, deg] { setOrthoStep(deg); });
    }
    m_orthoButton = new QToolButton(holder);
    m_orthoButton->setDefaultAction(m_orthoAction);
    m_orthoButton->setMenu(stepMenu);
    m_orthoButton->setPopupMode(QToolButton::MenuButtonPopup);
    m_orthoButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    row->addWidget(m_orthoButton);
    connect(m_orthoAction, &QAction::toggled, this, [this](bool on) {
        SnapSettings s = m_view->snapOptions();
        if (s.ortho == on)
            return;
        s.ortho = on;
        setSnapOptions(s);
        statusBar()->showMessage(on ? tr("Ortho on: lines from the last point hold to %1° steps (Shift+O turns it off)").arg(s.orthoStepDegrees)
                                    : tr("Ortho off"),
                                 4000);
    });

    // The same in the Draw menu, beside Snap.
    for (QAction *top : menuBar()->actions())
        if (top->menu() && top->menu()->actions().contains(m_snapAction)) {
            QMenu *draw = top->menu();
            QMenu *sub = new QMenu(tr("Snap and ortho"), draw);
            sub->addAction(tr("Snap settings…"), this, [this] {
                if (m_snapButton->isVisible())
                    m_snapButton->showMenu();
            });
            sub->addAction(m_orthoAction);
            sub->addSeparator();
            for (QAction *a : m_orthoSteps)
                sub->addAction(a);
            draw->insertMenu(m_snapAction, sub);
            break;
        }

    // On the right of the tool options bar, where Snap was; the bar is rebuilt for each tool, so it keeps this action.
    m_snapControls = new QWidgetAction(this);
    m_snapControls->setDefaultWidget(holder);
    setSnapOptions(saved);
}

void MainWindow::setSnapOptions(const SnapSettings &options)
{
    m_view->setSnapOptions(options);
    saveSnapOptions(options);
    const QString step = QStringLiteral("%1°").arg(options.orthoStepDegrees);
    if (m_orthoAction) {
        const QSignalBlocker block(m_orthoAction);
        m_orthoAction->setChecked(options.ortho);
        m_orthoAction->setText(tr("Ortho %1").arg(step));
        m_orthoAction->setToolTip(tr("Ortho lock (Shift+O or F8): lines from the last point hold to %1 steps. The arrow picks 90°, 45° or 15°.").arg(step));
    }
    for (QAction *a : m_orthoSteps)
        a->setChecked(a->data().toDouble() == options.orthoStepDegrees);
}

void MainWindow::setOrthoStep(double degrees)
{
    SnapSettings s = m_view->snapOptions();
    s.orthoStepDegrees = degrees;
    s.ortho = true;  // picking a step means you want it
    setSnapOptions(s);
}
