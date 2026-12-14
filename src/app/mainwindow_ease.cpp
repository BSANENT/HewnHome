// Making HewnHome easier to get around: Open Recent and the recent list at
// launch, reopening where you left off, one Settings window and the list of
// keyboard shortcuts.
#include "mainwindow.h"

#include "checkerpanel.h"
#include "document.h"
#include "newprojectdialog.h"
#include "planscene.h"
#include "planview.h"
#include "polebarnworkspace.h"
#include "recentprojects.h"
#include "similar.h"
#include "snappanel.h"
#include "mesh.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QMessageBox>
#include <QTimer>
#include <QToolButton>
#include <QUndoStack>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollBar>
#include <QSettings>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

using namespace hewn;

namespace {

QMenu *menuTitled(QMenuBar *bar, const QString &title)
{
    for (QAction *a : bar->actions())
        if (a->menu() && a->text() == title)
            return a->menu();
    return nullptr;
}

QString plainText(QString text) { return text.remove(QLatin1Char('&')).trimmed(); }

QString viewStateKey(const QString &path)
{
    const QByteArray hash = QCryptographicHash::hash(QFileInfo(path).absoluteFilePath().toUtf8(), QCryptographicHash::Sha1).toHex().left(16);
    return QStringLiteral("viewState/") + QString::fromLatin1(hash) + QLatin1Char('/');
}

} // namespace

// ----------------------------------------------------------------- recent projects

namespace recent {

static const QString kList = QStringLiteral("recent/files");
static const QString kLast = QStringLiteral("recent/last");
static const QString kStartup = QStringLiteral("startup/action");

QStringList projects()
{
    QStringList out;
    for (const QString &path : QSettings().value(kList).toStringList())
        if (QFileInfo::exists(path))
            out << path;
    return out;
}

void note(const QString &path)
{
    if (path.isEmpty())
        return;
    const QString full = QFileInfo(path).absoluteFilePath();
    QStringList list = QSettings().value(kList).toStringList();
    list.removeAll(full);
    list.prepend(full);
    while (list.size() > kMaxRecent)
        list.removeLast();
    QSettings s;
    s.setValue(kList, list);
    s.setValue(kLast, full);
}

void forget(const QString &path)
{
    QStringList list = QSettings().value(kList).toStringList();
    list.removeAll(QFileInfo(path).absoluteFilePath());
    QSettings().setValue(kList, list);
}

void clear()
{
    QSettings s;
    s.remove(kList);
    s.remove(kLast);
}

QString last()
{
    const QString path = QSettings().value(kLast).toString();
    return QFileInfo::exists(path) ? path : QString();
}

StartupAction startupAction()
{
    return StartupAction(std::clamp(QSettings().value(kStartup, int(StartupAction::ReopenLast)).toInt(), 0, 2));
}

void setStartupAction(StartupAction action) { QSettings().setValue(kStartup, int(action)); }

QString describe(const QString &path)
{
    const QFileInfo info(path);
    return QStringLiteral("%1  —  %2").arg(info.completeBaseName(), QDir::toNativeSeparators(info.absolutePath()));
}

} // namespace recent

// ----------------------------------------------------------------- window setup

void MainWindow::createEaseTools()
{
    {
        QSettings s;
        m_view->setSnapLabels(s.value(QStringLiteral("plan/snapLabels"), true).toBool());
        LabelItem::tidy = s.value(QStringLiteral("plan/tidyDimensions"), true).toBool();
    }
    // --- File > Open Recent, after Open…
    if (QMenu *file = menuTitled(menuBar(), tr("&File"))) {
        m_recentMenu = new QMenu(tr("Open &recent"), this);
        m_recentMenu->setObjectName(QStringLiteral("recentMenu"));
        QAction *openAction = nullptr;
        for (QAction *a : file->actions())
            if (plainText(a->text()) == tr("Open…"))
                openAction = a;
        const auto all = file->actions();
        const int at = openAction ? int(all.indexOf(openAction)) + 1 : 0;
        file->insertMenu(all.value(at), m_recentMenu);
        connect(m_recentMenu, &QMenu::aboutToShow, this, &MainWindow::fillRecentMenu);
        fillRecentMenu();  // so the commands are there for Find a command and tests
    }

    // --- Settings, in one window (the application menu on a Mac).
    QMenu *edit = menuTitled(menuBar(), tr("&Edit"));
    auto *settings = new QAction(tr("Settings…"), this);
    settings->setShortcut(QKeySequence::Preferences);
    settings->setMenuRole(QAction::PreferencesRole);
    settings->setToolTip(tr("Every HewnHome setting in one place: start-up, plan display, snapping and units"));
    connect(settings, &QAction::triggered, this, [this] { showSettings(); });
    if (edit) {
        edit->addSeparator();
        edit->addAction(settings);
    }
    addAction(settings);

    // --- Help > Keyboard shortcuts
    QMenu *help = menuTitled(menuBar(), tr("&Help"));
    if (!help)
        help = menuBar()->addMenu(tr("&Help"));
    QAction *keys = help->addAction(tr("Keyboard shortcuts"), this, [this] { showShortcuts(); });
    keys->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Slash));
    keys->setToolTip(tr("Every keyboard shortcut, searchable"));

    // --- Lock layers: right-click a layer in the Layers panel. A view setting, like
    // showing and hiding, so it saves with the plan but is not an undo step.
    if (m_layers) {
        m_layers->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(m_layers, &QListWidget::customContextMenuRequested, this, [this](QPoint at) {
            QListWidgetItem *item = m_layers->itemAt(at);
            if (!item)
                return;
            const Id id = item->data(Qt::UserRole).toULongLong();
            const bool locked = m_doc->project().isLayerLocked(id);
            QMenu menu(this);
            menu.addAction(locked ? tr("Unlock “%1”").arg(item->text()) : tr("Lock “%1”").arg(item->text()), this,
                           [this, id, locked] { setLayerLocked(id, !locked); });
            menu.addAction(tr("Unlock all layers"), this, [this] {
                for (const Layer &l : m_doc->project().layers())
                    if (l.locked)
                        setLayerLocked(l.id, false);
            });
            menu.exec(m_layers->viewport()->mapToGlobal(at));
        });
    }

    // --- Page Up and Page Down go a floor up or down on the plan.
    {
        QMenu *floors = menuTitled(menuBar(), tr("F&loors"));
        auto add = [&](const QString &text, QKeySequence key, int step) {
            auto *a = new QAction(text, this);
            a->setShortcut(key);
            a->setShortcutContext(Qt::WidgetWithChildrenShortcut);  // the plan's own keys; Layout and 3D keep theirs
            connect(a, &QAction::triggered, this, [this, step] { stepFloor(step); });
            m_view->addAction(a);
            if (floors) {
                if (step > 0)
                    floors->insertSeparator(floors->actions().value(0));
                floors->insertAction(floors->actions().value(step > 0 ? 0 : 1), a);
            }
            return a;
        };
        add(tr("Go to the floor above"), QKeySequence(Qt::Key_PageUp), 1)
            ->setToolTip(tr("Draw on the floor above (Page Up on the plan)"));
        add(tr("Go to the floor below"), QKeySequence(Qt::Key_PageDown), -1)
            ->setToolTip(tr("Draw on the floor below (Page Down on the plan)"));
    }

    // --- Everything back in 3D after Hide this or Show only this (right-click in 3D).
    if (m_viewMenu) {
        QAction *all = m_viewMenu->addAction(tr("Show everything in 3D"), this, [this] { m_view3d->showAllSurfaces(); });
        all->setToolTip(tr("Bring back what was hidden in 3D with right-click > Hide or Show only"));
    }

    // Pole barns go in the recent list too.
    if (m_barn)
        connect(m_barn, &PoleBarnWorkspace::titleChanged, this, [this] {
            if (!m_barn->filePath().isEmpty())
                recent::note(m_barn->filePath());
        });
}

void MainWindow::setLayerLocked(Id layer, bool locked)
{
    if (!m_doc->project().setLayerLocked(layer, locked))
        return;
    // Anything picked on it lets go.
    if (locked)
        for (QGraphicsItem *item : m_scene->selectedItems())
            if (const Id id = item->data(kIdRole).toULongLong(); id && itemLocked(m_doc->project(), id))
                item->setSelected(false);
    refresh();
    const Layer *l = m_doc->project().layer(layer);
    statusBar()->showMessage(locked ? tr("%1 is locked: it shows, but can't be picked or changed.").arg(l ? l->name : QString())
                                    : tr("%1 is unlocked.").arg(l ? l->name : QString()),
                             5000);
}

void MainWindow::stepFloor(int step)
{
    Project &p = m_doc->project();
    const auto &levels = p.levels();
    int at = 0;
    for (size_t i = 0; i < levels.size(); ++i)
        if (levels[i].id == p.activeLevel())
            at = int(i);
    const int next = at + step;
    if (next < 0 || next >= int(levels.size())) {
        m_view->explainClick(levels.size() == 1 ? tr("This plan has one floor. Floors > Add floor above makes another.")
                             : step > 0        ? tr("This is the top floor.")
                                               : tr("This is the bottom floor."));
        return;
    }
    p.setActiveLevel(levels[size_t(next)].id);
    m_doc->notifyChanged();  // switching floors is not an edit, so it is not in undo history
    statusBar()->showMessage(tr("Now drawing on %1").arg(levels[size_t(next)].name), 3000);
}

// ----------------------------------------------------------------- banner with Undo

// Fewer popups: news after a change (and "do this first" notes) show in a
// banner over the top of the plan, with Undo for a change, instead of a box to
// click away. It goes by itself after a while. Settings can bring the boxes back.
void MainWindow::showBanner(const QString &text, bool offerUndo, const QString &title)
{
    if (!QSettings().value(QStringLiteral("plan/undoBanner"), true).toBool()) {
        if (!offerUndo)
            QMessageBox::information(this, title.isEmpty() ? tr("HewnHome") : title, text);
        else
            statusBar()->showMessage(text, 8000);
        return;
    }
    if (!m_banner) {
        m_banner = new QFrame(m_view);
        m_banner->setObjectName(QStringLiteral("undoBanner"));
        m_banner->setStyleSheet(QStringLiteral("#undoBanner { background: #2f3b45; border-radius: 6px; } "
                                               "#undoBanner QLabel { color: white; } "
                                               "#undoBanner QPushButton { color: white; background: #4a90c2; border: none; "
                                               "border-radius: 4px; padding: 3px 12px; font-weight: bold; } "
                                               "#undoBanner QToolButton { color: #cfd8dc; border: none; }"));
        auto *row = new QHBoxLayout(m_banner);
        row->setContentsMargins(12, 6, 6, 6);
        m_bannerText = new QLabel(m_banner);
        m_bannerText->setWordWrap(true);
        m_bannerText->setMaximumWidth(520);
        row->addWidget(m_bannerText, 1);
        m_bannerUndo = new QPushButton(tr("Undo"), m_banner);
        m_bannerUndo->setObjectName(QStringLiteral("bannerUndo"));
        row->addWidget(m_bannerUndo);
        auto *close = new QToolButton(m_banner);
        close->setText(QStringLiteral("✕"));
        close->setToolTip(tr("Close"));
        row->addWidget(close);
        connect(close, &QToolButton::clicked, m_banner, &QWidget::hide);
        connect(m_bannerUndo, &QPushButton::clicked, this, [this] {
            // Undo only the change the banner is about, not something done since.
            if (m_doc->undoStack()->index() == m_bannerUndoIndex)
                m_doc->undoStack()->undo();
            m_banner->hide();
        });
        m_bannerTimer = new QTimer(this);
        m_bannerTimer->setSingleShot(true);
        connect(m_bannerTimer, &QTimer::timeout, m_banner, &QWidget::hide);
        // A later change makes its Undo out of date.
        connect(m_doc->undoStack(), &QUndoStack::indexChanged, this, [this](int index) {
            if (m_bannerUndo->isVisible() && index != m_bannerUndoIndex)
                m_bannerUndo->hide();
        });
    }
    m_bannerText->setText(text);
    m_bannerUndoIndex = m_doc->undoStack()->index();
    m_bannerUndo->setVisible(offerUndo && m_doc->undoStack()->canUndo());
    m_banner->adjustSize();
    m_banner->move(std::max(8, (m_view->width() - m_banner->width()) / 2), 10);
    m_banner->show();
    m_banner->raise();
    m_bannerTimer->start(offerUndo ? 15000 : 9000);
}

QString MainWindow::bannerText() const
{
    return m_banner && m_banner->isVisible() ? m_bannerText->text() : QString();
}

// ----------------------------------------------------------------- hide or isolate in 3D

void MainWindow::add3dVisibility(QMenu &menu, const View3D::Pick &pick)
{
    const Surface s = pick.surface == Surface::Fascia ? Surface::Trim : pick.surface;
    const QString what = surfaceLabel(s).toLower();
    menu.addSeparator();
    menu.addAction(tr("Hide %1 in 3D").arg(what), this, [this, s, what] {
        m_view3d->hideSurface(s);
        statusBar()->showMessage(tr("%1 hidden in 3D. Right-click > Show everything brings it back.").arg(surfaceLabel(s)), 6000);
    });
    menu.addAction(tr("Show only %1").arg(what), this, [this, s] { m_view3d->showOnlySurface(s); });
    if (m_view3d->anySurfaceHidden())
        menu.addAction(tr("Show everything"), this, [this] { m_view3d->showAllSurfaces(); });
}

void MainWindow::fillRecentMenu()
{
    m_recentMenu->clear();
    const QStringList paths = recent::projects();
    for (const QString &path : paths) {
        QAction *a = m_recentMenu->addAction(QFileInfo(path).completeBaseName(), this, [this, path] { openRecent(path); });
        a->setToolTip(QDir::toNativeSeparators(path));
        a->setData(path);
    }
    if (paths.isEmpty())
        m_recentMenu->addAction(tr("No recent projects"))->setEnabled(false);
    m_recentMenu->addSeparator();
    m_recentMenu->addAction(tr("Clear recent projects"), this, [] { recent::clear(); })->setEnabled(!paths.isEmpty());
}

bool MainWindow::openRecent(const QString &path)
{
    if (!QFileInfo::exists(path)) {
        recent::forget(path);
        statusBar()->showMessage(tr("“%1” is no longer there; it was taken off the recent list.").arg(QFileInfo(path).fileName()), 6000);
        return false;
    }
    // A pole barn asks about this plan's changes as it switches over.
    if (!path.endsWith(QLatin1String(".hewnbarn"), Qt::CaseInsensitive) && !m_barnMode && !confirmDiscard())
        return false;
    return openFile(path);
}

// ----------------------------------------------------------------- where you left off

void MainWindow::saveViewState()
{
    if (m_barnMode || m_doc->filePath().isEmpty())
        return;
    QSettings s;
    const QString key = viewStateKey(m_doc->filePath());
    const Project &p = m_doc->project();
    int floor = 0;
    for (size_t i = 0; i < p.levels().size(); ++i)
        if (p.levels()[i].id == p.activeLevel())
            floor = int(i);
    s.setValue(key + QStringLiteral("floor"), floor);
    s.setValue(key + QStringLiteral("view"), m_viewKey);
    s.setValue(key + QStringLiteral("tab"), m_viewTabs ? m_viewTabs->tabData(m_viewTabs->currentIndex()).toString() : QString());
    s.setValue(key + QStringLiteral("zoom"), m_view->transform().m11());
    s.setValue(key + QStringLiteral("centre"), m_view->mapToScene(m_view->viewport()->rect().center()));
}

bool MainWindow::restoreViewState()
{
    if (m_barnMode || m_doc->filePath().isEmpty())
        return false;
    QSettings s;
    const QString key = viewStateKey(m_doc->filePath());
    if (!s.contains(key + QStringLiteral("zoom")))
        return false;
    Project &p = m_doc->project();
    const int floor = s.value(key + QStringLiteral("floor")).toInt();
    if (floor >= 0 && floor < int(p.levels().size()) && p.levels()[size_t(floor)].id != p.activeLevel()) {
        p.setActiveLevel(p.levels()[size_t(floor)].id);
        m_doc->notifyChanged();  // not an edit: nothing to undo
    }
    const QString view = s.value(key + QStringLiteral("view")).toString();
    if (!view.isEmpty() && view != m_viewKey && m_planMode && m_planMode->findData(view) >= 0) {
        m_planMode->setCurrentIndex(m_planMode->findData(view));
        showView(view);
    }
    const QString tab = s.value(key + QStringLiteral("tab")).toString();
    if (m_viewTabs && !tab.isEmpty())
        for (int i = 0; i < m_viewTabs->count(); ++i)
            if (m_viewTabs->tabData(i).toString() == tab) {
                m_viewTabs->setCurrentIndex(i);
                break;
            }
    const double zoom = s.value(key + QStringLiteral("zoom")).toDouble();
    if (zoom > 1e-6) {
        m_view->resetTransform();
        m_view->scale(zoom, zoom);
        m_view->centerOn(s.value(key + QStringLiteral("centre")).toPointF());
    }
    m_view->setTool(Tool::Select);
    return true;
}

bool MainWindow::startup()
{
    if (offerRecovery())
        return true;
    switch (recent::startupAction()) {
    case recent::StartupAction::ReopenLast:
        if (const QString last = recent::last(); !last.isEmpty() && openFile(last)) {
            statusBar()->showMessage(tr("Opened “%1” where you left off. File > Open recent for others.").arg(QFileInfo(last).completeBaseName()), 6000);
            return true;
        }
        break;
    case recent::StartupAction::BlankPlan:
        return true;
    case recent::StartupAction::StartWindow:
        break;
    }
    if (NewProjectDialog::showAtStartup())
        return newProject(true);
    return true;
}

// ----------------------------------------------------------------- settings

void MainWindow::showSettings()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Settings"));
    dialog.setObjectName(QStringLiteral("settingsDialog"));
    dialog.setMinimumWidth(520);
    auto *outer = new QVBoxLayout(&dialog);
    auto *tabs = new QTabWidget(&dialog);
    outer->addWidget(tabs);

    // A checkbox that mirrors a menu command, so the menus and this window always agree.
    auto mirror = [&dialog](QVBoxLayout *column, QAction *action, const QString &label, const QString &detail = {}) {
        if (!action)
            return;
        auto *box = new QCheckBox(label, &dialog);
        box->setChecked(action->isChecked());
        box->setToolTip(detail.isEmpty() ? action->toolTip() : detail);
        QObject::connect(box, &QCheckBox::toggled, action, [action](bool on) {
            if (action->isChecked() != on)
                action->trigger();
        });
        column->addWidget(box);
    };
    auto findAction = [this](const QString &text) -> QAction * {
        for (QAction *a : findChildren<QAction *>())
            if (plainText(a->text()) == text && a->isCheckable())
                return a;
        return nullptr;
    };
    auto page = [&](const QString &title) {
        auto *w = new QWidget(tabs);
        auto *v = new QVBoxLayout(w);
        tabs->addTab(w, title);
        return v;
    };

    // --- General
    {
        QVBoxLayout *v = page(tr("General"));
        auto *startBox = new QGroupBox(tr("When HewnHome starts"), &dialog);
        auto *sv = new QVBoxLayout(startBox);
        auto *group = new QButtonGroup(&dialog);
        const struct {
            recent::StartupAction action;
            QString text;
        } choices[] = {{recent::StartupAction::ReopenLast, tr("Reopen the last project, on the same floor and view")},
                       {recent::StartupAction::StartWindow, tr("Show the New project window with recent projects")},
                       {recent::StartupAction::BlankPlan, tr("Start with a blank plan")}};
        for (const auto &c : choices) {
            auto *r = new QRadioButton(c.text, startBox);
            r->setChecked(recent::startupAction() == c.action);
            group->addButton(r, int(c.action));
            sv->addWidget(r);
        }
        connect(group, &QButtonGroup::idClicked, this, [](int id) { recent::setStartupAction(recent::StartupAction(id)); });
        v->addWidget(startBox);
        auto *clear = new QPushButton(tr("Clear recent projects"), &dialog);
        clear->setEnabled(!recent::projects().isEmpty());
        connect(clear, &QPushButton::clicked, clear, [clear] {
            recent::clear();
            clear->setEnabled(false);
        });
        auto *row = new QHBoxLayout;
        row->addWidget(clear);
        row->addStretch();
        v->addLayout(row);
        mirror(v, findAction(tr("Show Steps")), tr("Show the guided steps bar"));
        mirror(v, m_ghostAction, tr("3D preview in the corner of the plan"));
        v->addStretch();
    }

    // --- Plan
    {
        QVBoxLayout *v = page(tr("Plan"));
        mirror(v, m_darkAction, tr("Dark plan (prints stay on white paper)"));
        mirror(v, m_metric, tr("Metric units (metres and millimetres)"));
        mirror(v, findAction(tr("Problems on the plan")), tr("Show problems on the plan as red badges"));
        auto *labels = new QCheckBox(tr("Say what the cursor snaps to (End, Midpoint, Wall face…)"), &dialog);
        labels->setChecked(m_view->snapLabels());
        connect(labels, &QCheckBox::toggled, this, [this](bool on) {
            m_view->setSnapLabels(on);
            QSettings().setValue(QStringLiteral("plan/snapLabels"), on);
        });
        v->addWidget(labels);
        auto *tidy = new QCheckBox(tr("Leave off dimension text that doesn't fit when zoomed out"), &dialog);
        tidy->setChecked(LabelItem::tidy);
        tidy->setToolTip(tr("On screen only: prints and PDFs always show every dimension"));
        connect(tidy, &QCheckBox::toggled, this, [this](bool on) {
            LabelItem::tidy = on;
            QSettings().setValue(QStringLiteral("plan/tidyDimensions"), on);
            m_view->viewport()->update();
        });
        v->addWidget(tidy);
        auto *banner = new QCheckBox(tr("Show a banner with Undo after big changes, instead of a message box"), &dialog);
        banner->setChecked(QSettings().value(QStringLiteral("plan/undoBanner"), true).toBool());
        connect(banner, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue(QStringLiteral("plan/undoBanner"), on); });
        v->addWidget(banner);
        mirror(v, findAction(tr("2x6 plumbing walls as fixtures go in")), tr("Make a 2x4 wall 2x6 when a toilet, tub or sink goes against it"));
        v->addStretch();
    }

    // --- Snapping: the same panel as the arrow on the Snap button.
    {
        QVBoxLayout *v = page(tr("Snapping"));
        auto *panel = new SnapPanel(&dialog);
        panel->setOptions(m_view->snapOptions(), m_doc->project().defaults.gridSpacing, m_doc->project().unitSystem);
        if (m_snapPanel) {
            connect(panel, &SnapPanel::optionsChanged, m_snapPanel, &SnapPanel::optionsChanged);
            connect(panel, &SnapPanel::gridSpacingChosen, m_snapPanel, &SnapPanel::gridSpacingChosen);
        }
        v->addWidget(panel);
        mirror(v, m_snapAction, tr("Snapping on (Ctrl+Alt+G)"));
        mirror(v, m_orthoAction, tr("Ortho lock (Shift+O or F8)"));
        v->addStretch();
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::accept);
    outer->addWidget(buttons);
    dialog.exec();
}

// ----------------------------------------------------------------- keyboard shortcuts

void MainWindow::showShortcuts()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Keyboard shortcuts"));
    dialog.setObjectName(QStringLiteral("shortcutsDialog"));
    dialog.resize(620, 680);
    auto *v = new QVBoxLayout(&dialog);
    auto *search = new QLineEdit(&dialog);
    search->setPlaceholderText(tr("Search: type part of a command or a key, like \"wall\" or \"Ctrl+D\""));
    search->setClearButtonEnabled(true);
    v->addWidget(search);
    auto *tree = new QTreeWidget(&dialog);
    tree->setObjectName(QStringLiteral("shortcutList"));
    tree->setColumnCount(2);
    tree->setHeaderLabels({tr("Command"), tr("Keys")});
    tree->setRootIsDecorated(true);
    tree->setAlternatingRowColors(true);
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    v->addWidget(tree, 1);

    QStringList seen;
    auto addGroup = [&](const QString &title, const QList<std::pair<QString, QString>> &rows) {
        if (rows.isEmpty())
            return;
        auto *group = new QTreeWidgetItem(tree, {title});
        QFont f = group->font(0);
        f.setBold(true);
        group->setFont(0, f);
        for (const auto &[name, keys] : rows)
            new QTreeWidgetItem(group, {name, keys});
        group->setExpanded(true);
    };
    auto keysOf = [](QAction *a) {
        QStringList keys;
        for (const QKeySequence &k : a->shortcuts())
            keys << k.toString(QKeySequence::NativeText);
        return keys.join(QStringLiteral(", "));
    };
    // The menus, in menu-bar order, then the tools on the toolbar.
    std::function<void(QMenu *, QList<std::pair<QString, QString>> &)> walk = [&](QMenu *menu, QList<std::pair<QString, QString>> &rows) {
        for (QAction *a : menu->actions()) {
            if (a->menu()) {
                walk(a->menu(), rows);
                continue;
            }
            const QString keys = keysOf(a);
            QString name = plainText(a->text()).remove(QStringLiteral("…"));
            // Undo and Redo carry the step they would undo ("Undo Delete floor").
            for (const QString &verb : {tr("Undo"), tr("Redo")})
                if (name.startsWith(verb + QLatin1Char(' ')))
                    name = verb;
            if (keys.isEmpty() || name.isEmpty() || seen.contains(name + keys))
                continue;
            seen << name + keys;
            rows.push_back({name, keys});
        }
    };
    for (QAction *top : menuBar()->actions()) {
        if (!top->menu() || !top->isVisible())
            continue;
        QList<std::pair<QString, QString>> rows;
        walk(top->menu(), rows);
        addGroup(plainText(top->text()), rows);
    }
    {
        QList<std::pair<QString, QString>> rows;
        for (QAction *a : findChildren<QAction *>()) {
            const QString keys = keysOf(a);
            const QString name = plainText(a->text()).remove(QStringLiteral("…"));
            if (keys.isEmpty() || name.isEmpty() || seen.contains(name + keys) || !a->isEnabled())
                continue;
            seen << name + keys;
            rows.push_back({name, keys});
        }
        std::sort(rows.begin(), rows.end());
        addGroup(tr("Tools and other commands"), rows);
    }
    addGroup(tr("On the plan"),
             {{tr("Back to Select (tap); pan (hold and drag)"), tr("Space")},
              {tr("Repeat the last command"), tr("Space or Return, with Select")},
              {tr("Stop drawing; a second press goes back to Select"), tr("Esc")},
              {tr("Finish an any-shape room"), tr("Return or double-click")},
              {tr("Take back the last corner"), tr("Backspace")},
              {tr("Type a length while drawing, then"), tr("Return")},
              {tr("Move the selection 6\" (1' with Shift)"), tr("Arrow keys")},
              {tr("Turn a cabinet, fixture or preset before placing"), tr("R, Shift+R")},
              {tr("Floor above, floor below"), tr("Page Up, Page Down")},
              {tr("Edit a wall's length, a door's size or a note"), tr("Double-click it")},
              {tr("Pan"), tr("Middle button drag")},
              {tr("Zoom"), tr("Scroll wheel or pinch")}});

    connect(search, &QLineEdit::textChanged, tree, [tree](const QString &text) {
        const QString t = text.trimmed();
        for (int g = 0; g < tree->topLevelItemCount(); ++g) {
            QTreeWidgetItem *group = tree->topLevelItem(g);
            int shown = 0;
            for (int i = 0; i < group->childCount(); ++i) {
                QTreeWidgetItem *row = group->child(i);
                const bool match = t.isEmpty() || row->text(0).contains(t, Qt::CaseInsensitive) || row->text(1).contains(t, Qt::CaseInsensitive);
                row->setHidden(!match);
                shown += match;
            }
            group->setHidden(shown == 0);
        }
    });
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::accept);
    v->addWidget(buttons);
    search->setFocus();
    dialog.exec();
}
