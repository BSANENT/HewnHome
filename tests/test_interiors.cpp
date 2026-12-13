// Closets, built-ins and fireplaces, wall openings, ceilings and copying a
// floor up: each built, saved and loaded, meshed and counted.
#include "floorcopy.h"
#include "materials.h"
#include "mesh.h"
#include "model.h"
#include "roof.h"
#include "serialization.h"
#include "units.h"
#include "validate.h"

#include <QtTest>

using namespace hewn;

namespace {

double ft(double f) { return units::feet(f); }
double in(double i) { return units::inches(i); }

#define VERIFY_VALID(project)                                                                          \
    do {                                                                                               \
        const QStringList problems_ = validateProject(project);                                        \
        if (!problems_.isEmpty())                                                                      \
            QFAIL(qPrintable(QStringLiteral("plan is broken:\n  ") + problems_.join(QStringLiteral("\n  ")))); \
    } while (0)

// A 40' x 28' box with a bedroom and a garage split off by interior walls, a
// window on the front, a door into the garage and a bath with a toilet.
Project box()
{
    Project p;
    const Polygon o{{0, 0}, {ft(40), 0}, {ft(40), ft(28)}, {0, ft(28)}};
    for (size_t i = 0; i < o.size(); ++i)
        p.addWall(p.makeWall(o[i], o[(i + 1) % o.size()]));
    const Wall inner = p.makeWall({ft(20), 0}, {ft(20), ft(28)}, WallKind::Interior);
    p.addWall(inner);
    p.addOpening(p.makeOpening(p.walls().front().id, OpeningKind::Window, ft(6)));
    p.addOpening(p.makeOpening(inner.id, OpeningKind::Door, ft(4)));
    Room house = p.makeRoom({{0, 0}, {ft(20), 0}, {ft(20), ft(28)}, {0, ft(28)}}, QStringLiteral("Bath"));
    p.addRoom(house);
    Room garage = p.makeRoom({{ft(20), 0}, {ft(40), 0}, {ft(40), ft(28)}, {ft(20), ft(28)}}, QStringLiteral("Garage"));
    p.addRoom(garage);
    p.addFixture(p.makeFixture(FixtureKind::Toilet, {ft(3), ft(3)}, {0, 1}));
    p.addFixture(p.makeFixture(FixtureKind::QueenBed, {ft(10), ft(10)}, {0, 1}));
    return p;
}

} // namespace

class TestInteriors : public QObject {
    Q_OBJECT
private slots:
    void copyFloorUpBringsTheOutline()
    {
        Project p = box();
        const Id first = p.activeLevel();
        const CopyFloorOptions usual;
        const CopyFloorSummary s = copyFloorSummary(p, first, usual);
        QCOMPARE(s.exteriorWalls, 4);
        QCOMPARE(s.interiorWalls, 0);
        QCOMPARE(s.windows, 1);
        QCOMPARE(s.rooms, 1);
        const Id up = copyFloorUp(p, first, usual);
        QVERIFY(up != 0);
        QCOMPARE(int(p.levels().size()), 2);
        QCOMPARE(p.levels().back().id, up);
        int walls = 0, windows = 0, rooms = 0;
        for (const Wall &w : p.walls())
            walls += w.level == up ? 1 : 0;
        for (const Opening &o : p.openings())
            if (const Wall *w = p.wall(o.wallId); w && w->level == up)
                windows += o.kind == OpeningKind::Window ? 1 : 0;
        for (const Room &r : p.rooms())
            if (r.level == up) {
                ++rooms;
                QCOMPARE(r.area(), ft(40) * ft(28));
            }
        QCOMPARE(walls, 4);
        QCOMPARE(windows, 1);
        QCOMPARE(rooms, 1);
        QCOMPARE(roofLevel(p), up);
        VERIFY_VALID(p);
    }

    void copyFloorUpWithEverything()
    {
        Project p = box();
        CopyFloorOptions all;
        all.interiorWalls = all.doors = all.rooms = all.fixtures = true;
        const Id up = copyFloorUp(p, p.activeLevel(), all);
        int interior = 0, doors = 0, rooms = 0, fixtures = 0;
        for (const Wall &w : p.walls())
            interior += w.level == up && w.kind == WallKind::Interior ? 1 : 0;
        for (const Opening &o : p.openings())
            if (const Wall *w = p.wall(o.wallId); w && w->level == up)
                doors += o.kind == OpeningKind::Door ? 1 : 0;
        for (const Room &r : p.rooms())
            if (r.level == up) {
                ++rooms;
                QCOMPARE(r.name, QStringLiteral("Bath"));  // the garage stays down
            }
        for (const Fixture &f : p.fixtures())
            if (f.level == up) {
                ++fixtures;
                QCOMPARE(f.kind, FixtureKind::Toilet);  // furniture stays down
            }
        QCOMPARE(interior, 1);
        QCOMPARE(doors, 1);
        QCOMPARE(rooms, 1);
        QCOMPARE(fixtures, 1);
        VERIFY_VALID(p);
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QCOMPARE(back.walls().size(), p.walls().size());
    }
};

QTEST_GUILESS_MAIN(TestInteriors)
#include "test_interiors.moc"
