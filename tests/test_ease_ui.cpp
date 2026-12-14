// "Make the app easier" in the real window: change several things at once in
// Details, select similar, double-click to edit on the plan, and the rest of
// the list, driven the way a person drives it. Needs a display (xvfb-run on Linux).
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

class TestEaseUi : public QObject {
    Q_OBJECT

    MainWindow *w = nullptr;
    PlanView *view = nullptr;
    PlanScene *scene = nullptr;
    Document *doc = nullptr;
    DialogGuard *guard = nullptr;

    QAction *action(const QString &text)
    {
        for (QAction *a : w->findChildren<QAction *>())
            if (plain(a->text()) == text)
                return a;
        return nullptr;
    }
    void frame(Vec2 lo, Vec2 hi)
    {
        QApplication::processEvents();
        view->resetTransform();
        const double s = std::min(view->viewport()->width() / (hi.x - lo.x + ft(10)), view->viewport()->height() / (hi.y - lo.y + ft(10)));
        view->scale(s, s);
        view->centerOn(toScene((lo + hi) * 0.5));
        QApplication::processEvents();
    }
    QPoint px(Vec2 p) const { return view->mapFromScene(toScene(p)); }
    void click(Vec2 p, Qt::KeyboardModifiers m = {})
    {
        QTest::mouseMove(view->viewport(), px(p));
        QTest::mouseClick(view->viewport(), Qt::LeftButton, m, px(p));
    }
    void doubleClick(Vec2 p)
    {
        QTest::mouseMove(view->viewport(), px(p));
        QTest::mouseDClick(view->viewport(), Qt::LeftButton, {}, px(p));
        QApplication::processEvents();
    }
    void select(const std::vector<Id> &ids)
    {
        scene->clearSelection();
        for (QGraphicsItem *item : scene->items())
            if (const Id id = item->data(kIdRole).toULongLong(); id && std::find(ids.begin(), ids.end(), id) != ids.end())
                item->setSelected(true);
        QTest::qWait(150);  // Details refreshes on the event loop
    }
    // Details' boxes for several things, in order (Thickness, Height, Length for walls).
    QList<QLineEdit *> multiBoxes()
    {
        QList<QLineEdit *> out;
        for (QLineEdit *e : w->findChild<PropertiesPanel *>()->findChildren<QLineEdit *>())
            if (e->isVisible() && e->toolTip().startsWith(QStringLiteral("Type a length for all of them")))
                out << e;
        return out;
    }
    void type(QLineEdit *e, const QString &text)
    {
        e->setFocus();
        e->setText(text);
        emit e->editingFinished();
        QTest::qWait(20);
    }
    std::vector<Id> exteriorWalls() const
    {
        std::vector<Id> ids;
        for (const Wall &wall : doc->project().walls())
            if (wall.kind == WallKind::Exterior && wall.level == doc->project().activeLevel())
                ids.push_back(wall.id);
        return ids;
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("HewnHomeTests"));
        QCoreApplication::setApplicationName(QStringLiteral("HewnHomeEaseTests"));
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
        scene = qobject_cast<PlanScene *>(view->scene());
        QTest::qWait(50);
        doc->newProject(buildTemplate(StarterTemplate::Ranch));
        QApplication::processEvents();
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

    // #2 Several walls in Details: a typed height goes to all, +6" adds to each, one undo step.
    void changeSeveralWallsAtOnce()
    {
        const auto walls = exteriorWalls();
        QVERIFY(walls.size() >= 4);
        const std::vector<Id> picked(walls.begin(), walls.begin() + 3);
        select(picked);
        auto boxes = multiBoxes();
        QCOMPARE(boxes.size(), 3);  // thickness, height, length
        const int steps = doc->undoStack()->count();
        type(boxes[1], QStringLiteral("9'"));
        for (Id id : picked)
            QCOMPARE(doc->project().wall(id)->height, ft(9));
        QCOMPARE(doc->undoStack()->count(), steps + 1);
        select(picked);
        boxes = multiBoxes();
        type(boxes[1], QStringLiteral("+6\""));
        for (Id id : picked)
            QCOMPARE(doc->project().wall(id)->height, ft(9.5));
        doc->undoStack()->undo();
        for (Id id : picked)
            QCOMPARE(doc->project().wall(id)->height, ft(9));
    }

    // #2 A mixed selection offers to narrow to one kind.
    void mixedSelectionNarrows()
    {
        const Project &p = doc->project();
        const Id wall = exteriorWalls().front();
        const Id window = std::find_if(p.openings().begin(), p.openings().end(), [](const Opening &o) { return o.kind == OpeningKind::Window; })->id;
        select({wall, window});
        QPushButton *only = nullptr;
        for (QPushButton *b : w->findChild<PropertiesPanel *>()->findChildren<QPushButton *>())
            if (b->isVisible() && b->text().startsWith(QStringLiteral("Only the 1 window")))
                only = b;
        QVERIFY(only);
        only->click();
        QApplication::processEvents();
        QCOMPARE(scene->selectedIds(), std::vector<Id>{window});
    }

    // #3 Select similar picks every exterior wall of the same thickness on the floor.
    void selectSimilarWalls()
    {
        const auto walls = exteriorWalls();
        select({walls.front()});
        QAction *similar = action(QStringLiteral("Select similar"));
        QVERIFY(similar);
        similar->trigger();
        auto picked = scene->selectedIds();
        std::sort(picked.begin(), picked.end());
        std::vector<Id> expected;
        const double t = doc->project().wall(walls.front())->thickness;
        for (Id id : walls)
            if (std::abs(doc->project().wall(id)->thickness - t) < 1)
                expected.push_back(id);
        std::sort(expected.begin(), expected.end());
        QCOMPARE(picked, expected);
    }

    // #20 and #10 Double-click a wall and type its length, with a sum.
    void doubleClickWallTypesLength()
    {
        const Project &p = doc->project();
        const Wall *longest = nullptr;
        for (Id id : exteriorWalls())
            if (!longest || p.wall(id)->length() > longest->length())
                longest = p.wall(id);
        const Id id = longest->id;
        const double before = longest->length();
        frame({-ft(5), -ft(5)}, {ft(70), ft(45)});
        // A point on the wall away from its doors and windows.
        Vec2 at = longest->start + (longest->end - longest->start) * 0.5;
        for (double t : {0.5, 0.3, 0.7, 0.2, 0.8, 0.1, 0.9}) {
            at = longest->start + (longest->end - longest->start) * t;
            bool clear = true;
            for (const Opening &o : p.openingsOnWall(id))
                clear = clear && std::abs(o.offset - t * longest->length()) > o.width / 2 + ft(1);
            if (clear)
                break;
        }
        view->setTool(Tool::Select);
        doubleClick(at);
        auto *box = view->viewport()->findChild<QLineEdit *>(QStringLiteral("inlineEdit"));
        QVERIFY2(box, "no box on the plan after a double-click on a wall");
        box->setText(units::formatLength(before) + QStringLiteral(" + 2'"));
        QTest::keyClick(box, Qt::Key_Return);
        QApplication::processEvents();
        QVERIFY2(std::abs(doc->project().wall(id)->length() - (before + ft(2))) < 1,
                 qPrintable(QStringLiteral("length %1").arg(doc->project().wall(id)->length())));
    }

    // #20 Double-click a window and type a new size.
    void doubleClickWindowTypesSize()
    {
        const Project &p = doc->project();
        const Opening *win = nullptr;
        for (const Opening &o : p.openings())
            if (o.kind == OpeningKind::Window)
                win = &o;
        const Id id = win->id;
        const Wall *wall = p.wall(win->wallId);
        frame({-ft(5), -ft(5)}, {ft(70), ft(45)});
        const Vec2 at = wall->start + (wall->end - wall->start) * (win->offset / wall->length());
        view->setTool(Tool::Select);
        doubleClick(at);
        auto *box = view->viewport()->findChild<QLineEdit *>(QStringLiteral("inlineEdit"));
        QVERIFY(box);
        box->setText(QStringLiteral("4040"));
        QTest::keyClick(box, Qt::Key_Return);
        QApplication::processEvents();
        QCOMPARE(doc->project().opening(id)->width, ft(4));
        QCOMPARE(doc->project().opening(id)->height, ft(4));
    }

    // #6 The snap marker says what it caught.
    void snapLabelSaysWhat()
    {
        frame({-ft(5), -ft(5)}, {ft(70), ft(45)});
        view->setTool(Tool::Wall);
        const Wall *wall = doc->project().wall(exteriorWalls().front());
        QTest::mouseMove(view->viewport(), px(wall->start + Vec2{30, 30}));
        QApplication::processEvents();
        QCOMPARE(view->snapLabelShowing(), QStringLiteral("End"));
        view->setTool(Tool::Select);
    }

    // #7 A door clicked off any wall says why nothing happened.
    void deadClickExplains()
    {
        frame({-ft(5), -ft(5)}, {ft(70), ft(45)});
        view->setTool(Tool::Door);
        const int walls = int(doc->project().openings().size());
        click({ft(-3), ft(-3)});
        QCOMPARE(int(doc->project().openings().size()), walls);
        QVERIFY2(view->clickExplanation().contains(QStringLiteral("wall")), qPrintable(view->clickExplanation()));
        view->setTool(Tool::Select);
        scene->clearSelection();
        action(QStringLiteral("Delete"))->trigger();
        QVERIFY(view->clickExplanation().startsWith(QStringLiteral("Nothing is selected")));
    }

    // #9 A gap between walls shows a badge on the plan; clicking it picks the walls.
    void problemsShowOnThePlan()
    {
        Project p;
        Wall a = p.makeWall({0, 0}, {ft(20), 0});
        p.addWall(a);
        Wall b = p.makeWall({ft(20) + 60, 0}, {ft(20) + 60, ft(12)});  // a small gap at the corner
        p.addWall(b);
        doc->newProject(p);
        QTest::qWait(50);
        w->findChild<class CheckerPanel *>()->refreshNow();
        QApplication::processEvents();
        QVERIFY2(!view->issueMarkers().empty(), "no problem badge on the plan");
        const PlanIssue issue = view->issueMarkers().front();
        frame({-ft(5), -ft(5)}, {ft(25), ft(15)});
        view->setTool(Tool::Select);
        click(issue.at);
        QVERIFY(!scene->selectedIds().empty());
        QVERIFY(!view->clickExplanation().isEmpty());
        // Turned off, the badges go.
        QAction *show = action(QStringLiteral("Problems on the plan"));
        QVERIFY(show);
        show->setChecked(false);
        QVERIFY(view->issueMarkers().empty());
        show->setChecked(true);
    }

    // #13 The tape measure reads the distance and adds nothing.
    void tapeMeasure()
    {
        Project p;
        doc->newProject(p);
        frame({0, 0}, {ft(20), ft(20)});
        const int steps = doc->undoStack()->count();
        view->setTool(Tool::Measure);
        click({0, 0});
        click({ft(12), ft(9)});
        QVERIFY2(view->measureReadout().startsWith(QStringLiteral("15' 0\"")), qPrintable(view->measureReadout()));
        QVERIFY2(view->measureReadout().contains(QStringLiteral("across 12' 0\", up 9' 0\"")), qPrintable(view->measureReadout()));
        QCOMPARE(doc->undoStack()->count(), steps);
        QTest::keyClick(view->viewport(), Qt::Key_Escape);
        QVERIFY(view->measureReadout().isEmpty());
        QTest::keyClick(view->viewport(), Qt::Key_Escape);
        QCOMPARE(view->tool(), Tool::Select);
    }

    // #14 A short dimension's words drop off the screen when zoomed out, never off prints.
    void tidyDimensions()
    {
        LabelItem label({QStringLiteral("2' 6\"")});
        label.setSpan(ft(2.5));
        QVERIFY(label.fitsAtScale(1.0));        // 762 px long: plenty of room
        QVERIFY(!label.fitsAtScale(0.01));      // under 8 px
        LabelItem::tidy = false;
        QVERIFY(label.fitsAtScale(0.01));
        LabelItem::tidy = true;
    }

    // Runs `inspect` on the dialog `open` puts up, then closes it.
    void withDialog(const QString &objectName, const std::function<void()> &open, const std::function<void(QDialog *)> &inspect)
    {
        bool seen = false;
        guard->paused = true;
        QTimer::singleShot(100, this, [&] {
            guard->paused = false;
            auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (d && d->objectName() == objectName) {
                seen = true;
                inspect(d);
                d->accept();
            }
        });
        open();
        QVERIFY2(seen, qPrintable(objectName + QStringLiteral(" did not open")));
        guard->seen.clear();
    }
    QString savedTemplate(QTemporaryDir &dir, StarterTemplate kind, const QString &name)
    {
        const QString path = dir.filePath(name);
        doc->newProject(buildTemplate(kind));
        QString error;
        doc->save(path, &error);
        doc->undoStack()->setClean();
        return path;
    }

    // #4 Opened files go to the top of File > Open recent, and a gone file drops off.
    void openRecent()
    {
        recent::clear();
        QTemporaryDir dir;
        const QString a = savedTemplate(dir, StarterTemplate::Ranch, QStringLiteral("Ranch.hewn"));
        const QString b = savedTemplate(dir, StarterTemplate::Garage, QStringLiteral("Garage.hewn"));
        QVERIFY(w->openFile(a));
        QVERIFY(w->openFile(b));
        QCOMPARE(recent::projects(), (QStringList{QFileInfo(b).absoluteFilePath(), QFileInfo(a).absoluteFilePath()}));
        auto *menu = w->findChild<QMenu *>(QStringLiteral("recentMenu"));
        QVERIFY(menu);
        emit menu->aboutToShow();
        QStringList names;
        for (QAction *act : menu->actions())
            names << act->text();
        QVERIFY2(names.mid(0, 2) == (QStringList{QStringLiteral("Garage"), QStringLiteral("Ranch")}), qPrintable(names.join(", ")));
        // Picking one opens it.
        for (QAction *act : menu->actions())
            if (act->text() == QStringLiteral("Ranch"))
                act->trigger();
        QCOMPARE(QFileInfo(doc->filePath()).fileName(), QStringLiteral("Ranch.hewn"));
        QFile::remove(b);
        QCOMPARE(recent::projects(), QStringList{QFileInfo(a).absoluteFilePath()});
    }

    // #4 The New project window lists recent projects and opens one.
    void recentInNewProjectWindow()
    {
        recent::clear();
        QTemporaryDir dir;
        const QString a = savedTemplate(dir, StarterTemplate::Adu, QStringLiteral("Cottage.hewn"));
        QVERIFY(w->openFile(a));
        doc->newProject();
        withDialog(QStringLiteral("newProjectDialog"), [&] { w->newProject(); }, [](QDialog *d) {
            auto *list = d->findChild<QListWidget *>(QStringLiteral("recentProjects"));
            QVERIFY(list && list->count() == 1);
            static_cast<NewProjectDialog *>(d)->openRecent(0);
        });
        QCOMPARE(QFileInfo(doc->filePath()).fileName(), QStringLiteral("Cottage.hewn"));
    }

    // #18 Reopening a plan goes back to the floor and zoom it was left at; so does starting up.
    void reopenWhereYouLeftOff()
    {
        recent::clear();
        recent::setStartupAction(recent::StartupAction::ReopenLast);
        QTemporaryDir dir;
        const QString path = savedTemplate(dir, StarterTemplate::TwoStory, QStringLiteral("Two story.hewn"));
        QVERIFY(w->openFile(path));
        Project &p = doc->project();
        QVERIFY(p.levels().size() >= 2);
        p.setActiveLevel(p.levels()[1].id);
        doc->notifyChanged();
        view->resetTransform();
        view->scale(0.123, 0.123);
        w->saveViewState();
        doc->undoStack()->setClean();
        delete w;
        w = new MainWindow;
        w->resize(1600, 1000);
        w->show();
        QVERIFY(QTest::qWaitForWindowExposed(w));
        view = w->findChild<PlanView *>();
        doc = w->findChild<Document *>();
        scene = qobject_cast<PlanScene *>(view->scene());
        QVERIFY(w->startup());
        QCOMPARE(QFileInfo(doc->filePath()).fileName(), QStringLiteral("Two story.hewn"));
        QCOMPARE(doc->project().activeLevel(), doc->project().levels()[1].id);
        QVERIFY(std::abs(view->transform().m11() - 0.123) < 1e-6);
    }

    // #17 One Settings window with the start-up choice, plan display and snapping.
    void settingsWindow()
    {
        QAction *settings = action(QStringLiteral("Settings…").remove(QStringLiteral("…")));
        QVERIFY(settings);
        withDialog(QStringLiteral("settingsDialog"), [&] { settings->trigger(); }, [this](QDialog *d) {
            auto *tabs = d->findChild<QTabWidget *>();
            QVERIFY(tabs);
            QStringList names;
            for (int i = 0; i < tabs->count(); ++i)
                names << tabs->tabText(i);
            QCOMPARE(names, (QStringList{QStringLiteral("General"), QStringLiteral("Plan"), QStringLiteral("Snapping")}));
            // A box there flips the same switch as the menu.
            QCheckBox *dark = nullptr;
            for (QCheckBox *b : d->findChildren<QCheckBox *>())
                if (b->text().startsWith(QStringLiteral("Dark plan")))
                    dark = b;
            QVERIFY(dark);
            QAction *menuDark = action(QStringLiteral("Dark plan"));
            const bool was = menuDark->isChecked();
            dark->setChecked(!was);
            QCOMPARE(menuDark->isChecked(), !was);
            dark->setChecked(was);
        });
    }

    // #16 Every shortcut in one searchable list.
    void shortcutsList()
    {
        QAction *keys = action(QStringLiteral("Keyboard shortcuts"));
        QVERIFY(keys);
        withDialog(QStringLiteral("shortcutsDialog"), [&] { keys->trigger(); }, [](QDialog *d) {
            auto *tree = d->findChild<QTreeWidget *>(QStringLiteral("shortcutList"));
            QVERIFY(tree);
            auto rows = [tree] {
                QStringList out;
                for (int g = 0; g < tree->topLevelItemCount(); ++g)
                    for (int i = 0; i < tree->topLevelItem(g)->childCount(); ++i)
                        if (!tree->topLevelItem(g)->child(i)->isHidden())
                            out << tree->topLevelItem(g)->child(i)->text(0);
                return out;
            };
            QVERIFY(rows().contains(QStringLiteral("Select similar")));
            QVERIFY(rows().contains(QStringLiteral("Tape measure")));
            QVERIFY(rows().size() > 40);
            d->findChild<QLineEdit *>()->setText(QStringLiteral("similar"));
            QCOMPARE(rows(), QStringList{QStringLiteral("Select similar")});
        });
    }

    // #12 A locked layer shows but its things can't be picked or dragged.
    void lockLayers()
    {
        frame({-ft(5), -ft(5)}, {ft(70), ft(45)});
        view->setTool(Tool::Select);
        const Project &p = doc->project();
        const Id wall = exteriorWalls().front();
        w->setLayerLocked(p.wallLayer(), true);
        QVERIFY(p.isLayerLocked(p.wallLayer()));
        // Select all leaves the walls out; a drag on one does nothing but say why.
        action(QStringLiteral("Select all"))->trigger();
        for (Id id : scene->selectedIds())
            QVERIFY(!p.wall(id));
        scene->clearSelection();
        const Wall before = *p.wall(wall);
        Vec2 mid = (before.start + before.end) * 0.5;
        for (const Opening &o : p.openingsOnWall(wall))
            if (std::abs(o.offset - before.length() / 2) < o.width)
                mid = before.start + (before.end - before.start) * 0.15;
        QTest::mousePress(view->viewport(), Qt::LeftButton, {}, px(mid));
        QTest::mouseMove(view->viewport(), px(mid + Vec2{0, ft(3)}));
        QTest::mouseRelease(view->viewport(), Qt::LeftButton, {}, px(mid + Vec2{0, ft(3)}));
        QCOMPARE(p.wall(wall)->start.x, before.start.x);
        QCOMPARE(p.wall(wall)->start.y, before.start.y);
        QVERIFY2(view->clickExplanation().contains(QStringLiteral("locked")), qPrintable(view->clickExplanation()));
        w->setLayerLocked(p.wallLayer(), false);
        action(QStringLiteral("Select all"))->trigger();
        bool anyWall = false;
        for (Id id : scene->selectedIds())
            anyWall = anyWall || p.wall(id);
        QVERIFY(anyWall);
    }

    // #11 Page Up and Page Down change floors on the plan.
    void pageUpDownFloors()
    {
        doc->newProject(buildTemplate(StarterTemplate::TwoStory));
        QApplication::processEvents();
        const Project &p = doc->project();
        QVERIFY(p.levels().size() >= 2);
        doc->project().setActiveLevel(p.levels()[0].id);
        doc->notifyChanged();
        w->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(w));
        view->setFocus();
        QTest::keyClick(view->viewport(), Qt::Key_PageUp);
        QCOMPARE(p.activeLevel(), p.levels()[1].id);
        QTest::keyClick(view->viewport(), Qt::Key_PageUp);  // the top: stays, and says so
        QCOMPARE(p.activeLevel(), p.levels().back().id);
        QTest::keyClick(view->viewport(), Qt::Key_PageDown);
        QCOMPARE(p.activeLevel(), p.levels()[p.levels().size() - 2].id);
    }

    // #8 Deleting a floor asks nothing; a banner offers Undo.
    void bannerWithUndo()
    {
        doc->newProject(buildTemplate(StarterTemplate::TwoStory));
        QApplication::processEvents();
        const int floors = int(doc->project().levels().size());
        QAction *del = action(QStringLiteral("Delete this floor"));
        QVERIFY(del);
        del->trigger();
        QCOMPARE(int(doc->project().levels().size()), floors - 1);
        QVERIFY2(w->bannerText().startsWith(QStringLiteral("Deleted")), qPrintable(w->bannerText()));
        auto *undo = w->findChild<QPushButton *>(QStringLiteral("bannerUndo"));
        QVERIFY(undo && undo->isVisible());
        undo->click();
        QCOMPARE(int(doc->project().levels().size()), floors);
        QVERIFY(w->bannerText().isEmpty());
    }

    // #19 Hide this / show only this in 3D.
    void hideOrIsolateIn3d()
    {
        auto *v3 = w->findChild<View3D *>();
        QVERIFY(v3);
        QVERIFY(!v3->anySurfaceHidden());
        v3->hideSurface(Surface::Roof);
        QVERIFY(!v3->surfaceShown(Surface::Roof));
        QVERIFY(v3->surfaceShown(Surface::Siding));
        v3->showOnlySurface(Surface::Cabinet);
        QVERIFY(v3->surfaceShown(Surface::Cabinet));
        QVERIFY(!v3->surfaceShown(Surface::Siding));
        QVERIFY(!v3->surfaceShown(Surface::Roof));
        action(QStringLiteral("Show everything in 3D"))->trigger();
        QVERIFY(!v3->anySurfaceHidden());
        // Fascia goes with trim.
        v3->hideSurface(Surface::Fascia);
        QVERIFY(!v3->surfaceShown(Surface::Trim));
        v3->showAllSurfaces();
    }
};

QTEST_MAIN(TestEaseUi)
#include "test_ease_ui.moc"
