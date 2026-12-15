// Getting around the app, in the real window: click in 3D to select on the plan,
// Show in 3D, Zoom to selection, Go to room, saved spots, the panel sidebar, the
// drawing windows as tabs and the tidier View menu. Needs a display (xvfb-run on Linux).
#include "document.h"
#include "mainwindow.h"
#include "planscene.h"
#include "planview.h"
#include "propertiespanel.h"
#include "templates.h"
#include "checkerpanel.h"
#include "newprojectdialog.h"
#include "recentprojects.h"
#include "units.h"
#include "view3d.h"
#include "geometry.h"
#include "dialogtab.h"
#include "serialization.h"
#include <QDockWidget>
#include <QMenuBar>
#include <QTabBar>
#include <QToolBar>
#include <QSettings>
#include "mesh.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDialog>
#include <QLineEdit>
#include <QLabel>
#include <QCheckBox>
#include <QFileInfo>
#include <QListWidget>
#include <QMenu>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <functional>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QTimer>
#include <QUndoStack>
#include <QtTest>

using namespace hewn;

namespace {

double ft(double f) { return units::feet(f); }
QString plain(QString text) { return text.remove(QLatin1Char('&')).remove(QStringLiteral("…")).trimmed(); }

// Closes any dialog that pops up so a test never hangs, and remembers its title.
class DialogGuard : public QObject {
public:
    QStringList seen;
    bool paused = false;
    DialogGuard()
    {
        m_timer.setInterval(50);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            if (paused)
                return;
            if (QWidget *w = QApplication::activeModalWidget()) {
                seen << w->windowTitle();
                if (auto *box = qobject_cast<QMessageBox *>(w)) {
                    for (QAbstractButton *b : box->buttons())
                        if (box->buttonRole(b) == QMessageBox::DestructiveRole || box->buttonRole(b) == QMessageBox::NoRole) {
                            b->click();
                            return;
                        }
                }
                if (auto *d = qobject_cast<QDialog *>(w))
                    d->reject();
                else
                    w->close();
            }
        });
        m_timer.start();
    }

private:
    QTimer m_timer;
};

} // namespace

class TestNavigateUi : public QObject {
    Q_OBJECT

    MainWindow *w = nullptr;
    PlanView *view = nullptr;
    PlanScene *scene = nullptr;
    Document *doc = nullptr;
    View3D *v3 = nullptr;
    DialogGuard *guard = nullptr;

    QAction *action(const QString &text)
    {
        for (QAction *a : w->findChildren<QAction *>())
            if (plain(a->text()) == text)
                return a;
        return nullptr;
    }
    QTabBar *tabs() const { return w->findChild<QTabBar *>(); }
    QString tabKind() const { return tabs()->tabData(tabs()->currentIndex()).toString(); }
    void openTab(const QString &kind)
    {
        for (int i = 0; i < tabs()->count(); ++i)
            if (tabs()->tabData(i).toString() == kind)
                tabs()->setCurrentIndex(i);
        QTest::qWait(60);
    }
    QMenu *viewMenu() const
    {
        for (QAction *a : w->menuBar()->actions())
            if (plain(a->text()) == QStringLiteral("View"))
                return a->menu();
        return nullptr;
    }
    static void dump(QMenu *m, int depth)
    {
        for (QAction *a : m->actions()) {
            if (a->isSeparator()) {
                qInfo("%s----", qPrintable(QString(depth * 2, QLatin1Char(' '))));
                continue;
            }
            qInfo("%s%s  [%s]", qPrintable(QString(depth * 2, QLatin1Char(' '))), qPrintable(plain(a->text())),
                  qPrintable(a->shortcut().toString()));
            if (a->menu())
                dump(a->menu(), depth + 1);
        }
    }
    // A click on the middle of a wall face, seen from the 3D view: a pick as the 3D would make it.
    View3D::Pick pickOn(const Wall &wall, double along, double height, bool outsideFace)
    {
        const Vec2 d = (wall.end - wall.start) * (1.0 / wall.length());
        Vec2 n = d.perpendicular();
        const Vec2 mid = wall.start + d * (along * wall.length());
        View3D::Pick pick;
        pick.hit = true;
        pick.surface = outsideFace ? Surface::Siding : Surface::Wall;
        const Vec2 face = mid + n * (wall.thickness / 2);
        pick.point = {face.x, face.y, height};
        pick.normal = {n.x, n.y, 0};
        pick.cameraSide = {face.x + n.x * 100, face.y + n.y * 100, height};
        return pick;
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("HewnHomeTests"));
        QCoreApplication::setApplicationName(QStringLiteral("HewnHomeNavigateTests"));
        QSettings().clear();
        guard = new DialogGuard;
    }
    void cleanupTestCase() { delete guard; }
    void init()
    {
        w = new MainWindow;
        w->resize(1600, 1000);
        w->show();
        QVERIFY(QTest::qWaitForWindowExposed(w, 20000));
        view = w->findChild<PlanView *>();
        doc = w->findChild<Document *>();
        v3 = w->findChild<View3D *>();
        scene = qobject_cast<PlanScene *>(view->scene());
        QTest::qWait(50);
        doc->newProject(buildTemplate(StarterTemplate::TwoStory));
        QApplication::processEvents();
        view->setTool(Tool::Select);
        guard->seen.clear();
    }
    void cleanup()
    {
        doc->undoStack()->setClean();
        delete w;
        w = nullptr;
        if (!guard->seen.isEmpty()) {
            const QString seen = guard->seen.join(QStringLiteral("; "));
            guard->seen.clear();
            QFAIL(qPrintable(QStringLiteral("unexpected dialog: ") + seen));
        }
    }


    // #9 The View menu's top level is a handful of groups, and no two commands share a key.
    void viewMenuIsShortAndKeysAreUnique()
    {
        QMenu *view = viewMenu();
        QVERIFY(view);
        QStringList top;
        for (QAction *a : view->actions())
            if (!a->isSeparator() && a->isVisible())
                top << plain(a->text());
        QVERIFY2(top.size() <= 8, qPrintable(top.join(QStringLiteral(", "))));
        QVERIFY(top.contains(QStringLiteral("Zoom and go to")));
        QVERIFY(top.contains(QStringLiteral("Drawings")));
        // Moved, not lost: still found by name, and still in a menu for Ctrl+K.
        for (const char *name : {"Elevations", "Walk through", "Dark plan", "Undo history", "Bearing walls"}) {
            QAction *a = action(QString::fromLatin1(name));
            QVERIFY2(a && !a->associatedObjects().isEmpty(), name);
        }
        std::map<QString, QStringList> byKey;
        for (QAction *a : w->findChildren<QAction *>())
            for (const QKeySequence &k : a->shortcuts())
                if (!k.isEmpty() && a->isEnabled())
                    byKey[k.toString()] << plain(a->text());
        QStringList clashes;
        for (const auto &[key, names] : byKey)
            if (names.size() > 1)
                clashes << key + QStringLiteral(": ") + names.join(QStringLiteral(" / "));
        QVERIFY2(clashes.isEmpty(), qPrintable(clashes.join(QStringLiteral("; "))));
    }

    // #1 A click on a wall in 3D selects that wall on the plan, going to its floor, with Details.
    void clickIn3dSelectsOnPlan()
    {
        const Project &p = doc->project();
        QVERIFY(p.levels().size() >= 2);
        const Level &upper = p.levels()[1];
        QCOMPARE(p.activeLevel(), p.levels()[0].id);
        // An outside wall upstairs, at a spot clear of its doors and windows.
        const Wall *plainWall = nullptr;
        double along = 0;
        for (const Wall &wall : p.walls()) {
            if (wall.level != upper.id || wall.kind != WallKind::Exterior || wall.length() < ft(6) || plainWall)
                continue;
            for (double t = 0.15; t < 0.9 && !plainWall; t += 0.05) {
                bool clear = true;
                for (const Opening &o : p.openings())
                    clear = clear && !(o.wallId == wall.id && std::abs(o.offset - t * wall.length()) < o.width / 2 + ft(1));
                if (clear) {
                    plainWall = &wall;
                    along = t;
                }
            }
        }
        QVERIFY(plainWall);
        const Id wallId = plainWall->id;
        w->showPanel(QStringLiteral("layers"));
        emit v3->clicked(pickOn(*plainWall, along, upper.elevation + ft(4), true), QPoint());
        QApplication::processEvents();
        QCOMPARE(doc->project().activeLevel(), upper.id);
        QCOMPARE(scene->selectedIds(), std::vector<Id>{wallId});
        QCOMPARE(w->panelShowing(), QStringLiteral("details"));

        // A window: its glass, halfway up.
        const Opening *win = nullptr;
        for (const Opening &o : doc->project().openings())
            if (o.kind == OpeningKind::Window)
                win = &o;
        QVERIFY(win);
        const Wall *ww = doc->project().wall(win->wallId);
        const Vec2 d = (ww->end - ww->start) * (1.0 / ww->length());
        const Vec2 at = ww->start + d * win->offset;
        const double z0 = doc->project().level(ww->level)->elevation;
        View3D::Pick glass;
        glass.hit = true;
        glass.surface = Surface::Glass;
        glass.point = {at.x, at.y, z0 + win->sill + win->height / 2};
        const Id winId = win->id;
        QVERIFY(w->selectFromPick(glass));
        QCOMPARE(scene->selectedIds(), std::vector<Id>{winId});

        // A cabinet or appliance: its top.
        const Fixture *f = nullptr;
        for (const Fixture &fx : doc->project().fixtures())
            if (fx.kind == FixtureKind::Refrigerator || fx.kind == FixtureKind::Range)
                f = &fx;
        QVERIFY(f);
        View3D::Pick top;
        top.hit = true;
        top.surface = Surface::Appliance;
        top.point = {f->position.x, f->position.y, doc->project().level(f->level)->elevation + f->elevation + f->height};
        const Id fixtureId = f->id;
        QVERIFY(w->selectFromPick(top));
        QCOMPARE(scene->selectedIds(), std::vector<Id>{fixtureId});

        // A floor: its room.
        const Room *room = nullptr;
        for (const Room &r : doc->project().rooms())
            if (r.name == QStringLiteral("Living"))
                room = &r;
        QVERIFY(room);
        View3D::Pick floor;
        floor.hit = true;
        floor.surface = Surface::Floor;
        const Vec2 c = centroid(room->boundary);
        floor.point = {c.x, c.y, doc->project().level(room->level)->elevation};
        const Id roomId = room->id;
        QVERIFY(w->selectFromPick(floor));
        QCOMPARE(scene->selectedIds(), std::vector<Id>{roomId});
        QCOMPARE(doc->project().activeLevel(), doc->project().levels()[0].id);

        // The sky: nothing.
        QVERIFY(!w->selectFromPick(View3D::Pick{}));
        QVERIFY(scene->selectedIds().empty());
        // None of this is an edit.
        QVERIFY(doc->undoStack()->isClean());
    }

    // #1 Show in 3D turns the 3D view to face what is selected, and #6 Zoom to selection fills the plan with it.
    void showInThreeDAndZoomToSelection()
    {
        const Project &p = doc->project();
        const Wall *wall = nullptr;
        for (const Wall &wl : p.walls())
            if (wl.level == p.activeLevel() && wl.kind == WallKind::Exterior && wl.length() > ft(10))
                wall = &wl;
        QVERIFY(wall);
        const Vec2 mid = (wall->start + wall->end) * 0.5;
        openTab(QStringLiteral("plan"));
        view->zoomToFit();
        QApplication::processEvents();
        const double before = view->transform().m11();
        view->focusOn(mid, {wall->id});
        QCOMPARE(scene->selectedIds().size(), size_t(1));
        action(QStringLiteral("Zoom to selection"))->trigger();
        QApplication::processEvents();
        QVERIFY(view->transform().m11() > before * 1.2);
        const Vec2 centre = toModel(view->mapToScene(view->viewport()->rect().center()));
        QVERIFY(distance(centre, mid) < ft(3));

        action(QStringLiteral("Show in 3D"))->trigger();
        QApplication::processEvents();
        QCOMPARE(tabKind(), QStringLiteral("plan3d"));
        const auto pose = v3->cameraPose();
        QVERIFY(std::abs(pose[0] - mid.x / 1000) < 0.5);
        QVERIFY(std::abs(pose[1] - mid.y / 1000) < 0.5);
        // An outside wall is seen from outside: the eye is on the far side of the wall from the house.
        const double yaw = qDegreesToRadians(pose[3]);
        const Vec2 eye{mid.x + std::cos(yaw) * 1000, mid.y + std::sin(yaw) * 1000};
        Vec2 middle;
        int n = 0;
        for (const Wall &wl : p.walls())
            if (wl.level == p.activeLevel() && wl.kind == WallKind::Exterior) {
                middle = middle + (wl.start + wl.end) * 0.5;
                ++n;
            }
        middle = middle * (1.0 / n);
        QVERIFY(distance(eye, middle) > distance(mid, middle));

        // Nothing selected: it says what to do instead of doing nothing.
        scene->clearSelection();
        action(QStringLiteral("Zoom to selection"))->trigger();
        auto *explain = view->viewport()->findChild<QLabel *>(QStringLiteral("clickExplain"));
        QVERIFY(explain && explain->text().contains(QStringLiteral("Select something first")));
    }

    // #6 Go to room: from any floor, straight to the room, selected and filling the plan.
    void goToRoom()
    {
        QMenu *rooms = nullptr;
        for (QMenu *m : w->findChildren<QMenu *>())
            if (plain(m->title()) == QStringLiteral("Go to room"))
                rooms = m;
        QVERIFY(rooms);
        emit rooms->aboutToShow();
        QAction *bed = nullptr;
        for (QAction *a : rooms->actions())
            if (plain(a->text()) == QStringLiteral("Primary bedroom"))
                bed = a;
        QVERIFY(bed);
        bed->trigger();
        QApplication::processEvents();
        const auto ids = scene->selectedIds();
        QCOMPARE(ids.size(), size_t(1));
        const Room *r = doc->project().room(ids[0]);
        QVERIFY(r);
        QCOMPARE(r->name, QStringLiteral("Primary bedroom"));
        QCOMPARE(doc->project().activeLevel(), r->level);
    }

    // #10 Saved spots: the plan's floor and zoom and the 3D camera, by name, saved with the plan.
    void savedSpots()
    {
        openTab(QStringLiteral("plan3d"));
        Project &p = doc->project();
        const Id upper = p.levels()[1].id;
        p.setActiveLevel(upper);
        doc->notifyChanged();
        view->resetTransform();
        view->scale(0.12, 0.12);
        view->centerOn(toScene({ft(12), ft(10)}));
        v3->setOrbit(QVector3D(3, 4, 1), 40, 30, 12);
        w->saveSpot(QStringLiteral("Upstairs corner"));
        QCOMPARE(doc->project().savedSpots.size(), size_t(1));
        QVERIFY(!doc->undoStack()->isClean());

        // Somewhere else.
        p.setActiveLevel(p.levels()[0].id);
        doc->notifyChanged();
        view->zoomToFit();
        v3->setOrbit(QVector3D(0, 0, 0), -120, 10, 30);
        openTab(QStringLiteral("plan"));
        QTest::qWait(300);  // the menu catches up

        QAction *go = nullptr;
        for (QAction *a : w->findChildren<QAction *>())
            if (plain(a->text()).startsWith(QStringLiteral("Upstairs corner")))
                go = a;
        QVERIFY(go);
        QCOMPARE(go->shortcut(), QKeySequence(Qt::ALT | Qt::Key_1));
        go->trigger();
        QTest::qWait(80);
        QCOMPARE(tabKind(), QStringLiteral("plan3d"));
        QCOMPARE(doc->project().activeLevel(), upper);
        QVERIFY(std::abs(view->transform().m11() - 0.12) < 1e-6);
        const Vec2 centre = toModel(view->mapToScene(view->viewport()->rect().center()));
        QVERIFY(distance(centre, {ft(12), ft(10)}) < ft(1));
        const auto pose = v3->cameraPose();
        QVERIFY(std::abs(pose[3] - 40) < 1e-3 && std::abs(pose[5] - 12) < 1e-3);

        // Kept in the file.
        Project copy;
        QVERIFY(fromJson(toJson(doc->project()), copy));
        QCOMPARE(copy.savedSpots.size(), size_t(1));
        QCOMPARE(copy.savedSpots[0].name, QStringLiteral("Upstairs corner"));
        QCOMPARE(copy.savedSpots[0].level, upper);
        QCOMPARE(copy.savedSpots[0].camera.size(), size_t(6));
        // And undone like any change.
        doc->undoStack()->undo();
        QVERIFY(doc->project().savedSpots.empty());
    }

    // #7 One panel at a time in the right column, from the sidebar, and each view keeps its own.
    void panelSidebar()
    {
        auto *bar = w->findChild<QToolBar *>(QStringLiteral("panelSidebar"));
        QVERIFY(bar && bar->isVisible());
        QAction *layers = w->findChild<QAction *>(QStringLiteral("panel_layers"));
        QAction *history = w->findChild<QAction *>(QStringLiteral("panel_history"));
        QVERIFY(layers && history);
        openTab(QStringLiteral("plan3d"));
        layers->trigger();
        QCOMPARE(w->panelShowing(), QStringLiteral("layers"));
        QVERIFY(layers->isChecked());
        int shown = 0;
        for (QDockWidget *d : w->findChildren<QDockWidget *>())
            shown += d->isVisible() && d->windowTitle() != QStringLiteral("Tutorial: draw a small house");
        QCOMPARE(shown, 1);
        // Shown some other way (View > Panels > Undo history): still one at a time.
        action(QStringLiteral("Undo history"))->trigger();
        QCOMPARE(w->panelShowing(), QStringLiteral("history"));
        QVERIFY(history->isChecked() && !layers->isChecked());
        // Click it again: the column closes.
        history->trigger();
        QVERIFY(w->panelShowing().isEmpty());
        // Each view remembers: 3D gets Layers, the plan keeps nothing open.
        openTab(QStringLiteral("3d"));
        layers->trigger();
        openTab(QStringLiteral("plan3d"));
        QVERIFY(w->panelShowing().isEmpty());
        openTab(QStringLiteral("3d"));
        QCOMPARE(w->panelShowing(), QStringLiteral("layers"));
        // The column keeps its width whatever Details holds, so the plan doesn't jump.
        openTab(QStringLiteral("plan3d"));
        w->showPanel(QStringLiteral("details"));
        const Project &p = doc->project();
        QDockWidget *details = nullptr;
        for (QDockWidget *d : w->findChildren<QDockWidget *>())
            if (d->windowTitle() == QStringLiteral("Details"))
                details = d;
        QVERIFY(details);
        std::vector<int> widths;
        // Twice round: the column may widen once for the widest, then it stays put.
        for (Id id : {p.openings().front().id, p.fixtures().front().id, p.rooms().front().id, Id(0)}) {
            scene->clearSelection();
            if (id)
                view->focusOn(toModel(view->mapToScene(view->viewport()->rect().center())), {id});
            QTest::qWait(150);
        }
        for (Id id : {p.openings().front().id, p.fixtures().front().id, p.rooms().front().id, Id(0)}) {
            scene->clearSelection();
            if (id)
                view->focusOn(toModel(view->mapToScene(view->viewport()->rect().center())), {id});
            QTest::qWait(150);
            widths.push_back(details->width());
        }
        QVERIFY2(*std::max_element(widths.begin(), widths.end()) == *std::min_element(widths.begin(), widths.end()),
                 qPrintable(QStringLiteral("%1 %2 %3 %4").arg(widths[0]).arg(widths[1]).arg(widths[2]).arg(widths[3])));
        // Cabinets tool shows its panel; back to Select brings Details.
        w->showPanel(QStringLiteral("details"));
        openTab(QStringLiteral("plan"));
        w->showPanel(QStringLiteral("fixtures"));
        view->setTool(Tool::Select);
        QTest::qWait(30);
        QCOMPARE(w->panelShowing(), QStringLiteral("details"));
    }

    // #5 The drawing windows open as view tabs, follow the plan, and keep their place.
    void drawingWindowsAreTabs()
    {
        action(QStringLiteral("Elevations"))->trigger();
        QTest::qWait(100);
        QCOMPARE(tabKind(), QStringLiteral("win:elevations"));
        QCOMPARE(tabs()->tabText(tabs()->currentIndex()), QStringLiteral("Elevations"));
        auto *tab = w->findChild<DialogTab *>(QStringLiteral("win:elevations"));
        QVERIFY(tab && tab->isVisible());
        QDialog *d = tab->dialog();
        QVERIFY(d && d->isVisible() && !d->isWindow());
        auto *inner = d->findChild<QTabWidget *>();
        QVERIFY(inner && inner->count() >= 4);
        inner->setCurrentIndex(2);
        // Esc doesn't empty the tab.
        QTest::keyClick(d, Qt::Key_Escape);
        QVERIFY(d->isVisible());
        // A change to the plan draws it again, on the same side.
        Project before = doc->project();
        doc->project().roof.pitch += 1;
        doc->notifyChanged();
        QTest::qWait(600);
        QVERIFY(tab->dialog() && tab->dialog() != d);
        QCOMPARE(tab->dialog()->findChild<QTabWidget *>()->currentIndex(), 2);
        // The others, from the menu or the + button.
        for (const char *name : {"Sections", "Interior elevations", "Wall framing elevations", "Plumbing riser diagrams",
                                 "Door and window schedules", "Construction details"}) {
            action(QString::fromLatin1(name))->trigger();
            QTest::qWait(60);
            QVERIFY2(tabKind().startsWith(QStringLiteral("win:")), name);
            QVERIFY2(w->findChild<DialogTab *>(tabKind())->dialog()->isVisible(), name);
        }
        // Opening one again goes to its tab, not a second copy.
        const int count = tabs()->count();
        action(QStringLiteral("Elevations"))->trigger();
        QCOMPARE(tabs()->count(), count);
        QCOMPARE(tabKind(), QStringLiteral("win:elevations"));
        // The plan set and drawing tabs start with the panel column closed.
        QVERIFY(w->panelShowing().isEmpty());
    }
};

QTEST_MAIN(TestNavigateUi)
#include "test_navigate_ui.moc"
