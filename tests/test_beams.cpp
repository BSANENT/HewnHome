// Beams in the floors over a storey: joist spans with and without them,
// sizing from the load, posts and what carries them down, the plan check's
// fix, saving, the materials list, the 3D model and the two-story template.
#include "beams.h"
#include "costs.h"
#include "foundation.h"
#include "framing.h"
#include "materials.h"
#include "mesh.h"
#include "model.h"
#include "planassist.h"
#include "serialization.h"
#include "templates.h"
#include "units.h"

#include <QtTest>

using namespace hewn;

namespace {
double ft(double f) { return units::feet(f); }
double in(double i) { return units::inches(i); }

void addBox(Project &p, Id level, double x0, double y0, double x1, double y1)
{
    const Polygon outline{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    for (size_t i = 0; i < outline.size(); ++i) {
        Wall w = p.makeWall(outline[i], outline[(i + 1) % outline.size()]);
        w.level = level;
        p.addWall(w);
    }
}

// A 36' x 26' two-story box with no walls inside: the upstairs joists span the whole 26'.
Project openBox()
{
    Project p;
    const Id first = p.levels().front().id;
    addBox(p, first, 0, 0, ft(36), ft(26));
    const Id second = p.addLevelAbove();
    addBox(p, second, 0, 0, ft(36), ft(26));
    return p;
}
} // namespace

class TestBeams : public QObject {
    Q_OBJECT
private slots:
    void openFloorNeedsABeam();
    void sizedFromItsLoad();
    void undersizedAndFixes();
    void postsAndLoadPath();
    void postOnNothingBelow();
    void flushBeamIsDeepEnough();
    void savesAndLoads();
    void materialsAndCosts();
    void meshShowsBeamAndPosts();
    void removedWithItsFloor();
    void twoStoryTemplateHasItsBeam();
};

void TestBeams::openFloorNeedsABeam()
{
    Project p = openBox();
    const Id first = p.levels().front().id;
    // Joists run the short way, 26', with nothing in between.
    const JoistSpan before = longestJoistSpan(p, first);
    QVERIFY(before.valid);
    QCOMPARE(before.direction.y, 1.0);
    QVERIFY(before.span > ft(24.5) && before.span < ft(26));  // between the walls' inside faces
    QVERIFY(!floorJoistsFor(before.span).fits);
    const auto issues = beamIssues(p);
    QCOMPARE(issues.size(), size_t(1));
    QCOMPARE(issues[0].customFix, int(FixAddBeams));
    QVERIFY(overheadFraming(p, first).text.contains(QStringLiteral("too long")));

    // The checker's fix: one beam across the middle, posts at most 16' apart.
    QVERIFY(fixPlanIssue(p, issues[0]));
    QCOMPARE(p.floorBeams.size(), size_t(1));
    const FloorBeam &b = p.floorBeams[0];
    QCOMPARE(b.level, first);
    QVERIFY(std::abs(b.a.y - ft(13)) < in(1) && std::abs(b.b.y - ft(13)) < in(1));
    QCOMPARE(b.posts.size(), size_t(2));  // 36' in three 12' spans
    const JoistSpan after = longestJoistSpan(p, first);
    QVERIFY(after.span < ft(13));
    QCOMPARE(floorJoistsFor(after.span).name, QStringLiteral("2x10"));
    QVERIFY(beamIssues(p).empty());
    QVERIFY(overheadFraming(p, first).text.contains(QStringLiteral("beam B1")));
    // Nothing more to add.
    QCOMPARE(addBeamsForLongSpans(p, first), 0);
}

void TestBeams::sizedFromItsLoad()
{
    Project p = openBox();
    const Id first = p.levels().front().id;
    const Id id = addFloorBeam(p, first, {0, ft(13)}, {ft(36), ft(13)});
    // Both ends on the outside walls: no posts yet, one 36' span.
    QVERIFY(floorBeam(p, id)->posts.empty());
    BeamDesign d = designBeam(p, *floorBeam(p, id));
    QVERIFY(d.valid);
    QCOMPARE(d.mark, QStringLiteral("B1"));
    QVERIFY(d.carriesFloor && d.squareToJoists);
    // Half the joists' span each side: about 12' 3" of floor at 50 psf.
    QVERIFY(d.tributary > ft(12) && d.tributary < ft(13));
    QVERIFY(std::abs(d.totalPlf - d.tributary / 304.8 * 50) < 1);
    QCOMPARE(d.supports.size(), size_t(2));
    QVERIFY(std::abs(d.longestSpan - ft(36)) < 1);
    QVERIFY(!d.ok());  // nothing 5 1/2" wide spans 36' under 600 plf
    QVERIFY(!d.undersized.isEmpty());

    addPostsToSpan(p, id, ft(12));
    d = designBeam(p, *floorBeam(p, id));
    QCOMPARE(floorBeam(p, id)->posts.size(), size_t(2));
    QVERIFY(std::abs(d.longestSpan - ft(12)) < 1);
    QVERIFY(d.autoSized);
    QVERIFY(d.ok());
    // The automatic size is the cheapest that works: no built-up lumber that fits a
    // 2x6 wall carries 600 plf over 12', so two plies of 11 7/8" LVL.
    QCOMPARE(d.sizeKey, QStringLiteral("2-lvl11.875"));
    // The reactions add up to the load on it.
    double sum = 0;
    for (const BeamSupport &s : d.supports)
        sum += s.reaction;
    QVERIFY(std::abs(sum - d.totalPlf * 36) < 5);
}

void TestBeams::undersizedAndFixes()
{
    Project p = openBox();
    const Id first = p.levels().front().id;
    const Id id = addFloorBeam(p, first, {0, ft(13)}, {ft(36), ft(13)});
    addPostsToSpan(p, id, ft(12));
    floorBeam(p, id)->size = QStringLiteral("2-2x8");
    BeamDesign d = designBeam(p, *floorBeam(p, id));
    QVERIFY(!d.ok());
    QVERIFY(!d.needs.isEmpty());
    PlanIssue fix;
    for (const PlanIssue &i : beamIssues(p))
        if (i.customFix == FixSizeBeam)
            fix = i;
    QCOMPARE(fix.ids, std::vector<Id>{id});
    QVERIFY(fixPlanIssue(p, fix));
    QVERIFY(floorBeam(p, id)->size.isEmpty());
    QVERIFY(designBeam(p, *floorBeam(p, id)).ok());
}

void TestBeams::postsAndLoadPath()
{
    Project p = openBox();
    const Id first = p.levels().front().id;
    // From the west wall out to the middle of the room: the free end gets a post.
    const Id id = addFloorBeam(p, first, {0, ft(13)}, {ft(14), ft(13)});
    const FloorBeam &b = *floorBeam(p, id);
    QCOMPARE(b.posts, std::vector<double>{ft(14)});
    const BeamDesign d = designBeam(p, b);
    QCOMPARE(d.supports.size(), size_t(2));
    QVERIFY(d.supports[0].wall && !d.supports[1].wall);
    QVERIFY(d.supports[0].studs >= 2);
    // On the outside wall it goes down the foundation; the post gets its own footing.
    QCOMPARE(d.supports[0].pad, 0.0);
    QVERIFY(d.supports[1].pad >= ft(2));
    QVERIFY(d.supports[1].onFoundation && d.supports[1].belowOk);
    // Floor to the underside of the dropped beam, under the joists over the floor.
    QVERIFY(std::abs(d.supports[1].postHeight - (d.top - d.depth)) < 1);
    QVERIFY(d.supports[1].postHeight > ft(7));
    QVERIFY(d.problems.isEmpty());
    // A beam with a free end and no post is flagged, and the fix puts one there.
    floorBeam(p, id)->posts.clear();
    PlanIssue fix;
    for (const PlanIssue &i : beamIssues(p))
        if (i.customFix == FixBeamPosts)
            fix = i;
    QVERIFY(fix.text.contains(QStringLiteral("far end")));
    QVERIFY(fixPlanIssue(p, fix));
    QCOMPARE(floorBeam(p, id)->posts.size(), size_t(1));
    // Running it to the walls takes it across the house; the end post goes.
    extendFloorBeamToWalls(p, id);
    QVERIFY(distance(floorBeam(p, id)->b, {ft(36), ft(13)}) < in(4));
    QVERIFY(floorBeam(p, id)->posts.empty());
}

void TestBeams::postOnNothingBelow()
{
    // A three-storey box: a beam in the third floor with a post on the second
    // floor that has nothing under it on the first.
    Project p = openBox();
    const Id second = p.levels()[1].id;
    const Id third = p.addLevelAbove();
    addBox(p, third, 0, 0, ft(36), ft(26));
    const Id id = addFloorBeam(p, second, {0, ft(13)}, {ft(14), ft(13)});
    const BeamDesign d = designBeam(p, *floorBeam(p, id));
    QVERIFY(!d.supports.back().belowOk);
    QVERIFY(!d.problems.isEmpty());
    // A beam under it on the first floor carries it.
    addFloorBeam(p, p.levels().front().id, {0, ft(13)}, {ft(36), ft(13)});
    QVERIFY(designBeam(p, *floorBeam(p, id)).supports.back().belowOk);
}

void TestBeams::flushBeamIsDeepEnough()
{
    Project p = openBox();
    const Id first = p.levels().front().id;
    const Id id = addFloorBeam(p, first, {0, ft(13)}, {ft(36), ft(13)}, true);
    addPostsToSpan(p, id, ft(8));
    const BeamDesign d = designBeam(p, *floorBeam(p, id));
    QVERIFY(d.ok());
    QVERIFY(d.depth >= d.joistDepth - 1.0);
    // Flush: level with the tops of the joists under the subfloor.
    const Level &second = p.levels()[1];
    QVERIFY(std::abs(d.top - (second.elevation - p.foundation.subfloorThickness)) < 1);
    // A dropped beam hangs under them.
    floorBeam(p, id)->flush = false;
    const BeamDesign dropped = designBeam(p, *floorBeam(p, id));
    QVERIFY(std::abs(dropped.top - (d.top - d.joistDepth)) < 1);
    // A flush beam shallower than the joists is flagged.
    floorBeam(p, id)->flush = true;
    floorBeam(p, id)->size = QStringLiteral("3-2x8");
    QVERIFY(designBeam(p, *floorBeam(p, id)).problems.join(' ').contains(QStringLiteral("flush")));
}

void TestBeams::savesAndLoads()
{
    Project p = openBox();
    const Id first = p.levels().front().id;
    const Id id = addFloorBeam(p, first, {0, ft(13)}, {ft(20), ft(13)}, true);
    floorBeam(p, id)->size = QStringLiteral("3-lvl11.875");
    floorBeam(p, id)->postKind = BeamPostKind::SteelColumn;
    addBeamPost(p, id, ft(10));
    Project q;
    QVERIFY(fromJson(toJson(p), q));
    QCOMPARE(q.floorBeams.size(), size_t(1));
    const FloorBeam &b = q.floorBeams[0];
    QCOMPARE(b.level, q.levels().front().id);
    QVERIFY(distance(b.b, {ft(20), ft(13)}) < 0.01);
    QCOMPARE(b.size, QStringLiteral("3-lvl11.875"));
    QVERIFY(b.flush);
    QCOMPARE(b.postKind, BeamPostKind::SteelColumn);
    QCOMPARE(b.posts.size(), size_t(2));  // the free end's and the one added
    QVERIFY(q.floorBeams[0].id != 0);
}

void TestBeams::materialsAndCosts()
{
    Project p = openBox();
    const Id first = p.levels().front().id;
    const Id a = addFloorBeam(p, first, {0, ft(13)}, {ft(36), ft(13)});
    addPostsToSpan(p, a, ft(12));
    const Id b = addFloorBeam(p, first, {0, ft(6)}, {ft(18), ft(6)}, true);
    floorBeam(p, b)->size = QStringLiteral("3-2x10");
    const auto lines = materialsList(p);
    auto find = [&](const QString &start) {
        for (const MaterialLine &l : lines)
            if (l.item.startsWith(start))
                return l;
        return MaterialLine{};
    };
    QVERIFY(find(QStringLiteral("LVL, 1 3/4\" x 11 7/8\"")).quantity >= 2 * 36);
    QCOMPARE(find(QStringLiteral("2x10 x 20' beam plies")).quantity, 3.0);
    // Two posts under the first, one at the free end of the second.
    QCOMPARE(find(QStringLiteral("6x6 x ")).quantity, 3.0);
    QCOMPARE(find(QStringLiteral("Post caps, 6x6")).quantity, 3.0);
    QVERIFY(find(QStringLiteral("Concrete mix, 80 lb")).quantity > 0);
    QVERIFY(find(QStringLiteral("2x10 joist hangers")).quantity > 20);
    QVERIFY(find(QStringLiteral("2x6 x 10' studs, beam bearing")).quantity >= 6);  // three ends on walls
    // Priced in the estimate.
    for (const MaterialLine &l : lines)
        if (l.item.contains(QStringLiteral("beam plies")) || l.item.startsWith(QStringLiteral("LVL")) || l.item.startsWith(QStringLiteral("6x6 x ")))
            QVERIFY2(typicalUnitPrice(l) > 0, qPrintable(l.item));
}

void TestBeams::meshShowsBeamAndPosts()
{
    Project p = openBox();
    const Id first = p.levels().front().id;
    MeshOptions framing;
    framing.framing = true;
    auto count = [](const Mesh &m, Surface s) {
        return std::count_if(m.triangles.begin(), m.triangles.end(), [s](const Triangle &t) { return t.surface == s; });
    };
    const auto lumber = count(buildMesh(p, 0, framing), Surface::Lumber);
    const auto ceiling = count(buildMesh(p), Surface::Ceiling);
    const Id id = addFloorBeam(p, first, {0, ft(13)}, {ft(14), ft(13)});
    QCOMPARE(count(buildMesh(p, 0, framing), Surface::Lumber), lumber + 24);  // the beam and its post
    // Finished: the dropped beam comes through the ceiling, cased in drywall.
    QVERIFY(count(buildMesh(p), Surface::Ceiling) > ceiling);
    floorBeam(p, id)->flush = true;
    floorBeam(p, id)->size = QStringLiteral("2-lvl9.25");  // as deep as the 2x10s: nothing shows below
    QCOMPARE(count(buildMesh(p), Surface::Ceiling), ceiling);
}

void TestBeams::removedWithItsFloor()
{
    Project p = openBox();
    const Id second = p.levels()[1].id;
    const Id third = p.addLevelAbove();
    addBox(p, third, 0, 0, ft(36), ft(26));
    addFloorBeam(p, second, {0, ft(13)}, {ft(36), ft(13)});
    addFloorBeam(p, p.levels().front().id, {0, ft(13)}, {ft(36), ft(13)});
    QVERIFY(p.removeLevel(second));
    QCOMPARE(p.floorBeams.size(), size_t(1));
    QVERIFY(removeFloorBeam(p, p.floorBeams[0].id));
    QVERIFY(p.floorBeams.empty());
}

void TestBeams::twoStoryTemplateHasItsBeam()
{
    const Project p = buildTemplate(StarterTemplate::TwoStory);
    const Id first = p.levels().front().id;
    QCOMPARE(p.floorBeams.size(), size_t(1));
    const FloorBeam &b = p.floorBeams[0];
    const BeamDesign d = designBeam(p, b);
    // Across the open living and dining room on the line of the kitchen wall,
    // from the west wall to the end of the kitchen wall.
    QVERIFY(std::abs(b.a.y - b.b.y) < 1);
    QVERIFY(std::abs(b.a.y - ft(13)) < in(4));
    QVERIFY(d.length > ft(13) && d.length < ft(14.5));
    QCOMPARE(d.supports.size(), size_t(2));
    QVERIFY(d.supports[0].wall && d.supports[1].wall);
    QVERIFY(d.ok());
    QVERIFY(d.problems.isEmpty());
    QVERIFY(longestJoistSpan(p, first).span < ft(13));
    QVERIFY(beamIssues(p).empty());
    QVERIFY(overheadFraming(p, first).text.startsWith(QStringLiteral("2x10 floor joists")));
    for (const PlanIssue &i : checkPlan(p))
        QVERIFY2(i.category != QStringLiteral("Structure") || !i.text.contains(QStringLiteral("joists")), qPrintable(i.text));
}

QTEST_GUILESS_MAIN(TestBeams)
#include "test_beams.moc"
