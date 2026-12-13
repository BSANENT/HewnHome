// Drafting helpers: outside-face sizes, closing and squaring, wall joins,
// room edits, doors between rooms, readouts, guides, spacing and the checker.
#include "drafting.h"
#include "editing.h"
#include "fixtures.h"
#include "model.h"
#include "plandims.h"
#include "units.h"

#include <QTest>

using namespace hewn;

namespace {
double ft(double f) { return units::feet(f); }
double in(double i) { return units::inches(i); }

Polygon rect(double x0, double y0, double x1, double y1) { return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; }

// What the Room tool does: the room, then walls along any side that has none.
Id drawRoom(Project &p, const Polygon &drawn, bool outsideFaces = true)
{
    const Polygon b = outsideFaces ? roomOutlineForOutsideFaces(p, drawn) : drawn;
    Room r = p.makeRoom(b);
    p.addRoom(r);
    for (size_t i = 0; i < b.size(); ++i)
        for (const auto &[s, e] : uncoveredStretches(p, b[i], b[(i + 1) % b.size()]))
            p.addWall(p.makeWall(s, e));
    return r.id;
}

double overall(const Project &p)
{
    double best = 0;
    for (const DimensionString &d : planDimensionStrings(p, p.activeLevel(), true))
        if (d.tier == 2 && d.points.size() >= 2)
            best = std::max(best, distance(d.points.front(), d.points.back()));
    return best;
}
} // namespace

class TestDrafting : public QObject {
    Q_OBJECT
private slots:
    void typedBoxMeasuresToTheOutside()
    {
        // Brandon's 36' x 36' box: the outside dimension reads 36' 0", not 36' 6 1/2".
        Project p;
        drawRoom(p, rect(0, 0, ft(36), ft(36)));
        QCOMPARE(units::formatLength(overall(p)), QStringLiteral("36' 0\""));
        for (const Wall &w : p.walls())
            QVERIFY(std::abs(w.length() - (ft(36) - units::inches(5.5))) < 0.01);  // framed 36' to the outside of the 2x6s
        // With finish dimensions the outside of the wall is 36'.
        Project q;
        q.planDims.face = DimensionFace::Finish;
        drawRoom(q, rect(0, 0, ft(36), ft(36)));
        QCOMPARE(units::formatLength(overall(q)), QStringLiteral("36' 0\""));
        for (const Wall &w : q.walls())
            QVERIFY(std::abs(w.length() - (ft(36) - q.defaults.exteriorWallThickness)) < 0.01);
    }

    void roomAgainstWallsKeepsItsOutline()
    {
        Project p;
        drawRoom(p, rect(0, 0, ft(20), ft(20)));
        const Wall east = *std::max_element(p.walls().begin(), p.walls().end(),
                                             [](const Wall &a, const Wall &b) { return a.start.x + a.end.x < b.start.x + b.end.x; });
        // A second room sharing the east wall's centre line stays as drawn and builds 3 walls.
        const double x = east.start.x;
        const size_t before = p.walls().size();
        const Polygon drawn = rect(x, east.start.y < east.end.y ? east.start.y : east.end.y, x + ft(10),
                                   std::max(east.start.y, east.end.y));
        QCOMPARE(roomOutlineForOutsideFaces(p, drawn), drawn);
        drawRoom(p, drawn);
        QCOMPARE(p.walls().size(), before + 3);
    }

    void closedWallRunMeasuresToTheOutside()
    {
        Project p;
        std::vector<Id> run;
        const Polygon c = rect(0, 0, ft(30), ft(24));
        for (size_t i = 0; i < 4; ++i) {
            Wall w = p.makeWall(c[i], c[(i + 1) % 4]);
            p.addWall(w);
            run.push_back(w.id);
        }
        Opening o = p.makeOpening(run[0], OpeningKind::Window, ft(10));
        p.addOpening(o);
        QVERIFY(insetClosedRun(p, run));
        QCOMPARE(units::formatLength(overall(p)), QStringLiteral("30' 0\""));
        // The window stays where it was drawn, 10' from the corner.
        const Wall *w = p.wall(run[0]);
        const Vec2 at = w->start + (w->end - w->start).normalized() * p.opening(o.id)->offset;
        QVERIFY(std::abs(at.x - ft(10)) < 1.0);
        // A run that isn't closed is left alone.
        Project q;
        Wall a = q.makeWall({0, 0}, {ft(10), 0}), b = q.makeWall({ft(10), 0}, {ft(10), ft(10)});
        q.addWall(a), q.addWall(b);
        QVERIFY(!insetClosedRun(q, {a.id, b.id}));
    }

    void insetPolygonBothWindings()
    {
        Polygon ccw = rect(0, 0, 100, 100);
        Polygon cw(ccw.rbegin(), ccw.rend());
        QVERIFY(std::abs(area(insetPolygon(ccw, 10)) - 80 * 80) < 0.01);
        QVERIFY(std::abs(area(insetPolygon(cw, 10)) - 80 * 80) < 0.01);
        QVERIFY(std::abs(area(insetPolygon(ccw, -10)) - 120 * 120) < 0.01);
    }

    void closingSuggestionAndSquare()
    {
        Project p;
        Wall a = p.makeWall({0, 0}, {ft(20), 0}), b = p.makeWall({ft(20), 0}, {ft(20), ft(15) - in(2)});
        p.addWall(a), p.addWall(b);
        Wall c = p.makeWall(b.end, {0, ft(15)});  // slightly skewed toward the start's line
        p.addWall(c);
        // Close from c's end back to a's start.
        const auto s = suggestClosingWall(p, {a.id, b.id, c.id});
        QVERIFY(s);
        QCOMPARE(s->to, a.start);
        // Off-square walls are flagged and squared.
        Project q;
        Wall w = q.makeWall({0, 0}, {ft(20), ft(20) * std::tan(2.0 * M_PI / 180)});
        q.addWall(w);
        const auto off = offSquareWalls(q, q.activeLevel());
        QCOMPARE(off.size(), size_t(1));
        QVERIFY(std::abs(off[0].degrees - 2.0) < 0.01);
        QVERIFY(squareWall(q, w.id));
        QVERIFY(offSquareWalls(q, q.activeLevel()).empty());
        QVERIFY(std::abs(q.wall(w.id)->end.y - q.wall(w.id)->start.y) < 0.01);
    }

    void cleanupJoins()
    {
        Project p;
        // An L with a 2" gap at the corner.
        Wall a = p.makeWall({0, 0}, {ft(10) - in(2), 0}), b = p.makeWall({ft(10), in(1)}, {ft(10), ft(10)});
        // A T stopping at the face of a instead of its centre line.
        Wall t = p.makeWall({ft(5), ft(8)}, {ft(5), p.defaults.exteriorWallThickness / 2});
        t.kind = WallKind::Interior;
        // Two walls overlapping along x = 0.
        Wall o1 = p.makeWall({0, ft(2)}, {0, ft(8)}), o2 = p.makeWall({0, ft(6)}, {0, ft(12)});
        // And a 1" sliver.
        Wall tiny = p.makeWall({ft(20), 0}, {ft(20) + in(1), 0});
        for (Wall *w : {&a, &b, &t, &o1, &o2, &tiny})
            p.addWall(*w);
        const JoinReport dry = findJoinProblems(p, p.activeLevel());
        QCOMPARE(p.walls().size(), size_t(6));  // dry run changes nothing
        const JoinReport rep = cleanupWallJoins(p, p.activeLevel());
        QCOMPARE(rep.total(), dry.total());
        QCOMPARE(rep.gapsClosed, 1);
        QCOMPARE(rep.teesJoined, 1);
        QCOMPARE(rep.overlapsMerged, 1);
        QCOMPARE(rep.tinyRemoved, 1);
        QVERIFY(distance(p.wall(a.id)->end, p.wall(b.id)->start) < 0.01);
        QVERIFY(std::abs(p.wall(t.id)->end.y) < 0.01);
        QCOMPARE(p.walls().size(), size_t(4));
        QCOMPARE(findJoinProblems(p, p.activeLevel()).total(), 0);
    }

    void dragRoomEdgeMovesSharedWall()
    {
        Project p;
        const Id left = drawRoom(p, rect(0, 0, ft(12), ft(12)), false);
        const Id right = drawRoom(p, rect(ft(12), 0, ft(24), ft(12)), false);
        const double before = p.room(right)->area();
        // Push the left room's east side (shared with the right room) 2' east.
        int edge = roomEdgeAt(*p.room(left), {ft(12), ft(6)}, 10);
        QVERIFY(edge >= 0);
        pushRoomEdge(p, left, edge, ft(2));
        QVERIFY(std::abs(p.room(left)->area() - ft(14) * ft(12)) < 1);
        QVERIFY(std::abs(p.room(right)->area() - (before - ft(2) * ft(12))) < 1);
        bool moved = false;
        for (const Wall &w : p.walls())
            if (std::abs(w.start.x - ft(14)) < 0.01 && std::abs(w.end.x - ft(14)) < 0.01)
                moved = true;
        QVERIFY(moved);
    }

    void splitRoomAtDistance()
    {
        Project p;
        const Id r = drawRoom(p, rect(0, 0, ft(20), ft(12)), false);
        // Split 8' in from the west side (edge 3 runs from (0,12) to (0,0)).
        const int edge = roomEdgeAt(*p.room(r), {0, ft(6)}, 10);
        // Sides on an exterior wall measure from its outside face, like the dimension strings.
        QCOMPARE(sideMeasureOffset(p, r, edge), p.defaults.exteriorWallThickness / 2);
        const auto wall = splitRoomAt(p, r, edge, ft(8));
        QVERIFY(wall);
        QCOMPARE(p.rooms().size(), size_t(2));
        QVERIFY(std::abs(p.wall(*wall)->start.x - ft(8)) < 0.01);
        QCOMPARE(p.wall(*wall)->kind, WallKind::Interior);
    }

    void doorsBetweenRoomsAndHints()
    {
        Project p;
        const Id kitchen = drawRoom(p, rect(0, 0, ft(12), ft(12)), false);
        const Id bath = drawRoom(p, rect(ft(12), 0, ft(20), ft(8)), false);
        Room k = *p.room(kitchen);
        k.name = QStringLiteral("Kitchen");
        p.replaceRoom(k);
        Room b = *p.room(bath);
        b.name = QStringLiteral("Bath");
        p.replaceRoom(b);
        QCOMPARE(unconnectedNeighbours(p, p.activeLevel()).size(), size_t(1));
        const auto door = addDoorBetween(p, kitchen, bath);
        QVERIFY(door);
        QCOMPARE(p.opening(*door)->width, in(30));
        QCOMPARE(roomLinks(p, p.activeLevel()).size(), size_t(1));
        QVERIFY(unconnectedNeighbours(p, p.activeLevel()).empty());
        const auto hints = adjacencyHints(p, p.activeLevel());
        QCOMPARE(hints.size(), size_t(1));
        QVERIFY(hints[0].text.startsWith(QStringLiteral("Bath opens to the kitchen")));
        // A second door in the same stretch isn't added.
        QVERIFY(!addDoorBetween(p, kitchen, bath));
    }

    void readoutsAndGuides()
    {
        Project p;
        drawRoom(p, rect(0, 0, ft(20), ft(20)), false);
        Fixture f = p.makeFixture(FixtureKind::Island, {ft(10), ft(10)}, {0, -1});
        const auto r = distanceReadouts(p, p.activeLevel(), f.outline());
        QCOMPARE(r.size(), size_t(4));
        const double half = p.defaults.exteriorWallThickness / 2;
        for (const Readout &d : r)
            QVERIFY(d.length() > ft(5) && d.length() < ft(10) - half);
        // Smart guide: a window on the north wall lines up with one on the south wall.
        const Wall *south = nullptr, *north = nullptr;
        for (const Wall &w : p.walls()) {
            if (std::abs(w.start.y) < 1 && std::abs(w.end.y) < 1)
                south = &w;
            if (std::abs(w.start.y - ft(20)) < 1 && std::abs(w.end.y - ft(20)) < 1)
                north = &w;
        }
        Opening s = p.makeOpening(south->id, OpeningKind::Window, ft(6));
        p.addOpening(s);
        Opening n = p.makeOpening(north->id, OpeningKind::Window, 0);
        const Vec2 dir = (north->end - north->start).normalized();
        const double target = dot(Vec2{ft(6), ft(20)} - north->start, dir);
        const auto g = openingGuide(p, *north, n, target + in(3), in(6));
        QVERIFY(g);
        QVERIFY(std::abs(g->offset - target) < 0.01);
        QVERIFY(!openingGuide(p, *north, n, target + ft(2), in(6)));
        QCOMPARE(*commonWindowHead(p, p.activeLevel()), s.sill + s.height);
    }

    void evenlySpacedWindows()
    {
        Project p;
        Wall w = p.makeWall({0, 0}, {ft(20), 0});
        p.addWall(w);
        Opening like = p.makeOpening(w.id, OpeningKind::Window, 0);
        like.width = in(36);
        const auto ids = spaceOpeningsEvenly(p, w.id, 3, like, true);
        QCOMPARE(ids.size(), size_t(3));
        // Equal gaps: (240 - 108) / 4 = 33".
        QVERIFY(std::abs(p.opening(ids[0])->offset - in(33 + 18)) < 0.1);
        QVERIFY(std::abs(p.opening(ids[1])->offset - in(120)) < 0.1);
        QVERIFY(spaceOpeningsEvenly(p, w.id, 9, like, true).empty());  // don't fit
    }

    void checkerFindsAndFixes()
    {
        Project p;
        const Id r = drawRoom(p, rect(0, 0, ft(12), ft(12)), false);
        // Remove one wall: the room isn't closed and has no door.
        p.removeWall(p.walls().back().id);
        // A door whose header can't fit under a 7' wall.
        Wall low = p.makeWall({ft(30), 0}, {ft(40), 0});
        low.height = in(84);
        p.addWall(low);
        Opening d = p.makeOpening(low.id, OpeningKind::Door, ft(5));
        p.addOpening(d);
        // Two cabinets on top of each other.
        Fixture a = p.makeFixture(FixtureKind::BaseCabinet, {ft(6), ft(6)}, {0, -1});
        Fixture b = p.makeFixture(FixtureKind::BaseCabinet, {ft(6) + in(10), ft(6)}, {0, -1});
        p.addFixture(a), p.addFixture(b);
        auto issues = checkDrafting(p);
        auto find = [&](IssueFix fix) {
            for (const PlanIssue &i : issues)
                if (i.fix == fix)
                    return i;
            return PlanIssue{};
        };
        QVERIFY(find(IssueFix::BuildRoomWalls).ids == std::vector<Id>{r});
        QVERIFY(find(IssueFix::LowerOpening).ids == std::vector<Id>{d.id});
        QCOMPARE(find(IssueFix::MoveFixture).ids.size(), size_t(2));
        for (IssueFix fix : {IssueFix::BuildRoomWalls, IssueFix::LowerOpening, IssueFix::MoveFixture})
            QVERIFY(fixDraftingIssue(p, find(fix)));
        issues = checkDrafting(p);
        QCOMPARE(find(IssueFix::BuildRoomWalls).fix, IssueFix::None);
        QCOMPARE(find(IssueFix::LowerOpening).fix, IssueFix::None);
        QCOMPARE(find(IssueFix::MoveFixture).fix, IssueFix::None);
    }
};

QTEST_GUILESS_MAIN(TestDrafting)
#include "test_drafting.moc"
