// Plan helpers: wall heights by room, bearing walls, bump-outs, plumbing walls,
// windows by side, headers and bracing, swings, stacking, stairs, kitchen and
// bath layouts, clearances, annotation and the print checks.
#include "drafting.h"
#include "editing.h"
#include "fixtures.h"
#include "model.h"
#include "planassist.h"
#include "units.h"

#include <QTest>

using namespace hewn;

namespace {
double ft(double f) { return units::feet(f); }
double in(double i) { return units::inches(i); }

Polygon rect(double x0, double y0, double x1, double y1) { return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; }

// What the Room tool does: the room, then walls along any side that has none.
Id drawRoom(Project &p, const Polygon &drawn, RoomType type = RoomType::Unset, const QString &name = {})
{
    Room r = p.makeRoom(drawn);
    r.type = type;
    if (!name.isEmpty())
        r.name = name;
    p.addRoom(r);
    for (size_t i = 0; i < drawn.size(); ++i)
        for (const auto &[s, e] : uncoveredStretches(p, drawn[i], drawn[(i + 1) % drawn.size()]))
            p.addWall(p.makeWall(s, e));
    return r.id;
}

// A 40' x 28' house split into two rooms by an interior wall at x = 16'.
struct TwoRooms {
    Project p;
    Id left = 0, right = 0;
    TwoRooms()
    {
        // Drawn as one 40' x 28' box, then split 16' in from the left side.
        drawRoom(p, rect(0, 0, ft(40), ft(28)));
        splitRoomAt(p, p.rooms().front().id, 3, ft(16));
        for (const Room &r0 : std::vector<Room>(p.rooms())) {
            Room r = r0;
            const bool isLeft = centroid(r.boundary).x < ft(16);
            r.type = isLeft ? RoomType::Living : RoomType::Bedroom;
            r.name = isLeft ? QStringLiteral("Great room") : QStringLiteral("Bedroom");
            p.replaceRoom(r);
            (isLeft ? left : right) = r.id;
        }
    }
};

const Wall *wallAlong(const Project &p, Vec2 a, Vec2 b)
{
    for (const Wall &w : p.walls())
        if (stretchAlongWall(w, a, b, 1.0))
            return &w;
    return nullptr;
}

bool overlaps(const Fixture &a, const Fixture &b)
{
    // Axis-aligned footprints (the generators only place square to the walls).
    auto box = [](const Fixture &f) {
        double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
        for (Vec2 v : f.outline())
            x0 = std::min(x0, v.x), y0 = std::min(y0, v.y), x1 = std::max(x1, v.x), y1 = std::max(y1, v.y);
        return std::array<double, 4>{x0, y0, x1, y1};
    };
    const auto A = box(a), B = box(b);
    const double e = 1.0;
    return A[0] < B[2] - e && B[0] < A[2] - e && A[1] < B[3] - e && B[1] < A[3] - e;
}

bool onFloor(const Fixture &f) { return f.elevation < in(12); }
} // namespace

class TestPlanAssist : public QObject {
    Q_OBJECT
private slots:
    void roomWallHeightStepsThePlates()
    {
        TwoRooms t;
        Project &p = t.p;
        const double usual = usualWallHeight(p, p.activeLevel());
        QVERIFY(usual > in(90));
        const size_t before = p.walls().size();
        QVERIFY(setRoomPlateHeight(p, t.left, ft(12)) > 0);
        // The bottom and top walls ran the full 40': each splits at 16' where the heights differ.
        QCOMPARE(p.walls().size(), before + 2);
        int tall = 0, low = 0;
        for (const Wall &w : p.walls()) {
            const Vec2 mid = (w.start + w.end) * 0.5;
            if (mid.x < ft(16) + 1)
                tall += std::abs(w.height - ft(12)) < 1;  // the great room's walls and the shared wall
            else
                low += std::abs(w.height - usual) < 1;
        }
        QCOMPARE(tall, 4);  // left, two left halves, shared wall
        QCOMPARE(low, 3);   // right, two right halves
        // Back to the usual height: every wall comes down.
        setRoomPlateHeight(p, t.left, 0);
        for (const Wall &w : p.walls())
            QVERIFY(std::abs(w.height - usual) < 1);
    }

    void splitWallMovesOpenings()
    {
        Project p;
        Wall w = p.makeWall({0, 0}, {ft(20), 0});
        p.addWall(w);
        Opening a = p.makeOpening(w.id, OpeningKind::Window, ft(4));
        Opening b = p.makeOpening(w.id, OpeningKind::Window, ft(15));
        p.addOpening(a);
        p.addOpening(b);
        const auto far = splitWallAt(p, w.id, ft(10));
        QVERIFY(far);
        QCOMPARE(p.opening(a.id)->wallId, w.id);
        QCOMPARE(p.opening(b.id)->wallId, *far);
        QVERIFY(std::abs(p.opening(b.id)->offset - ft(5)) < 0.01);
        QVERIFY(!splitWallAt(p, w.id, 0));
    }

    void bearingWallsCarryTheJoists()
    {
        TwoRooms t;
        Project &p = t.p;
        const auto ids = bearingWalls(p, p.activeLevel());
        QVERIFY(!ids.empty());
        // Every exterior wall that bears is square to the framing; walls along the framing don't bear.
        int exterior = 0;
        for (Id id : ids)
            exterior += p.wall(id)->kind == WallKind::Exterior;
        QVERIFY(exterior >= 2);
        QVERIFY(exterior < 4);
    }

    void bumpOutPushesTheWallAndRoom()
    {
        Project p;
        const Id room = drawRoom(p, rect(0, 0, ft(20), ft(14)));
        const Wall *south = wallAlong(p, {ft(5), 0}, {ft(15), 0});
        QVERIFY(south);
        const Id southId = south->id;
        Opening win = p.makeOpening(southId, OpeningKind::Window, ft(10) - south->start.x);
        p.addOpening(win);
        const double areaBefore = std::abs(p.room(room)->area());
        const auto front = bumpOut(p, southId, dot(Vec2{ft(10), 0} - south->start, (south->end - south->start).normalized()), ft(8), ft(2));
        QVERIFY(front);
        const Wall *f = p.wall(*front);
        QVERIFY(f);
        // Out is away from the room: below y = 0.
        QVERIFY(std::abs(f->start.y + ft(2)) < 1 && std::abs(f->end.y + ft(2)) < 1);
        QVERIFY(std::abs(f->length() - ft(8)) < 1);
        // The window moved out with the bump; the room grew by 8' x 2'.
        QCOMPARE(p.opening(win.id)->wallId, *front);
        QVERIFY(std::abs(std::abs(p.room(room)->area()) - areaBefore - ft(8) * ft(2)) < 1e4);
        // Too narrow does nothing.
        QVERIFY(!bumpOut(p, *front, ft(4), in(6), ft(1)));
    }

    void plumbingWallsGo2x6()
    {
        TwoRooms t;
        Project &p = t.p;
        const Wall *shared = wallAlong(p, {ft(16), ft(5)}, {ft(16), ft(20)});
        QVERIFY(shared && shared->kind == WallKind::Interior);
        const double half = shared->thickness / 2;
        Fixture toilet = p.makeFixture(FixtureKind::Toilet, {0, 0}, {1, 0});
        toilet.position = {ft(16) + half + toilet.depth / 2, ft(10)};
        toilet.level = p.activeLevel();
        p.addFixture(toilet);
        QCOMPARE(thinPlumbingWalls(p, p.activeLevel()).size(), size_t(1));
        QCOMPARE(thickenPlumbingWalls(p, p.activeLevel()), 1);
        QVERIFY(std::abs(p.wall(shared->id)->thickness - kPlumbingWallThickness) < 0.01);
        // The toilet moved out with the face of the wall.
        const double grow = (kPlumbingWallThickness - 2 * half) / 2;
        QVERIFY(std::abs(p.fixture(toilet.id)->position.x - (toilet.position.x + grow)) < 0.5);
        QVERIFY(thinPlumbingWalls(p, p.activeLevel()).empty());
    }

    void windowsApplyToAWholeSide()
    {
        Project p;
        drawRoom(p, rect(0, 0, ft(30), ft(24)));
        const Wall *south = wallAlong(p, {ft(5), 0}, {ft(25), 0});
        const Wall *north = wallAlong(p, {ft(5), ft(24)}, {ft(25), ft(24)});
        QVERIFY(south && north);
        Opening door = p.makeOpening(south->id, OpeningKind::Door, ft(15));
        p.addOpening(door);  // the door marks the front
        Opening w1 = p.makeOpening(south->id, OpeningKind::Window, ft(5));
        Opening w2 = p.makeOpening(south->id, OpeningKind::Window, ft(24));
        Opening back = p.makeOpening(north->id, OpeningKind::Window, ft(10));
        for (const Opening &o : {w1, w2, back})
            p.addOpening(o);
        QVERIFY(dot(houseSideFacing(p, HouseSide::Front), Vec2{0, -1}) > 0.9);
        QCOMPARE(windowsOnSide(p, HouseSide::Front).size(), size_t(2));
        QCOMPARE(windowsOnSide(p, HouseSide::Back).size(), size_t(1));
        Opening like;
        like.kind = OpeningKind::Window;
        like.windowStyle = WindowStyle::DoubleHung;
        like.grids = true;
        like.width = in(36);
        like.height = in(60);
        const double head = w1.sill + w1.height;
        QCOMPARE(applyWindowsToSide(p, HouseSide::Front, like, true), 2);
        const Opening *o = p.opening(w1.id);
        QCOMPARE(o->windowStyle, WindowStyle::DoubleHung);
        QVERIFY(o->grids);
        QVERIFY(std::abs(o->width - in(36)) < 0.01 && std::abs(o->sill + o->height - head) < 0.01);
        QVERIFY(!p.opening(back.id)->grids);
    }

    void headersAndBracing()
    {
        Project p;
        drawRoom(p, rect(0, 0, ft(30), ft(24)));
        const Wall *south = wallAlong(p, {ft(5), 0}, {ft(25), 0});
        // A wall of windows: nowhere left for a 48" braced panel in the middle.
        for (int k = 0; k < 5; ++k) {
            Opening w = p.makeOpening(south->id, OpeningKind::Window, ft(3) + k * ft(5.5));
            w.width = in(60);
            p.addOpening(w);
        }
        const auto tags = headerTags(p, p.activeLevel());
        QCOMPARE(tags.size(), size_t(5));
        for (const HeaderTag &t : tags)
            QVERIFY(t.text.contains(QLatin1String("2x")));
        QVERIFY(!bracingCheck(p, p.activeLevel()).empty());
    }

    void doorSwingsCollide()
    {
        Project p;
        drawRoom(p, rect(0, 0, ft(12), ft(10)));
        const Wall *south = wallAlong(p, {ft(2), 0}, {ft(10), 0});
        Opening d = p.makeOpening(south->id, OpeningKind::Door, ft(6) - south->start.x);
        p.addOpening(d);
        QVERIFY(doorSwing(*south, d).size() >= 3);
        QVERIFY(doorSwingConflicts(p, p.activeLevel()).empty());
        // A base cabinet right where the door swings.
        const Polygon swing = doorSwing(*south, d);
        Fixture f = p.makeFixture(FixtureKind::BaseCabinet, centroid(swing), {0, 1});
        f.level = p.activeLevel();
        p.addFixture(f);
        QVERIFY(!doorSwingConflicts(p, p.activeLevel()).empty());
    }

    void upperWallWithNothingUnder()
    {
        Project p;
        drawRoom(p, rect(0, 0, ft(30), ft(24)));
        const Id up = p.addLevelAbove();
        p.setActiveLevel(up);
        drawRoom(p, rect(0, 0, ft(30), ft(24)));
        QVERIFY(stackCheck(p, up).empty());
        // An interior bearing wall upstairs across the middle, nothing below it.
        Wall w = p.makeWall({ft(15), 0}, {ft(15), ft(24)});
        w.level = up;
        p.addWall(w);
        bool flagged = false;
        for (const PlanIssue &i : stackCheck(p, up))
            flagged = flagged || std::find(i.ids.begin(), i.ids.end(), w.id) != i.ids.end();
        // Whether it bears depends on the framing direction; it must not crash and,
        // if it is bearing, it is flagged.
        if (isBearing(p, *p.wall(w.id)))
            QVERIFY(flagged);
    }

    void kitchenLayoutsFit_data()
    {
        QTest::addColumn<int>("shape");
        QTest::addColumn<bool>("island");
        QTest::newRow("one wall") << int(KitchenShape::OneWall) << false;
        QTest::newRow("galley") << int(KitchenShape::Galley) << false;
        QTest::newRow("L + island") << int(KitchenShape::LShape) << true;
        QTest::newRow("U") << int(KitchenShape::UShape) << false;
    }
    void kitchenLayoutsFit()
    {
        QFETCH(int, shape);
        QFETCH(bool, island);
        Project p;
        const Id room = drawRoom(p, rect(0, 0, ft(16), ft(14)), RoomType::Kitchen);
        const Wall *south = wallAlong(p, {ft(2), 0}, {ft(14), 0});
        Opening win = p.makeOpening(south->id, OpeningKind::Window, ft(8) - south->start.x);
        p.addOpening(win);
        const LayoutResult r = generateKitchen(p, room, KitchenShape(shape), island);
        QVERIFY2(r.ok, qPrintable(r.notes.join(QStringLiteral("; "))));
        QVERIFY(r.ids.size() > 4);
        std::vector<const Fixture *> floor;
        bool sink = false, range = false, fridge = false, isl = false;
        for (Id id : r.ids) {
            const Fixture *f = p.fixture(id);
            QVERIFY(f);
            for (Vec2 v : f->outline())
                QVERIFY2(containsPoint(rect(-1, -1, ft(16) + 1, ft(14) + 1), v), "inside the room");
            sink = sink || f->kind == FixtureKind::SinkBase;
            range = range || f->kind == FixtureKind::Range;
            fridge = fridge || f->kind == FixtureKind::Refrigerator;
            isl = isl || f->kind == FixtureKind::Island;
            if (onFloor(*f))
                floor.push_back(f);
        }
        QVERIFY(sink && range && fridge);
        QCOMPARE(isl, island);
        for (size_t i = 0; i < floor.size(); ++i)
            for (size_t j = i + 1; j < floor.size(); ++j)
                QVERIFY2(!overlaps(*floor[i], *floor[j]),
                         qPrintable(QStringLiteral("%1 overlaps %2").arg(fixtureSpec(floor[i]->kind).name, fixtureSpec(floor[j]->kind).name)));
        // Its own aisles are clear.
        for (const ClearanceZone &z : clearanceZones(p, p.activeLevel()))
            QVERIFY2(!z.blocked, qPrintable(QStringLiteral("%1 blocked").arg(fixtureSpec(p.fixture(z.fixture)->kind).name)));
        // Running it again replaces the layout rather than stacking a second one.
        const size_t count = p.fixtures().size();
        generateKitchen(p, room, KitchenShape(shape), island);
        QCOMPARE(p.fixtures().size(), count);
    }

    void bathLayoutsFit_data()
    {
        QTest::addColumn<double>("w");
        QTest::addColumn<double>("h");
        QTest::addColumn<QString>("kind");
        QTest::newRow("half 4x6") << 4.5 << 6.0 << QStringLiteral("half");
        QTest::newRow("5x8") << 5.5 << 8.5 << QStringLiteral("full");
        QTest::newRow("8x10") << 8.5 << 10.5 << QStringLiteral("primary");
        QTest::newRow("10x12") << 10.5 << 12.5 << QStringLiteral("primary");
    }
    void bathLayoutsFit()
    {
        QFETCH(double, w);
        QFETCH(double, h);
        QFETCH(QString, kind);
        Project p;
        const Id room = drawRoom(p, rect(0, 0, ft(w), ft(h)), RoomType::Bathroom);
        // A door near the bottom of the left wall.
        const Wall *west = wallAlong(p, {0, ft(1)}, {0, ft(h - 1)});
        QVERIFY(west);
        Opening d = p.makeOpening(west->id, OpeningKind::Door, 0);
        d.width = in(28);
        const Vec2 dir = (west->end - west->start).normalized();
        d.offset = dot(Vec2{0, ft(h) - in(24)} - west->start, dir);
        p.addOpening(d);
        QVERIFY(bathLayoutName(p, room).contains(kind));
        const LayoutResult r = generateBath(p, room);
        QVERIFY2(r.ok, qPrintable(r.notes.join(QStringLiteral("; "))));
        std::vector<const Fixture *> fx;
        bool toilet = false;
        for (Id id : r.ids) {
            const Fixture *f = p.fixture(id);
            for (Vec2 v : f->outline())
                QVERIFY2(containsPoint(rect(-1, -1, ft(w) + 1, ft(h) + 1), v), qPrintable(fixtureSpec(f->kind).name + " outside"));
            toilet = toilet || f->kind == FixtureKind::Toilet;
            if (onFloor(*f))
                fx.push_back(f);
        }
        QVERIFY(toilet);
        for (size_t i = 0; i < fx.size(); ++i)
            for (size_t j = i + 1; j < fx.size(); ++j)
                QVERIFY2(!overlaps(*fx[i], *fx[j]),
                         qPrintable(QStringLiteral("%1 overlaps %2").arg(fixtureSpec(fx[i]->kind).name, fixtureSpec(fx[j]->kind).name)));
        // Nothing generated sits in the door's swing.
        QVERIFY(doorSwingConflicts(p, p.activeLevel()).empty());
    }

    void clearanceInFrontOfAToilet()
    {
        Project p;
        drawRoom(p, rect(0, 0, ft(5), ft(8)), RoomType::Bathroom);
        Fixture t = p.makeFixture(FixtureKind::Toilet, {0, 0}, {0, 1});
        const double half = p.walls().front().thickness / 2;
        t.position = {ft(2.5), half + t.depth / 2};
        t.level = p.activeLevel();
        p.addFixture(t);
        auto zones = clearanceZones(p, p.activeLevel());
        QVERIFY(!zones.empty());
        QVERIFY(!zones.front().blocked);
        // A vanity right in front of it blocks the 21".
        Fixture v = p.makeFixture(FixtureKind::Vanity, {ft(2.5), t.position.y + t.depth / 2 + in(10)}, {0, -1});
        v.level = p.activeLevel();
        p.addFixture(v);
        zones = clearanceZones(p, p.activeLevel());
        bool blocked = false;
        for (const ClearanceZone &z : zones)
            blocked = blocked || (z.fixture == t.id && z.blocked);
        QVERIFY(blocked);
    }

    void annotateAddsNamesAndDimensions()
    {
        Project p;
        const Id a = drawRoom(p, rect(0, 0, ft(14), ft(12)), RoomType::Bedroom);
        drawRoom(p, rect(ft(14), 0, ft(30), ft(12)), RoomType::Kitchen);
        Room r = *p.room(a);
        r.showLabel = false;
        p.replaceRoom(r);
        const AnnotateReport rep = annotatePlan(p, p.activeLevel());
        QVERIFY(rep.labels >= 1);
        QCOMPARE(rep.roomDims, 4);
        QVERIFY(rep.exteriorDims > 0);
        QVERIFY(p.room(a)->showLabel);
        QVERIFY(!rep.summary().isEmpty());
        // Again: room dimensions are replaced, not doubled.
        const size_t n = p.annotations().size();
        annotatePlan(p, p.activeLevel());
        QCOMPARE(p.annotations().size(), n);
    }

    void egressWindows()
    {
        Opening w;
        w.kind = OpeningKind::Window;
        w.windowStyle = WindowStyle::Casement;
        w.width = in(30);
        w.height = in(48);
        w.sill = in(36);
        QVERIFY(meetsEgress(w));
        w.sill = in(48);
        QVERIFY(!meetsEgress(w));  // sill too high
        w.sill = in(30);
        w.windowStyle = WindowStyle::DoubleHung;
        w.width = in(36);
        w.height = in(48);
        QVERIFY(!meetsEgress(w));  // 21" clear high
        w.height = in(60);
        QVERIFY(meetsEgress(w));
        w.windowStyle = WindowStyle::Fixed;
        QVERIFY(!meetsEgress(w));
    }

    void printChecksAndFixes()
    {
        TwoRooms t;
        Project &p = t.p;
        auto has = [&](const QString &word) {
            for (const PlanIssue &i : printChecks(p))
                if (i.text.contains(word))
                    return true;
            return false;
        };
        QVERIFY(has(QStringLiteral("egress")));
        QVERIFY(has(QStringLiteral("smoke")));
        QVERIFY(has(QStringLiteral("outside door")));
        // Click-to-fix the smoke alarm through the whole checker.
        bool fixed = false;
        for (const PlanIssue &i : checkPlan(p))
            if (i.text.contains(QLatin1String("smoke")))
                fixed = fixPlanIssue(p, i);
        QVERIFY(fixed);
        QVERIFY(!has(QStringLiteral("smoke")));
        // A hidden layer is flagged and shown again.
        p.setLayerVisible(p.dimensionLayer(), false);
        for (const PlanIssue &i : printChecks(p))
            if (i.text.contains(QLatin1String("hidden")))
                QVERIFY(fixPlanIssue(p, i));
        QVERIFY(p.isLayerVisible(p.dimensionLayer()));
    }
};

QTEST_MAIN(TestPlanAssist)
#include "test_planassist.moc"
