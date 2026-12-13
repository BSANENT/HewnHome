// Plan reuse: mirroring the whole house, the plan library, print presets and kitchen finishes.
#include "cabinets.h"
#include "drafting.h"
#include "editing.h"
#include "layout.h"
#include "library.h"
#include "model.h"
#include "planassist.h"
#include "units.h"

#include <QTemporaryDir>
#include <QTest>

using namespace hewn;

namespace {
double ft(double f) { return units::feet(f); }

Polygon rect(double x0, double y0, double x1, double y1) { return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; }

Id drawRoom(Project &p, const Polygon &b, RoomType type, const QString &name)
{
    Room r = p.makeRoom(b);
    r.type = type;
    r.name = name;
    p.addRoom(r);
    for (size_t i = 0; i < b.size(); ++i)
        for (const auto &[s, e] : uncoveredStretches(p, b[i], b[(i + 1) % b.size()]))
            p.addWall(p.makeWall(s, e));
    return r.id;
}

// A 40' x 28' house: a kitchen on the left, a bedroom and a bath on the right, a door and stairs.
Project house()
{
    Project p;
    drawRoom(p, rect(0, 0, ft(16), ft(28)), RoomType::Kitchen, QStringLiteral("Kitchen"));
    drawRoom(p, rect(ft(16), ft(10), ft(40), ft(28)), RoomType::Bedroom, QStringLiteral("Bedroom"));
    drawRoom(p, rect(ft(16), 0, ft(40), ft(10)), RoomType::Bathroom, QStringLiteral("Bath"));
    const Wall *south = nullptr;
    for (const Wall &w : p.walls())
        if (std::abs(w.start.y) < 1 && std::abs(w.end.y) < 1 && std::min(w.start.x, w.end.x) < 1)
            south = &w;
    Opening d = p.makeOpening(south->id, OpeningKind::Door, ft(4));
    p.addOpening(d);
    Stair s = p.makeStair({ft(2), ft(20)}, {1, 0});
    p.addStair(s);
    return p;
}
} // namespace

class TestLibrary : public QObject {
    Q_OBJECT
private slots:
    void mirrorFlipsTheWholeHouse()
    {
        Project p = house();
        const Project before = p;
        mirrorWholePlan(p, true);
        // The kitchen was on the left (x 0..16): now on the right (24..40).
        for (const Room &r : p.rooms())
            if (r.name == QLatin1String("Kitchen")) {
                const Vec2 c = centroid(r.boundary);
                QVERIFY(c.x > ft(24));
                QVERIFY(r.area() > 0);  // still counter-clockwise
            }
        QVERIFY(p.stairs().front().direction.x < -0.99);
        QVERIFY(p.stairs().front().start.x > ft(37));
        QCOMPARE(p.openings().front().swingFlipped, !before.openings().front().swingFlipped);
        // Twice is back where it started.
        mirrorWholePlan(p, true);
        for (size_t i = 0; i < p.walls().size(); ++i) {
            QVERIFY(distance(p.walls()[i].start, before.walls()[i].start) < 0.01);
            QVERIFY(distance(p.walls()[i].end, before.walls()[i].end) < 0.01);
        }
        QCOMPARE(p.openings().front().swingFlipped, before.openings().front().swingFlipped);
        QCOMPARE(p.rooms().front().boundary.size(), before.rooms().front().boundary.size());
        for (size_t i = 0; i < p.rooms().front().boundary.size(); ++i)
            QVERIFY(distance(p.rooms().front().boundary[i], before.rooms().front().boundary[i]) < 0.01);
    }

    void mirrorKeepsTheRoofPlaneEave()
    {
        Project p = house();
        CustomRoofPlane r;
        r.outline = rect(0, 0, ft(16), ft(10));
        r.baseEdge = 1;  // the east edge, x = 16
        p.roofPlanes.push_back(r);
        mirrorWholePlan(p, true);
        const CustomRoofPlane &m = p.roofPlanes.front();
        const Vec2 a = m.outline[size_t(m.baseEdge)], b = m.outline[(size_t(m.baseEdge) + 1) % m.outline.size()];
        // East edge at 16 mirrors to x = 40 - 16 = 24.
        QVERIFY(std::abs(a.x - ft(24)) < 1 && std::abs(b.x - ft(24)) < 1);
        QVERIFY(signedArea(m.outline) > 0);
    }

    void libraryRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Project p = house();
        p.info.owner = QStringLiteral("Smith");
        p.info.address = QStringLiteral("12 Oak Lane");
        const LibraryPlan facts = describePlan(p);
        QCOMPARE(facts.bedrooms, 1);
        QCOMPARE(facts.baths, 1.0);
        QCOMPARE(facts.floors, 1);
        QVERIFY(facts.width > ft(40) && facts.width < ft(41));
        const QString path = saveToLibrary(p, dir.path(), QStringLiteral("Oak Lane ranch"), QStringLiteral("Our best seller"));
        QVERIFY(!path.isEmpty());
        const auto plans = listLibrary(dir.path());
        QCOMPARE(plans.size(), size_t(1));
        QCOMPARE(plans.front().name, QStringLiteral("Oak Lane ranch"));
        QCOMPARE(plans.front().description, QStringLiteral("Our best seller"));
        QCOMPARE(plans.front().bedrooms, 1);
        QVERIFY(plans.front().summary().contains(QLatin1String("1 bed")));
        Project fresh;
        QVERIFY(startFromLibrary(plans.front(), fresh));
        QCOMPARE(fresh.walls().size(), p.walls().size());
        QVERIFY(fresh.info.owner.isEmpty());
        QVERIFY(fresh.info.address.isEmpty());
        QVERIFY(removeFromLibrary(plans.front()));
        QVERIFY(listLibrary(dir.path()).empty());
    }

    void printPresets()
    {
        Project p = house();
        auto has = [](const std::vector<PlanSheet> &v, SheetKind k) {
            return std::any_of(v.begin(), v.end(), [k](const PlanSheet &s) { return s.kind == k && s.include; });
        };
        const auto permit = presetSheets(p, PrintPreset::Permit);
        QVERIFY(has(permit, SheetKind::Floor));
        QVERIFY(has(permit, SheetKind::Elevations));
        QVERIFY(!has(permit, SheetKind::Picture3D));
        QVERIFY(!has(permit, SheetKind::Materials));
        const auto client = presetSheets(p, PrintPreset::Client);
        QVERIFY(has(client, SheetKind::Floor));
        QVERIFY(!has(client, SheetKind::Framing));
        QVERIFY(!has(client, SheetKind::Details));
        // Ticked sheets come first.
        bool seenOff = false;
        for (const PlanSheet &s : client) {
            QVERIFY(!(seenOff && s.include));
            seenOff = seenOff || !s.include;
        }
    }

    void layoutPresetsRenumber()
    {
        Project p = house();
        LayoutSettings s;
        const auto all = defaultLayoutSheets(p, s);
        const auto framing = presetLayoutSheets(p, s, PrintPreset::Framing);
        const auto client = presetLayoutSheets(p, s, PrintPreset::Client);
        QVERIFY(!framing.empty() && framing.size() < all.size());
        QVERIFY(!client.empty() && client.size() < all.size());
        // No gaps: A1, A2, ... within each letter.
        for (const auto &set : {framing, client}) {
            std::map<QString, int> count;
            for (const LayoutSheet &sh : set) {
                const QString prefix = sh.number.left(1);
                QCOMPARE(sh.number.mid(1).toInt(), ++count[prefix]);
            }
        }
        for (const LayoutSheet &sh : client)
            for (const LayoutView &v : sh.views)
                QVERIFY(v.kind != LayoutViewKind::Framing && v.kind != LayoutViewKind::Foundation);
    }

    void kitchenFinishes()
    {
        Project p = house();
        const Id kitchen = p.rooms().front().id;
        QVERIFY(generateKitchen(p, kitchen, KitchenShape::LShape, false).ok);
        KitchenFinish k;
        k.style = CabinetStyle::Slab;
        k.counter = CounterKind::Granite;
        k.edge = CounterEdge::Ogee;
        k.backsplash = Backsplash::FullHeight;
        k.crown = true;
        k.lightRail = true;
        QVERIFY(applyKitchenFinish(p, kitchen, k) > 5);
        const KitchenFinish now = kitchenFinishOf(p, kitchen);
        QCOMPARE(now.style, CabinetStyle::Slab);
        QCOMPARE(now.counter, CounterKind::Granite);
        QCOMPARE(now.edge, CounterEdge::Ogee);
        QVERIFY(now.crown && now.lightRail);
        QCOMPARE(applyKitchenFinish(p, kitchen, k), 0);  // nothing left to change
    }
};

QTEST_MAIN(TestLibrary)
#include "test_library.moc"
