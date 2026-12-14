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
#include "units.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDialog>
#include <QLineEdit>
#include <QLabel>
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
    DialogGuard()
    {
        m_timer.setInterval(50);
        connect(&m_timer, &QTimer::timeout, this, [this] {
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
};

QTEST_MAIN(TestEaseUi)
#include "test_ease_ui.moc"
