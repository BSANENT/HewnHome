// Curved walls and curved bays: arcs, flat sections for doors and windows,
// editing, saving, and the roof, framing, 3D and materials over them.
#include "curvedwalls.h"
#include "drafting.h"
#include "editing.h"
#include "framing.h"
#include "materials.h"
#include "planassist.h"
#include "mesh.h"
#include "model.h"
#include "roof.h"
#include "selection.h"
#include "serialization.h"
#include "units.h"

#include <QTest>
#include <cmath>
#include <numbers>

using namespace hewn;

namespace {
double ft(double f) { return units::feet(f); }
double in(double i) { return units::inches(i); }

// A 30' x 20' box of exterior walls with a room inside, on centre lines.
void box(Project &p, double w = ft(30), double d = ft(20))
{
    const Polygon b{{0, 0}, {w, 0}, {w, d}, {0, d}};
    for (size_t i = 0; i < 4; ++i)
        p.addWall(p.makeWall(b[i], b[(i + 1) % 4]));
    Room r = p.makeRoom(b, QStringLiteral("Living"));
    p.addRoom(r);
}

const Wall *wallAlong(const Project &p, Vec2 a, Vec2 b)
{
    for (const Wall &w : p.walls())
        if ((distance(w.start, a) < 1 && distance(w.end, b) < 1) || (distance(w.start, b) < 1 && distance(w.end, a) < 1))
            return &w;
    return nullptr;
}

const Opening *openingOn(const Project &p, Id wall)
{
    for (const Opening &o : p.openings())
        if (o.wallId == wall)
            return &o;
    return nullptr;
}

double maxDeviation(const Project &p, Id curve)
{
    const auto arc = curveArc(p, curve);
    double worst = 0;
    for (const Wall *f : curveFacets(p, curve)) {
        worst = std::max({worst, std::abs(distance(f->start, arc->centre) - arc->radius), std::abs(distance(f->end, arc->centre) - arc->radius)});
        // The facet's middle stands in from the curve by its sagitta.
        const Vec2 m = (f->start + f->end) * 0.5;
        if (!openingOn(p, f->id))
            worst = std::max(worst, arc->radius - distance(m, arc->centre));
    }
    return worst;
}
} // namespace

class TestCurves : public QObject {
    Q_OBJECT

private slots:
    void arcThroughThreePoints()
    {
        // A half circle of radius 10' from (-10', 0) over the top to (10', 0).
        const auto arc = arcThrough({-ft(10), 0}, {0, ft(10)}, {ft(10), 0});
        QVERIFY(arc);
        QVERIFY(distance(arc->centre, {0, 0}) < 0.01);
        QCOMPARE(qRound(arc->radius), qRound(ft(10)));
        QVERIFY(std::abs(std::abs(arc->sweep) - std::numbers::pi) < 1e-9);
        QVERIFY(distance(arc->mid(), {0, ft(10)}) < 0.01);
        QVERIFY(distance(arc->start(), {-ft(10), 0}) < 0.01 && distance(arc->end(), {ft(10), 0}) < 0.01);
        // The other way round, under the chord.
        const auto under = arcThrough({-ft(10), 0}, {0, -ft(10)}, {ft(10), 0});
        QVERIFY(distance(under->mid(), {0, -ft(10)}) < 0.01);
        QVERIFY(arc->sweep * under->sweep < 0);
        // In a line: no arc.
        QVERIFY(!arcThrough({0, 0}, {ft(1), 0}, {ft(2), 0}));
    }

    void arcByBulgeCentreAndSweep()
    {
        // Bulge to the left of a->b (here, up).
        const auto up = arcWithBulge({0, 0}, {ft(8), 0}, ft(2));
        QVERIFY(up);
        QVERIFY(distance(up->mid(), {ft(4), ft(2)}) < 0.01);
        QVERIFY(std::abs(up->bulge() - ft(2)) < 0.01);
        // Same turn, new ends: the same shape, scaled.
        const auto again = arcWithSweep({0, 0}, {ft(16), 0}, up->sweep);
        QVERIFY(std::abs(again->bulge() - ft(4)) < 0.1);
        // Centre and turn: a quarter circle counter-clockwise from (10', 0) round (0, 0).
        const auto q = arcAround({0, 0}, {ft(10), 0}, 90);
        QVERIFY(distance(q->end(), {0, ft(10)}) < 0.01);
        QCOMPARE(qRound(q->length()), qRound(ft(10) * std::numbers::pi / 2));
        QVERIFY(std::abs(q->along({ft(10), ft(10)}) - q->length() / 2) < 1);
    }

    void smoothCurveStaysOnTheArc()
    {
        Project p;
        const auto arc = arcAround({0, 0}, {ft(12), 0}, 90);
        Id curve = 0;
        const auto ids = addCurvedWall(p, *arc, p.makeWall({}, {}), 0, &curve);
        QVERIFY(ids.size() >= 6);  // 90° at 12': flat sections within 1/2" of the curve
        QCOMPARE(curveFacets(p, curve).size(), ids.size());
        QVERIFY(maxDeviation(p, curve) <= in(0.5) + 0.1);
        const auto back = curveArc(p, curve);
        QVERIFY(std::abs(back->sweep - arc->sweep) < 1e-9);
        QVERIFY(std::abs(back->radius - arc->radius) < 1e-6);
        // Every facet a plain wall with the curve's centre and radius.
        for (Id id : ids)
            QVERIFY(p.wall(id)->curve == curve && p.wall(id)->curveRadius == arc->radius);
        // A bay of 5 equal flat sections.
        Id bay = 0;
        addCurvedWall(p, *arcWithBulge({0, -ft(20)}, {ft(10), -ft(20)}, ft(3)), p.makeWall({}, {}), 5, &bay);
        const auto bayFacets = curveFacets(p, bay);
        QCOMPARE(int(bayFacets.size()), 5);
        for (const Wall *f : bayFacets)
            QVERIFY(std::abs(f->length() - bayFacets.front()->length()) < 0.01);
    }

    void windowGetsAFlatSection()
    {
        Project p;
        Id curve = 0;
        addCurvedWall(p, *arcAround({0, 0}, {ft(10), 0}, 120), p.makeWall({}, {}), 0, &curve);
        const auto before = curveFacets(p, curve);
        const Vec2 mid = curveArc(p, curve)->mid();
        Opening o = p.makeOpening(before[before.size() / 2]->id, OpeningKind::Window, 0);
        o.width = in(36);
        QVERIFY(addOpeningOnCurve(p, o, mid));
        const Opening *placed = p.opening(o.id);
        QVERIFY(placed);
        const Wall *host = p.wall(placed->wallId);
        QCOMPARE(host->curve, curve);
        // Its flat section fits the window plus trim, and it is centred where clicked.
        QVERIFY(host->length() >= o.width + in(3.9));
        QVERIFY(host->length() <= o.width + in(4.1));
        const Vec2 centre = host->start + (host->end - host->start).normalized() * placed->offset;
        QVERIFY(distance(centre, mid) < in(4));
        QVERIFY(maxDeviation(p, curve) <= in(0.5) + 0.1);
        // Sliding it along the curve moves the flat section with it.
        const double L = curveArc(p, curve)->length();
        QVERIFY(placeOnCurve(p, o.id, L * 0.25));
        const Opening *slid = p.opening(o.id);
        const Wall *h2 = p.wall(slid->wallId);
        const Vec2 c2 = h2->start + (h2->end - h2->start).normalized() * slid->offset;
        QVERIFY(std::abs(curveArc(p, curve)->along(c2) - L * 0.25) < in(2));
        // Too wide for the curve: refused.
        Opening huge = p.makeOpening(h2->id, OpeningKind::Door, 0);
        huge.width = ft(30);
        QVERIFY(!addOpeningOnCurve(p, huge, mid));
    }

    void dragAndPushReshapeTheWholeCurve()
    {
        Project q;
        box(q);
        const Id fid = wallAlong(q, {0, 0}, {ft(30), 0})->id;
        const auto bay = curvedBay(q, fid, ft(15), ft(12), ft(3));
        QVERIFY(bay);
        auto arc = curveArc(q, *bay);
        QVERIFY(arc);
        // It bows out of the house (down, away from the room).
        QVERIFY(arc->mid().y < -ft(2.9));
        QVERIFY(std::abs(arc->bulge()) > ft(2.99) && std::abs(arc->bulge()) < ft(3.01));
        // The room takes the bay into its outline.
        const Room &room = q.rooms().front();
        QVERIFY(containsPoint(room.boundary, {ft(15), -ft(2)}));
        QVERIFY(std::abs(std::abs(room.area()) - (ft(30) * ft(20))) > ft(10) * ft(2));
        // The front wall is now two pieces either side of the curve.
        QVERIFY(wallAlong(q, {0, 0}, {ft(9), 0}));
        QVERIFY(wallAlong(q, {ft(21), 0}, {ft(30), 0}));

        // Dragging the middle of the curve bends it through the new point.
        const auto pts = curveFacets(q, *bay);
        const Vec2 joint = pts[pts.size() / 2]->start;
        moveCorner(q, joint, {ft(15), -ft(5)});
        arc = curveArc(q, *bay);
        QVERIFY(std::abs(arc->mid().y + ft(5)) < in(1));
        QVERIFY(distance(arc->start(), {ft(9), 0}) < 1 && distance(arc->end(), {ft(21), 0}) < 1);
        QVERIFY(containsPoint(q.rooms().front().boundary, {ft(15), -ft(4.5)}));

        // Pushing a facet bows it back in.
        const Wall *anyFacet = curveFacets(q, *bay)[1];
        const Vec2 n = (anyFacet->end - anyFacet->start).normalized().perpendicular();
        const double sign = dot(n, {0, -1}) > 0 ? 1.0 : -1.0;
        pushWall(q, anyFacet->id, sign * -ft(2));
        arc = curveArc(q, *bay);
        QVERIFY(std::abs(arc->mid().y + ft(3)) < in(1));

        // Dragging an end of the curve keeps its turn and drags the straight wall along.
        const double sweep = arc->sweep;
        moveCorner(q, {ft(21), 0}, {ft(23), 0});
        arc = curveArc(q, *bay);
        QVERIFY(std::abs(arc->sweep - sweep) < 1e-6);
        QVERIFY(distance(arc->end(), {ft(23), 0}) < 1);
        QVERIFY(wallAlong(q, {ft(23), 0}, {ft(30), 0}));
    }

    void bayOpeningsAndStraighten()
    {
        Project p;
        box(p);
        const Id fid = wallAlong(p, {0, 0}, {ft(30), 0})->id;
        Opening w = p.makeOpening(fid, OpeningKind::Window, ft(15));
        w.width = in(30);
        p.addOpening(w);
        const auto bay = curvedBay(p, fid, ft(15), ft(10), ft(2.5), 4);
        QVERIFY(bay);
        QCOMPARE(int(curveFacets(p, *bay).size()), 4);
        // The window on the stretch went onto the bay.
        QVERIFY(p.opening(w.id));
        QCOMPARE(p.wall(p.opening(w.id)->wallId)->curve, *bay);
        // Back to a straight wall: the window comes along, the room loses the bay.
        const Id straight = straightenCurve(p, *bay);
        QVERIFY(straight);
        QVERIFY(curveFacets(p, *bay).empty());
        QCOMPARE(p.opening(w.id)->wallId, straight);
        QVERIFY(std::abs(std::abs(p.rooms().front().area()) - ft(30) * ft(20)) < 10);
    }

    void savesAndLoads()
    {
        Project p;
        box(p);
        const Id fid = wallAlong(p, {0, 0}, {ft(30), 0})->id;
        const auto bay = curvedBay(p, fid, ft(15), ft(12), ft(3), 0);
        Project loaded;
        QString error;
        QVERIFY(fromJson(toJson(p), loaded, &error));
        const auto a = curveArc(p, *bay), b = curveArc(loaded, *bay);
        QVERIFY(b);
        QVERIFY(std::abs(a->radius - b->radius) < 1e-6 && std::abs(a->sweep - b->sweep) < 1e-9);
        QCOMPARE(curveFacets(loaded, *bay).size(), curveFacets(p, *bay).size());
        // New ids never clash with the curve's.
        QVERIFY(loaded.nextId() > *bay);
    }

    void copyAndMirrorKeepCurves()
    {
        Project p;
        Id curve = 0;
        addCurvedWall(p, *arcAround({0, 0}, {ft(10), 0}, 90), p.makeWall({}, {}), 0, &curve);
        const Id one = curveFacets(p, curve).front()->id;
        // Picking one flat section picks the whole curve.
        const Selection sel = gather(p, {one});
        QCOMPARE(sel.walls.size(), curveFacets(p, curve).size());
        insertCopy(p, sel, translateBy({ft(40), 0}));
        const auto curves = curvesOn(p, p.activeLevel());
        QCOMPARE(int(curves.size()), 2);
        const auto copy = curveArc(p, curves[0] == curve ? curves[1] : curves[0]);
        QVERIFY(distance(copy->centre, {ft(40), 0}) < 0.01);
        transformInPlace(p, gather(p, {one}), mirrorLeftRight(0), true);
        const auto mirrored = curveArc(p, curve);
        QVERIFY(distance(mirrored->centre, {0, 0}) < 0.01);
        QVERIFY(mirrored->start().x < 0);
    }

    void offsetAndAngle()
    {
        Project p;
        Id curve = 0;
        const auto ids = addCurvedWall(p, *arcAround({0, 0}, {ft(10), 0}, 90), p.makeWall({}, {}), 0, &curve);
        const Wall *f = p.wall(ids.front());
        // Offset toward the centre: a curve of its own, a hall's width in.
        const Vec2 n = (f->end - f->start).normalized().perpendicular();
        const bool leftIsIn = dot(n, (f->start + f->end) * 0.5 * -1.0) > 0;
        const Id copy = offsetWall(p, ids.front(), ft(3), leftIsIn);
        QVERIFY(copy);
        const Wall *c = p.wall(copy);
        QVERIFY(c->curve && c->curve != curve);
        QVERIFY(std::abs(curveArc(p, c->curve)->radius - (ft(10) - ft(3) - f->thickness)) < 1);
        // An angled wall turned by its angle, keeping its length.
        Wall w = p.makeWall({0, -ft(20)}, {ft(10), -ft(20)});
        p.addWall(w);
        setWallAngle(p, w.id, 45);
        QVERIFY(std::abs(wallAngle(*p.wall(w.id)) - 45) < 1e-6);
        QVERIFY(std::abs(p.wall(w.id)->length() - ft(10)) < 0.01);
        // Bump-outs and wall splits leave curves alone.
        QVERIFY(!bumpOut(p, ids.front(), 100, ft(2), ft(1)));
    }

    void roofFramingAnd3DSeeFacets()
    {
        Project p;
        box(p);
        const Id fid = wallAlong(p, {0, 0}, {ft(30), 0})->id;
        QVERIFY(curvedBay(p, fid, ft(15), ft(12), ft(3), 0));
        // The outline runs round the bay.
        const Polygon outline = exteriorOutline(p, p.activeLevel());
        QVERIFY(outline.size() > 6);
        QVERIFY(containsPoint(outline, {ft(15), -ft(2.5)}));
        p.roof.enabled = true;
        const RoofModel roof = buildRoof(p);
        QVERIFY(roof.valid());
        // The roof covers the bay.
        bool covered = false;
        for (Vec2 v : roof.eaves)
            covered = covered || v.y < -ft(3);
        QVERIFY(covered);
        // Each flat section frames as a wall, and the 3D has them.
        for (const Wall &w : p.walls())
            if (w.curve)
                QVERIFY(!wallFramePieces(p, w, {}, w.height).empty());
        QVERIFY(!buildMesh(p).empty());
        QVERIFY(!materialsList(p).empty());
    }
};

QTEST_GUILESS_MAIN(TestCurves)
#include "test_curves.moc"
