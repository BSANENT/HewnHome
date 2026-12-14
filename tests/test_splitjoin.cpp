// Drawing helpers: splitting a wall in two and joining two walls in a line
// (splitjoin.h), and guides from any corner (snapping.h).
#include "model.h"
#include "snapping.h"
#include "splitjoin.h"
#include "units.h"
#include "validate.h"

#include <QTest>

using namespace hewn;

namespace {
double ft(double f) { return units::feet(f); }
double in(double i) { return units::inches(i); }

Vec2 openingCentre(const Project &p, const Opening &o)
{
    const Wall *w = p.wall(o.wallId);
    return w->start + (w->end - w->start).normalized() * o.offset;
}
} // namespace

class TestSplitJoin : public QObject {
    Q_OBJECT
private slots:
    void splitKeepsOpeningsAndPointsInPlace()
    {
        Project p;
        Wall w = p.makeWall({0, 0}, {ft(20), 0});
        w.kind = WallKind::Interior;
        w.height = in(96);
        p.addWall(w);
        Opening door = p.makeOpening(w.id, OpeningKind::Door, ft(4));
        door.width = in(32);
        p.addOpening(door);
        Opening window = p.makeOpening(w.id, OpeningKind::Window, ft(15));
        window.width = in(36);
        p.addOpening(window);
        Annotation pt = p.makePoint({ft(17), 0}, QStringLiteral("A"));
        pt.host = w.id;
        pt.along = ft(17);
        p.addAnnotation(pt);
        const Vec2 doorAt = openingCentre(p, door), windowAt = openingCentre(p, window);

        const auto far = splitWall(p, w.id, ft(10) + 3.0);  // rounds to the inch
        QVERIFY(far);
        const Wall *a = p.wall(w.id), *b = p.wall(*far);
        QVERIFY(a && b);
        QCOMPARE(a->length(), ft(10));
        QCOMPARE(b->length(), ft(10));
        QCOMPARE(b->kind, WallKind::Interior);
        QCOMPARE(b->height, in(96));
        QCOMPARE(p.opening(door.id)->wallId, w.id);
        QCOMPARE(p.opening(window.id)->wallId, *far);
        QVERIFY(distance(openingCentre(p, *p.opening(door.id)), doorAt) < 0.01);
        QVERIFY(distance(openingCentre(p, *p.opening(window.id)), windowAt) < 0.01);
        const Annotation *moved = p.annotation(pt.id);
        QCOMPARE(moved->host, *far);
        QVERIFY(std::abs(moved->along - ft(7)) < 0.01);
        QVERIFY(validateProject(p).isEmpty());
    }

    void splitMovesOffADoorAndNotAtTheEnds()
    {
        Project p;
        Wall w = p.makeWall({0, 0}, {ft(12), 0});
        p.addWall(w);
        Opening door = p.makeOpening(w.id, OpeningKind::Door, ft(6));
        door.width = in(36);  // jambs at 4' 6" and 7' 6"
        p.addOpening(door);
        // Into the door near its first jamb: the cut goes to that jamb.
        QCOMPARE(*splitPoint(p, w.id, ft(5)), ft(4.5));
        QCOMPARE(*splitPoint(p, w.id, ft(7)), ft(7.5));
        QVERIFY(!splitPoint(p, w.id, 0.2));
        QVERIFY(!splitPoint(p, w.id, ft(12)));
        const auto far = splitWall(p, w.id, ft(6.2));
        QVERIFY(far);
        // The door stays whole, on the first piece.
        QCOMPARE(p.opening(door.id)->wallId, w.id);
        QVERIFY(p.opening(door.id)->offset + door.width / 2 <= p.wall(w.id)->length() + 0.01);
    }

    void splitThenJoinIsTheSameWall()
    {
        Project p;
        Wall w = p.makeWall({0, 0}, {ft(30), 0});
        p.addWall(w);
        Opening win = p.makeOpening(w.id, OpeningKind::Window, ft(22));
        win.width = in(48);
        p.addOpening(win);
        const auto far = splitWall(p, w.id, ft(12));
        QVERIFY(far);
        QCOMPARE(joinPartner(p, w.id), *far);
        QCOMPARE(joinPartner(p, *far), w.id);
        QString why;
        const auto joined = joinWalls(p, w.id, *far, &why);
        QVERIFY2(joined, qPrintable(why));
        QCOMPARE(int(p.walls().size()), 1);
        const Wall *j = p.wall(*joined);
        QVERIFY(distance(j->start, {0, 0}) < 0.01);
        QVERIFY(distance(j->end, {ft(30), 0}) < 0.01);
        QCOMPARE(p.opening(win.id)->wallId, *joined);
        QVERIFY(std::abs(p.opening(win.id)->offset - ft(22)) < 0.01);
    }

    void joinTheOtherWayKeepsDoorsSwinging()
    {
        Project p;
        // The short wall runs back toward the long one: its direction is reversed.
        Wall a = p.makeWall({0, 0}, {ft(14), 0});
        Wall b = p.makeWall({ft(20), 0}, {ft(14), 0});
        p.addWall(a);
        p.addWall(b);
        Opening door = p.makeOpening(b.id, OpeningKind::Door, ft(2));
        door.width = in(30);
        door.hingeAtEnd = false;
        door.swingFlipped = false;
        p.addOpening(door);
        const Vec2 at = openingCentre(p, door);
        const auto joined = joinWalls(p, b.id, a.id);
        QVERIFY(joined);
        QCOMPARE(*joined, a.id);  // the longer wall keeps its id and direction
        const Opening *d = p.opening(door.id);
        QCOMPARE(d->wallId, a.id);
        QVERIFY(distance(openingCentre(p, *d), at) < 0.01);
        QVERIFY(d->hingeAtEnd);
        QVERIFY(d->swingFlipped);
        QVERIFY(distance(p.wall(a.id)->end, {ft(20), 0}) < 0.01);
    }

    void joinRefusesWallsNotInALine()
    {
        Project p;
        Wall a = p.makeWall({0, 0}, {ft(10), 0});
        Wall corner = p.makeWall({ft(10), 0}, {ft(10), ft(10)});
        Wall gap = p.makeWall({ft(12), 0}, {ft(20), 0});
        Wall beside = p.makeWall({ft(10), in(6)}, {ft(18), in(6)});
        for (const Wall &w : {a, corner, gap, beside})
            p.addWall(w);
        QVERIFY(!whyNotJoin(p, a.id, corner.id).isEmpty());
        QVERIFY(!whyNotJoin(p, a.id, gap.id).isEmpty());
        QVERIFY(!whyNotJoin(p, a.id, beside.id).isEmpty());
        QCOMPARE(joinPartner(p, a.id), Id(0));
        QString why;
        QVERIFY(!joinWalls(p, a.id, corner.id, &why));
        QVERIFY(!why.isEmpty());
        QCOMPARE(int(p.walls().size()), 4);
    }

    void guideLinesUpAcrossAndDown()
    {
        Project p;
        p.addWall(p.makeWall({0, 0}, {ft(20), 0}));
        p.addWall(p.makeWall({ft(20), 0}, {ft(20), ft(12)}));
        SnapSettings s;
        s.tolerance = in(6);
        // Free: near x = 20' and y = 12' at once: both guides, the point where they cross.
        {
            const Vec2 raw{ft(20) - in(1), ft(30)};
            const auto g = cornerGuide(p, raw, raw, s, nullptr, false);
            QVERIFY(g);
            QCOMPARE(g->point.x, ft(20));
            QCOMPARE(g->point.y, ft(30));
            QCOMPARE(int(g->from.size()), 1);
        }
        {
            const Vec2 raw{ft(-2) - in(2), ft(12) + in(4)};  // below x=0 by 2' and lined up with the 12' corner
            const auto g = cornerGuide(p, raw, raw, s, nullptr, false);
            QVERIFY(g);
            QCOMPARE(g->point.y, ft(12));
        }
        // Too far from any line: nothing.
        QVERIFY(!cornerGuide(p, {ft(7) + in(5), ft(7) + in(5)}, {ft(7) + in(5), ft(7) + in(5)}, s, nullptr, false));
        // Turned off: nothing.
        s.cornerGuides = false;
        QVERIFY(!cornerGuide(p, {ft(20) + in(3), ft(30)}, {ft(20) + in(3), ft(30)}, s, nullptr, false));
    }

    void guideStopsALineWhereItLinesUp()
    {
        Project p;
        p.addWall(p.makeWall({0, 0}, {ft(24), 0}));
        SnapSettings s;
        s.tolerance = in(6);
        // Drawing up from (0, 10') to the right: stops at x = 24', in line with the far end.
        const Vec2 anchor{0, ft(10)};
        const Vec2 snapped{ft(24) - in(4), ft(10)};
        const auto g = cornerGuide(p, snapped, snapped, s, &anchor, true);
        QVERIFY(g);
        QVERIFY(distance(g->point, {ft(24), ft(10)}) < 0.01);
        QVERIFY(std::abs(g->from.front().x - ft(24)) < 0.01);  // the wall end or a corner of its square end
        // The first corner of the run counts too.
        const Vec2 start{ft(-5), ft(30)};
        const Vec2 near{ft(-5) + in(5), ft(10)};
        const auto h = cornerGuide(p, near, near, s, &anchor, true, {start});
        QVERIFY(h);
        QVERIFY(std::abs(h->point.x - ft(-5)) < 0.01);
    }
};

QTEST_GUILESS_MAIN(TestSplitJoin)
#include "test_splitjoin.moc"
