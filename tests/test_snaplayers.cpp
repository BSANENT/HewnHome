// Snap settings (midpoints, wall faces, doors and windows, the ortho lock)
// and layer sets (built-in, your own, per view, per sheet, print presets).
#include "editing.h"
#include "layersets.h"
#include "layout.h"
#include "library.h"
#include "model.h"
#include "serialization.h"
#include "snapping.h"
#include "units.h"

#include <QTest>
#include <cmath>

using namespace hewn;

namespace {
double ft(double f) { return units::feet(f); }

// One 20' wall along x with a 3' door 6' along it, on its own.
Project oneWall(Id *wallId = nullptr, Id *doorId = nullptr)
{
    Project p;
    Wall w = p.makeWall({0, 0}, {ft(20), 0}, WallKind::Exterior);
    p.addWall(w);
    Opening d = p.makeOpening(w.id, OpeningKind::Door, ft(6));
    d.width = ft(3);
    p.addOpening(d);
    if (wallId)
        *wallId = w.id;
    if (doorId)
        *doorId = d.id;
    return p;
}

bool near(Vec2 a, Vec2 b, double tol = 0.5) { return distance(a, b) <= tol; }
} // namespace

class TestSnapLayers : public QObject {
    Q_OBJECT
private slots:
    void midpointsAndOpenings()
    {
        Project p = oneWall();
        SnapSettings s;
        s.tolerance = units::inches(9);
        s.grid = false;
        // The wall's middle.
        SnapResult r = snapPoint(p, {ft(10) + units::inches(4), units::inches(3)}, s);
        QCOMPARE(r.kind, SnapKind::Midpoint);
        QVERIFY(near(r.point, {ft(10), 0}));
        // The door's edges (4' 6" and 7' 6") and centre (6').
        r = snapPoint(p, {ft(7.5) + units::inches(2), units::inches(2)}, s);
        QCOMPARE(r.kind, SnapKind::Opening);
        QVERIFY(near(r.point, {ft(7.5), 0}));
        r = snapPoint(p, {ft(6) - units::inches(3), units::inches(1)}, s);
        QCOMPARE(r.kind, SnapKind::Opening);
        QVERIFY(near(r.point, {ft(6), 0}));
        // Turned off, they fall back to the wall's line.
        s.midpoints = s.openings = false;
        r = snapPoint(p, {ft(10) + units::inches(4), units::inches(3)}, s);
        QCOMPARE(r.kind, SnapKind::OnWall);
        QVERIFY(near(r.point, {ft(10) + units::inches(4), 0}));
        // Wall ends still beat both.
        s.midpoints = s.openings = true;
        r = snapPoint(p, {units::inches(3), units::inches(3)}, s);
        QCOMPARE(r.kind, SnapKind::Endpoint);
    }

    void wallFaces()
    {
        Project p = oneWall();
        const double half = p.walls().front().thickness / 2;
        SnapSettings s;
        s.tolerance = units::inches(9);
        s.grid = false;
        s.midpoints = s.openings = false;
        // Drawing walls: the centre line first.
        const Vec2 raw{ft(14), half + units::inches(1)};
        SnapResult r = snapPoint(p, raw, s);
        QCOMPARE(r.kind, SnapKind::OnWall);
        QVERIFY(std::abs(r.point.y) < 0.5);
        // Anything else: the face first.
        s.preferCentreLine = false;
        r = snapPoint(p, raw, s);
        QCOMPARE(r.kind, SnapKind::Face);
        QVERIFY(std::abs(r.point.y - half) < 0.5);
        // With faces off, back to the centre line.
        s.wallFaces = false;
        r = snapPoint(p, raw, s);
        QCOMPARE(r.kind, SnapKind::OnWall);
        // With everything off, the mouse stays where it is.
        s.onWall = s.endpoints = false;
        r = snapPoint(p, raw, s);
        QCOMPARE(r.kind, SnapKind::None);
        QVERIFY(near(r.point, raw));
    }

    void orthoLock()
    {
        Project p;  // nothing to snap to
        SnapSettings s;
        s.tolerance = units::inches(9);
        s.ortho = true;
        const Vec2 a{0, 0};
        // 90°: a line drawn a little off level stays level; the length rounds to the grid.
        SnapResult r = snapPoint(p, {ft(10) + units::inches(1), ft(2)}, s, &a);
        QVERIFY2(std::abs(r.point.y) < 0.01, qPrintable(QString::number(r.point.y)));
        QVERIFY(std::abs(r.point.x - ft(10)) < 0.5);
        // ...and nearer the vertical, it goes straight up.
        r = snapPoint(p, {ft(2), ft(9)}, s, &a);
        QVERIFY(std::abs(r.point.x) < 0.01);
        // 45°: a diagonal holds at 45°.
        s.orthoStepDegrees = 45;
        r = snapPoint(p, {ft(10), ft(8)}, s, &a);
        QVERIFY(std::abs(r.point.x - r.point.y) < 0.5);
        // 15°: 30° holds at 30°.
        s.orthoStepDegrees = 15;
        const double deg = 31.0 * M_PI / 180;
        r = snapPoint(p, {ft(10) * std::cos(deg), ft(10) * std::sin(deg)}, s, &a);
        QVERIFY(std::abs(std::atan2(r.point.y, r.point.x) * 180 / M_PI - 30) < 0.01);
        // With the angle snap itself turned off, ortho still holds.
        s.angles = false;
        s.orthoStepDegrees = 90;
        r = snapPoint(p, {ft(10), ft(1)}, s, &a);
        QVERIFY(std::abs(r.point.y) < 0.01);
    }

    void keepStraight()
    {
        Project p;  // nothing to snap to
        SnapSettings s;
        s.tolerance = units::inches(9);
        s.grid = false;
        const Vec2 a{0, 0};
        // A wall drawn 3 degrees off level is level, keeping the mouse's reach along it.
        SnapResult r = snapPoint(p, {ft(10), ft(10) * std::tan(3 * M_PI / 180)}, s, &a);
        QVERIFY2(std::abs(r.point.y) < 0.01, qPrintable(QString::number(r.point.y)));
        // ...with the 15-degree snap off too.
        s.angles = false;
        r = snapPoint(p, {ft(10), ft(10) * std::tan(3 * M_PI / 180)}, s, &a);
        QVERIFY(std::abs(r.point.y) < 0.01);
        // Clearly off (20 degrees): free with the angle snap off, 15 degrees with it on.
        r = snapPoint(p, {ft(10) * std::cos(20 * M_PI / 180), ft(10) * std::sin(20 * M_PI / 180)}, s, &a);
        QVERIFY(std::abs(std::atan2(r.point.y, r.point.x) * 180 / M_PI - 20) < 0.01);
        s.angles = true;
        r = snapPoint(p, {ft(10) * std::cos(20 * M_PI / 180), ft(10) * std::sin(20 * M_PI / 180)}, s, &a);
        QVERIFY(std::abs(std::atan2(r.point.y, r.point.x) * 180 / M_PI - 15) < 0.01);
        // Turned off, a slight angle stays.
        s.keepStraight = false;
        s.angles = false;
        r = snapPoint(p, {ft(10), ft(10) * std::tan(3 * M_PI / 180)}, s, &a);
        QVERIFY(std::abs(r.point.y) > ft(0.4));
    }

    void keepStraightToWallsAlreadyDrawn()
    {
        // A wall at 22.5 degrees: a new wall started elsewhere holds to that angle, and to square to it.
        Project p;
        const double t = 22.5 * M_PI / 180;
        p.addWall(p.makeWall({0, 0}, {ft(20) * std::cos(t), ft(20) * std::sin(t)}, WallKind::Exterior));
        SnapSettings s;
        s.tolerance = units::inches(9);
        s.grid = false;
        s.angles = false;
        const Vec2 a{ft(40), ft(-20)};
        auto angleOf = [&](Vec2 v) { return std::atan2(v.y - a.y, v.x - a.x) * 180 / M_PI; };
        SnapResult r = snapPoint(p, a + Vec2{std::cos(t + 0.06), std::sin(t + 0.06)} * ft(12), s, &a);
        QVERIFY2(std::abs(angleOf(r.point) - 22.5) < 0.01, qPrintable(QString::number(angleOf(r.point))));
        r = snapPoint(p, a + Vec2{std::cos(t + M_PI / 2 - 0.05), std::sin(t + M_PI / 2 - 0.05)} * ft(12), s, &a);
        QVERIFY(std::abs(angleOf(r.point) - 112.5) < 0.01);
        // Square still wins near level.
        r = snapPoint(p, a + Vec2{ft(12), ft(0.3)}, s, &a);
        QVERIFY(std::abs(r.point.y - a.y) < 0.01);
        QVERIFY(straightBase(p, a, a + Vec2{ft(12), ft(0.3)}, s).value() == 0.0);
    }

    void keepStraightSlidesNearbyEndsOntoTheLine()
    {
        // A wall end 4" above the level line: drawing level toward it stays level and stops in line with it.
        Project p;
        p.addWall(p.makeWall({ft(10), units::inches(4)}, {ft(10), ft(10)}, WallKind::Interior));
        SnapSettings s;
        s.tolerance = units::inches(12);
        const Vec2 a{0, 0};
        const SnapResult r = snapPoint(p, {ft(10) - units::inches(1), units::inches(3)}, s, &a);
        QVERIFY2(std::abs(r.point.y) < 0.01, qPrintable(QString::number(r.point.y)));
        QVERIFY(std::abs(r.point.x - ft(10)) < 0.5);
    }

    void stretchWallEndKeepsJoinsAndOpenings()
    {
        // A 20' x 12' box; stretch the bottom wall's start 3' to the left.
        Project p;
        const std::vector<Vec2> c{{0, 0}, {ft(20), 0}, {ft(20), ft(12)}, {0, ft(12)}};
        std::vector<Id> ids;
        for (size_t i = 0; i < 4; ++i) {
            const Wall w = p.makeWall(c[i], c[(i + 1) % 4], WallKind::Exterior);
            p.addWall(w);
            ids.push_back(w.id);
        }
        Opening d = p.makeOpening(ids[0], OpeningKind::Door, ft(10));
        d.width = ft(3);
        p.addOpening(d);
        stretchWallEnd(p, ids[0], true, ft(23));
        const Wall *bottom = p.wall(ids[0]), *left = p.wall(ids[3]), *top = p.wall(ids[2]);
        QVERIFY(near(bottom->start, {ft(-3), 0}));
        QVERIFY(near(bottom->end, {ft(20), 0}));
        // The left wall slid with it, still square; the top wall stretched to meet it.
        QVERIFY(near(left->start, {ft(-3), ft(12)}) && near(left->end, {ft(-3), 0}));
        QVERIFY(near(top->end, {ft(-3), ft(12)}));
        // The door stayed where it was in the plan.
        QVERIFY(std::abs(p.opening(d.id)->offset - ft(13)) < 0.5);
        // Shorten from the far end: the right wall comes in.
        stretchWallEnd(p, ids[0], false, ft(18));
        QVERIFY(near(p.wall(ids[0])->end, {ft(15), 0}));
        QVERIFY(near(p.wall(ids[1])->start, {ft(15), 0}));
        QVERIFY(std::abs(p.opening(d.id)->offset - ft(13)) < 0.5);
        // A free end just moves along the line.
        Project q;
        const Wall lone = q.makeWall({0, 0}, {ft(8), ft(6)}, WallKind::Interior);
        q.addWall(lone);
        stretchWallEnd(q, lone.id, false, ft(20));
        QVERIFY(near(q.wall(lone.id)->end, {ft(16), ft(12)}));
    }

    void orthoSlidesSnapsOntoItsLine()
    {
        // A wall end a foot off the ortho line: the point lands on the line, level with it.
        Project p;
        p.addWall(p.makeWall({ft(10), ft(1)}, {ft(10), ft(12)}, WallKind::Interior));
        SnapSettings s;
        s.tolerance = units::inches(18);
        s.grid = false;
        s.ortho = true;
        const Vec2 a{0, 0};
        const SnapResult r = snapPoint(p, {ft(10) - units::inches(2), ft(1) - units::inches(2)}, s, &a);
        QVERIFY2(std::abs(r.point.y) < 0.01, qPrintable(QString::number(r.point.y)));
        QVERIFY(std::abs(r.point.x - ft(10)) < 0.5);
        // projectOnOrtho on its own.
        const Vec2 on = projectOnOrtho(a, {ft(5), ft(1)}, {ft(7), ft(3)}, 90);
        QVERIFY(near(on, {ft(7), 0}, 0.01));
    }

    void builtInLayerSets()
    {
        Project p;
        QVERIFY(!hewn::builtInLayerSets().empty());
        for (const LayerSetInfo &s : hewn::builtInLayerSets()) {
            QVERIFY2(layerSetHidden(p, s.key).has_value(), qPrintable(s.key));
            QVERIFY(!layerSetName(p, s.key).isEmpty());
            QVERIFY(std::any_of(planViews().begin(), planViews().end(), [&](const PlanViewInfo &v) { return v.key == s.view; }));
        }
        QVERIFY(applyLayerSet(p, QStringLiteral("*permit")));
        QVERIFY(!p.isLayerVisible(p.furnitureLayer()));
        QVERIFY(p.isLayerVisible(p.wallLayer()));
        QCOMPARE(matchingLayerSet(p), QStringLiteral("*permit"));
        QVERIFY(applyLayerSet(p, QStringLiteral("*client")));
        QVERIFY(p.isLayerVisible(p.furnitureLayer()));
        QVERIFY(!p.isLayerVisible(p.electricalLayer()));
        QVERIFY(!p.isLayerVisible(p.noteLayer()));
        QVERIFY(applyLayerSet(p, QStringLiteral("*trade:electrical")));
        QVERIFY(p.isLayerVisible(p.electricalLayer()));
        QVERIFY(!p.isLayerVisible(p.furnitureLayer()));
        // Unknown and empty keys change nothing.
        const std::vector<Id> before = hiddenLayers(p);
        QVERIFY(!applyLayerSet(p, QString()));
        QVERIFY(!applyLayerSet(p, QStringLiteral("*nope")));
        QVERIFY(!applyLayerSet(p, QStringLiteral("Not a set")));
        QCOMPARE(hiddenLayers(p), before);
        QVERIFY(applyLayerSet(p, QStringLiteral("*all")));
        QVERIFY(hiddenLayers(p).empty());
        QCOMPARE(matchingLayerSet(p), QStringLiteral("*all"));
    }

    void ownLayerSets()
    {
        Project p;
        p.setLayerVisible(p.dimensionLayer(), false);
        p.setLayerVisible(p.noteLayer(), false);
        p.layerSets[QStringLiteral("Bid copy")] = hiddenLayers(p);
        QVERIFY(applyLayerSet(p, QStringLiteral("*all")));
        QVERIFY(applyLayerSet(p, QStringLiteral("Bid copy")));
        QVERIFY(!p.isLayerVisible(p.dimensionLayer()));
        QVERIFY(p.isLayerVisible(p.wallLayer()));
        QCOMPARE(matchingLayerSet(p), QStringLiteral("Bid copy"));
        QCOMPARE(layerSetName(p, QStringLiteral("Bid copy")), QStringLiteral("Bid copy"));
        QVERIFY(layerSetExists(p, QStringLiteral("Bid copy")));
        QVERIFY(!layerSetExists(p, QStringLiteral("Gone")));
    }

    void layerSetsPerView()
    {
        Project p;
        // The usual sets: the floor plan keeps your layers, the trades get theirs.
        QCOMPARE(viewLayerSet(p, QStringLiteral("floor")), QString());
        QCOMPARE(viewLayerSet(p, QStringLiteral("framing")), QStringLiteral("*trade:framing"));
        QCOMPARE(viewLayerSet(p, QStringLiteral("electrical")), QStringLiteral("*trade:electrical"));
        QCOMPARE(viewLayerSet(p, QStringLiteral("client")), QStringLiteral("*client"));
        for (const PlanViewInfo &v : planViews()) {
            const QString set = viewLayerSet(p, v.key);
            QVERIFY2(set.isEmpty() || layerSetExists(p, set), qPrintable(v.key));
        }
        // Your choice wins, including "your own layers"; a deleted set falls back to your own layers.
        p.viewLayerSets[QStringLiteral("framing")] = QString();
        QCOMPARE(viewLayerSet(p, QStringLiteral("framing")), QString());
        p.layerSets[QStringLiteral("Mine")] = {p.furnitureLayer()};
        p.viewLayerSets[QStringLiteral("floor")] = QStringLiteral("Mine");
        QCOMPARE(viewLayerSet(p, QStringLiteral("floor")), QStringLiteral("Mine"));
        p.layerSets.clear();
        QCOMPARE(viewLayerSet(p, QStringLiteral("floor")), QString());

        // Saved with the plan.
        p.layerSets[QStringLiteral("Mine")] = {p.furnitureLayer()};
        p.viewLayerSets[QStringLiteral("hvac")] = QStringLiteral("*walls");
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QCOMPARE(back.viewLayerSets, p.viewLayerSets);
        QCOMPARE(viewLayerSet(back, QStringLiteral("hvac")), QStringLiteral("*walls"));
        QCOMPARE(viewLayerSet(back, QStringLiteral("floor")), QStringLiteral("Mine"));
    }

    void layerSetsPerSheetAndPrintPresets()
    {
        Project p = oneWall();
        // Plan set sheets: the floor plans carry the preset's set.
        for (PrintPreset preset : {PrintPreset::Permit, PrintPreset::Framing, PrintPreset::Client, PrintPreset::Everything}) {
            const QString want = printPresetLayerSet(preset);
            QVERIFY(isBuiltInLayerSet(want));
            for (const PlanSheet &s : presetSheets(p, preset))
                if (s.kind == SheetKind::Floor)
                    QCOMPARE(s.layerSet, want);
            const LayoutSettings settings;
            int plans = 0;
            for (const LayoutSheet &sh : presetLayoutSheets(p, settings, preset))
                for (const LayoutView &v : sh.views)
                    if (v.kind == LayoutViewKind::Plan) {
                        QCOMPARE(v.layerSet, want);
                        ++plans;
                    }
            QVERIFY(plans > 0);
        }
        QCOMPARE(defaultSheetLayerSet(LayoutViewKind::Electrical), QStringLiteral("*trade:electrical"));
        QCOMPARE(defaultSheetLayerSet(LayoutViewKind::Plan), QString());

        // Saved with the plan, on both kinds of sheet.
        p.planSet.sheets = presetSheets(p, PrintPreset::Client);
        p.layout.sheets = presetLayoutSheets(p, p.layout, PrintPreset::Permit);
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QCOMPARE(back.planSet.sheets, p.planSet.sheets);
        QCOMPARE(back.layout.sheets, p.layout.sheets);
    }
};

QTEST_MAIN(TestSnapLayers)
#include "test_snaplayers.moc"
