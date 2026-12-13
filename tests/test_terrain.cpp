// Houses on a slope: walkout basements (the ground, stepped walls and footings,
// notes and materials) and split levels (their own foundation wings).
#include "foundation.h"
#include "grading.h"
#include "materials.h"
#include "mesh.h"
#include "model.h"
#include "serialization.h"
#include "site.h"
#include "terrain.h"
#include "units.h"

#include <QtTest>

using namespace hewn;

namespace {

double ft(double f) { return units::feet(f); }

void addBox(Project &p, Id level, double x0, double y0, double x1, double y1)
{
    const Polygon outline{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    for (size_t i = 0; i < outline.size(); ++i) {
        Wall w = p.makeWall(outline[i], outline[(i + 1) % outline.size()]);
        w.level = level;
        p.addWall(w);
    }
    Room r = p.makeRoom(outline, QStringLiteral("Living"));
    r.level = level;
    p.addRoom(r);
}

Project walkoutHouse(Walkout side = Walkout::Back)
{
    Project p;
    addBox(p, p.levels().front().id, 0, 0, ft(40), ft(28));
    p.foundation.kind = FoundationKind::Basement;
    p.foundation.walkout = side;
    p.site.placed = true;  // the front faces the street, down the plan
    p.site.lotCorner = {-ft(15), -ft(30)};
    return p;
}

double total(const std::vector<MaterialLine> &lines, const QString &item, const QString &noteHas = {})
{
    double q = 0;
    for (const MaterialLine &l : lines)
        if (l.item == item && (noteHas.isEmpty() || l.note.contains(noteHas)))
            q += l.quantity;
    return q;
}

} // namespace

class TestTerrain : public QObject {
    Q_OBJECT
private slots:
    void levelGroundWithoutWalkout()
    {
        Project p = walkoutHouse(Walkout::None);
        QVERIFY(!houseGround(p).on);
        QVERIFY(foundationRuns(p, foundationPlan(p)).empty());
        QVERIFY(!walkoutInfo(p).on);
        // Only basements walk out.
        p = walkoutHouse();
        p.foundation.kind = FoundationKind::Crawlspace;
        QVERIFY(!houseGround(p).on);
    }

    void groundFallsToTheWalkout()
    {
        const Project p = walkoutHouse();
        const FloorSystem fs = floorSystem(p);
        const GroundSlope g = houseGround(p);
        QVERIFY(g.on);
        // The back is up the plan (+y) on a placed lot.
        QVERIFY(g.down.y > 0.9);
        QCOMPARE(g.z0, fs.grade);
        QCOMPARE(g.z1, fs.slabTop - p.foundation.walkoutSlabAboveGrade);
        // The front corners are at the usual grade, the back at the walkout's, the middle between.
        QCOMPARE(g.at({0, -ft(1)}), fs.grade);
        QVERIFY(std::abs(g.at({ft(20), ft(30)}) - g.z1) < 1);
        const double mid = g.at({ft(40), ft(14)});
        QVERIFY(mid < g.z0 && mid > g.z1);
    }

    void wallsAndFootingsStepDown()
    {
        const Project p = walkoutHouse();
        const FoundationPlan plan = foundationPlan(p);
        const FloorSystem fs = floorSystem(p);
        const std::vector<FoundationRun> runs = foundationRuns(p, plan);
        QVERIFY(runs.size() > 4);  // the two sides step
        double length = 0, lowestTop = 1e9, lowestFooting = 1e9;
        for (const FoundationRun &r : runs) {
            length += distance(r.a, r.b);
            // Concrete at least 8" over the grade (or at the slab), never over the sill.
            QVERIFY(r.wallTop <= fs.wallTop + 0.5);
            QVERIFY(r.wallTop >= std::min(fs.wallTop, r.grade + units::inches(8)) - 0.5 || r.wallTop >= fs.slabTop - 0.5);
            // Footings below the frost line.
            QVERIFY(r.footingBottom <= r.grade - p.foundation.frostDepth + 0.5);
            QCOMPARE(r.footingTop - r.footingBottom, p.foundation.footingDepth);
            lowestTop = std::min(lowestTop, r.wallTop);
            lowestFooting = std::min(lowestFooting, r.footingBottom);
        }
        QVERIFY(std::abs(length - plan.perimeter) < 5);
        // At the walkout the wall is a short stem near the slab, with a framed wall on it,
        // and its footing is deeper than the basement's to stay below the frost.
        QVERIFY(lowestTop < fs.slabTop + ft(1.5));
        QVERIFY(lowestFooting < fs.footingBottom);
        const WalkoutInfo info = walkoutInfo(p);
        QVERIFY(info.on);
        QCOMPARE(info.side, QStringLiteral("back"));
        QVERIFY(info.steps >= 4);
        QVERIFY(info.exposed >= ft(40));  // the whole back wall at least
        QVERIFY(info.fall > ft(6));
    }

    void notesMaterialsAndMesh()
    {
        const Project level = walkoutHouse(Walkout::None);
        const Project p = walkoutHouse();
        const QStringList notes = foundationNotes(p, foundationPlan(p));
        QVERIFY(notes.join('\n').contains(QStringLiteral("Walkout basement to the back")));
        QVERIFY(notes.join('\n').contains(QStringLiteral("R403.1.5")));
        // Less concrete wall where the ground is low, a framed wall there, and form steps.
        const auto flat = materialsList(level), walk = materialsList(p);
        QVERIFY(total(walk, QStringLiteral("Ready-mix concrete, 3000 psi")) < total(flat, QStringLiteral("Ready-mix concrete, 3000 psi")));
        QVERIFY(total(walk, QStringLiteral("2x6 x 16' treated sill plate"), QStringLiteral("walkout")) > 0);
        QVERIFY(total(walk, QStringLiteral("Form steps and bulkheads")) > 0);
        QVERIFY(total(walk, QStringLiteral("Damp-proofing, foundation walls")) < total(flat, QStringLiteral("Damp-proofing, foundation walls")));
        // The 3D model carries the slope, and the wall comes down at the back.
        const Mesh m = buildMesh(p);
        QVERIFY(m.slope.on);
        QVERIFY(m.lowestGround() < m.groundZ - ft(6));
        bool siding = false;
        for (const Triangle &t : m.triangles)
            if (t.surface == Surface::Siding && t.p[0].z < floorSystem(p).wallTop - ft(4) && t.p[0].y > ft(27))
                siding = true;
        QVERIFY(siding);
    }

    void savesAndLoads()
    {
        Project p = walkoutHouse(Walkout::Left);
        p.foundation.walkoutSlabAboveGrade = units::inches(4);
        const Id split = addSplitLevel(p, p.levels().front().id, true);
        QVERIFY(split);
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QCOMPARE(q.foundation.walkout, Walkout::Left);
        QCOMPARE(q.foundation.walkoutSlabAboveGrade, units::inches(4));
        bool found = false;
        for (const Level &l : q.levels())
            found = found || (l.split && l.name == QStringLiteral("Upper level"));
        QVERIFY(found);
    }

    void lotSaysWhereToWalkOut()
    {
        Project p = walkoutHouse(Walkout::None);
        QVERIFY(!lotFall(p).known);
        // Corner grades on a 70' x 120' lot: the back is 9' lower than the street.
        p.site.lotWidth = ft(70);
        p.site.lotDepth = ft(120);
        p.site.cornerElevations = {ft(100), ft(100), ft(91), ft(91)};
        const LotFall fall = lotFall(p);
        QVERIFY(fall.known);
        QCOMPARE(fall.low, Walkout::Back);
        QVERIFY(fall.fall > ft(2) && fall.fall < ft(9));
        QVERIFY(fall.text.contains(QStringLiteral("back")));
    }

    void splitLevelWing()
    {
        // A main floor, a lower wing a half flight down beside it, and an upper level over the lower wing.
        Project p;
        const Id main = p.levels().front().id;
        addBox(p, main, 0, 0, ft(30), ft(28));
        const Id lower = addSplitLevel(p, main, false);
        const Id upper = addSplitLevel(p, main, true);
        addBox(p, lower, ft(30), 0, ft(54), ft(28));
        addBox(p, upper, ft(30), 0, ft(54), ft(28));
        QCOMPARE(foundationLevel(p), main);
        QCOMPARE(splitRise(p, main), std::round((p.levels()[1].height / 2) / units::inches(1)) * units::inches(1));
        const std::vector<FoundationWing> wings = foundationWings(p);
        QCOMPARE(wings.size(), size_t(1));  // the upper level sits on the lower one
        const FoundationWing &w = wings.front();
        QCOMPARE(w.level, lower);
        QVERIFY(w.slab);
        QVERIFY(w.floor < 0);
        QVERIFY(w.footingBottom <= w.grade - p.foundation.frostDepth + 0.5);
        // The ground falls toward the lower wing.
        const GroundSlope g = houseGround(p);
        QVERIFY(g.on);
        QVERIFY(g.down.x > 0.9);
        QCOMPARE(g.z1, w.grade);
        QVERIFY(slopeNotes(p).join('\n').contains(QStringLiteral("Lower level (split level)")));
        const auto lines = materialsList(p);
        QVERIFY(total(lines, QStringLiteral("Ready-mix concrete, 3000 psi"), QStringLiteral("Split level")) > 0);
        QVERIFY(!buildMesh(p).empty());
    }
};

QTEST_GUILESS_MAIN(TestTerrain)
#include "test_terrain.moc"
