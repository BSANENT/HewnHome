// UI tests: the real main window, driven the way a person drives it. Rooms
// and walls are drawn with the mouse, doors and windows clicked onto walls,
// floors switched, every view tab and plan mode opened, files saved and
// opened, everything undone and redone, and the plan set and Layout sheets
// exported to PDF. Needs a display (on Linux CI, xvfb-run); the 3D view is
// checked only where OpenGL is available.
#include "materials.h"
#include "contractordialogs.h"
#include "costs.h"
#include "takeoffdialogs.h"
#include "document.h"
#include "energy.h"
#include "jobfolder.h"
#include "drafting.h"
#include "layouttab.h"
#include "planset.h"
#include "layoutpaint.h"
#include "layout.h"
#include "layoutmerge.h"
#include "pdfnav.h"
#include "plansetlayout.h"
#include "sheettools.h"
#include "keyplan.h"
#include "elevation.h"
#include "pdflayers.h"
#include "sheetstyle.h"
#include "mainwindow.h"
#include "drawingtab.h"
#include "paintpanel.h"
#include "newprojectdialog.h"
#include "pdfexport.h"
#include "plandims.h"
#include "planscene.h"
#include "planview.h"
#include "polebarn.h"
#include "polebarnworkspace.h"
#include "serialization.h"
#include "layersets.h"
#include "snappanel.h"
#include "templates.h"
#include "units.h"
#include "validate.h"
#include "view3d.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QTreeWidget>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QRandomGenerator>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTabBar>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QUndoStack>
#include <QtTest>
#include <QToolBar>
#include <QWidgetAction>

#include <set>

using namespace hewn;

namespace {

double ft(double f) { return units::feet(f); }

QByteArray jsonBytes(const Project &p) { return QJsonDocument(toJson(p)).toJson(QJsonDocument::Compact); }

#define VERIFY_VALID(project)                                                                          \
    do {                                                                                               \
        const QStringList problems_ = validateProject(project);                                        \
        if (!problems_.isEmpty())                                                                      \
            QFAIL(qPrintable(QStringLiteral("plan is broken:\n  ") + problems_.join(QStringLiteral("\n  ")))); \
    } while (0)

// Where two JSON values differ, as paths like walls[3].start (at most `limit`).
void jsonDiff(const QJsonValue &a, const QJsonValue &b, const QString &path, QStringList &out, int limit = 8)
{
    if (out.size() >= limit || a == b)
        return;
    if (a.isObject() && b.isObject()) {
        const QJsonObject oa = a.toObject(), ob = b.toObject();
        QStringList keys = oa.keys() + ob.keys();
        keys.removeDuplicates();
        for (const QString &k : keys)
            jsonDiff(oa.value(k), ob.value(k), path + QLatin1Char('.') + k, out, limit);
    } else if (a.isArray() && b.isArray() && a.toArray().size() == b.toArray().size()) {
        const QJsonArray aa = a.toArray(), ab = b.toArray();
        for (int i = 0; i < aa.size(); ++i)
            jsonDiff(aa[i], ab[i], path + QStringLiteral("[%1]").arg(i), out, limit);
    } else {
        auto text = [](const QJsonValue &v) {
            const QByteArray t = v.isObject() ? QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact)
                                : v.isArray() ? QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact)
                                              : QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact);
            return QString::fromUtf8(t.left(160));
        };
        out << QStringLiteral("%1: %2 vs %3").arg(path, text(a), text(b));
    }
}

QString plain(QString text) { return text.remove(QLatin1Char('&')).remove(QStringLiteral("…")).trimmed(); }

// Dismisses any dialog that pops up (file pickers, questions, warnings) so a
// test never hangs, and remembers its title so the test can complain.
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
                    seen.last() += QStringLiteral(": ") + box->text();
                    // "Discard" or "No" where asked, so nothing is saved by accident.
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

class TestUi : public QObject {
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
    // The house's Plan set command (the pole barn has its own of the same name).
    QAction *planSetAction()
    {
        for (QAction *a : w->findChildren<QAction *>())
            if (a->shortcut() == QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P))
                return a;
        return nullptr;
    }
    QComboBox *combo(const QString &firstItemOrTip)
    {
        for (QComboBox *c : w->findChildren<QComboBox *>())
            if ((c->count() && c->itemText(0) == firstItemOrTip) || c->toolTip().startsWith(firstItemOrTip))
                return c;
        return nullptr;
    }

    // Frames a fixed area of the plan so model points map to known pixels.
    void frame(Vec2 lo, Vec2 hi)
    {
        QApplication::processEvents();
        view->resetTransform();
        const double sx = view->viewport()->width() / (hi.x - lo.x + ft(10));
        const double sy = view->viewport()->height() / (hi.y - lo.y + ft(10));
        const double s = std::min(sx, sy);
        view->scale(s, s);
        view->centerOn(toScene((lo + hi) * 0.5));
        QApplication::processEvents();
    }
    QPoint px(Vec2 p) const { return view->mapFromScene(toScene(p)); }
    void moveTo(Vec2 p) { QTest::mouseMove(view->viewport(), px(p)); }
    void click(Vec2 p)
    {
        moveTo(p);
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, px(p));
    }
    void key(Qt::Key k, Qt::KeyboardModifiers m = {}) { QTest::keyClick(view->viewport(), k, m); }

    void loadTemplate(StarterTemplate kind)
    {
        doc->newProject(buildTemplate(kind));
        QApplication::processEvents();
    }

    std::set<Id> idsInPlan() const
    {
        std::set<Id> ids;
        for (QGraphicsItem *item : scene->items())
            if (item->isVisible())
                if (const qulonglong id = item->data(kIdRole).toULongLong())
                    ids.insert(id);
        return ids;
    }

    void checkNoDialogs()
    {
        if (!guard->seen.isEmpty()) {
            const QString seen = guard->seen.join(QStringLiteral("; "));
            guard->seen.clear();
            QFAIL(qPrintable(QStringLiteral("unexpected dialog: ") + seen));
        }
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("HewnHomeTests"));
        QCoreApplication::setApplicationName(QStringLiteral("HewnHomeTests"));
        guard = new DialogGuard;
    }
    void cleanupTestCase() { delete guard; }

    void init()
    {
        w = new MainWindow;
        w->resize(1600, 1000);
        w->show();
        w->raise();
        w->activateWindow();
        // A fresh macOS runner can take a while to put the first window on screen.
        QVERIFY(QTest::qWaitForWindowExposed(w, 20000));
        view = w->findChild<PlanView *>();
        doc = w->findChild<Document *>();
        QVERIFY(view && doc);
        scene = qobject_cast<PlanScene *>(view->scene());
        QVERIFY(scene);
        QTest::qWait(50);  // the first layout and zoom happen on the event loop
        guard->seen.clear();
    }
    void cleanup()
    {
        if (doc)
            doc->undoStack()->setClean();  // no "save changes?" on close
        delete w;
        w = nullptr;
        checkNoDialogs();
    }

    // Every version on the options bar has an icon, and the Floor picker is on that bar at any tool.
    void optionsBarHasIcons()
    {
        auto *bar = w->findChild<QToolBar *>(QStringLiteral("optionsBar"));
        QVERIFY(bar);
        for (Tool t : {Tool::Wall, Tool::Room, Tool::Door, Tool::Window, Tool::Stairs, Tool::Deck, Tool::Dimension, Tool::RoofPlane, Tool::Beam}) {
            view->setTool(t);
            QApplication::processEvents();
            int buttons = 0;
            bool floorPicker = false;
            for (QAction *a : bar->actions()) {
                if (auto *wa = qobject_cast<QWidgetAction *>(a))
                    if (QWidget *box = bar->widgetForAction(wa))
                        floorPicker = floorPicker || box->findChild<QComboBox *>() != nullptr;
                if (a->isSeparator() || qobject_cast<QWidgetAction *>(a))
                    continue;
                ++buttons;
                QVERIFY2(!a->icon().isNull(), qPrintable(QStringLiteral("no icon for \"%1\" (tool %2)").arg(a->text()).arg(int(t))));
            }
            QVERIFY2(buttons >= 4, qPrintable(QStringLiteral("tool %1 has %2 buttons").arg(int(t)).arg(buttons)));
            QVERIFY(floorPicker);
        }
    }

    // The Beam tool: B, click two ends on the floor below the open upstairs; the beam
    // is sized, drawn, selectable with its Details, deleted and undone.
    void drawBeamWithMouse()
    {
        Project p;
        const Id first = p.levels().front().id;
        const Polygon box{{0, 0}, {ft(36), 0}, {ft(36), ft(26)}, {0, ft(26)}};
        for (Id level : {first, p.addLevelAbove()})
            for (size_t i = 0; i < box.size(); ++i) {
                Wall wl = p.makeWall(box[i], box[(i + 1) % box.size()]);
                wl.level = level;
                p.addWall(wl);
            }
        p.setActiveLevel(first);
        doc->newProject(p);
        QApplication::processEvents();
        frame({0, 0}, {ft(36), ft(26)});
        QAction *beam = action(QStringLiteral("Beam"));
        QVERIFY(beam);
        beam->trigger();
        QCOMPARE(view->tool(), Tool::Beam);
        click({0, ft(13)});
        click({ft(14), ft(13)});
        QApplication::processEvents();
        const Project &now = doc->project();
        QCOMPARE(now.floorBeams.size(), size_t(1));
        const FloorBeam b = now.floorBeams[0];
        QCOMPARE(b.level, first);
        QVERIFY(std::abs(b.b.x - ft(14)) < units::inches(6) && std::abs(b.b.y - ft(13)) < units::inches(6));
        QCOMPARE(b.posts.size(), size_t(1));  // the free end
        QCOMPARE(doc->undoStack()->count(), 1);
        QVERIFY(idsInPlan().count(b.id));
        // Selected with its Details: the size it was given from its load.
        QCOMPARE(scene->selectedIds(), std::vector<Id>{b.id});
        QApplication::processEvents();
        QComboBox *size = nullptr;
        for (QComboBox *c : w->findChildren<QComboBox *>())
            if (c->count() && c->itemText(0).startsWith(QStringLiteral("Sized from its load")))
                size = c;
        QVERIFY(size);
        // Escape the tool, click it with Select, delete it, and bring it back.
        key(Qt::Key_Escape);
        view->setTool(Tool::Select);
        scene->clearSelection();
        click({ft(7), ft(13)});
        QCOMPARE(scene->selectedIds(), std::vector<Id>{b.id});
        key(Qt::Key_Delete);
        QApplication::processEvents();
        QVERIFY(doc->project().floorBeams.empty());
        doc->undoStack()->undo();
        QCOMPARE(doc->project().floorBeams.size(), size_t(1));
        // The framing plan draws it too.
        loadTemplate(StarterTemplate::TwoStory);
        doc->project().setActiveLevel(doc->project().levels().front().id);
        scene->setMode(PlanMode::Framing);
        scene->rebuild(doc->project());
        QVERIFY(idsInPlan().count(doc->project().floorBeams.at(0).id));
        scene->setMode(PlanMode::Floor);
        scene->rebuild(doc->project());
    }

    // The typing box by the cursor: Length and Angle, Tab switches between them.
    void typingBoxTabSwitchesLengthAndAngle()
    {
        view->setWallType(0);
        view->setWallShape(PlanView::WallShape::Straight);
        view->setTool(Tool::Wall);
        frame({-ft(5), -ft(5)}, {ft(30), ft(30)});
        click({0, 0});
        moveTo({ft(10), ft(1)});
        QLabel *box = nullptr;
        for (QLabel *l : view->viewport()->findChildren<QLabel *>())
            if (l->isVisible() && l->text().contains(QStringLiteral("Angle")))
                box = l;
        QVERIFY2(box, "the length and angle box shows while drawing");
        QTest::keyClicks(view->viewport(), QStringLiteral("12'"));
        QTest::keyClick(view, Qt::Key_Tab);
        QTest::keyClicks(view->viewport(), QStringLiteral("90"));
        QVERIFY(box->text().contains(QStringLiteral("90°")));
        key(Qt::Key_Return);
        QApplication::processEvents();
        QCOMPARE(int(doc->project().walls().size()), 1);
        const Wall first = doc->project().walls().front();
        QVERIFY(distance(first.end, {0, ft(12)}) < 0.5);
        key(Qt::Key_Escape);
        // Only the angle typed: the length follows the mouse along it.
        click({ft(20), 0});
        QTest::keyClick(view, Qt::Key_Tab);
        QTest::keyClicks(view->viewport(), QStringLiteral("90"));
        moveTo({ft(21), ft(8)});
        key(Qt::Key_Return);
        key(Qt::Key_Escape);
        QApplication::processEvents();
        QCOMPARE(int(doc->project().walls().size()), 2);
        const Wall second = doc->project().walls().back();
        QVERIFY(distance(second.start, {ft(20), 0}) < 0.5);
        QVERIFY(std::abs(second.end.x - ft(20)) < 0.5);
        QVERIFY(std::abs(second.end.y - ft(8)) < units::inches(6.5));
        // Backspace in an empty angle goes back to the length.
        click({ft(25), 0});
        QTest::keyClick(view, Qt::Key_Tab);
        key(Qt::Key_Backspace);
        QTest::keyClicks(view->viewport(), QStringLiteral("5"));
        QVERIFY(!box->text().contains(QStringLiteral("<b>5°</b>")));
        key(Qt::Key_Escape);
        key(Qt::Key_Escape);
    }

    // Split wall: one click cuts a wall in two; Join walls puts them back.
    void splitAndJoinWalls()
    {
        frame({-ft(5), -ft(5)}, {ft(30), ft(15)});
        view->setWallType(0);
        view->setWallShape(PlanView::WallShape::Straight);
        view->setTool(Tool::Wall);
        click({0, 0});
        click({ft(20), 0});
        key(Qt::Key_Escape);
        QApplication::processEvents();
        QCOMPARE(int(doc->project().walls().size()), 1);
        view->setTool(Tool::SplitWall);
        click({ft(8), 0});
        QApplication::processEvents();
        QCOMPARE(int(doc->project().walls().size()), 2);
        std::vector<double> lengths;
        for (const Wall &w : doc->project().walls())
            lengths.push_back(w.length());
        std::sort(lengths.begin(), lengths.end());
        QVERIFY(std::abs(lengths[0] - ft(8)) < 0.5);
        QVERIFY(std::abs(lengths[1] - ft(12)) < 0.5);
        // Typed: 3' from the nearer end of the 12' piece.
        moveTo({ft(18), 0});
        QTest::keyClicks(view->viewport(), QStringLiteral("3'"));
        key(Qt::Key_Return);
        QApplication::processEvents();
        QCOMPARE(int(doc->project().walls().size()), 3);
        bool three = false;
        for (const Wall &w : doc->project().walls())
            three = three || (std::abs(w.length() - ft(3)) < 0.5 && std::abs(w.end.x - ft(20)) < 0.5);
        QVERIFY(three);
        doc->undoStack()->undo();
        QCOMPARE(int(doc->project().walls().size()), 2);
        // Join: select one piece; Join walls finds the other.
        view->setTool(Tool::Select);
        click({ft(4), 0});
        QApplication::processEvents();
        QAction *join = nullptr;
        for (QAction *a : w->findChildren<QAction *>())
            if (a->text() == QStringLiteral("Join walls") && !a->menu())
                join = a;
        QVERIFY(join);
        join->trigger();
        QApplication::processEvents();
        QCOMPARE(int(doc->project().walls().size()), 1);
        QVERIFY(std::abs(doc->project().walls().front().length() - ft(20)) < 0.5);
        VERIFY_VALID(doc->project());
    }

    // Guides from any corner: a point clicked in line with a wall end lines up exactly.
    void guidesLineUpWithCorners()
    {
        frame({-ft(5), -ft(5)}, {ft(30), ft(15)});
        Project &p = doc->project();
        p.addWall(p.makeWall({0, 0}, {ft(20) + units::inches(1), 0}));
        doc->notifyChanged();
        QApplication::processEvents();
        view->setWallType(0);
        view->setWallShape(PlanView::WallShape::Straight);
        view->setTool(Tool::Wall);
        click({ft(20) + units::inches(2), ft(10)});
        click({ft(5), ft(10)});
        key(Qt::Key_Escape);
        QApplication::processEvents();
        QCOMPARE(int(doc->project().walls().size()), 2);
        const Wall drawn = doc->project().walls().back();
        QVERIFY2(std::abs(drawn.start.x - (ft(20) + units::inches(1))) < 0.5, qPrintable(QString::number(drawn.start.x)));
    }

    // Curved walls with the Wall tool: by two ends and a point on the curve, and
    // from a centre with a typed radius and turn; then a window clicked onto one.
    void drawCurvedWallsWithMouse()
    {
        view->setWallType(0);
        view->setWallShape(PlanView::WallShape::Arc);
        frame({0, -ft(5)}, {ft(60), ft(15)});
        click({0, 0});
        click({ft(20), 0});
        click({ft(10), ft(5)});
        key(Qt::Key_Escape);
        QApplication::processEvents();
        auto curves = curvesOn(doc->project(), doc->project().activeLevel());
        QCOMPARE(int(curves.size()), 1);
        const Id first = curves.front();
        auto arc = curveArc(doc->project(), first);
        QVERIFY(arc);
        // Two ends 20' apart, bowed 5': a 12' 6" radius.
        QVERIFY2(std::abs(arc->radius - ft(12.5)) < units::inches(2), qPrintable(QString::number(arc->radius / ft(1))));
        QCOMPARE(doc->undoStack()->count(), 1);

        // From a centre: the radius typed, then the turn typed.
        view->setWallShape(PlanView::WallShape::ArcFromCentre);
        click({ft(45), 0});
        moveTo({ft(55), 0});
        QTest::keyClicks(view->viewport(), QStringLiteral("8'"));
        key(Qt::Key_Return);
        moveTo({ft(45), ft(8)});
        QTest::keyClicks(view->viewport(), QStringLiteral("90"));
        key(Qt::Key_Return);
        QApplication::processEvents();
        curves = curvesOn(doc->project(), doc->project().activeLevel());
        QCOMPARE(int(curves.size()), 2);
        const Id second = curves[0] == first ? curves[1] : curves[0];
        arc = curveArc(doc->project(), second);
        QVERIFY(distance(arc->centre, {ft(45), 0}) < 1);
        QVERIFY(std::abs(arc->radius - ft(8)) < 1);
        QVERIFY(std::abs(std::abs(arc->sweep) - M_PI / 2) < 1e-6);

        // A window on the first curve gets a flat section of its own.
        view->setWindowStyle(WindowStyle::Casement);
        const Vec2 mid = curveArc(doc->project(), first)->mid();
        click(mid);
        QApplication::processEvents();
        const Project &p = doc->project();
        QCOMPARE(int(p.openings().size()), 1);
        const Wall *host = p.wall(p.openings().front().wallId);
        QVERIFY(host && host->curve == first);
        QVERIFY(host->length() >= p.openings().front().width);
        VERIFY_VALID(p);
        // Every flat section of a curve is one wall to select, copy or delete.
        view->setTool(Tool::Select);
        doc->undoStack()->undo();
        QCOMPARE(int(doc->project().openings().size()), 0);
        doc->undoStack()->redo();
        QCOMPARE(int(doc->project().openings().size()), 1);
        VERIFY_VALID(doc->project());
    }

    // Two clicks with the Room tool: a room with its four walls, one undo step.
    void drawRoomWithMouse()
    {
        view->setTool(Tool::Room);
        frame({0, 0}, {ft(30), ft(20)});
        click({0, 0});
        click({ft(20), ft(14)});
        QApplication::processEvents();
        const Project &p = doc->project();
        QCOMPARE(int(p.rooms().size()), 1);
        QCOMPARE(int(p.walls().size()), 4);
        // The corners clicked are the outside of the walls' studs (framing
        // dimensions); the room runs along the walls' centre lines.
        const double t = units::inches(5.5);
        const double expect = (ft(20) - t) * (ft(14) - t);
        QVERIFY2(std::abs(p.rooms().front().area() - expect) < ft(1) * ft(1),
                 qPrintable(QStringLiteral("room is %1 sq ft, expected %2").arg(p.rooms().front().area() / ft(1) / ft(1)).arg(expect / ft(1) / ft(1))));
        VERIFY_VALID(p);
        QVERIFY(idsInPlan().count(p.rooms().front().id));
        QCOMPARE(doc->undoStack()->count(), 1);

        doc->undoStack()->undo();
        QCOMPARE(int(doc->project().rooms().size()), 0);
        QCOMPARE(int(doc->project().walls().size()), 0);
        doc->undoStack()->redo();
        QCOMPARE(int(doc->project().rooms().size()), 1);
        QCOMPARE(int(doc->project().walls().size()), 4);
    }

    // The Room divider wall type: drawn across an open room it splits it in two,
    // shows dashed on the plan, and is selectable and deletable like a wall, but
    // nothing is built for it.
    void drawRoomDivider()
    {
        view->setTool(Tool::Room);
        frame({0, 0}, {ft(30), ft(20)});
        click({0, 0});
        click({ft(30), ft(14)});
        QApplication::processEvents();
        const Project &p = doc->project();
        QCOMPARE(int(p.rooms().size()), 1);
        QCOMPARE(int(p.walls().size()), 4);
        const auto materials = materialsList(p);

        int divider = -1;
        for (int i = 0; i < int(PlanView::wallTypes().size()); ++i)
            if (PlanView::wallTypes()[size_t(i)].divider)
                divider = i;
        QVERIFY(divider >= 0);
        view->setWallType(divider);
        QCOMPARE(view->tool(), Tool::Wall);
        click({ft(12), 0});
        click({ft(12), ft(14)});
        key(Qt::Key_Escape);
        QApplication::processEvents();
        QCOMPARE(int(p.walls().size()), 4);
        QCOMPARE(int(p.allWalls().size()), 5);
        QCOMPARE(int(p.rooms().size()), 2);
        // Nothing built changes: no framing, drywall, paint or baseboard along it. Only
        // what goes by room (each room's flooring, a register each) can differ.
        for (const MaterialLine &m : materialsList(p)) {
            if (m.category == QLatin1String("Flooring") || m.category == QLatin1String("Heating and cooling"))
                continue;
            const bool same = std::any_of(materials.begin(), materials.end(),
                                          [&](const MaterialLine &b) { return b.item == m.item && b.quantity == m.quantity; });
            QVERIFY2(same, qPrintable(QStringLiteral("materials changed: %1 %2").arg(m.item).arg(m.quantity)));
        }
        Id id = 0;
        for (const Wall &w : p.allWalls())
            if (w.divider)
                id = w.id;
        QVERIFY(id);
        QVERIFY2(idsInPlan().count(id), "the divider is missing from the plan");
        VERIFY_VALID(p);

        // Hiding its layer takes it off the plan.
        Project &mp = doc->project();
        mp.setLayerVisible(mp.dividerLayer(), false);
        doc->notifyChanged();
        QApplication::processEvents();
        QVERIFY(!idsInPlan().count(id));
        mp.setLayerVisible(mp.dividerLayer(), true);
        doc->notifyChanged();
        QApplication::processEvents();

        // Click it to select it, delete it, and undo brings it back.
        view->setTool(Tool::Select);
        click({ft(12), ft(7)});
        QApplication::processEvents();
        QCOMPARE(scene->selectedIds(), std::vector<Id>{id});
        key(Qt::Key_Delete);
        QApplication::processEvents();
        QVERIFY(!p.wall(id));
        doc->undoStack()->undo();
        QApplication::processEvents();
        QVERIFY(p.wall(id) && p.wall(id)->divider);
    }

    // Walls click to click around a box, then a door and a window clicked onto them.
    void drawWallsDoorsAndWindows()
    {
        frame({0, 0}, {ft(30), ft(20)});
        view->setTool(Tool::Wall);
        click({0, 0});
        click({ft(30), 0});
        click({ft(30), ft(20)});
        click({0, ft(20)});
        click({0, 0});
        key(Qt::Key_Escape);
        QApplication::processEvents();
        QCOMPARE(int(doc->project().walls().size()), 4);
        VERIFY_VALID(doc->project());

        view->setTool(Tool::Door);
        click({ft(15), 0});
        view->setTool(Tool::Window);
        click({ft(15), ft(20)});
        click({ft(30), ft(10)});
        QApplication::processEvents();
        const Project &p = doc->project();
        int doors = 0, windows = 0;
        for (const Opening &o : p.openings())
            (o.kind == OpeningKind::Door ? doors : windows)++;
        QCOMPARE(doors, 1);
        QCOMPARE(windows, 2);
        VERIFY_VALID(p);
        for (const Opening &o : p.openings())
            QVERIFY2(idsInPlan().count(o.id), "a door or window is missing from the plan");

        // Deleting a wall takes its door with it, and undo brings both back.
        const Id doorWall = std::find_if(p.openings().begin(), p.openings().end(), [](const Opening &o) { return o.kind == OpeningKind::Door; })->wallId;
        view->setTool(Tool::Select);
        const Wall *dw = p.wall(doorWall);
        const Vec2 onWall = dw->start + (dw->end - dw->start) * 0.2;
        click(onWall);
        QVERIFY(!scene->selectedIds().empty());
        action(QStringLiteral("Delete"))->trigger();
        QCOMPARE(int(doc->project().walls().size()), 3);
        QCOMPARE(int(doc->project().openings().size()), 2);
        VERIFY_VALID(doc->project());
        doc->undoStack()->undo();
        QCOMPARE(int(doc->project().walls().size()), 4);
        QCOMPARE(int(doc->project().openings().size()), 3);
        VERIFY_VALID(doc->project());
    }

    // Click one wall, shift-click another, drag them both; then centre them in the space.
    void dragTwoWallsTogether()
    {
        Project p;
        const Polygon box{{0, 0}, {ft(30), 0}, {ft(30), ft(12)}, {0, ft(12)}};
        for (size_t i = 0; i < 4; ++i)
            p.addWall(p.makeWall(box[i], box[(i + 1) % 4]));
        const Wall a = p.makeWall({ft(10), 0}, {ft(10), ft(12)}, WallKind::Interior);
        const Wall b = p.makeWall({ft(13), 0}, {ft(13), ft(12)}, WallKind::Interior);
        p.addWall(a);
        p.addWall(b);
        doc->newProject(p);
        QApplication::processEvents();
        frame({0, 0}, {ft(30), ft(12)});
        view->setTool(Tool::Select);
        click({ft(10), ft(6)});
        moveTo({ft(13), ft(6)});
        QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::ShiftModifier, px({ft(13), ft(6)}));
        QApplication::processEvents();
        QCOMPARE(int(scene->selectedIds().size()), 2);

        const Vec2 from{ft(10), ft(6)}, to{ft(12), ft(6)};
        moveTo(from);
        QTest::mousePress(view->viewport(), Qt::LeftButton, {}, px(from));
        for (int k = 1; k <= 4; ++k) {
            const Vec2 at = from + (to - from) * (k / 4.0);
            QMouseEvent move(QEvent::MouseMove, px(at), view->viewport()->mapToGlobal(px(at)), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(view->viewport(), &move);
            QApplication::processEvents();
        }
        QTest::mouseRelease(view->viewport(), Qt::LeftButton, {}, px(to));
        QApplication::processEvents();
        const double movedA = doc->project().wall(a.id)->start.x - ft(10), movedB = doc->project().wall(b.id)->start.x - ft(13);
        QVERIFY2(movedA > ft(1) && std::abs(movedA - movedB) < 0.01, "both walls should move the same");
        QCOMPARE(doc->undoStack()->count(), 1);
        VERIFY_VALID(doc->project());

        action(QStringLiteral("Center between walls"))->trigger();
        QApplication::processEvents();
        const double mid = (doc->project().wall(a.id)->start.x + doc->project().wall(b.id)->start.x) / 2;
        QVERIFY(std::abs(mid - ft(15)) < 0.01);
        VERIFY_VALID(doc->project());
    }

    // Match properties: click a window to copy, click another to match it; one undo step each.
    void matchPropertiesEyedropper()
    {
        Project p;
        const Wall wl = p.makeWall({0, 0}, {ft(30), 0});
        p.addWall(wl);
        Opening a = p.makeOpening(wl.id, OpeningKind::Window, ft(5));
        a.windowStyle = WindowStyle::Casement;
        a.width = units::inches(30);
        p.addOpening(a);
        const Opening b = p.makeOpening(wl.id, OpeningKind::Window, ft(20));
        p.addOpening(b);
        doc->newProject(p);
        QApplication::processEvents();
        frame({0, ft(-5)}, {ft(30), ft(5)});
        action(QStringLiteral("Match properties"))->trigger();
        QCOMPARE(view->tool(), Tool::MatchProperties);
        click({ft(5), 0});
        click({ft(20), 0});
        QApplication::processEvents();
        QCOMPARE(doc->project().opening(b.id)->windowStyle, WindowStyle::Casement);
        QCOMPARE(doc->project().opening(b.id)->width, units::inches(30));
        QCOMPARE(doc->undoStack()->count(), 1);
        key(Qt::Key_Escape);
        VERIFY_VALID(doc->project());
    }

    // A selected door shows its distances to the wall faces and a bar of quick
    // tools beside it: type a distance to move the door, flip it with one click.
    // The Colours panel: picking a swatch turns the paint tool on, and a click on
    // the siding in an elevation tab paints it; undo puts the old colour back. A
    // typed colour code works the same way.
    void paintFromColoursPanelOnElevation()
    {
        loadTemplate(StarterTemplate::Ranch);
        auto *panel = w->findChild<PaintPanel *>();
        QVERIFY(panel);
        QAbstractButton *navy = nullptr;
        for (QAbstractButton *b : panel->findChildren<QAbstractButton *>())
            if (b->property("colourName").toString() == QLatin1String("Deep navy"))
                navy = b;
        QVERIFY(navy);
        const unsigned rgb = navy->property("rgb").toUInt();
        const unsigned before = doc->project().exterior.sidingColor;
        QVERIFY(before != rgb);

        // Open the front elevation, then pick the colour.
        QToolButton *plus = nullptr;
        for (QToolButton *b : w->findChildren<QToolButton *>())
            if (b->text() == QLatin1String("+") && b->menu())
                plus = b;
        QVERIFY(plus);
        QAction *front = nullptr;
        for (QAction *a : plus->menu()->actions())
            if (a->text().contains(QLatin1String("Front elevation")))
                front = a;
        QVERIFY(front);
        front->trigger();
        navy->click();
        QApplication::processEvents();
        QVERIFY(panel->isVisible());
        QCOMPARE(panel->colour().value_or(0), rgb);
        QAction *paint = nullptr;
        for (QAction *a : w->findChildren<QAction *>())
            if (a->shortcut() == QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_P))
                paint = a;
        QVERIFY(paint && paint->isChecked());

        DrawingTab *tab = nullptr;
        for (DrawingTab *t : w->findChildren<DrawingTab *>())
            if (t->isVisible())
                tab = t;
        QVERIFY(tab);
        QTest::qWait(400);  // the drawing renders a moment after it shows

        // Click across the drawing until a click lands on the siding.
        // The drawing stands on the ground near the bottom, walls under the roof: work up from there.
        std::vector<QPoint> spots;
        for (int y = tab->height() - 50; y > tab->height() / 4; y -= 8)
            for (int x = tab->width() / 3; x < tab->width() * 2 / 3; x += 40)
                spots.push_back(QPoint(x, y));
        bool painted = false;
        for (const QPoint &spot : spots) {
            QTest::mouseClick(tab, Qt::LeftButton, {}, spot);
            QApplication::processEvents();
            painted = doc->project().exterior.sidingColor == rgb;
            if (painted)
                break;
            if (doc->undoStack()->canUndo() && doc->undoStack()->undoText().startsWith(QLatin1String("Colour of"))) {
                doc->undoStack()->undo();  // landed on another part
                QTest::qWait(200);
            }
        }
        QVERIFY2(painted, "no click on the front elevation painted the siding");
        QVERIFY(doc->undoStack()->undoText().contains(QLatin1String("siding")));
        doc->undoStack()->undo();
        QCOMPARE(doc->project().exterior.sidingColor, before);

        // A typed code picks a colour too, and shows its name.
        auto *hex = panel->findChild<QLineEdit *>(QStringLiteral("paintHex"));
        QVERIFY(hex);
        hex->setText(QStringLiteral("#123456"));
        emit hex->returnPressed();
        QCOMPARE(panel->colour().value_or(0), 0x123456u);
        QCOMPARE(PaintPanel::colourName(rgb), QStringLiteral("Deep navy"));

        // The panel's Paint button turns painting off.
        auto *toggle = panel->findChild<QToolButton *>(QStringLiteral("paintToggle"));
        QVERIFY(toggle && toggle->isChecked());
        toggle->click();
        QVERIFY(!paint->isChecked());
    }

    void doorMovesByTypedDimensionAndQuickTools()
    {
        frame({0, 0}, {ft(30), ft(20)});
        view->setTool(Tool::Wall);
        for (Vec2 p : {Vec2{0, 0}, Vec2{ft(30), 0}, Vec2{ft(30), ft(20)}, Vec2{0, ft(20)}, Vec2{0, 0}})
            click(p);
        key(Qt::Key_Escape);
        view->setTool(Tool::Door);
        click({ft(10), 0});
        QApplication::processEvents();
        QCOMPARE(int(doc->project().openings().size()), 1);
        const Opening door = doc->project().openings().front();
        view->setTool(Tool::Select);
        const Wall *wall = doc->project().wall(door.wallId);
        const Vec2 at = wall->start + (wall->end - wall->start).normalized() * door.offset;
        // Press, let the event loop run as it does between a real press and release, then release:
        // the quick tools must show without a zoom or pan to repaint the plan.
        moveTo(at);
        QTest::mousePress(view->viewport(), Qt::LeftButton, {}, px(at));
        QTest::qWait(20);
        QTest::mouseRelease(view->viewport(), Qt::LeftButton, {}, px(at));
        QApplication::processEvents();
        QCOMPARE(scene->selectedIds(), std::vector<Id>{door.id});

        // Quick tools: flip the swing in or out.
        auto *swing = view->findChild<QToolButton *>(QStringLiteral("quickSwing"));
        QVERIFY(swing && swing->isVisible());
        const bool flipped = door.swingFlipped;
        swing->click();
        QApplication::processEvents();
        QApplication::processEvents();
        QCOMPARE(doc->project().opening(door.id)->swingFlipped, !flipped);
        QCOMPARE(scene->selectedIds(), std::vector<Id>{door.id});

        // The temporary dimensions run to stud faces: click one, type, Return.
        QGraphicsItem *tag = nullptr;
        for (QGraphicsItem *item : scene->items())
            if (item->toolTip().contains(QStringLiteral("rough opening")) && !item->toolTip().contains(QStringLiteral("Automatic")))
                tag = item;
        QVERIFY(tag);
        const OpeningBounds before = openingBounds(doc->project(), *doc->project().opening(door.id));
        const bool isBefore = tag->toolTip().startsWith(QStringLiteral("Stud face to"));
        const double was = isBefore ? before.roStart - before.before : before.after - before.roEnd;
        const QPoint tagAt = view->mapFromScene(tag->scenePos());
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, tagAt);
        QApplication::processEvents();
        auto *edit = view->findChild<QLineEdit *>(QStringLiteral("spanEdit"));
        QVERIFY(edit && edit->isVisible());
        edit->setText(units::formatLength(was + ft(1), doc->project().unitSystem));
        QTest::keyClick(edit, Qt::Key_Return);
        QApplication::processEvents();
        const OpeningBounds after = openingBounds(doc->project(), *doc->project().opening(door.id));
        const double now = isBefore ? after.roStart - after.before : after.after - after.roEnd;
        QVERIFY2(std::abs(now - (was + ft(1))) < 1.0, qPrintable(QStringLiteral("%1 mm, expected %2").arg(now).arg(was + ft(1))));
        VERIFY_VALID(doc->project());

        // Placing a door a little to one side of the north wall swings it into that side.
        view->setTool(Tool::Door);
        const double northY = doc->project().wall(door.wallId)->start.y < ft(10) ? ft(20) : 0;  // the wall across from the first door
        const Wall *north = nullptr;
        for (const Wall &x : doc->project().walls())
            if (std::abs(x.start.y - x.end.y) < 1 && std::abs(x.start.y - northY) < units::inches(6))
                north = &x;
        QVERIFY(north);
        const double y = north->start.y;
        click({ft(8), y - units::inches(3)});
        click({ft(22), y + units::inches(3)});
        QApplication::processEvents();
        std::vector<bool> flips;
        for (const Opening &x : doc->project().openings())
            if (x.wallId == north->id)
                flips.push_back(x.swingFlipped);
        QCOMPARE(int(flips.size()), 2);
        QVERIFY2(flips[0] != flips[1], "doors placed on either side of the wall swing the same way");
        view->setTool(Tool::Select);
    }

    // Door and window sizes: a list of standard sizes in the quick tools, a typed
    // size like 3050, and dragging a jamb to make it wider.
    void doorAndWindowSizes()
    {
        frame({0, 0}, {ft(30), ft(20)});
        view->setTool(Tool::Wall);
        for (Vec2 p : {Vec2{0, 0}, Vec2{ft(30), 0}, Vec2{ft(30), ft(20)}, Vec2{0, ft(20)}, Vec2{0, 0}})
            click(p);
        key(Qt::Key_Escape);
        view->setTool(Tool::Window);
        click({ft(15), 0});
        QApplication::processEvents();
        QCOMPARE(int(doc->project().openings().size()), 1);
        const Id id = doc->project().openings().front().id;
        view->setTool(Tool::Select);
        click({ft(15), 0});
        QApplication::processEvents();
        QApplication::processEvents();
        QCOMPARE(scene->selectedIds(), std::vector<Id>{id});

        // Pick 3050 from the list: 3' 0" x 5' 0", same centre and head height.
        const Opening before = *doc->project().opening(id);
        auto *size = view->findChild<QComboBox *>(QStringLiteral("quickSize"));
        QVERIFY(size && size->isVisible());
        const int at = size->findText(QStringLiteral("3050"), Qt::MatchStartsWith);
        QVERIFY(at >= 0);
        size->setCurrentIndex(at);
        emit size->activated(at);
        QApplication::processEvents();
        QApplication::processEvents();
        Opening now = *doc->project().opening(id);
        QCOMPARE(now.width, units::inches(36));
        QCOMPARE(now.height, units::inches(60));
        QCOMPARE(now.offset, before.offset);
        QVERIFY(std::abs(now.sill + now.height - (before.sill + before.height)) < 0.5);

        // Type 4040 and press Return.
        size = view->findChild<QComboBox *>(QStringLiteral("quickSize"));
        QVERIFY(size);
        size->setEditText(QStringLiteral("4040"));
        QTest::keyClick(size->lineEdit(), Qt::Key_Return);
        QApplication::processEvents();
        QApplication::processEvents();
        now = *doc->project().opening(id);
        QCOMPARE(now.width, units::inches(48));
        QCOMPARE(now.height, units::inches(48));

        // Drag the right jamb 1' out: the left jamb stays put.
        const Wall *wall = doc->project().wall(now.wallId);
        const Vec2 dir = (wall->end - wall->start).normalized();
        const Vec2 jamb = wall->start + dir * (now.offset + now.width / 2 - 20);
        const double left = now.offset - now.width / 2;
        moveTo(jamb);
        QTest::mousePress(view->viewport(), Qt::LeftButton, {}, px(jamb));
        const Vec2 to = jamb + dir * ft(1);
        for (int k = 1; k <= 4; ++k) {
            const Vec2 at = jamb + dir * (ft(1) * k / 4.0);
            QMouseEvent move(QEvent::MouseMove, px(at), view->viewport()->mapToGlobal(px(at)), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(view->viewport(), &move);
        }
        QTest::mouseRelease(view->viewport(), Qt::LeftButton, {}, px(to));
        QApplication::processEvents();
        now = *doc->project().opening(id);
        QVERIFY2(std::abs(now.width - units::inches(60)) < units::inches(1.5), qPrintable(units::formatLength(now.width)));
        QVERIFY(std::abs((now.offset - now.width / 2) - left) < 0.5);
        VERIFY_VALID(doc->project());
    }

    // Stairs drawn with two clicks on a two-storey plan: on the plan of their
    // floor after switching floors back and forth, and cut into the floor above.
    void stairsStayOnThePlan()
    {
        loadTemplate(StarterTemplate::TwoStory);
        QComboBox *floors = combo(QStringLiteral("The floor you are drawing on"));
        QVERIFY(floors);
        QVERIFY(floors->count() >= 2);
        const Project &p = doc->project();
        QVERIFY(!p.stairs().empty());
        const Id stairId = p.stairs().front().id, stairLevel = p.stairs().front().level;

        for (int round = 0; round < 2; ++round)
            for (int i = 0; i < floors->count(); ++i) {
                floors->setCurrentIndex(i);
                emit floors->activated(i);
                QApplication::processEvents();
                QCOMPARE(doc->project().activeLevel(), Id(floors->itemData(i).toULongLong()));
                QCOMPARE(doc->project().stairs().size(), size_t(1));
                if (doc->project().activeLevel() == stairLevel)
                    QVERIFY2(idsInPlan().count(stairId), qPrintable(QStringLiteral("the stairs vanished from %1").arg(floors->itemText(i))));
            }

        // A second stair drawn with the mouse on the first floor.
        const int first = floors->findData(QVariant::fromValue<qulonglong>(stairLevel));
        QVERIFY(first >= 0);
        floors->setCurrentIndex(first);
        emit floors->activated(first);
        frame({0, 0}, {ft(50), ft(40)});
        view->setTool(Tool::Stairs);
        const int before = int(doc->project().stairs().size());
        click({ft(4), ft(4)});
        QTest::qWait(400);  // not a double click
        click({ft(4), ft(16)});
        QApplication::processEvents();
        QCOMPARE(int(doc->project().stairs().size()), before + 1);
        VERIFY_VALID(doc->project());
        doc->undoStack()->undo();
        QCOMPARE(int(doc->project().stairs().size()), before);
    }

    void templates_data()
    {
        QTest::addColumn<int>("kind");
        for (const TemplateInfo &t : starterTemplates())
            QTest::newRow(qPrintable(t.name)) << int(t.kind);
    }

    // Every template: saved, opened again unchanged, every plan mode and
    // every view tab drawn, and the plan set exported to PDF.
    void templates()
    {
        QFETCH(int, kind);
        loadTemplate(StarterTemplate(kind));
        VERIFY_VALID(doc->project());
        const QByteArray original = jsonBytes(doc->project());

        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("plan.hewn"));
        QString error;
        QVERIFY2(doc->save(path, &error), qPrintable(error));
        QVERIFY(!doc->isModified());
        QVERIFY(w->openFile(path));
        QCOMPARE(jsonBytes(doc->project()), original);
        QVERIFY(!doc->isModified());

        // Every plan mode, on every floor.
        QComboBox *modes = combo(QStringLiteral("Floor plan"));
        QComboBox *floors = combo(QStringLiteral("The floor you are drawing on"));
        QVERIFY(modes && floors);
        for (int f = 0; f < floors->count(); ++f) {
            floors->setCurrentIndex(f);
            emit floors->activated(f);
            for (int m = 0; m < modes->count(); ++m) {
                modes->setCurrentIndex(m);
                emit modes->activated(m);
                QApplication::processEvents();
                QVERIFY2(!scene->items().isEmpty(), qPrintable(modes->itemText(m) + QStringLiteral(" is empty")));
                QVERIFY(!view->grab().isNull());
            }
        }
        modes->setCurrentIndex(0);
        emit modes->activated(0);

        // Every view tab, from the "+" menu.
        QToolButton *plus = nullptr;
        for (QToolButton *b : w->findChildren<QToolButton *>())
            if (b->text() == QLatin1String("+") && b->menu())
                plus = b;
        QVERIFY(plus);
        auto *tabs = w->findChild<QTabBar *>();
        QVERIFY(tabs);
        for (QAction *a : plus->menu()->actions()) {
            a->trigger();
            QApplication::processEvents();
            QVERIFY(!w->grab().isNull());
        }
        int views = 0;
        for (QAction *a : plus->menu()->actions())
            views += !a->isSeparator();
        QVERIFY(tabs->count() >= views);
        for (int i = 0; i < tabs->count(); ++i) {
            tabs->setCurrentIndex(i);
            QApplication::processEvents();
            QVERIFY(!w->grab().isNull());
        }

        // The plan set as a PDF.
        const QString pdf = dir.filePath(QStringLiteral("set.pdf"));
        QVERIFY2(exportPlanSet(scene, doc->project(), QStringLiteral("Test"), pdf, &error), qPrintable(error));
        QFile f(pdf);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        QVERIFY(bytes.startsWith("%PDF"));
        QVERIFY2(bytes.count("/Type /Page\n") + bytes.count("/Type /Page ") + bytes.count("/Type /Page>") >= 2, "the plan set has fewer than two sheets");
        VERIFY_VALID(doc->project());
        QCOMPARE(jsonBytes(doc->project()), original);  // exporting changes nothing
    }

    // Turning the plan into sheets: a clickable PDF (a bookmark a sheet, the
    // sheet index and section marks jump), printing part of the set under a
    // good name, laying out again keeping changes, favourite sheets, templates
    // and a client presentation kept beside the permit set.
    void planSetSheetTools()
    {
        loadTemplate(StarterTemplate::TwoStory);
        doc->project().planSet.projectName = QStringLiteral("Smith Residence");
        doc->project().planSet.revision = QStringLiteral("2");
        QAction *planSet = planSetAction();
        QVERIFY(planSet);
        planSet->trigger();
        QApplication::processEvents();
        auto *tab = w->findChild<LayoutTab *>();
        QVERIFY(tab);
        const LayoutSettings &l = doc->project().layout;
        const int count = int(l.sheets.size());
        QVERIFY(count >= 6);
        QVERIFY(!l.autoBase.sheets.empty());

        // The PDF: every sheet bookmarked; the cover's index jumps to the sheets; section marks jump too.
        QTemporaryDir dir;
        const QString pdf = dir.filePath(QStringLiteral("set.pdf"));
        QString error;
        QVERIFY2(tab->exportPdf(pdf, &error), qPrintable(error));
        PdfNavigation nav;
        QVERIFY(readPdfNavigation(pdf, &nav));
        QCOMPARE(nav.pages, count);
        QCOMPARE(int(nav.bookmarks.size()), count);
        QCOMPARE(nav.bookmarks[1], QStringLiteral("%1  %2").arg(l.sheets[1].number, l.sheets[1].title));
        QVERIFY2(nav.jumps[0].size() >= 5, "the sheet index on the cover doesn't jump to its sheets");
        QVERIFY(std::find(nav.jumps[0].begin(), nav.jumps[0].end(), count - 1) != nav.jumps[0].end() ||
                l.sheets.back().number == l.sheets[size_t(count - 2)].number);
        int sectionJumps = 0;
        for (int i = 1; i < nav.pages; ++i)
            sectionJumps += int(nav.jumps[size_t(i)].size());
        QVERIFY2(sectionJumps > 0, "no section mark or callout on the plans jumps to its sheet");
        for (const auto &uris : nav.uris)
            QVERIFY(uris.empty());  // every sheet link became a jump

        // Part of the set, under a good name.
        QCOMPARE(tab->pdfFileName(), QStringLiteral("Smith Residence - Plan set - Rev 2.pdf"));
        QCOMPARE(tab->pdfFileName({1, 2}), QStringLiteral("Smith Residence - Plan set - Rev 2 - %1 to %2.pdf").arg(l.sheets[1].number, l.sheets[2].number));
        const QString part = dir.filePath(QStringLiteral("part.pdf"));
        QVERIFY2(tab->exportPdf(part, &error, {1, 2}), qPrintable(error));
        QVERIFY(readPdfNavigation(part, &nav));
        QCOMPARE(nav.pages, 2);
        QCOMPARE(nav.bookmarks[0], QStringLiteral("%1  %2").arg(l.sheets[1].number, l.sheets[1].title));

        // Laying out again keeps a moved view and a renamed sheet.
        tab->edit(QStringLiteral("Move view"), [](LayoutSettings &s) { s.sheets[1].views[0].x += 1.5; });
        tab->edit(QStringLiteral("Rename sheet"), [](LayoutSettings &s) { s.sheets[2].title = QStringLiteral("Upstairs"); });
        const double movedX = l.sheets[1].views[0].x;
        LayoutMergeReport r;
        const LayoutSettings merged = mergeLayout(l, planSetLayout(doc->project(), tab->jobTitle(), true), &r);
        QCOMPARE(merged.sheets[1].views[0].x, movedX);
        QCOMPARE(merged.sheets[2].title, QStringLiteral("Upstairs"));
        QCOMPARE(int(merged.sheets.size()), count);
        QCOMPARE(r.kept.size(), 2);
        QVERIFY(r.added.isEmpty() && r.removed.isEmpty());

        // A favourite sheet: saved, then added to the set after the sheet shown.
        tab->setCurrentSheet(0);
        tab->saveFavouriteSheet(QStringLiteral("My cover"));
        QVERIFY(LayoutTab::favouriteSheetNames().contains(QStringLiteral("My cover")));
        tab->addFavouriteSheet(QStringLiteral("My cover"));
        QCOMPARE(int(l.sheets.size()), count + 1);
        QCOMPARE(l.sheets[1].views.size(), l.sheets[0].views.size());
        QVERIFY(l.sheets[1].number != l.sheets[0].number);
        QVERIFY(LayoutTab::removeFavouriteSheet(QStringLiteral("My cover")));
        doc->undoStack()->undo();
        QCOMPARE(int(l.sheets.size()), count);

        // A template from the gallery: the views move into the new drawing area, one undo step.
        const int undo = doc->undoStack()->index();
        const LayoutTemplate right = builtInTemplates()[1].tmpl;
        tab->applyTemplate(right);
        QCOMPARE(l.tmpl.style, TitleBlockStyle::Right);
        const LayoutRect a = layoutDrawingArea(l);
        for (const LayoutView &v : l.sheets[2].views)  // (sheet 1's plan was moved past the edge above)
            QVERIFY(v.x + v.w <= a.x + a.w + 0.01);
        doc->undoStack()->undo();
        QCOMPARE(doc->undoStack()->index(), undo);

        // A client presentation beside the permit set: switch between them; undo takes it away.
        tab->startClientPresentation();
        QCOMPARE(l.name, clientPresentationName());
        QCOMPARE(int(doc->project().otherLayouts.size()), 1);
        QCOMPARE(int(doc->project().otherLayouts[0].sheets.size()), count);
        QCOMPARE(tab->setNames(), QStringList({clientPresentationName(), QStringLiteral("Permit set")}));
        bool roomSizes = false;
        for (const LayoutSheet &sh : l.sheets)
            for (const LayoutView &v : sh.views)
                roomSizes |= v.kind == LayoutViewKind::RoomSizes;
        QVERIFY(roomSizes);
        for (int i = 0; i < int(l.sheets.size()); ++i) {
            tab->setCurrentSheet(i);
            QApplication::processEvents();
            QVERIFY(!tab->grab().isNull());
        }
        QCOMPARE(tab->pdfFileName(), QStringLiteral("Smith Residence - Client presentation - Rev 2.pdf"));
        const QString clientPdf = dir.filePath(QStringLiteral("client.pdf"));
        QVERIFY2(tab->exportPdf(clientPdf, &error), qPrintable(error));
        tab->switchToSet(1);
        QCOMPARE(int(l.sheets.size()), count);
        QCOMPARE(l.name, QStringLiteral("Permit set"));
        // Both sets save with the plan.
        const QString path = dir.filePath(QStringLiteral("plan.hewn"));
        QVERIFY(doc->save(path, &error));
        QVERIFY(w->openFile(path));
        QCOMPARE(int(doc->project().otherLayouts.size()), 1);
        QCOMPARE(doc->project().otherLayouts[0].name, clientPresentationName());
        VERIFY_VALID(doc->project());
    }

    // The Layout tab fills a set of sheets and exports them to one PDF, one
    // page per sheet; undo takes the sheets away again.
    void layoutSheetsToPdf()
    {
        loadTemplate(StarterTemplate::TwoStory);
        QAction *layout = planSetAction();
        QVERIFY(layout);
        layout->trigger();
        QApplication::processEvents();
        auto *tab = w->findChild<LayoutTab *>();
        QVERIFY(tab);
        tab->startUsualSet(false);
        QApplication::processEvents();
        const int sheets = int(doc->project().layout.sheets.size());
        QVERIFY(sheets >= 3);
        for (int i = 0; i < sheets; ++i) {
            tab->setCurrentSheet(i);
            QApplication::processEvents();
            QVERIFY(!tab->grab().isNull());
        }
        QTemporaryDir dir;
        const QString pdf = dir.filePath(QStringLiteral("layout.pdf"));
        QString error;
        QVERIFY2(tab->exportPdf(pdf, &error), qPrintable(error));
        QFile f(pdf);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        QVERIFY(bytes.startsWith("%PDF"));
        QVERIFY2(bytes.size() > 20000, "the layout PDF is nearly empty");
        VERIFY_VALID(doc->project());

        // The sheets save with the plan.
        const QString path = dir.filePath(QStringLiteral("plan.hewn"));
        QVERIFY(doc->save(path, &error));
        QVERIFY(w->openFile(path));
        QCOMPARE(int(doc->project().layout.sheets.size()), sheets);
    }

    // Plan set opens the plan set as sheets in its own tab: every sheet the
    // plan set has, numbered as the plan set numbers them, with its title
    // block. Edits on a sheet are undo steps, and the PDF has a page per sheet
    // drawn by the same code as the screen.
    // Sheets drafted like a pro's: line weights and wall fills, dimension ends and text above
    // the line, room names clear of each other, scale bar and key plan, callouts, PDF layers.
    void professionalSheets()
    {
        Project p = buildTemplate(StarterTemplate::TwoStory);
        p.planSet.status = QStringLiteral("ISSUED FOR PERMIT");
        p.layout = planSetLayout(p, QStringLiteral("Test"), false);
        QVERIFY(p.layout.tmpl.drafterWeights && p.layout.tmpl.wallPoche && p.layout.tmpl.pdfLayers);
        // The plan on a sheet at 1/4" = 1'-0".
        PlanScene sheetScene;
        Project copy = p;
        copy.setActiveLevel(p.levels().front().id);
        SheetStyle style = sheetStyleFor(p.layout.tmpl);
        style.mark = 1;  // arrows
        const SheetStyleScope scope(style);
        SheetStyleScope::setPtPerMm(0.25 * 72 / units::kMmPerFoot);
        sheetScene.rebuild(copy);
        sheetScene.setPrintMode(true);
        int dark = 0, arrows = 0, above = 0;
        std::vector<std::pair<LabelItem *, QRectF>> rooms;
        for (QGraphicsItem *item : sheetScene.items()) {
            if (item->data(kWallFillRole).toString() == QLatin1String("ext")) {
                auto *poly = dynamic_cast<QGraphicsPolygonItem *>(item);
                QVERIFY(poly);
                dark += 1;
            }
            if (item->data(kKindRole).toString() == QLatin1String("dimmark"))
                ++arrows;
            if (auto *label = dynamic_cast<LabelItem *>(item)) {
                if (label->isDimension())
                    above += label->paperRect().bottom() < 0;
                if (item->data(kKindRole).toString() == QLatin1String("roomlabel")) {
                    const double k = sheetStyle().ptPerMm;
                    const QRectF r = label->paperRect();
                    rooms.push_back({label, QRectF(label->pos() + r.topLeft() / k, r.size() / k)});
                    // Room names print 1/8" high (9 points) or smaller where they had to shrink.
                    QVERIFY(label->shrink() <= 1.0);
                }
            }
        }
        QVERIFY(dark > 0);
        QVERIFY(arrows > 0);
        QVERIFY(above > 0);
        QVERIFY(rooms.size() >= 4);
        int overlaps = 0;
        for (size_t i = 0; i < rooms.size(); ++i)
            for (size_t j = i + 1; j < rooms.size(); ++j)
                overlaps += rooms[i].second.intersects(rooms[j].second);
        QCOMPARE(overlaps, 0);
        // The drafted look comes off again for the screen.
        sheetScene.setPrintMode(false);

        // The key plan covers the floor a plan sheet shows, and marks an elevation's sides.
        const auto sheetWith = [&](LayoutViewKind kind) {
            for (const LayoutSheet &sh : p.layout.sheets)
                for (const LayoutView &v : sh.views)
                    if (v.kind == kind)
                        return sh;
            return LayoutSheet{};
        };
        QVERIFY(!keyPlanFor(p, sheetWith(LayoutViewKind::Plan)).covered.empty());
        QCOMPARE(keyPlanFor(p, sheetWith(LayoutViewKind::Elevation)).marks.size(), size_t(4));
        // The elevations call out their materials, and the line of finishes is gone.
        const Elevation e = renderElevation(p, Facing::South, 0.02);
        QVERIFY(std::any_of(e.spots.begin(), e.spots.end(), [](const Elevation::Spot &s) { return s.surface == Surface::Siding; }));
        for (const LayoutView &v : sheetWith(LayoutViewKind::Elevation).views)
            QVERIFY(v.kind != LayoutViewKind::Notes);

        // Every sheet paints, and the PDF has layers a viewer can turn off, one page a sheet.
        PlanScene scene2;
        LayoutPaintContext ctx;
        ctx.project = &p;
        ctx.scene = &scene2;
        ctx.title = QStringLiteral("Test");
        QTemporaryDir dir;
        const QString pdf = dir.filePath(QStringLiteral("layers.pdf"));
        QString error;
        QVERIFY2(exportLayoutPdf(ctx, pdf, &error), qPrintable(error));
        QFile f(pdf);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        QVERIFY(bytes.contains("/OCProperties"));
        QCOMPARE(int(bytes.count("/Type /OCG\n")), kPdfLayerCount);
        QCOMPARE(int(bytes.count("/Type /Page\n")), int(p.layout.sheets.size()));
        QVERIFY(!QFile::exists(pdf + QStringLiteral(".layers.tmp")));
        // Without layers: a plain PDF.
        p.layout.tmpl.pdfLayers = false;
        const QString plain = dir.filePath(QStringLiteral("plain.pdf"));
        QVERIFY2(exportLayoutPdf(ctx, plain, &error), qPrintable(error));
        QFile g(plain);
        QVERIFY(g.open(QIODevice::ReadOnly));
        QVERIFY(!g.readAll().contains("/OCProperties"));
    }

    void planSetPreviewAndEdit()
    {
        loadTemplate(StarterTemplate::Ranch);
        doc->project().planSet.paper = PaperSize::ArchD;
        doc->project().planSet.projectName = QStringLiteral("Smith Residence");
        QAction *planSet = planSetAction();
        QVERIFY(planSet);
        planSet->trigger();
        QApplication::processEvents();
        auto *tab = w->findChild<LayoutTab *>();
        QVERIFY(tab);
        const LayoutSettings &l = doc->project().layout;
        QCOMPARE(l.tmpl.style, TitleBlockStyle::PlanSet);
        QCOMPARE(l.paper, QStringLiteral("archD"));
        // Every plan set sheet is there, in order, under its number.
        const auto numbered = numberedSheets(doc->project());
        QVERIFY(int(l.sheets.size()) >= int(numbered.size()));
        int at = 0;
        for (const NumberedSheet &n : numbered) {
            if (n.sheet.kind == SheetKind::Picture3D)
                continue;  // only when the 3D view can draw
            const QString first = n.number.section(QStringLiteral(" to "), 0, 0);
            while (at < int(l.sheets.size()) && l.sheets[size_t(at)].number != first)
                ++at;
            QVERIFY2(at < int(l.sheets.size()), qPrintable(first + QStringLiteral(" is missing")));
        }
        QCOMPARE(l.sheets.front().views.front().kind, LayoutViewKind::JobTitle);
        bool interiors = false, materials = false;
        for (const LayoutSheet &sh : l.sheets)
            for (const LayoutView &v : sh.views) {
                interiors |= v.kind == LayoutViewKind::Interior;
                materials |= v.kind == LayoutViewKind::Materials;
            }
        QVERIFY(interiors);
        QVERIFY(materials);
        const QString shots = qEnvironmentVariable("HEWN_SHEET_PNGS");
        for (int i = 0; i < int(l.sheets.size()); ++i) {
            tab->setCurrentSheet(i);
            QApplication::processEvents();
            QVERIFY(!tab->grab().isNull());
            if (!shots.isEmpty()) {
                const auto [W, H] = layoutSheetSize(l);
                QImage img(int(W * 50), int(H * 50), QImage::Format_RGB32);
                img.fill(Qt::white);
                QPainter painter(&img);
                paintLayoutSheet(painter, QPointF(), 50, tab->paintContext(), i);
                painter.end();
                img.save(QStringLiteral("%1/sheet%2.png").arg(shots).arg(i, 2, 10, QLatin1Char('0')));
                tab->canvas()->zoomToFit();
                QTest::qWait(250);
                tab->grab().save(QStringLiteral("%1/tab%2.png").arg(shots).arg(i, 2, 10, QLatin1Char('0')));
            }
        }

        // Move a view, reorder sheets, edit the title block words: each one undo step.
        const QByteArray before = jsonBytes(doc->project());
        const int undo = doc->undoStack()->index();
        tab->edit(QStringLiteral("Move view"), [](LayoutSettings &s) { s.sheets[1].views[0].x += 1; });
        tab->edit(QStringLiteral("Move sheet"), [](LayoutSettings &s) { std::swap(s.sheets[1], s.sheets[2]); });
        tab->editProject(QStringLiteral("Edit title block"), [](Project &p) { p.planSet.revision = QStringLiteral("Rev 2"); });
        QCOMPARE(doc->undoStack()->index(), undo + 3);
        QCOMPARE(doc->project().planSet.revision, QStringLiteral("Rev 2"));
        for (int i = 0; i < 3; ++i)
            doc->undoStack()->undo();
        QCOMPARE(jsonBytes(doc->project()), before);

        // The PDF: a page per sheet.
        QTemporaryDir dir;
        const QString pdf = dir.filePath(QStringLiteral("set.pdf"));
        QString error;
        QVERIFY2(tab->exportPdf(pdf, &error), qPrintable(error));
        if (!shots.isEmpty())
            QFile::copy(pdf, shots + QStringLiteral("/set.pdf"));
        QFile f(pdf);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        QVERIFY(bytes.startsWith("%PDF"));
        QCOMPARE(int(bytes.count("/Type /Page\n") + bytes.count("/Type /Page ") + bytes.count("/Type /Page>")), int(l.sheets.size()));
        VERIFY_VALID(doc->project());

        // Send to plan set: onto a new sheet at the end, filling it, or onto a sheet beside what is there.
        const int count = int(l.sheets.size());
        LayoutView front;
        front.kind = LayoutViewKind::Elevation;
        front.arg = QStringLiteral("S");
        tab->sendView(front, -1, QStringLiteral("Front elevation"));
        QCOMPARE(int(l.sheets.size()), count + 1);
        QCOMPARE(l.sheets.back().title, QStringLiteral("Front elevation"));
        QVERIFY(l.sheets.back().number.startsWith(QLatin1String("A-")));  // numbered after the last A sheet
        QCOMPARE(tab->currentSheet(), count);
        const size_t onCover = l.sheets[1].views.size();
        tab->sendView(front, 1, QString());
        QCOMPARE(l.sheets[1].views.size(), onCover + 1);
        // Where a drawing is: every sheet it is on, by number, whatever its scale or frame.
        {
            LayoutView back = front;
            back.arg = QStringLiteral("n");
            back.scale = 3;
            const auto found = layoutFindDrawing(doc->project(), front);
            QVERIFY(found.size() >= 2);
            QVERIFY(std::any_of(found.begin(), found.end(), [&](auto f) { return f.first == count; }));
            const QString where = layoutDrawingSheets(doc->project(), front);
            QVERIFY(where.contains(l.sheets[size_t(count)].number));
            QVERIFY(where.contains(l.sheets[1].number));
            QVERIFY(!layoutSameDrawing(doc->project(), front, back));
            back.arg = QStringLiteral("S");
            QVERIFY(layoutSameDrawing(doc->project(), front, back));
            LayoutView plan, firstFloor;
            plan.kind = firstFloor.kind = LayoutViewKind::Plan;
            firstFloor.level = doc->project().levels().front().id;
            QVERIFY(layoutSameDrawing(doc->project(), plan, firstFloor));  // floor 0 is the first floor
            LayoutView note1, note2;
            note1.kind = note2.kind = LayoutViewKind::Text;
            QVERIFY(!layoutSameDrawing(doc->project(), note1, note2));  // text is never "already there"
        }
        // The button by the view tabs says when the view on screen is in the set, and where.
        if (auto *button = w->findChild<QToolButton *>(QStringLiteral("sendToPlanSet"))) {
            auto *tabs = w->findChild<QTabBar *>();
            QVERIFY(tabs);
            for (int i = 0; i < tabs->count(); ++i)
                if (tabs->tabData(i).toString() == QLatin1String("plan"))
                    tabs->setCurrentIndex(i);
            QApplication::processEvents();
            LayoutView plan;
            plan.kind = LayoutViewKind::Plan;
            plan.level = doc->project().activeLevel();
            const QString where = layoutDrawingSheets(doc->project(), plan);
            if (where.isEmpty())
                QVERIFY(button->text().startsWith(QLatin1String("Send to plan set")));
            else
                QVERIFY2(button->text().contains(where), qPrintable(button->text()));
        } else {
            QFAIL("no Send to plan set button by the view tabs");
        }
        // Scales: typed in, read back as drafted; one scale for every view of a kind.
        DrawingScale sc;
        QVERIFY(parseDrawingScale(QStringLiteral("3/32\" = 1'-0\""), &sc));
        QCOMPARE(sc.label, QStringLiteral("3/32\" = 1'-0\""));
        QVERIFY(parseDrawingScale(QStringLiteral("1/4"), &sc));
        QCOMPARE(sc.label, QStringLiteral("1/4\" = 1'-0\""));
        QVERIFY(qAbs(sc.ptPerMm - 0.25 * 72 / 304.8) < 1e-9);
        QVERIFY(parseDrawingScale(QStringLiteral("1\" = 40'"), &sc));
        QCOMPARE(sc.label, QStringLiteral("1\" = 40'"));
        QVERIFY(parseDrawingScale(QStringLiteral("1:75"), &sc));
        QCOMPARE(sc.label, QStringLiteral("1:75"));
        QVERIFY(!parseDrawingScale(QStringLiteral("big"), &sc));
        tab->edit(QStringLiteral("Change view scale"), [](LayoutSettings &s) { s.sheets[1].views[0].customScale = QStringLiteral("3/32\" = 1'-0\""); });
        tab->useScaleForKind(1, 0);
        for (const LayoutSheet &sh : l.sheets)
            for (const LayoutView &v : sh.views)
                if (v.kind == l.sheets[1].views[0].kind)
                    QCOMPARE(v.customScale, QStringLiteral("3/32\" = 1'-0\""));
        tab->setCurrentSheet(1);
        QApplication::processEvents();
        QVERIFY(!tab->grab().isNull());
        tab->selectView(0);
        tab->stepScale(1);  // from 3/32" one standard scale larger: 1/8"
        QVERIFY(l.sheets[1].views[0].customScale.isEmpty());
        QCOMPARE(layoutScales(doc->project().unitSystem)[size_t(l.sheets[1].views[0].scale)].label, QStringLiteral("1/8\" = 1'-0\""));

        QAction *send = action(QStringLiteral("Send to plan set"));
        QVERIFY(send);

        // The sheets and their edits save with the plan.
        const QString path = dir.filePath(QStringLiteral("plan.hewn"));
        QVERIFY(doc->save(path, &error));
        const LayoutSettings saved = doc->project().layout;
        QVERIFY(w->openFile(path));
        QVERIFY(doc->project().layout == saved);
    }

    // A run of edits on a two-storey plan, each recorded; undoing all of them
    // goes back through exactly the same states, and redoing comes forward again.
    void undoRedoGoesThroughTheSameStates()
    {
        loadTemplate(StarterTemplate::TwoStory);
        std::vector<QByteArray> states{jsonBytes(doc->project())};
        auto step = [&](const char *what) {
            QApplication::processEvents();
            const QStringList problems = validateProject(doc->project());
            if (!problems.isEmpty())
                QFAIL(qPrintable(QStringLiteral("after %1: ").arg(QLatin1String(what)) + problems.join(QStringLiteral("; "))));
            const QByteArray now = jsonBytes(doc->project());
            QVERIFY2(now != states.back(), qPrintable(QStringLiteral("%1 changed nothing").arg(QLatin1String(what))));
            states.push_back(now);
        };

        // Draw a room to the side, add a door to it, then work on the whole plan.
        frame({ft(-30), ft(-10)}, {ft(60), ft(50)});
        view->setTool(Tool::Room);
        click({ft(-24), 0});
        click({ft(-6), ft(12)});
        step("drawing a room");
        view->setTool(Tool::Door);
        click({ft(-15), 0});
        step("placing a door");
        view->setTool(Tool::Select);
        action(QStringLiteral("Select all"))->trigger();
        action(QStringLiteral("Mirror left to right"))->trigger();
        step("mirroring");
        action(QStringLiteral("Rotate 90° clockwise"))->trigger();
        step("rotating");
        view->nudgeSelection({ft(1), 0});
        step("nudging");
        action(QStringLiteral("Duplicate"))->trigger();
        step("duplicating");
        action(QStringLiteral("Delete"))->trigger();
        step("deleting");

        QUndoStack *undo = doc->undoStack();
        const int steps = undo->index();
        QVERIFY(steps >= int(states.size()) - 1);
        // Some UI actions take more than one undo step; compare at each recorded state.
        auto settle = [&](auto move, size_t expect) {
            for (int guardSteps = 0; guardSteps < 20 && jsonBytes(doc->project()) != states[expect]; ++guardSteps)
                move();
            QVERIFY2(jsonBytes(doc->project()) == states[expect], qPrintable(QStringLiteral("undo/redo did not reach state %1").arg(expect)));
            VERIFY_VALID(doc->project());
        };
        for (size_t s = states.size() - 1; s-- > 0;) {
            undo->undo();
            settle([&] { undo->undo(); }, s);
        }
        QCOMPARE(undo->index(), 0);
        for (size_t s = 1; s < states.size(); ++s) {
            undo->redo();
            settle([&] { undo->redo(); }, s);
        }
        QCOMPARE(undo->index(), steps);
    }

    // Pole Barn mode: a window is a house plan or a pole barn, never both.
    // Starting a barn closes the house plan; place doors, undo, draw every
    // drawing, export the plan set; going back closes the barn.
    // The guided start: the dialog's three steps for a house and a barn, and the
    // window becoming what was picked.
    void guidedStart()
    {
        {
            NewProjectDialog dialog(w);
            dialog.show();  // not modal, so it can be driven here
            dialog.setType(ProjectType::House);
            QCOMPARE(dialog.step(), 0);
            const QString shots = qEnvironmentVariable("HEWN_SHOTS");
            if (!shots.isEmpty())
                dialog.grab().save(shots + QStringLiteral("/guided-step1.png"));
            dialog.next();
            dialog.setHouseStart(HouseStart::Blank);
            if (!shots.isEmpty())
                dialog.grab().save(shots + QStringLiteral("/guided-step2.png"));
            dialog.next();
            QCOMPARE(dialog.step(), 2);
            auto *width = dialog.findChild<LengthEdit *>(QStringLiteral("houseWidth"));
            auto *depth = dialog.findChild<LengthEdit *>(QStringLiteral("houseDepth"));
            auto *stories = dialog.findChild<QComboBox *>(QStringLiteral("stories"));
            auto *kind = dialog.findChild<QComboBox *>(QStringLiteral("foundationKind"));
            QVERIFY(width && depth && stories && kind);
            width->setText(QStringLiteral("44'"));  // typed, not yet committed
            depth->setValue(units::feet(30));
            stories->setCurrentIndex(1);
            kind->setCurrentIndex(kind->findData(int(FoundationKind::Crawlspace)));
            if (!qEnvironmentVariableIsEmpty("HEWN_SHOTS"))
                dialog.grab().save(qEnvironmentVariable("HEWN_SHOTS") + QStringLiteral("/guided-house.png"));
            const NewHouseOptions o = dialog.houseOptions();
            QCOMPARE(o.width, units::feet(44));
            QCOMPARE(o.depth, units::feet(30));
            QCOMPARE(o.stories, 2);
            QCOMPARE(o.foundation.kind, FoundationKind::Crawlspace);
            QCOMPARE(o.foundation.wallHeight, units::inches(48));
            QCOMPARE(o.foundation.stemHeight, units::inches(6));
            // A template brings its own size: the footprint boxes give way to its size.
            dialog.back();
            dialog.setHouseStart(HouseStart::Template, StarterTemplate::Ranch);
            dialog.next();
            if (!shots.isEmpty())
                dialog.grab().save(shots + QStringLiteral("/guided-template.png"));
            QVERIFY(!width->isVisibleTo(&dialog));
            QCOMPARE(dialog.houseOptions().starter, StarterTemplate::Ranch);
            dialog.reject();
            QVERIFY(w->startNewHouse(o));
        }
        QApplication::processEvents();
        QCOMPARE(int(doc->project().levels().size()), 2);
        QCOMPARE(int(doc->project().walls().size()), 8);
        QCOMPARE(doc->project().foundation.kind, FoundationKind::Crawlspace);
        QVERIFY(!doc->isModified());

        // A pole barn: the house plan closes and the barn takes the size picked.
        {
            NewProjectDialog dialog(w);
            dialog.show();
            dialog.setType(ProjectType::PoleBarn);
            dialog.next();
            dialog.setBarnStart(barn::BarnStart::EquipmentShed);
            dialog.next();
            dialog.findChild<LengthEdit *>(QStringLiteral("barnWidth"))->setValue(units::feet(36));
            dialog.findChild<LengthEdit *>(QStringLiteral("barnLength"))->setValue(units::feet(48));
            if (!qEnvironmentVariableIsEmpty("HEWN_SHOTS"))
                dialog.grab().save(qEnvironmentVariable("HEWN_SHOTS") + QStringLiteral("/guided-barn.png"));
            const barn::NewBarnOptions b = dialog.barnOptions();
            dialog.accept();
            QCOMPARE(dialog.result(), int(QDialog::Accepted));
            QVERIFY(w->startNewBarn(b));
        }
        QApplication::processEvents();
        QVERIFY(w->isPoleBarnMode());
        QVERIFY(doc->project().walls().empty());
        auto *ws = w->findChild<PoleBarnWorkspace *>();
        QCOMPARE(ws->barn().width, units::feet(36));
        QCOMPARE(ws->barn().length, units::feet(48));
        QCOMPARE(int(ws->barn().addOns.size()), 1);
        QVERIFY(!ws->isModified());
        if (!qEnvironmentVariableIsEmpty("HEWN_SHOTS"))
            w->grab().save(qEnvironmentVariable("HEWN_SHOTS") + QStringLiteral("/guided-barn-window.png"));
        // And back to a house from the barn.
        NewHouseOptions ranch;
        ranch.start = HouseStart::Template;
        QVERIFY(w->startNewHouse(ranch));
        QApplication::processEvents();
        QVERIFY(!w->isPoleBarnMode());
        QCOMPARE(doc->project().walls().size(), buildTemplate(StarterTemplate::Ranch).walls().size());
        QCOMPARE(doc->project().foundation.kind, FoundationKind::Crawlspace);
    }

    void poleBarn()
    {
        loadTemplate(StarterTemplate::Garage);
        QVERIFY(!doc->project().walls().empty());
        QVERIFY(w->switchProjectType(true));
        QApplication::processEvents();
        QVERIFY(w->isPoleBarnMode());
        QVERIFY(doc->project().walls().empty());  // the house plan was closed
        QVERIFY(!doc->isModified());
        auto *ws = w->findChild<PoleBarnWorkspace *>();
        QVERIFY(ws && ws->isVisible());
        const size_t openings = ws->barn().openings.size();
        ws->change(QStringLiteral("Add a door"), [](barn::PoleBarn &b) {
            barn::Opening o;
            o.kind = barn::OpeningKind::Overhead;
            o.wall = barn::Wall::Front;
            o.width = units::feet(10);
            o.height = units::feet(10);
            o.offset = units::feet(8);
            b.openings.push_back(o);
        });
        QCOMPARE(ws->barn().openings.size(), openings + 1);
        for (QTabBar *tabs : ws->findChildren<QTabBar *>())
            for (int i = 0; i < tabs->count(); ++i) {
                tabs->setCurrentIndex(i);
                QApplication::processEvents();
                QVERIFY(!ws->grab().isNull());
            }
        QTemporaryDir dir;
        QString error;
        QVERIFY2(PoleBarnWorkspace::exportPdf(ws->barn(), dir.filePath(QStringLiteral("barn.pdf")), &error), qPrintable(error));
        QVERIFY(QFileInfo(dir.filePath(QStringLiteral("barn.pdf"))).size() > 10000);

        // Back to a house: the unsaved barn asks first (the guard answers Discard), then is closed.
        QVERIFY(w->switchProjectType(false));
        QApplication::processEvents();
        // Matched on the question, not the title: a macOS message box has no window title.
        QVERIFY(guard->seen.join(QLatin1Char(' ')).contains(QStringLiteral("starting a house plan closes the pole barn")));
        guard->seen.clear();
        QVERIFY(!w->isPoleBarnMode());
        QVERIFY(view->isVisible());
        QVERIFY(!ws->isModified());
        QCOMPARE(ws->barn().openings.size(), openings);  // a fresh barn waits for next time
    }

    // Pole barn editing on the drawings: drag a wall to resize the building, a
    // post for the bay spacing, type into a temporary dimension, pick a door
    // size from the quick tools, draw an inside wall, and pick things in 3D.
    void poleBarnEditing()
    {
        w->setPoleBarnMode(true);
        QApplication::processEvents();
        auto *ws = w->findChild<PoleBarnWorkspace *>();
        QVERIFY(ws);
        ws->setBarn(barn::defaultBarn());
        BarnCanvas *c = ws->canvas();
        QTabBar *tabs = nullptr;
        for (QTabBar *t : ws->findChildren<QTabBar *>())
            tabs = t;
        tabs->setCurrentIndex(0);
        QApplication::processEvents();
        c->update();
        QApplication::processEvents();
        const double W = ws->barn().width;

        auto drag = [&](QPointF from, QPointF to) {
            QTest::mouseMove(c, from.toPoint());
            QTest::mousePress(c, Qt::LeftButton, {}, from.toPoint());
            QTest::mouseMove(c, (from + (to - from) * 0.3).toPoint());
            QTest::mouseMove(c, to.toPoint());
            QTest::mouseRelease(c, Qt::LeftButton, {}, to.toPoint());
            QApplication::processEvents();
        };
        // The back wall, away from its window, 4' out.
        drag(c->toWidget({ft(6), W - 30}), c->toWidget({ft(6), W + ft(4)}));
        QCOMPARE(ws->barn().width, W + ft(4));
        QCOMPARE(ws->selection().part, barnview::Part::Wall);
        QVERIFY(c->quickTools() && c->quickTools()->isVisible());
        QKeySequence undo(QKeySequence::Undo);
        for (QAction *a : ws->findChildren<QAction *>())
            if (a->shortcuts().contains(undo)) {
                a->trigger();
                break;
            }
        QCOMPARE(ws->barn().width, W);

        // A sidewall post: drag the first one from 8' to about 10' for 4 bays of 10'.
        c->update();
        QApplication::processEvents();
        const barn::BarnLayout l = barn::layout(ws->barn());
        int post = -1;
        for (int i = 0; i < int(l.posts.size()); ++i)
            if (l.posts[size_t(i)].wall == barn::Wall::Front && !l.posts[size_t(i)].corner && std::abs(l.posts[size_t(i)].center.x - ft(8)) < 10)
                post = i;
        QVERIFY(post >= 0);
        const QPointF pc{l.posts[size_t(post)].center.x, l.posts[size_t(post)].center.y};
        drag(c->toWidget(pc), c->toWidget(pc + QPointF(ft(2), 0)));
        QCOMPARE(ws->barn().baySpacing, ft(10));

        // Select the walk door, pick 3070 in the quick tools.
        int walk = -1;
        for (int i = 0; i < int(ws->barn().openings.size()); ++i)
            if (ws->barn().openings[size_t(i)].kind == barn::OpeningKind::WalkDoor)
                walk = i;
        QVERIFY(walk >= 0);
        ws->select(walk);
        QApplication::processEvents();
        auto *size = c->findChild<QComboBox *>(QStringLiteral("barnQuickSize"));
        QVERIFY(size);
        const int at = size->findText(QStringLiteral("3070"), Qt::MatchStartsWith);
        QVERIFY(at >= 0);
        emit size->activated(at);
        QApplication::processEvents();
        QApplication::processEvents();
        QCOMPARE(ws->barn().openings[size_t(walk)].height, units::inches(84));

        // Type into the temporary dimension for its width.
        c->update();
        QApplication::processEvents();
        // Corner to the door, the door's width, the door to the far corner.
        QCOMPARE(int(c->tempDims().size()), 3);
        const int widthDim = 1;
        QCOMPARE(c->tempDims()[1].value, units::inches(36));
        c->editDimension(widthDim);
        auto *edit = c->findChild<QLineEdit *>(QStringLiteral("barnDimEdit"));
        QVERIFY(edit);
        edit->setText(QStringLiteral("4'"));
        QTest::keyClick(edit, Qt::Key_Return);
        QApplication::processEvents();
        QCOMPARE(ws->barn().openings[size_t(walk)].width, ft(4));

        // Draw an inside wall with two clicks.
        ws->setTool(BarnTool::Partition);
        const size_t parts = ws->barn().partitions.size();
        for (QPointF p : {QPointF(ft(20), 0), QPointF(ft(20), ft(12))}) {
            const QPoint at2 = c->toWidget(p).toPoint();
            QTest::mouseMove(c, at2);
            QTest::mouseClick(c, Qt::LeftButton, {}, at2);
        }
        QTest::keyClick(c, Qt::Key_Escape);
        ws->setTool(BarnTool::Select);
        QCOMPARE(ws->barn().partitions.size(), parts + 1);
        const barn::Partition q = ws->barn().partitions.back();
        QVERIFY(std::abs(q.a.x - ft(20)) < 1 && std::abs(q.b.x - ft(20)) < 1);
        QVERIFY(std::abs(distance(q.a, q.b) - ft(12)) < 1);

        // Picking in 3D: the front wall by the walk door, and the roof.
        const barn::Opening door = ws->barn().openings[size_t(walk)];
        const Vec2 mid = barn::wallPoint(ws->barn(), door.wall, door.offset + door.width / 2);
        QCOMPARE(ws->pick3d({mid.x, mid.y - 20, units::inches(40)}, false).part, barnview::Part::Opening);
        QCOMPARE(ws->pick3d({ft(2), -20, ft(6)}, false).part, barnview::Part::Wall);
        QCOMPARE(ws->pick3d({ft(10), ft(10), ft(15)}, true).part, barnview::Part::Roof);

        // Elevations: drag the front eave up 2'.
        tabs->setCurrentIndex(1);
        QApplication::processEvents();
        c->update();
        QApplication::processEvents();
        const double eave = ws->barn().eaveHeight;
        const QPointF org = barnview::wallOrigin(barnview::Drawing::Elevations, ws->barn(), barn::Wall::Front);
        drag(c->toWidget(org + QPointF(ft(3), eave)), c->toWidget(org + QPointF(ft(3), eave + ft(2))));
        QCOMPARE(ws->barn().eaveHeight, eave + ft(2));
        tabs->setCurrentIndex(0);
        w->setPoleBarnMode(false);
    }

    // The 3D view draws the house, not a blank or washed-out picture, and
    // stays the same after many rebuilds. Skipped where there is no OpenGL.
    // Ortho lock from the keyboard: a wall clicked a little off level comes out level.
    // Shift+O is a window shortcut, so it only fires while this window is the
    // active one. On a Mac in use, macOS can refuse to bring the test window
    // forward (another app keeps focus); then the key is checked by its binding
    // and the action is triggered directly, so the rest still runs.
    void orthoLockDrawsSquare()
    {
        saveSnapOptions(SnapSettings{});
        frame({0, 0}, {ft(30), ft(20)});
        QVERIFY(!view->orthoOn());
        auto *ortho = w->findChild<QAction *>(QStringLiteral("orthoLock"));
        QVERIFY(ortho);
        QVERIFY(ortho->shortcuts().contains(QKeySequence(Qt::SHIFT | Qt::Key_O)));
        QCOMPARE(ortho->shortcutContext(), Qt::WindowShortcut);
        w->raise();
        w->activateWindow();
        const bool active = QTest::qWaitForWindowActive(w, 5000);
        if (!active)
            qWarning("The test window is not the active window (another app has focus), so Shift+O can't reach it; "
                     "triggering the Ortho action instead. Keep the test window in front to check the key itself.");
        auto shiftO = [&] {
            if (active)
                key(Qt::Key_O, Qt::ShiftModifier);
            else
                ortho->trigger();
            QApplication::processEvents();
        };
        shiftO();
        QVERIFY2(view->orthoOn(), "Shift+O did not turn ortho on");
        view->setTool(Tool::Wall);
        click({ft(2), ft(2)});
        click({ft(20), ft(4)});  // 2' high at the far end
        key(Qt::Key_Escape);
        QApplication::processEvents();
        QCOMPARE(int(doc->project().walls().size()), 1);
        const Wall level = doc->project().walls().front();
        QVERIFY2(std::abs(level.start.y - level.end.y) < 0.5, qPrintable(QStringLiteral("%1 vs %2").arg(level.start.y).arg(level.end.y)));
        // 45° from the Ortho button's menu.
        QAction *step45 = nullptr;
        for (QAction *a : w->findChildren<QAction *>())
            if (a->text() == QStringLiteral("45°"))
                step45 = a;
        QVERIFY(step45);
        step45->trigger();
        QCOMPARE(view->snapOptions().orthoStepDegrees, 45.0);
        view->setTool(Tool::Wall);
        click({ft(2), ft(10)});
        click({ft(10), ft(17)});
        key(Qt::Key_Escape);
        QApplication::processEvents();
        QCOMPARE(int(doc->project().walls().size()), 2);
        const Wall d = doc->project().walls().back();
        QVERIFY(std::abs(std::abs(d.end.x - d.start.x) - std::abs(d.end.y - d.start.y)) < 0.5);
        shiftO();
        QVERIFY2(!view->orthoOn(), "Shift+O did not turn ortho off");
        saveSnapOptions(SnapSettings{});
    }

    // Walls drawn a little off square come out square; a clear angle stays an angle.
    void wallsKeepStraight()
    {
        saveSnapOptions(SnapSettings{});
        frame({0, 0}, {ft(30), ft(20)});
        view->setTool(Tool::Wall);
        click({ft(2), ft(2)});
        click({ft(20), ft(2) + ft(18) * std::tan(4 * M_PI / 180)});  // 4 degrees off level
        key(Qt::Key_Escape);
        QApplication::processEvents();
        QCOMPARE(int(doc->project().walls().size()), 1);
        const Wall level = doc->project().walls().front();
        QVERIFY2(std::abs(level.start.y - level.end.y) < 0.5, qPrintable(QStringLiteral("%1 vs %2").arg(level.start.y).arg(level.end.y)));
        view->setTool(Tool::Wall);
        click({ft(2), ft(8)});
        click({ft(14), ft(8) + ft(12) * std::tan(45 * M_PI / 180)});
        key(Qt::Key_Escape);
        QApplication::processEvents();
        const Wall angled = doc->project().walls().back();
        const double deg = std::atan2(angled.end.y - angled.start.y, angled.end.x - angled.start.x) * 180 / M_PI;
        QVERIFY2(std::abs(std::abs(deg) - 45) < 0.5, qPrintable(QString::number(deg)));
        saveSnapOptions(SnapSettings{});
    }

    // A selected wall shows handles on its ends: drag one to stretch the wall
    // along its line (a joined square wall slides with it), or clearly off it to angle it.
    void wallEndHandles()
    {
        saveSnapOptions(SnapSettings{});
        Project p;
        const std::vector<Vec2> c{{0, 0}, {ft(20), 0}, {ft(20), ft(12)}, {0, ft(12)}};
        for (size_t i = 0; i < 4; ++i)
            p.addWall(p.makeWall(c[i], c[(i + 1) % 4], WallKind::Exterior));
        p.addWall(p.makeWall({ft(30), ft(4)}, {ft(40), ft(4)}, WallKind::Interior));  // on its own
        doc->newProject(p);
        QApplication::processEvents();
        frame({0, 0}, {ft(45), ft(16)});
        view->setTool(Tool::Select);
        const Id bottom = doc->project().walls().front().id, lone = doc->project().walls().back().id;
        auto drag = [&](Vec2 a, Vec2 b) {
            moveTo(a);
            QTest::mousePress(view->viewport(), Qt::LeftButton, {}, px(a));
            for (int k = 1; k <= 6; ++k) {
                const Vec2 at = a + (b - a) * (k / 6.0);
                QMouseEvent move(QEvent::MouseMove, px(at), view->viewport()->mapToGlobal(px(at)), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(view->viewport(), &move);
                QApplication::processEvents();
            }
            QTest::mouseRelease(view->viewport(), Qt::LeftButton, {}, px(b));
            QApplication::processEvents();
        };
        auto handles = [&] {
            int n = 0;
            for (QGraphicsItem *item : scene->items())
                n += item->data(kKindRole).toString() == QStringLiteral("wallHandle");
            return n;
        };
        // Select the bottom wall: two handles.
        click({ft(10), 0});
        QApplication::processEvents();
        QCOMPARE(scene->selectedIds(), std::vector<Id>{bottom});
        QCOMPARE(handles(), 2);
        // Drag its right end 4' further, a little off the line: 24' long, still level, the right wall moved with it.
        drag({ft(20), 0}, {ft(24), ft(0.4)});
        const Wall *b = doc->project().wall(bottom);
        QVERIFY2(std::abs(b->length() - ft(24)) < 1.0, qPrintable(QString::number(b->length() / 304.8)));
        QVERIFY(std::abs(b->end.y) < 0.5);
        int movedRight = 0;
        for (const Wall &w : doc->project().walls())
            movedRight += std::abs(w.start.x - ft(24)) < 1.0 && std::abs(w.end.x - ft(24)) < 1.0;
        QCOMPARE(movedRight, 1);
        QCOMPARE(doc->undoStack()->undoText(), QStringLiteral("Stretch wall"));
        // Undo puts it back.
        doc->undoStack()->undo();
        QApplication::processEvents();
        QVERIFY(std::abs(doc->project().wall(bottom)->length() - ft(20)) < 1.0);
        // The lone wall: shorten it from its start, then swing its end clearly off to 30 degrees.
        click({ft(35), ft(4)});
        QApplication::processEvents();
        QCOMPARE(scene->selectedIds(), std::vector<Id>{lone});
        drag({ft(30), ft(4)}, {ft(33), ft(4) + ft(0.2)});
        const Wall *l = doc->project().wall(lone);
        QVERIFY2(std::abs(l->start.x - ft(33)) < 1.0 && std::abs(l->start.y - ft(4)) < 0.5,
                 qPrintable(QStringLiteral("%1, %2").arg(l->start.x / 304.8).arg(l->start.y / 304.8)));
        click({ft(36), ft(4)});
        QApplication::processEvents();
        const Vec2 swing = Vec2{ft(33), ft(4)} + Vec2{std::cos(M_PI / 6), std::sin(M_PI / 6)} * ft(7);
        drag({ft(40), ft(4)}, swing);
        l = doc->project().wall(lone);
        const double deg = std::atan2(l->end.y - l->start.y, l->end.x - l->start.x) * 180 / M_PI;
        QVERIFY2(std::abs(deg - 30) < 0.5, qPrintable(QString::number(deg)));
        saveSnapOptions(SnapSettings{});
    }

    // Each view on the Show list switches to its own layers, and the floor plan gets its own back.
    void layerSetsPerView()
    {
        loadTemplate(StarterTemplate::Ranch);
        QComboBox *modes = combo(QStringLiteral("Floor plan"));
        QVERIFY(modes);
        Project &p = doc->project();
        QVERIFY(p.isLayerVisible(p.furnitureLayer()));
        p.setLayerVisible(p.noteLayer(), false);  // your own choice on the floor plan
        auto show = [&](const QString &view) {
            const int i = modes->findData(view);
            QVERIFY(i >= 0);
            modes->setCurrentIndex(i);
            emit modes->activated(i);
            QApplication::processEvents();
        };
        show(QStringLiteral("framing"));
        QCOMPARE(scene->mode(), PlanMode::Framing);
        QVERIFY(!p.isLayerVisible(p.furnitureLayer()));
        QCOMPARE(matchingLayerSet(p), QStringLiteral("*trade:framing"));
        show(QStringLiteral("electrical"));
        QCOMPARE(scene->mode(), PlanMode::Floor);
        QVERIFY(p.isLayerVisible(p.electricalLayer()));
        QVERIFY(!p.isLayerVisible(p.furnitureLayer()));
        show(QStringLiteral("client"));
        QVERIFY(p.isLayerVisible(p.furnitureLayer()));
        QVERIFY(!p.isLayerVisible(p.electricalLayer()));
        show(QStringLiteral("floor"));
        QVERIFY(p.isLayerVisible(p.furnitureLayer()));
        QVERIFY2(!p.isLayerVisible(p.noteLayer()), "the floor plan lost its own layers");

        // "This view" on the Layers panel: the floor plan now always shows the permit set; undo takes it back.
        QComboBox *thisView = nullptr;
        for (QComboBox *c : w->findChildren<QComboBox *>())
            if (c->toolTip().startsWith(QStringLiteral("The layer set this view switches to")))
                thisView = c;
        QVERIFY(thisView);
        const int permit = thisView->findData(QStringLiteral("*permit"));
        QVERIFY(permit >= 0);
        thisView->setCurrentIndex(permit);
        emit thisView->activated(permit);
        QApplication::processEvents();
        QCOMPARE(doc->project().viewLayerSets.at(QStringLiteral("floor")), QStringLiteral("*permit"));
        QVERIFY(!doc->project().isLayerVisible(doc->project().furnitureLayer()));
        show(QStringLiteral("client"));
        show(QStringLiteral("floor"));
        QVERIFY(!doc->project().isLayerVisible(doc->project().furnitureLayer()));
        doc->undoStack()->undo();
        QVERIFY(!doc->project().viewLayerSets.count(QStringLiteral("floor")));
    }

    void view3dIsNotBlank()
    {
        loadTemplate(StarterTemplate::Ranch);
        auto *tabs = w->findChild<QTabBar *>();
        QVERIFY(tabs);
        auto *v3 = w->findChild<View3D *>();
        QVERIFY(v3);
        QApplication::processEvents();
        if (!v3->isVisible() || !v3->context() || !v3->context()->isValid())
            QSKIP("no OpenGL here");
        auto whiteShare = [&] {
            const QImage img = v3->grabFramebuffer().convertToFormat(QImage::Format_RGB32);
            if (img.isNull())
                return -1.0;
            qint64 white = 0, all = 0;
            for (int y = 0; y < img.height(); y += 4)
                for (int x = 0; x < img.width(); x += 4) {
                    const QColor c = img.pixelColor(x, y);
                    white += c.lightness() > 245;
                    ++all;
                }
            return double(white) / double(all);
        };
        const double first = whiteShare();
        if (first < 0)
            QSKIP("could not read the 3D picture");
        QVERIFY2(first < 0.6, qPrintable(QStringLiteral("the 3D view is %1% white").arg(int(first * 100))));
        for (int i = 0; i < 10; ++i) {
            doc->notifyChanged();
            v3->markDirty();
            QApplication::processEvents();
        }
        const double later = whiteShare();
        QVERIFY2(later < first + 0.15, qPrintable(QStringLiteral("the 3D view drifted from %1% to %2% white").arg(int(first * 100)).arg(int(later * 100))));
    }

    void monkey_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<uint>("seed");
        for (const TemplateInfo &t : starterTemplates())
            // HEWN_MONKEY_SEEDS=50 for a longer hunt; CI runs three per template.
            for (uint seed = 1; seed <= uint(qEnvironmentVariableIntValue("HEWN_MONKEY_SEEDS") ?: 3); ++seed)
                QTest::newRow(qPrintable(QStringLiteral("%1, seed %2").arg(t.name).arg(seed))) << int(t.kind) << seed;
        for (uint seed = 1; seed <= uint(qEnvironmentVariableIntValue("HEWN_MONKEY_SEEDS") ?: 3); ++seed)
            QTest::newRow(qPrintable(QStringLiteral("blank, seed %1").arg(seed))) << -1 << seed + 1000;
    }

    // Random clicks, drags, keys and commands with every tool, on every
    // floor. After each one the plan must still hang together; at the end,
    // undoing everything gets back the plan we started with, and redoing
    // everything gets back the plan we ended with.
    void monkey()
    {
        QFETCH(int, kind);
        QFETCH(uint, seed);
        if (kind >= 0)
            loadTemplate(StarterTemplate(kind));
        QRandomGenerator rng(seed);
        auto noActive = [](const Project &p) {
            QJsonObject o = toJson(p);
            o.remove(QStringLiteral("activeLevel"));
            // Showing and hiding layers is a view setting, not an undoable edit.
            QJsonArray layers = o.value(QStringLiteral("layers")).toArray();
            for (QJsonValueRef l : layers) {
                QJsonObject lo = l.toObject();
                lo.remove(QStringLiteral("visible"));
                l = lo;
            }
            o.insert(QStringLiteral("layers"), layers);
            return QJsonDocument(o).toJson(QJsonDocument::Compact);
        };
        const QByteArray start = noActive(doc->project());
        frame({ft(-10), ft(-10)}, {ft(70), ft(50)});
        QComboBox *floors = combo(QStringLiteral("The floor you are drawing on"));
        QVERIFY(floors);
        const Tool tools[] = {Tool::Select, Tool::Select, Tool::Select, Tool::Wall, Tool::InsideWall, Tool::Room, Tool::CustomRoom,
                              Tool::Door, Tool::Window, Tool::Stairs, Tool::Fixture, Tool::Deck, Tool::Preset, Tool::Dimension,
                              Tool::Point, Tool::RoofPlane, Tool::OutdoorShape};
        const char *commands[] = {"Undo", "Redo", "Select all", "Delete", "Copy", "Paste", "Duplicate", "Mirror left to right",
                                  "Mirror top to bottom", "Rotate 90° clockwise", "Rotate 90° counterclockwise"};
        const Qt::Key keys[] = {Qt::Key_Escape, Qt::Key_Return, Qt::Key_Delete, Qt::Key_Backspace, Qt::Key_Left, Qt::Key_Up, Qt::Key_R};
        auto randomPoint = [&] {
            // On the 6" grid, sometimes right on a wall end or along a wall.
            const auto &walls = doc->project().walls();
            if (!walls.empty() && rng.bounded(3) == 0) {
                const Wall &wl = walls[rng.bounded(int(walls.size()))];
                return wl.start + (wl.end - wl.start) * (rng.bounded(5) / 4.0);
            }
            return Vec2{units::inches(6) * rng.bounded(-20, 140), units::inches(6) * rng.bounded(-20, 100)};
        };
        QStringList log;
        const int steps = qEnvironmentVariableIntValue("HEWN_MONKEY_STEPS") ?: 120;
        for (int i = 0; i < steps; ++i) {
            const int what = rng.bounded(100);
            QString did;
            if (what < 12) {
                const Tool t = tools[rng.bounded(int(std::size(tools)))];
                view->setTool(t);
                did = QStringLiteral("tool %1").arg(int(t));
            } else if (what < 55) {
                const Vec2 p = randomPoint();
                click(p);
                did = QStringLiteral("click %1, %2").arg(p.x / 304.8).arg(p.y / 304.8);
            } else if (what < 65) {
                const Vec2 a = randomPoint(), b = randomPoint();
                moveTo(a);
                QTest::mousePress(view->viewport(), Qt::LeftButton, {}, px(a));
                for (int k = 1; k <= 4; ++k) {
                    QMouseEvent move(QEvent::MouseMove, px(a + (b - a) * (k / 4.0)), view->viewport()->mapToGlobal(px(a + (b - a) * (k / 4.0))),
                                     Qt::NoButton, Qt::LeftButton, {});
                    QApplication::sendEvent(view->viewport(), &move);
                }
                QTest::mouseRelease(view->viewport(), Qt::LeftButton, {}, px(b));
                did = QStringLiteral("drag %1, %2 to %3, %4").arg(a.x / 304.8).arg(a.y / 304.8).arg(b.x / 304.8).arg(b.y / 304.8);
            } else if (what < 75) {
                const Qt::Key k = keys[rng.bounded(int(std::size(keys)))];
                key(k);
                did = QStringLiteral("key %1").arg(QKeySequence(k).toString());
            } else if (what < 95) {
                const char *c = commands[rng.bounded(int(std::size(commands)))];
                // Select all + duplicate doubles the plan; keep it to house size.
                if ((!qstrcmp(c, "Duplicate") || !qstrcmp(c, "Paste")) && doc->project().walls().size() > 300)
                    c = "Undo";
                if (QAction *a = action(QString::fromUtf8(c)); a && a->isEnabled())
                    a->trigger();
                did = QString::fromUtf8(c);
            } else if (floors->count() > 1) {
                const int f = rng.bounded(floors->count());
                floors->setCurrentIndex(f);
                emit floors->activated(f);
                did = QStringLiteral("floor %1").arg(f);
            }
            QElapsedTimer stepTime;
            stepTime.start();
            QApplication::processEvents();
            log << did;
            static const int slowMs = qEnvironmentVariableIsSet("HEWN_SLOW_STEP_MS") ? qEnvironmentVariableIntValue("HEWN_SLOW_STEP_MS") : 4000;
            if (stepTime.elapsed() > slowMs)
                qWarning("slow step (%lld ms) after %s with %zu walls, %zu rooms, %zu fixtures", stepTime.elapsed(), qPrintable(did),
                         doc->project().walls().size(), doc->project().rooms().size(), doc->project().fixtures().size());
            const QStringList problems = validateProject(doc->project());
            if (!problems.isEmpty())
                QFAIL(qPrintable(QStringLiteral("after:\n  %1\nthe plan is broken:\n  %2").arg(log.mid(std::max(0, int(log.size()) - 8)).join(QStringLiteral("\n  ")), problems.join(QStringLiteral("\n  ")))));
        }
        key(Qt::Key_Escape);
        view->setTool(Tool::Select);
        QApplication::processEvents();
        guard->seen.clear();  // a stray double click may open a size box; that is fine here

        const QByteArray end = noActive(doc->project());
        QUndoStack *undo = doc->undoStack();
        const int top = undo->index();
        undo->setIndex(0);
        QApplication::processEvents();
        VERIFY_VALID(doc->project());
        if (noActive(doc->project()) != start) {
            QStringList diff;
            jsonDiff(QJsonDocument::fromJson(start).object(), QJsonDocument::fromJson(noActive(doc->project())).object(), QString(), diff);
            QFAIL(qPrintable(QStringLiteral("undoing everything did not get back the starting plan (%1 undo steps; last: %2):\n  %3")
                                 .arg(top).arg(log.mid(log.size() - 6).join(QStringLiteral(", ")), diff.join(QStringLiteral("\n  ")))));
        }
        undo->setIndex(top);
        QApplication::processEvents();
        VERIFY_VALID(doc->project());
        if (noActive(doc->project()) != end) {
            QStringList diff;
            jsonDiff(QJsonDocument::fromJson(end).object(), QJsonDocument::fromJson(noActive(doc->project())).object(), QString(), diff);
            QFAIL(qPrintable(QStringLiteral("redoing everything did not get back the finished plan:\n  ") + diff.join(QStringLiteral("\n  "))));
        }
    }

    // The Job menu: each dialog edits the plan in one undo step and exports a PDF.
    void jobMenuDialogs()
    {
        loadTemplate(StarterTemplate::Ranch);
        QTemporaryDir dir;
        const QString plan = dir.filePath(QStringLiteral("Job test.hewn"));
        QString error;
        QVERIFY(doc->save(plan, &error));
        for (const char *name : {"Energy code check", "Bid package", "Save as contract plan", "Change order", "Job folder"})
            QVERIFY2(action(QString::fromUtf8(name)), name);

        // Energy: a setting typed in is an undoable edit, and the report follows it.
        {
            EnergyDialog d(doc);
            const double before = energyReport(doc->project()).ua;
            const int steps = doc->undoStack()->index();
            auto spins = d.findChildren<QDoubleSpinBox *>();
            QVERIFY(spins.size() >= 12);
            spins[1]->setValue(10);  // continuous insulation on the walls
            QCOMPARE(doc->project().contract.energy.wallContinuousR, 10.0);
            QCOMPARE(doc->undoStack()->index(), steps + 1);
            QVERIFY(energyReport(doc->project()).ua < before);
            QVERIFY(d.reportHtml().contains(QStringLiteral("Total")));
            QVERIFY2(d.exportPdf(dir.filePath(QStringLiteral("energy.pdf")), &error), qPrintable(error));
            QVERIFY(QFileInfo(dir.filePath(QStringLiteral("energy.pdf"))).size() > 2000);
            doc->undoStack()->undo();
            QCOMPARE(doc->project().contract.energy.wallContinuousR, 0.0);
            QCOMPARE(spins[1]->value(), 0.0);  // the dialog follows undo
        }
        // Bid: proposal PDF and priced CSV.
        {
            doc->project().info.owner = QStringLiteral("Test Client");
            BidDialog d(doc);
            QVERIFY(d.proposal().contains(QStringLiteral("Test Client")));
            QVERIFY2(d.exportPdf(dir.filePath(QStringLiteral("proposal.pdf")), &error), qPrintable(error));
            QVERIFY(QFileInfo(dir.filePath(QStringLiteral("proposal.pdf"))).size() > 2000);
            QVERIFY2(d.exportCsv(dir.filePath(QStringLiteral("bid.csv")), &error), qPrintable(error));
            QVERIFY(QFileInfo(dir.filePath(QStringLiteral("bid.csv"))).size() > 1000);
        }
        // Change order against the contract plan.
        {
            setContractBaseline(doc->project(), QStringLiteral("Contract"), QDate::currentDate(), 300000);
            frame({0, 0}, {ft(60), ft(40)});
            const Wall *w = nullptr;
            for (const Wall &x : doc->project().walls())
                if (x.kind == WallKind::Exterior && x.length() > ft(14))
                    w = &x;
            QVERIFY(w);
            view->setTool(Tool::Window);
            const Vec2 at = w->start + (w->end - w->start).normalized() * ft(3);
            click(at);
            QApplication::processEvents();
            ChangeOrderDialog d(doc);
            QVERIFY2(d.order().total > 0, qPrintable(d.order().changes.join(QStringLiteral("; "))));
            QCOMPARE(d.number(), 1);
            d.record();
            QCOMPARE(int(doc->project().contract.baseline.changeOrders.size()), 1);
            QCOMPARE(d.number(), 2);
            QVERIFY2(d.exportPdf(dir.filePath(QStringLiteral("co.pdf")), &error), qPrintable(error));
            // Against another saved version: the same window again.
            QVERIFY(d.compareWithFile(plan, &error));
            QVERIFY(d.order().total > 0);
        }
        // Job folder: a photo copied in, a permit, removal and undo.
        {
            JobFolderDialog d(doc);
            const QString photo = dir.filePath(QStringLiteral("slab.png"));
            QImage img(20, 20, QImage::Format_RGB32);
            img.fill(Qt::gray);
            QVERIFY(img.save(photo));
            QVERIFY2(d.addEntry(makeJobEntry(JobEntryKind::Photo, QStringLiteral("Slab poured")), photo, &error), qPrintable(error));
            JobEntry permit = makeJobEntry(JobEntryKind::Permit, QStringLiteral("Building permit"));
            permit.number = QStringLiteral("BP-7");
            QVERIFY(d.addEntry(permit, {}, &error));
            QCOMPARE(d.list()->topLevelItemCount(), 2);
            QVERIFY(QFile::exists(jobFilesDir(plan) + QStringLiteral("/slab.png")));
            QVERIFY(d.removeEntry(permit.id));
            QCOMPARE(d.list()->topLevelItemCount(), 1);
            doc->undoStack()->undo();
            QCOMPARE(d.list()->topLevelItemCount(), 2);
            QVERIFY2(d.exportPdf(dir.filePath(QStringLiteral("job.pdf")), &error), qPrintable(error));
        }
        VERIFY_VALID(doc->project());
        // All of it saves with the plan.
        QVERIFY(doc->save(plan, &error));
        const ContractData saved = doc->project().contract;
        QVERIFY(w->openFile(plan));
        QVERIFY(doc->project().contract == saved);
    }

    // Stud packs, the takeoff by phase and a supplier price sheet, from the File menu and Costs.
    void orderingDialogs()
    {
        loadTemplate(StarterTemplate::Ranch);
        for (const char *name : {"Stud packs and cut lists", "Takeoff by phase", "Materials and costs"})
            QVERIFY2(action(QString::fromUtf8(name)), name);
        {
            StudPacksDialog d(doc->project(), QStringLiteral("Ranch"));
            auto *browser = d.findChild<QTextBrowser *>();
            auto *panel = d.findChild<QDoubleSpinBox *>();
            QVERIFY(browser && panel);
            QVERIFY(browser->toPlainText().contains(QStringLiteral("Cutting plan")));
            panel->setValue(24);
            QVERIFY(browser->toPlainText().contains(QStringLiteral("up to 24'")));
            panel->setValue(16);
        }
        {
            PhasedTakeoffDialog d(doc, QStringLiteral("Ranch"));
            auto *table = d.findChild<QTableWidget *>();
            QVERIFY(table && table->rowCount() > 20);
            const int steps = doc->undoStack()->index();
            auto *phase = qobject_cast<QComboBox *>(table->cellWidget(0, table->columnCount() - 1));
            QVERIFY(phase);
            phase->setCurrentIndex((phase->currentIndex() + 1) % phase->count());
            QApplication::processEvents();
            d.done(QDialog::Rejected);
            QCOMPARE(int(doc->project().costs.phases.size()), 1);
            QCOMPARE(doc->undoStack()->index(), steps + 1);
            doc->undoStack()->undo();
            QVERIFY(doc->project().costs.phases.empty());
        }
        {
            const std::vector<MaterialLine> items = materialsList(doc->project());
            std::map<QString, double> current;
            for (const CostLine &c : estimateCost(doc->project()).lines)
                current[c.line.item] = c.unitPrice;
            PriceSheet sheet = parseDelimited(QStringLiteral("Item #,Description,UOM,Price\n1,2X6X16 #2 SPF,LF,0.81\n"
                                                             "2,7/16 OSB 4X8 SHEATHING,EA,13.95\n3,Shop broom,EA,19.99\n"));
            sheet.name = QStringLiteral("test.csv");
            PriceSheetDialog d(sheet, items, current);
            auto *table = d.findChild<QTableWidget *>();
            QVERIFY(table);
            QCOMPARE(table->rowCount(), 2);  // the broom matches nothing and is hidden
            QCOMPARE(int(d.prices().size()), 2);
            table->item(1, 0)->setCheckState(Qt::Unchecked);
            QApplication::processEvents();
            QCOMPARE(int(d.prices().size()), 1);
            d.findChild<QCheckBox *>()->setChecked(true);  // show rows with no match
            QApplication::processEvents();
            QCOMPARE(table->rowCount(), 3);
        }
    }

    // Big two-storey plan: redraws, hovering, drawing and dragging stay quick.
    // HEWN_PERF_COPIES=30 makes it bigger for profiling.
    void largePlan()
    {
        Project p = buildTemplate(StarterTemplate::TwoStory);
        const int copies = qEnvironmentVariableIntValue("HEWN_PERF_COPIES") ?: 8;
        const auto walls = p.walls();
        const auto rooms = p.rooms();
        const auto openings = p.openings();
        const auto fixtures = p.fixtures();
        const auto stairs = p.stairs();
        for (int copy = 1; copy < copies; ++copy) {
            const Vec2 shift{ft(60) * (copy % 6), ft(50) * (copy / 6)};
            std::map<Id, Id> wallIds;
            for (Wall wl : walls) {
                const Id old = wl.id;
                wl.id = p.nextId();
                wl.start = wl.start + shift;
                wl.end = wl.end + shift;
                p.addWall(wl);
                wallIds[old] = wl.id;
            }
            for (Room r : rooms) {
                r.id = p.nextId();
                for (Vec2 &v : r.boundary)
                    v = v + shift;
                p.addRoom(r);
            }
            for (Opening o : openings) {
                o.id = p.nextId();
                o.wallId = wallIds[o.wallId];
                p.addOpening(o);
            }
            for (Fixture f : fixtures) {
                f.id = p.nextId();
                f.position = f.position + shift;
                p.addFixture(f);
            }
            for (Stair st : stairs) {
                st.id = p.nextId();
                st.start = st.start + shift;
                p.addStair(st);
            }
        }
        p.setActiveLevel(p.levels().front().id);
        VERIFY_VALID(p);

        QElapsedTimer t;
        t.start();
        doc->newProject(p);
        QApplication::processEvents();
        const qint64 load = t.restart();
        for (int i = 0; i < 5; ++i)
            doc->notifyChanged();
        const qint64 rebuild = t.restart() / 5;
        frame({0, 0}, {ft(60) * std::min(copies, 6), ft(50) * ((copies + 5) / 6)});
        t.restart();
        for (int i = 0; i < 3; ++i)
            view->viewport()->grab();
        const qint64 paint = t.restart() / 3;

        auto hover = [&](Tool tool) {
            view->setTool(tool);
            QApplication::processEvents();
            QElapsedTimer h;
            h.start();
            for (int i = 0; i < 20; ++i) {
                moveTo({ft(3) + ft(7) * i, ft(5) + ft(2) * i});
                QApplication::processEvents();
            }
            return h.elapsed() / 20;
        };
        const qint64 hoverSelect = hover(Tool::Select), hoverWall = hover(Tool::Wall), hoverDoor = hover(Tool::Door);
        key(Qt::Key_Escape);

        // Drag the first wall's middle a few feet.
        view->setTool(Tool::Select);
        const Wall w0 = doc->project().walls().front();
        const Vec2 mid = (w0.start + w0.end) * 0.5, n = (w0.end - w0.start).normalized().perpendicular();
        moveTo(mid);
        QTest::mousePress(view->viewport(), Qt::LeftButton, {}, px(mid));
        t.restart();
        for (int k = 1; k <= 10; ++k) {
            const Vec2 at = mid + n * (ft(0.5) * k);
            QMouseEvent move(QEvent::MouseMove, px(at), view->viewport()->mapToGlobal(px(at)), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(view->viewport(), &move);
            QApplication::processEvents();
        }
        const qint64 drag = t.restart() / 10;
        QTest::mouseRelease(view->viewport(), Qt::LeftButton, {}, px(mid + n * ft(5)));
        QApplication::processEvents();
        const qint64 drop = t.restart();
        VERIFY_VALID(doc->project());

        t.restart();
        const auto issues = checkDrafting(doc->project());
        const qint64 checker = t.restart();
        qInfo("%zu walls, %zu rooms, %zu fixtures: first draw %lld ms, rebuild %lld ms, paint %lld ms, hover select/wall/door %lld/%lld/%lld ms, "
              "drag step %lld ms, drop %lld ms, plan checker %lld ms (%zu notes)",
              p.walls().size(), p.rooms().size(), p.fixtures().size(), load, rebuild, paint, hoverSelect, hoverWall, hoverDoor, drag, drop,
              checker, issues.size());
        if (copies <= 8)
            QVERIFY2(rebuild < 3000 && paint < 3000 && hoverWall < 1000 && drag < 3000 && checker < 3000, "a large plan is too slow");
    }
};

int main(int argc, char **argv)
{
    // Runs on the normal display. On Linux CI, run it under xvfb-run: Qt's
    // offscreen platform cannot host the 3D view's OpenGL widget.
    View3D::setDefaultSurfaceFormat();
    QApplication app(argc, argv);
    TestUi t;
    return QTest::qExec(&t, argc, argv);
}

#include "test_ui.moc"
