#include <QJsonDocument>
#include "cabinets.h"
#include "openingmesh.h"
#include "mesh.h"
#include "serialization.h"
#include "bonusroom.h"
#include "ceiling.h"
#include "ceiling.h"
#include "catalog.h"
#include "schedule.h"
#include "electrical.h"
#include "wizard.h"
#include <set>
#include "planset.h"
#include "templates.h"
#include "newproject.h"
#include "annotations.h"
#include "costs.h"
#include "decks.h"
#include "editing.h"
#include "drafting.h"
#include "finishes.h"
#include "foundation.h"
#include "framing.h"
#include "mep.h"
#include "presets.h"
#include "fixtures.h"
#include "geometry.h"
#include "materials.h"
#include "porch.h"
#include "plandims.h"
#include "planassist.h"
#include "drafting.h"
#include "details.h"
#include "planset.h"
#include "refpoints.h"
#include "storypole.h"
#include "mesh.h"
#include "selection.h"
#include "model.h"
#include "layersets.h"
#include "serialization.h"
#include "snapping.h"
#include "roof.h"
#include "roofcases.h"
#include "skeleton.h"
#include "stairs.h"
#include "templates.h"
#include "trussorder.h"
#include "units.h"

#include <QTemporaryDir>
#include "trace.h"
#include "site.h"
#include "survey.h"
#include "grading.h"
#include "landscape.h"
#include "presentation.h"
#include "section.h"
#include "layout.h"
#include "interior.h"
#include "wallsections.h"
#include "dxf.h"
#include "walk.h"
#include "remodel.h"
#include <QJsonArray>
#include <QSet>
#include <QTest>

using namespace hewn;

class TestCore : public QObject {
    Q_OBJECT
private slots:
    void roomArea()
    {
        // 12' x 15' room = 180 sq ft
        const Polygon room{{0, 0}, {units::feet(12), 0}, {units::feet(12), units::feet(15)}, {0, units::feet(15)}};
        QCOMPARE(units::formatArea(area(room)), QStringLiteral("180 sq ft"));
        const Vec2 c = centroid(room);
        QVERIFY(qAbs(c.x - units::feet(6)) < 1e-6);
        QVERIFY(qAbs(c.y - units::feet(7.5)) < 1e-6);
    }

    void pointInRoom()
    {
        const Polygon l{{0, 0}, {2000, 0}, {2000, 1000}, {1000, 1000}, {1000, 2000}, {0, 2000}};  // L-shape
        QVERIFY(containsPoint(l, {500, 1500}));
        QVERIFY(!containsPoint(l, {1500, 1500}));
        QCOMPARE(area(l), 3e6);
    }

    void formatLength_data()
    {
        QTest::addColumn<double>("mm");
        QTest::addColumn<QString>("expected");
        QTest::newRow("15 ft") << units::feet(15) << QStringLiteral("15' 0\"");
        QTest::newRow("12 ft 6 in") << units::feet(12) + units::inches(6) << QStringLiteral("12' 6\"");
        QTest::newRow("half inch") << units::inches(32.5) << QStringLiteral("2' 8 1/2\"");
        QTest::newRow("under a foot") << units::inches(4.5) << QStringLiteral("4 1/2\"");
    }
    void formatLength()
    {
        QFETCH(double, mm);
        QFETCH(QString, expected);
        QCOMPARE(units::formatLength(mm), expected);
    }

    void parseLength_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<double>("mm");
        QTest::newRow("feet") << "12'" << units::feet(12);
        QTest::newRow("feet inches") << "12'6\"" << units::feet(12) + units::inches(6);
        QTest::newRow("spaced fraction") << "12' 6 1/2\"" << units::feet(12) + units::inches(6.5);
        QTest::newRow("inches") << "150\"" << units::inches(150);
        QTest::newRow("bare number is feet") << "10" << units::feet(10);
        QTest::newRow("metres") << "3.5m" << 3500.0;
        QTest::newRow("cm") << "350 cm" << 3500.0;
    }
    void parseLength()
    {
        QFETCH(QString, text);
        QFETCH(double, mm);
        const auto parsed = units::parseLength(text);
        QVERIFY2(parsed.has_value(), qPrintable(text));
        QVERIFY2(qAbs(*parsed - mm) < 1e-6, qPrintable(QStringLiteral("%1 -> %2").arg(text).arg(*parsed)));
    }

    void parseSize_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<double>("w");
        QTest::addColumn<double>("d");
        QTest::newRow("bare feet") << "12x14" << units::feet(12) << units::feet(14);
        QTest::newRow("spaced") << "12 x 14" << units::feet(12) << units::feet(14);
        QTest::newRow("by") << "12 by 14" << units::feet(12) << units::feet(14);
        QTest::newRow("feet inches") << "12' 6\" x 14'" << units::feet(12.5) << units::feet(14);
        QTest::newRow("metric") << "3.5m x 4m" << 3500.0 << 4000.0;
    }
    void parseSize()
    {
        QFETCH(QString, text);
        QFETCH(double, w);
        QFETCH(double, d);
        const auto size = units::parseSize(text);
        QVERIFY2(size.has_value(), qPrintable(text));
        QVERIFY(qAbs(size->first - w) < 1e-6);
        QVERIFY(qAbs(size->second - d) < 1e-6);
        QVERIFY(!units::parseSize(QStringLiteral("12")).has_value());
        QVERIFY(!units::parseSize(QStringLiteral("12 x")).has_value());
    }

    void parseRejectsJunk() { QVERIFY(!units::parseLength(QStringLiteral("abc")).has_value()); }

    void snapsToGridAndEndpoints()
    {
        Project p;
        SnapSettings s;
        const SnapResult g = snapPoint(p, {units::inches(7), units::inches(11)}, s);
        QCOMPARE(g.kind, SnapKind::Grid);
        QCOMPARE(g.point, (Vec2{units::inches(6), units::inches(12)}));

        p.addWall(p.makeWall({0, 0}, {units::feet(10), 0}));
        const SnapResult e = snapPoint(p, {units::feet(10) + 20, 30}, s);
        QCOMPARE(e.kind, SnapKind::Endpoint);
        QCOMPARE(e.point, (Vec2{units::feet(10), 0}));
    }

    void snapsAngles()
    {
        // 44 degrees snaps to 45, length rounds to the 6" grid.
        const Vec2 snapped = snapAngle({0, 0}, {1000 * std::cos(qDegreesToRadians(44.0)), 1000 * std::sin(qDegreesToRadians(44.0))}, 15);
        QVERIFY(qAbs(snapped.x - snapped.y) < 1e-6);
    }

    void deletingWallRemovesItsOpenings()
    {
        Project p;
        const Wall w = p.makeWall({0, 0}, {units::feet(12), 0});
        p.addWall(w);
        p.addOpening(p.makeOpening(w.id, OpeningKind::Door, units::feet(3)));
        p.addOpening(p.makeOpening(w.id, OpeningKind::Window, units::feet(8)));
        QCOMPARE(p.openings().size(), size_t(2));
        QVERIFY(p.removeWall(w.id));
        QVERIFY(p.openings().empty());
    }

    void defaultsAreSensible()
    {
        Project p;
        const Wall ext = p.makeWall({0, 0}, {1000, 0}, WallKind::Exterior);
        const Wall in = p.makeWall({0, 0}, {1000, 0}, WallKind::Interior);
        QVERIFY(ext.thickness > in.thickness);
        QCOMPARE(units::formatLength(ext.height), QStringLiteral("9' 0\""));
        QCOMPARE(p.layers().size(), size_t(15));
    }

    // Every door and window style, design, grid pattern, casing and shutter
    // builds something in 3D, keeps its looks through a save and load, and is
    // offered in the pickers.
    void everyOpeningStyleBuildsAndSaves()
    {
        QCOMPARE(doorStyleOrder().size(), size_t(kLastDoorStyle) + 1);
        QCOMPARE(windowStyleOrder().size(), size_t(kLastWindowStyle) + 1);
        Project p;
        const Wall w = p.makeWall({0, 0}, {units::feet(20), 0});
        p.addWall(w);
        auto triangles = [&](const Opening &o) {
            Mesh m;
            addOpeningUnit(m, w, o);
            addOpeningOutsideTrim(m, w, o, {0, -1});
            for (const Triangle &t : m.triangles)
                for (const Vec3 &v : t.p)
                    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z))
                        return -1;
            return int(m.triangles.size());
        };
        for (DoorStyle st : doorStyleOrder())
            for (int d = 0; d <= int(kLastDoorDesign); ++d) {
                Opening o = p.makeOpening(w.id, OpeningKind::Door, units::feet(10));
                setDoorStyle(o, st, p.defaults);
                o.doorDesign = DoorDesign(d);
                o.grids = d % 2;
                QVERIFY2(triangles(o) > 0, qPrintable(doorStyleName(st) + QLatin1Char(' ') + doorDesignName(DoorDesign(d))));
            }
        for (int g = 0; g <= int(kLastGarageDesign); ++g) {
            Opening o = p.makeOpening(w.id, OpeningKind::Door, units::feet(10));
            setDoorStyle(o, DoorStyle::Garage, p.defaults);
            o.garageDesign = GarageDesign(g);
            QVERIFY(triangles(o) > 0);
        }
        for (WindowStyle st : windowStyleOrder())
            for (int g = 0; g <= int(kLastGridPattern); ++g)
                for (int c = 0; c <= int(kLastCasingStyle); ++c) {
                    Opening o = p.makeOpening(w.id, OpeningKind::Window, units::feet(10));
                    o.windowStyle = st;
                    o.grids = true;
                    o.gridPattern = GridPattern(g);
                    o.casing = CasingStyle(c);
                    o.shutters = ShutterStyle(c % (int(kLastShutterStyle) + 1));
                    QVERIFY2(triangles(o) > 0, qPrintable(windowStyleName(st)));
                }
        // A barn door switches to planks; leaving barn doors puts the panels back.
        Opening barn = p.makeOpening(w.id, OpeningKind::Door, units::feet(4));
        setDoorStyle(barn, DoorStyle::Barn, p.defaults);
        QCOMPARE(barn.doorDesign, DoorDesign::BarnZ);
        setDoorStyle(barn, DoorStyle::Hinged, p.defaults);
        QCOMPARE(barn.doorDesign, DoorDesign::Panel);
        // An entry's leaf is what's left between the sidelights.
        Opening entry = p.makeOpening(w.id, OpeningKind::Door, units::feet(14));
        setDoorStyle(entry, DoorStyle::EntrySidelights, p.defaults);
        QCOMPARE(entry.width, units::inches(64));
        QCOMPARE(doorLeafWidth(entry), units::inches(36));
        QVERIFY(doorHasGlass(entry));
        p.addOpening(barn);
        p.addOpening(entry);

        Opening win = p.makeOpening(w.id, OpeningKind::Window, units::feet(8));
        win.windowStyle = WindowStyle::ArchTop;
        win.grids = true;
        win.gridPattern = GridPattern::Prairie;
        win.casing = CasingStyle::Craftsman;
        win.shutters = ShutterStyle::Louvered;
        p.addOpening(win);
        Opening garage = p.makeOpening(w.id, OpeningKind::Door, units::feet(16));
        setDoorStyle(garage, DoorStyle::Garage, p.defaults);
        garage.garageDesign = GarageDesign::CarriageHouse;
        p.addOpening(garage);

        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("styles.hewn"));
        QString error;
        QVERIFY2(saveProject(p, path, &error), qPrintable(error));
        Project loaded;
        QVERIFY2(loadProject(path, loaded, &error), qPrintable(error));
        QCOMPARE(loaded.opening(barn.id)->doorStyle, DoorStyle::Hinged);
        QCOMPARE(loaded.opening(entry.id)->doorStyle, DoorStyle::EntrySidelights);
        const Opening *lw = loaded.opening(win.id);
        QCOMPARE(lw->windowStyle, WindowStyle::ArchTop);
        QCOMPARE(lw->gridPattern, GridPattern::Prairie);
        QCOMPARE(lw->casing, CasingStyle::Craftsman);
        QCOMPARE(lw->shutters, ShutterStyle::Louvered);
        QCOMPARE(loaded.opening(garage.id)->garageDesign, GarageDesign::CarriageHouse);

        // Awnings and hoppers don't count as a way out of a bedroom; a big single hung does.
        Opening awning = p.makeOpening(w.id, OpeningKind::Window, units::feet(4));
        awning.windowStyle = WindowStyle::Awning;
        awning.width = units::inches(48);
        awning.height = units::inches(48);
        awning.sill = units::inches(24);
        QVERIFY(!meetsEgress(awning));
        awning.windowStyle = WindowStyle::SingleHung;
        awning.height = units::inches(72);
        QVERIFY(meetsEgress(awning));
    }

    void saveAndLoadRoundTrip()
    {
        Project p;
        const Wall w = p.makeWall({0, 0}, {units::feet(20), 0});
        p.addWall(w);
        Opening win = p.makeOpening(w.id, OpeningKind::Window, units::feet(10));
        win.windowStyle = WindowStyle::Casement;
        p.addOpening(win);
        Opening door = p.makeOpening(w.id, OpeningKind::Door, units::feet(4));
        door.doorStyle = DoorStyle::Pocket;
        door.swingFlipped = true;
        p.addOpening(door);
        p.addRoom(p.makeRoom({{0, 0}, {units::feet(20), 0}, {units::feet(20), units::feet(12)}, {0, units::feet(12)}},
                             QStringLiteral("Living room")));
        p.setLayerVisible(p.dimensionLayer(), false);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("house.hewn"));
        QString error;
        QVERIFY2(saveProject(p, path, &error), qPrintable(error));

        Project loaded;
        QVERIFY2(loadProject(path, loaded, &error), qPrintable(error));
        QCOMPARE(loaded.walls().size(), size_t(1));
        QCOMPARE(loaded.walls().front().start, w.start);
        QCOMPARE(loaded.walls().front().end, w.end);
        QCOMPARE(loaded.openings().size(), size_t(2));
        QCOMPARE(loaded.openings().front().wallId, w.id);
        QCOMPARE(loaded.openings().at(0).windowStyle, WindowStyle::Casement);
        QCOMPARE(loaded.openings().at(1).doorStyle, DoorStyle::Pocket);
        QVERIFY(loaded.openings().at(1).swingFlipped);
        QCOMPARE(loaded.rooms().front().name, QStringLiteral("Living room"));
        QVERIFY(qAbs(loaded.totalRoomArea() - p.totalRoomArea()) < 1e-3);
        QVERIFY(!loaded.isLayerVisible(loaded.dimensionLayer()));
        // New ids never collide with loaded ones.
        QVERIFY(loaded.nextId() > loaded.rooms().front().id);
    }

    void movingCornerMovesWallsAndRoom()
    {
        Project p;
        const Polygon box{{0, 0}, {units::feet(10), 0}, {units::feet(10), units::feet(10)}, {0, units::feet(10)}};
        for (size_t i = 0; i < 4; ++i)
            p.addWall(p.makeWall(box[i], box[(i + 1) % 4]));
        p.addRoom(p.makeRoom(box));
        moveCorner(p, {units::feet(10), units::feet(10)}, {units::feet(12), units::feet(10)});
        int moved = 0;
        for (const Wall &w : p.walls())
            moved += (w.start == Vec2{units::feet(12), units::feet(10)}) + (w.end == Vec2{units::feet(12), units::feet(10)});
        QCOMPARE(moved, 2);
        QCOMPARE(units::formatArea(p.rooms().front().area()), QStringLiteral("110 sq ft"));
    }

    void pushingWallStretchesNeighbours()
    {
        Project p;
        const Polygon box{{0, 0}, {units::feet(10), 0}, {units::feet(10), units::feet(10)}, {0, units::feet(10)}};
        std::vector<Id> ids;
        for (size_t i = 0; i < 4; ++i) {
            const Wall w = p.makeWall(box[i], box[(i + 1) % 4]);
            ids.push_back(w.id);
            p.addWall(w);
        }
        p.addRoom(p.makeRoom(box));
        // The right wall runs bottom to top; its normal points left (into the room). Push it 2' out.
        pushWall(p, ids[1], -units::feet(2));
        QCOMPARE(units::formatLength(p.wall(ids[0])->length()), QStringLiteral("12' 0\""));
        QCOMPARE(units::formatLength(p.wall(ids[2])->length()), QStringLiteral("12' 0\""));
        QCOMPARE(units::formatArea(p.rooms().front().area()), QStringLiteral("120 sq ft"));
    }

    void wallFacesLineUp()
    {
        // A 2x4 interior wall carries straight on from a 2x6 exterior wall at a corner.
        const double in = units::inches(1);
        Project p;
        Wall up = p.makeWall({0, units::feet(10)}, {0, 0});  // exterior, down to the corner
        p.addWall(up);
        Wall across = p.makeWall({0, 0}, {units::feet(20), 0});
        p.addWall(across);
        Wall down = p.makeWall({0, 0}, {0, -units::feet(10)}, WallKind::Interior);
        p.addWall(down);
        QVERIFY(up.thickness > down.thickness);
        const auto fit = faceAlignment(p, up.id, down.id);
        QVERIFY(fit);
        QCOMPARE(fit->moving, down.id);  // the thinner one moves
        QVERIFY(std::abs(std::abs(fit->leftShift) - (up.thickness - down.thickness) / 2) < 0.01);
        const Vec2 n = (up.end - up.start).normalized().perpendicular();
        moveWalls(p, {down.id}, n * fit->rightShift);
        // The 2x6 and the wall across stay put; the 2x4 jogs over so the faces are flush.
        QCOMPARE(p.wall(up.id)->end, up.end);
        QCOMPARE(p.wall(across.id)->start, across.start);
        const Wall &d = *p.wall(down.id);
        QVERIFY(std::abs(std::abs(d.start.x) - (up.thickness - down.thickness) / 2) < 0.01);
        const double upFace = up.start.x - n.x * up.thickness / 2, downFace = d.start.x - n.x * d.thickness / 2;
        QVERIFY(std::abs(upFace - downFace) < 0.01);
        // The step is on purpose: the plan checker leaves it alone.
        for (const auto &i : checkDrafting(p))
            QVERIFY2(i.category != QStringLiteral("Walls"), qPrintable(i.text));
        // Dragging close snaps there too.
        const auto ups = faceLineUps(p, down.id, {}, 0.3 * in);
        QVERIFY(!ups.empty());
        QVERIFY(std::abs(ups.front().distance) < 0.01);

        // A big move still takes the corner with it, as before.
        Project q;
        Wall a = q.makeWall({0, units::feet(10)}, {0, 0});
        q.addWall(a);
        Wall b = q.makeWall({0, 0}, {0, -units::feet(10)});
        q.addWall(b);
        shiftWall(q, b.id, units::feet(3));
        QCOMPARE(q.wall(a.id)->end, q.wall(b.id)->start);
    }

    void thicknessKeepsHeldFace()
    {
        Project p;
        Wall w = p.makeWall({0, 0}, {units::feet(12), 0}, WallKind::Interior);
        w.hold = WallFace::Left;  // the face toward +y
        p.addWall(w);
        const double face = w.thickness / 2;
        setWallThickness(p, w.id, units::inches(5.5));
        const Wall &now = *p.wall(w.id);
        QVERIFY(std::abs(now.start.y + now.thickness / 2 - face) < 0.01);
        QVERIFY(std::abs(now.thickness - units::inches(5.5)) < 0.01);
        // Centre held: the centre line stays.
        Wall c = p.makeWall({0, units::feet(5)}, {units::feet(12), units::feet(5)}, WallKind::Interior);
        p.addWall(c);
        setWallThickness(p, c.id, units::inches(5.5));
        QCOMPARE(p.wall(c.id)->start.y, units::feet(5));
        // The held face is saved.
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QCOMPARE(back.wall(w.id)->hold, WallFace::Left);
        QCOMPARE(back.wall(c.id)->hold, WallFace::Centre);
    }

    void twoWallsMoveAndCentreTogether()
    {
        // A 30' x 12' box with two interior walls across it.
        const double f = units::feet(1);
        Project p;
        const Polygon box{{0, 0}, {30 * f, 0}, {30 * f, 12 * f}, {0, 12 * f}};
        for (size_t i = 0; i < 4; ++i)
            p.addWall(p.makeWall(box[i], box[(i + 1) % 4]));
        Wall a = p.makeWall({10 * f, 0}, {10 * f, 12 * f}, WallKind::Interior);
        Wall b = p.makeWall({13 * f, 0}, {13 * f, 12 * f}, WallKind::Interior);
        p.addWall(a);
        p.addWall(b);
        QVERIFY(wallsParallel(p, {a.id, b.id}));
        moveWalls(p, {a.id, b.id}, {2 * f, 0});
        QCOMPARE(p.wall(a.id)->start.x, 12 * f);
        QCOMPARE(p.wall(b.id)->end.x, 15 * f);
        QCOMPARE(p.wall(a.id)->start.y, 0.0);  // still on the outside walls
        const auto shift = centreWallsShift(p, {a.id, b.id});
        QVERIFY(shift);
        // Along a's left normal (-x): the pair's middle goes to 15'.
        moveWalls(p, {a.id, b.id}, Vec2{-1, 0} * *shift);
        QVERIFY(std::abs((p.wall(a.id)->start.x + p.wall(b.id)->start.x) / 2 - 15 * f) < 0.01);
        // Two walls joined at a corner move together, the corner with them.
        Project q;
        Wall c = q.makeWall({0, 0}, {10 * f, 0});
        Wall d = q.makeWall({10 * f, 0}, {10 * f, 10 * f});
        Wall e = q.makeWall({10 * f, 10 * f}, {0, 10 * f});
        q.addWall(c);
        q.addWall(d);
        q.addWall(e);
        moveWalls(q, {c.id, d.id}, {f, f});
        QCOMPARE(q.wall(d.id)->end, q.wall(e.id)->start);  // e stretches to follow
        QCOMPARE(q.wall(c.id)->end, (Vec2{11 * f, f}));
    }

    void matchPropertiesCopiesTypeAndStyle()
    {
        Project p;
        Wall ext = p.makeWall({0, 0}, {units::feet(20), 0});
        ext.height = units::feet(9);
        p.addWall(ext);
        Wall in = p.makeWall({0, units::feet(10)}, {units::feet(20), units::feet(10)}, WallKind::Interior);
        in.hold = WallFace::Left;
        p.addWall(in);
        const double leftFace = units::feet(10) + in.thickness / 2;
        // The interior wall takes the exterior wall's type, thickness and height; its held face stays.
        Wall src = *p.wall(ext.id);
        src.hold = WallFace::Left;
        p.replaceWall(src);
        QVERIFY(matchProperties(p, ext.id, in.id));
        const Wall &m = *p.wall(in.id);
        QCOMPARE(m.kind, WallKind::Exterior);
        QCOMPARE(m.height, units::feet(9));
        QVERIFY(std::abs(m.thickness - ext.thickness) < 0.01);
        QVERIFY(std::abs(m.start.y + m.thickness / 2 - leftFace) < 0.01);

        Opening a = p.makeOpening(ext.id, OpeningKind::Window, units::feet(5));
        a.windowStyle = WindowStyle::Casement;
        a.width = units::inches(24);
        a.grids = true;
        p.addOpening(a);
        Opening b = p.makeOpening(ext.id, OpeningKind::Window, units::feet(14));
        p.addOpening(b);
        Opening d = p.makeOpening(in.id, OpeningKind::Door, units::feet(5));
        p.addOpening(d);
        QVERIFY(matchProperties(p, a.id, b.id));
        QCOMPARE(p.opening(b.id)->windowStyle, WindowStyle::Casement);
        QCOMPARE(p.opening(b.id)->width, units::inches(24));
        QVERIFY(p.opening(b.id)->grids);
        QCOMPARE(p.opening(b.id)->offset, units::feet(14));  // stays where it was
        QVERIFY(!matchProperties(p, a.id, d.id));  // a window onto a door: no
        QVERIFY(!matchProperties(p, ext.id, d.id));
    }

    void settingWallLengthKeepsRectangles()
    {
        Project p;
        const Polygon box{{0, 0}, {units::feet(20), 0}, {units::feet(20), units::feet(15)}, {0, units::feet(15)}};
        std::vector<Id> ids;
        for (size_t i = 0; i < 4; ++i) {
            const Wall w = p.makeWall(box[i], box[(i + 1) % 4]);
            ids.push_back(w.id);
            p.addWall(w);
        }
        p.addRoom(p.makeRoom(box));
        setWallLength(p, ids[1], units::feet(18));  // right wall, 15' -> 18'
        QCOMPARE(units::formatArea(p.rooms().front().area()), QStringLiteral("360 sq ft"));
        QCOMPARE(units::formatLength(p.wall(ids[3])->length()), QStringLiteral("18' 0\""));
        // A lone wall just gets longer.
        const Wall lone = p.makeWall({0, units::feet(40)}, {units::feet(10), units::feet(40)});
        p.addWall(lone);
        setWallLength(p, lone.id, units::feet(12));
        QCOMPARE(units::formatLength(p.wall(lone.id)->length()), QStringLiteral("12' 0\""));
    }

    void slidingKeepsOpeningInsideWall()
    {
        Project p;
        const Wall w = p.makeWall({0, 0}, {units::feet(10), 0});
        p.addWall(w);
        const Opening door = p.makeOpening(w.id, OpeningKind::Door, units::feet(5));
        QCOMPARE(slideOffset(w, door, {units::feet(4), 300}), units::feet(4));
        QCOMPARE(slideOffset(w, door, {-units::feet(3), 0}), door.width / 2);
        QCOMPARE(slideOffset(w, door, {units::feet(30), 0}), units::feet(10) - door.width / 2);
    }

    void hitTestPrefersCornersThenOpenings()
    {
        Project p;
        const Wall w = p.makeWall({0, 0}, {units::feet(10), 0});
        p.addWall(w);
        const Opening o = p.makeOpening(w.id, OpeningKind::Window, units::feet(5));
        p.addOpening(o);
        QCOMPARE(hitTest(p, {10, 10}, 50).kind, HitKind::Corner);
        QCOMPARE(hitTest(p, {units::feet(5), 20}, 50).id, o.id);
        QCOMPARE(hitTest(p, {units::feet(8), 20}, 50).kind, HitKind::Wall);
        QCOMPARE(hitTest(p, {units::feet(5), units::feet(5)}, 50).kind, HitKind::None);
        // On a jamb: the edge says which, to drag it wider.
        QCOMPARE(hitTest(p, {units::feet(5), 20}, 50).edge, -1);
        QCOMPARE(hitTest(p, {units::feet(5) - o.width / 2 + 10, 20}, 50).edge, 0);
        QCOMPARE(hitTest(p, {units::feet(5) + o.width / 2 - 10, 20}, 50).edge, 1);
    }

    void roomSelectionBringsItsWallsAndOpenings()
    {
        Project p;
        const Polygon box{{0, 0}, {units::feet(10), 0}, {units::feet(10), units::feet(8)}, {0, units::feet(8)}};
        Id firstWall = 0;
        for (size_t i = 0; i < 4; ++i) {
            const Wall w = p.makeWall(box[i], box[(i + 1) % 4]);
            if (!firstWall)
                firstWall = w.id;
            p.addWall(w);
        }
        p.addWall(p.makeWall({units::feet(30), 0}, {units::feet(40), 0}));  // unrelated
        p.addOpening(p.makeOpening(firstWall, OpeningKind::Door, units::feet(5)));
        const Room room = p.makeRoom(box);
        p.addRoom(room);

        const Selection sel = gather(p, {room.id});
        QCOMPARE(sel.walls.size(), size_t(4));
        QCOMPARE(sel.openings.size(), size_t(1));

        const auto added = insertCopy(p, sel, translateBy({units::feet(15), 0}));
        QCOMPARE(added.size(), size_t(6));
        QCOMPARE(p.walls().size(), size_t(9));
        QCOMPARE(p.rooms().size(), size_t(2));
        // The copied door hangs on a copied wall, not the original.
        QVERIFY(p.openings().back().wallId != firstWall);
        QVERIFY(p.wall(p.openings().back().wallId) != nullptr);
    }

    void mirrorAndRotateKeepShape()
    {
        Project p;
        const Polygon l{{0, 0}, {units::feet(20), 0}, {units::feet(20), units::feet(10)}, {units::feet(10), units::feet(10)},
                        {units::feet(10), units::feet(20)}, {0, units::feet(20)}};
        const Room room = p.makeRoom(l);
        p.addRoom(room);
        const double before = p.totalRoomArea();
        const Selection sel = gather(p, {room.id});
        const Bounds b = bounds(sel);
        QCOMPARE(b.width(), units::feet(20));

        transformInPlace(p, sel, mirrorLeftRight(b.center().x), true);
        QCOMPARE(p.rooms().front().boundary.at(1), (Vec2{0, 0}));
        QVERIFY(qAbs(p.totalRoomArea() - before) < 1e-6);

        const Polygon start = p.rooms().front().boundary;
        for (int i = 0; i < 4; ++i)
            transformInPlace(p, gather(p, {room.id}), rotateQuarter(b.center(), true));
        for (size_t i = 0; i < start.size(); ++i)
            QVERIFY(distance(p.rooms().front().boundary[i], start[i]) < 1e-6);
    }

    void triangulatesLShape()
    {
        const Polygon l{{0, 0}, {2000, 0}, {2000, 1000}, {1000, 1000}, {1000, 2000}, {0, 2000}};
        for (bool reversed : {false, true}) {
            Polygon poly = l;
            if (reversed)
                std::reverse(poly.begin(), poly.end());
            const auto tris = triangulate(poly);
            QCOMPARE(tris.size(), size_t(4));
            double sum = 0;
            for (const auto &t : tris)
                sum += area({poly[t[0]], poly[t[1]], poly[t[2]]});
            QCOMPARE(sum, 3e6);
        }
    }

    void meshCutsOpenings()
    {
        Project p;
        const Wall w = p.makeWall({0, 0}, {units::feet(10), 0});
        p.addWall(w);
        const size_t solid = buildMesh(p).triangles.size();
        QCOMPARE(solid, size_t(12));  // one box
        p.addOpening(p.makeOpening(w.id, OpeningKind::Window, units::feet(5)));
        const Mesh m = buildMesh(p);
        // Left piece, below sill, above head, right piece, glass = 5 boxes,
        // plus casing on the outside (head, two sides and a sill), jambs and sashes.
        const auto trim = std::count_if(m.triangles.begin(), m.triangles.end(), [](const Triangle &t) { return t.surface == Surface::Trim; });
        QCOMPARE(m.triangles.size() - size_t(trim), size_t(60));
        QCOMPARE(trim, 48 + 4 * 12 + 8 * 12);  // casing, jambs and sill, two sliding sashes
        QCOMPARE(m.max.z, w.height);

        // A door is shown shut: its slab fills the opening.
        Project d;
        const Wall dw = d.makeWall({0, 0}, {units::feet(10), 0}, WallKind::Interior);
        d.addWall(dw);
        const Opening door = d.makeOpening(dw.id, OpeningKind::Door, units::feet(5));
        d.addOpening(door);
        const Mesh dm = buildMesh(d);
        double slabTop = 0;
        for (const Triangle &t : dm.triangles)
            if (t.color == 0xf3f1eb)
                for (const Vec3 &v : t.p)
                    slabTop = std::max(slabTop, v.z);
        QVERIFY(slabTop > door.height - units::inches(1.5) && slabTop < door.height);
    }

    void floorsStackAndSaveAndLoad()
    {
        Project p;
        QCOMPARE(p.levels().size(), size_t(1));
        const Id first = p.activeLevel();
        p.addWall(p.makeWall({0, 0}, {units::feet(10), 0}));
        const Id second = p.addLevelAbove();
        const Id basement = p.addLevelBelow();
        QCOMPARE(p.levels().front().id, basement);  // sorted bottom to top
        QCOMPARE(p.levels().back().id, second);
        QCOMPARE(p.levels().back().name, QStringLiteral("Second floor"));
        QVERIFY(p.level(second)->elevation > units::feet(9));
        QVERIFY(p.level(basement)->elevation < 0);
        QCOMPARE(p.levelBelow(second)->id, first);

        p.setActiveLevel(second);
        const Wall upper = p.makeWall({0, 0}, {units::feet(10), 0});
        QCOMPARE(upper.level, second);
        p.addWall(upper);
        // Moving a corner upstairs leaves the same corner downstairs alone.
        moveCorner(p, {0, 0}, {units::feet(-1), 0});
        QCOMPARE(p.walls().front().start, (Vec2{0, 0}));
        QCOMPARE(p.wall(upper.id)->start, (Vec2{units::feet(-1), 0}));
        // Each floor's walls stand on its own elevation in 3D.
        QVERIFY(buildMesh(p).max.z > units::feet(18));
        QVERIFY(buildMesh(p, first).max.z < units::feet(10));

        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("two-storey.hewn"));
        QVERIFY(saveProject(p, path));
        Project loaded;
        QVERIFY(loadProject(path, loaded));
        QCOMPARE(loaded.levels().size(), size_t(3));
        QCOMPARE(loaded.activeLevel(), second);
        QCOMPARE(loaded.wall(upper.id)->level, second);

        QVERIFY(loaded.removeLevel(second));
        QCOMPARE(loaded.walls().size(), size_t(1));
    }

    void filesWithoutFloorsLoadOnTheFirstFloor()
    {
        QJsonObject wall{{"id", "7"}, {"start", QJsonArray{0, 0}}, {"end", QJsonArray{3000, 0}}, {"thickness", 150},
                         {"height", 2700}, {"kind", "exterior"}, {"layer", "1"}};
        const QJsonObject old{{"format", "hewnhome"}, {"version", 1}, {"walls", QJsonArray{wall}}};
        Project p;
        QVERIFY(fromJson(old, p));
        QCOMPARE(p.levels().size(), size_t(1));
        QCOMPARE(p.walls().front().level, p.activeLevel());
        QVERIFY(p.activeLevel() != 7);  // the new level id does not collide with loaded ids
    }

    void stairsFitTheFloorHeight()
    {
        Project p;
        p.addLevelAbove();
        Stair s = p.makeStair({0, 0}, {0, 1});
        p.addStair(s);
        const StairLayout straight = layoutStair(p, s);
        // 9' walls + 12" floor = 10' rise: 16 risers of 7 1/2", 15 treads of 10 1/2".
        QCOMPARE(straight.risers, 16);
        QCOMPARE(units::formatLength(straight.riser, units::System::Imperial, 8), QStringLiteral("7 1/2\""));
        QCOMPARE(straight.steps.size(), size_t(15));
        QCOMPARE(units::formatLength(distance(straight.walkLine.front(), straight.walkLine.back())), QStringLiteral("13' 1 1/2\""));
        QVERIFY(straight.riser <= p.defaults.maxRiser);

        s.shape = StairShape::LTurnRight;
        const StairLayout l = layoutStair(p, s);
        QCOMPARE(l.steps.size(), size_t(15));  // 7 treads, a landing, 7 treads
        QVERIFY(l.steps.at(7).landing);
        QCOMPARE(l.steps.back().top, 15 * l.riser);
        QVERIFY(l.walkLine.back().x > 0);  // turning right from heading north goes east

        p.replaceStair(s);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("stairs.hewn"));
        QVERIFY(saveProject(p, path));
        Project loaded;
        QVERIFY(loadProject(path, loaded));
        QCOMPARE(loaded.stairs().size(), size_t(1));
        QCOMPARE(loaded.stairs().front().shape, StairShape::LTurnRight);
        QCOMPARE(hitTest(loaded, {0, units::feet(2)}, 10).kind, HitKind::Stair);
    }

    void stairsCutFloorOpenings()
    {
        // Cutting one square out of another leaves the ring around it.
        const Polygon big{{0, 0}, {100, 0}, {100, 100}, {0, 100}};
        const Polygon mid{{40, 40}, {60, 40}, {60, 60}, {40, 60}};
        double ring = 0;
        for (const Polygon &piece : subtractConvex(big, mid))
            ring += area(piece);
        QCOMPARE(std::round(ring), 10000.0 - 400.0);
        QCOMPARE(subtractConvex(mid, {{200, 200}, {300, 200}, {300, 300}}).size(), size_t(1));
        QVERIFY(subtractConvex(mid, big).empty());

        Project p;
        const Id ground = p.activeLevel();
        Stair s = p.makeStair({0, 0}, {0, 1});
        p.addStair(s);
        QVERIFY(stairOpening(p, s).pieces.empty());  // nothing above: no hole

        const Id upstairs = p.addLevelAbove();
        p.setActiveLevel(ground);
        const StairOpening hole = stairOpening(p, s);
        QCOMPARE(hole.level, upstairs);
        QCOMPARE(hole.pieces.size(), size_t(1));
        // 10' rise, 12" floor: treads from 28 1/2" up lack 6'8" headroom, so the hole
        // starts at the 4th tread and runs to the top: 12 treads of 10 1/2" = 10' 6".
        const StairLayout l = layoutStair(p, s);
        double len = 0;
        for (const Polygon &piece : hole.pieces)
            len += area(piece) / s.width;
        QCOMPARE(units::formatLength(len), QStringLiteral("10' 6\""));
        QCOMPARE(hole.edges.size(), size_t(4));
        // Open on both long sides and the bottom; the top is where you step off.
        QVERIFY(std::abs(hole.guardLength() - (2 * len + s.width)) < 1);
        QVERIFY(floorOpenings(p, ground).empty());
        QCOMPARE(floorOpenings(p, upstairs).size(), size_t(1));

        // A wall upstairs along the east side takes away that guard.
        const double t = p.defaults.exteriorWallThickness;
        const double east = s.width / 2 + t / 2;
        Wall w = p.makeWall({east, 0}, {east, units::feet(20)});
        w.level = upstairs;
        p.addWall(w);
        QVERIFY(std::abs(stairOpening(p, s).guardLength() - (len + s.width)) < 1);

        // The upstairs floor loses the hole; materials frame it and rail it.
        const double f = units::feet(1);
        Room r = p.makeRoom({{-10 * f, -5 * f}, {10 * f, -5 * f}, {10 * f, 20 * f}, {-10 * f, 20 * f}}, QStringLiteral("Loft"));
        r.level = upstairs;
        p.addRoom(r);
        const Level *up = p.level(upstairs);
        double floorArea = 0;
        for (const Triangle &tri : buildMesh(p).triangles)
            if (tri.surface == Surface::Floor && std::abs(tri.p[0].z - (up->elevation + 2)) < 0.5)
                floorArea += 0.5 * std::abs(cross(tri.p[1] - tri.p[0], tri.p[2] - tri.p[0]).z);
        QVERIFY(std::abs(floorArea - (500 * f * f - len * s.width)) < 1000);
        bool header = false, guard = false;
        for (const MaterialLine &m : materialsList(p)) {
            header |= m.item.startsWith(QStringLiteral("Doubled header"));
            guard |= m.item.startsWith(QStringLiteral("Guard rail")) && m.quantity == std::ceil((len + s.width) / 304.8 - 1e-9);
        }
        QVERIFY(header);
        QVERIFY(guard);

        // L-shaped: the upper flight, the landing and the last flight.
        s.shape = StairShape::LTurnLeft;
        p.replaceStair(s);
        QCOMPARE(stairOpening(p, s).pieces.size(), size_t(3));
        Q_UNUSED(l);
    }

    void starterTemplatesAreComplete()
    {
        const double sqft = 304.8 * 304.8;
        for (const TemplateInfo &t : starterTemplates()) {
            const Project p = buildTemplate(t.kind);
            QVERIFY2(!p.walls().empty() && !p.rooms().empty() && !p.openings().empty(), qPrintable(t.name));
            QVERIFY2(p.roof.enabled, qPrintable(t.name));
            // Every opening sits on a wall and fits on it.
            for (const Opening &o : p.openings()) {
                const Wall *w = p.wall(o.wallId);
                QVERIFY2(w, qPrintable(t.name));
                QVERIFY2(o.offset - o.width / 2 >= -1 && o.offset + o.width / 2 <= w->length() + 1, qPrintable(t.name));
            }
            // Rooms tile the walls' centre lines, and the stated size is to the
            // outside of the walls, on round numbers ("56' x 28'").
            double rooms = 0, outlines = 0, outside = 0;
            for (const Room &r : p.rooms())
                rooms += area(r.boundary);
            for (const Level &l : p.levels()) {
                const Polygon centre = exteriorOutline(p, l.id);
                outlines += area(centre);
                Wall typical;
                typical.kind = WallKind::Exterior;
                typical.thickness = p.defaults.exteriorWallThickness;
                const Polygon faces = insetPolygon(centre, -dimensionFaceOffset(p, typical));
                outside += area(faces);
                for (Vec2 v : faces)
                    for (double c : {v.x, v.y})
                        QVERIFY2(std::abs(c / 304.8 - std::round(c / 304.8)) < 0.01, qPrintable(t.name + QStringLiteral(": outside face off the foot")));
            }
            QVERIFY2(std::abs(rooms - outlines) < sqft, qPrintable(t.name));
            QVERIFY2(t.description.contains(QStringLiteral("%L1 sq ft").arg(qRound(outside / sqft))), qPrintable(t.name));
            // The plan checker finds nothing to fix in a fresh template (a garage door
            // as wide as the wall is the one thing a portal frame answers).
            for (const PlanIssue &i : checkPlan(p))
                QVERIFY2(i.text.contains(QLatin1String("portal frame")), qPrintable(t.name + QStringLiteral(": ") + i.text));
            // Fixtures are against a wall, inside a room on their floor.
            for (const Fixture &f : p.fixtures()) {
                bool inRoom = false;
                for (const Room &r : p.rooms())
                    inRoom |= r.level == f.level && containsPoint(r.boundary, f.position);
                QVERIFY2(inRoom, qPrintable(t.name + QStringLiteral(": ") + fixtureSpec(f.kind).name));
            }
            QVERIFY(!materialsList(p).empty());
            Project loaded;
            QVERIFY(fromJson(toJson(p), loaded));
            QCOMPARE(loaded.openings().size(), p.openings().size());
        }
        const Project two = buildTemplate(StarterTemplate::TwoStory);
        QCOMPARE(two.levels().size(), size_t(2));
        QCOMPARE(two.activeLevel(), two.levels().front().id);
        QCOMPARE(floorOpenings(two, two.levels().back().id).size(), size_t(1));
        const Project garage = buildTemplate(StarterTemplate::Garage);
        bool overhead = false;
        for (const Opening &o : garage.openings())
            overhead |= o.doorStyle == DoorStyle::Garage && std::abs(o.width - units::feet(16)) < 1;
        QVERIFY(overhead);
    }

    void costEstimates()
    {
        // Lumber is priced by size and length; studs by the wall height they are cut for.
        QCOMPARE(typicalUnitPrice({QStringLiteral("Framing"), QStringLiteral("2x6 x 16' plates, exterior walls"), 1, QStringLiteral("pcs")}),
                 0.95 * 16);
        const double stud8 = typicalUnitPrice({QStringLiteral("Framing"), QStringLiteral("2x4 studs, 92 5/8\" precut (8' walls)"), 1, QStringLiteral("pcs")});
        QVERIFY(stud8 > 3 && stud8 < 6);
        QVERIFY(typicalUnitPrice({QStringLiteral("Decks and porches"), QStringLiteral("2x8 x 12' joists, treated"), 1, QStringLiteral("pcs")}) >
                typicalUnitPrice({QStringLiteral("Framing"), QStringLiteral("2x8 x 12' joists"), 1, QStringLiteral("pcs")}));
        QCOMPARE(typicalUnitPrice({QStringLiteral("Cabinets and fixtures"), QStringLiteral("Base cabinet, 24\" wide"), 1, QStringLiteral("pcs")}), 9.0 * 24);
        QVERIFY(typicalUnitPrice({QStringLiteral("Doors and windows"), QStringLiteral("Sliding window, 48\" x 48\""), 1, QStringLiteral("pcs")}) >
                typicalUnitPrice({QStringLiteral("Doors and windows"), QStringLiteral("Sliding window, 24\" x 48\""), 1, QStringLiteral("pcs")}));

        Project p = buildTemplate(StarterTemplate::Ranch);
        CostEstimate e = estimateCost(p);
        QCOMPARE(e.unpriced, 0);  // every item in a starter plan has a typical price
        QVERIFY(e.labor > 0 && e.allowances > 0);
        QVERIFY(std::abs(e.total - (e.material + e.labor + e.allowances + e.tax + e.overheadProfit + e.contingency)) < 0.01);
        QVERIFY2(e.perSquareFoot() > 90 && e.perSquareFoot() < 250, qPrintable(formatMoney(e.perSquareFoot())));
        double sum = 0;
        for (const CostCategory &c : e.categories)
            sum += c.material + c.labor;
        QVERIFY(std::abs(sum - (e.material + e.labor + e.allowances)) < 0.01);

        // A region scales typical prices; a typed price wins and is saved with the plan.
        p.costs.regionFactor = 1.3;
        const CostEstimate dear = estimateCost(p);
        QVERIFY(std::abs(dear.material - e.material * 1.3) < 1);
        const QString shingles = QStringLiteral("Architectural shingles, bundles");
        p.costs.prices[shingles] = 0;
        p.costs.includeLabor = false;
        p.costs.salesTax = 8.25;
        const CostEstimate own = estimateCost(p);
        QCOMPARE(own.labor, 0.0);
        QVERIFY(std::abs(own.tax - own.material * 0.0825) < 0.01);
        for (const CostLine &c : own.lines)
            if (c.line.item == shingles)
                QVERIFY(c.custom && c.material == 0);
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QVERIFY(loaded.costs == p.costs);
        QVERIFY(costCsv(own).contains(QStringLiteral("Total")));
        QCOMPARE(formatMoney(1234.5), QStringLiteral("$1,235"));
        QCOMPARE(formatMoney(12.5, true), QStringLiteral("$12.50"));
    }

    void foundationPlans()
    {
        const double f = units::feet(1);
        // Offsetting a square grows each side by twice the offset.
        const Polygon sq{{0, 0}, {10 * f, 0}, {10 * f, 10 * f}, {0, 10 * f}};
        QVERIFY(std::abs(area(offsetPolygon(sq, f)) - 144 * f * f) < 1);
        QVERIFY(std::abs(area(offsetPolygon(sq, -f)) - 64 * f * f) < 1);

        Project p;
        QVERIFY(foundationPlan(p).empty());
        addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}});
        FoundationPlan slab = foundationPlan(p);
        QVERIFY(!slab.empty());
        const double t = p.defaults.exteriorWallThickness;
        QVERIFY(std::abs(slab.area - (40 * f + t) * (30 * f + t)) < 10);
        QVERIFY(slab.girders.empty() && slab.piers.empty());
        // Bolts 12" from each corner and no more than 6' apart: 40' sides take 8, 30' sides take 6.
        QCOMPARE(slab.anchorBolts.size(), size_t(2 * 8 + 2 * 6));
        bool concrete = false, mesh = false;
        for (const MaterialLine &l : materialsList(p)) {
            concrete |= l.item.startsWith(QStringLiteral("Ready-mix concrete")) && l.quantity > 30 && l.quantity < 50;  // slab and an edge to frost depth
            mesh |= l.item.startsWith(QStringLiteral("Welded wire mesh"));
        }
        QVERIFY(concrete);
        QVERIFY(mesh);

        // Crawlspace: girders so no joist spans more than 14' (29' inside takes two), piers at 8' or less.
        p.foundation.kind = FoundationKind::Crawlspace;
        const FoundationPlan crawl = foundationPlan(p);
        QCOMPARE(crawl.girders.size(), size_t(2));
        QVERIFY(crawl.joistSpan <= kMaxJoistSpan);
        QCOMPARE(crawl.piers.size(), size_t(8));  // each 40' girder in five bays
        QVERIFY(foundationNotes(p, crawl).join(QLatin1Char(' ')).contains(QStringLiteral("stem wall")));
        bool joists = false;
        for (const MaterialLine &l : materialsList(p))
            joists |= l.item.contains(QStringLiteral("floor joists"));
        QVERIFY(joists);

        // 11 7/8" I-joists at 16" span the 29' in two, on one girder; the floor rises with them.
        const double joistTop2x10 = floorSystem(p).joistBottom;
        p.foundation.joist = FloorJoist::IJoist11_875;
        const FoundationPlan iPlan = foundationPlan(p);
        QCOMPARE(iPlan.girders.size(), size_t(1));
        QVERIFY(iPlan.joistSpan <= maxJoistSpan(p.foundation));
        QVERIFY(std::abs((joistTop2x10 - floorSystem(p).joistBottom) - units::inches(11.875 - 9.25)) < 0.5);
        bool iJoists = false, lsl = false;
        for (const MaterialLine &l : materialsList(p)) {
            iJoists |= l.item.contains(QStringLiteral("I-joist x ")) && l.item.contains(QStringLiteral("floor joists"));
            lsl |= l.item.contains(QStringLiteral("LSL rim board"));
        }
        QVERIFY(iJoists && lsl);
        // Wider spacing shortens the allowed span; the settings save and load.
        p.foundation.joistSpacing = units::inches(24);
        p.foundation.subfloorThickness = units::inches(1.125);
        QVERIFY(maxJoistSpan(p.foundation) < units::feet(18.5));
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QVERIFY(back.foundation == p.foundation);
        p.foundation = FoundationSettings{};
        p.foundation.kind = FoundationKind::Crawlspace;
        // With a foundation drawn, the estimate prices it instead of a foundation allowance.
        for (const CostLine &c : estimateCost(p).lines)
            QVERIFY(c.line.item != QStringLiteral("Foundation and slab"));

        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QVERIFY(loaded.foundation == p.foundation);
    }

    void framingPlans()
    {
        Project p;
        const double f = units::feet(1);
        p.addWall(p.makeWall({0, 0}, {16 * f, 0}));
        const Id wallId = p.walls().front().id;
        WallFraming plain = wallFraming(p, p.walls().front());
        QCOMPARE(plain.stud, QStringLiteral("2x6"));
        QCOMPARE(plain.studs.size(), size_t(13));  // 16' at 16" on centre: 12 spaces, 13 studs
        QVERIFY(plain.headers.empty());

        // A 36" window: its 37" rough opening takes out common studs and adds kings, jacks and a header.
        p.addOpening(p.makeOpening(wallId, OpeningKind::Window, 8 * f));
        const WallFraming framed = wallFraming(p, p.walls().front());
        QCOMPARE(framed.headers.size(), size_t(1));
        QCOMPARE(framed.kings.size(), size_t(2));
        QCOMPARE(framed.jacks.size(), size_t(2));
        QCOMPARE(framed.headers.front().size, QStringLiteral("(2) 2x8"));
        for (double c : framed.studs)
            QVERIFY(c < 8 * f - units::inches(18.5) - kStudThickness || c > 8 * f + units::inches(18.5) + kStudThickness);
        QCOMPARE(headerSize(units::feet(3), true), QStringLiteral("(2) 2x6"));
        QCOMPARE(headerSize(units::feet(6), true), QStringLiteral("(2) 2x10"));
        QVERIFY(headerSize(units::feet(16), true).contains(QStringLiteral("LVL")));
        QCOMPARE(headerSize(units::feet(3), false), QStringLiteral("2x4 flat"));

        // Over a closed one-storey house: trusses if there is a roof, spanning the short way.
        Project house;
        addLoop(house, {{0, 10 * f}, {40 * f, 10 * f}, {40 * f, 40 * f}, {0, 40 * f}});
        house.roof.enabled = true;
        const OverheadFraming over = overheadFraming(house, house.activeLevel());
        QVERIFY(over.valid);
        QVERIFY(over.text.contains(QStringLiteral("trusses")));
        QCOMPARE(over.direction.y, 1.0);
        QVERIFY(!framingNotes(p, p.activeLevel()).isEmpty());
    }

    void plumbingAndHvacPlans()
    {
        QCOMPARE(drainageUnits(FixtureKind::Toilet), 3);
        QVERIFY(!needsHotWater(FixtureKind::Toilet));
        QVERIFY(needsColdWater(FixtureKind::Refrigerator));
        QVERIFY(!needsColdWater(FixtureKind::Dishwasher) && needsHotWater(FixtureKind::Dishwasher));

        const Project ranch = buildTemplate(StarterTemplate::Ranch);
        const Id ground = ranch.levels().front().id;
        const MepPlan plumb = plumbingPlan(ranch, ground);
        int drains = 0, hot = 0, cold = 0, vents = 0;
        bool sewer = false;
        for (const Run &r : plumb.runs) {
            drains += r.kind == RunKind::Drain;
            hot += r.kind == RunKind::Hot;
            cold += r.kind == RunKind::Cold;
        }
        for (const Mark &m : plumb.marks) {
            vents += m.kind == MarkKind::Stack && m.text == QStringLiteral("VTR");
            sewer |= m.kind == MarkKind::Cleanout && m.text.contains(QStringLiteral("sewer"));
        }
        QVERIFY(sewer);
        QCOMPARE(vents, 4);  // kitchen, bath, primary bath, laundry
        int drained = 0, hotFixtures = 0, coldFixtures = 0;
        for (const Fixture &f : ranch.fixtures()) {
            drained += drainageUnits(f.kind) > 0;
            hotFixtures += needsHotWater(f.kind);
            coldFixtures += needsColdWater(f.kind) && f.kind != FixtureKind::WaterHeater;
        }
        QCOMPARE(drains, drained + 1);  // a branch each, plus the building drain
        QCOMPARE(hot, hotFixtures);
        QCOMPARE(cold, coldFixtures);

        const MepPlan air = hvacPlan(ranch, ground);
        int supplies = 0, returns = 0, equipment = 0;
        for (const Mark &m : air.marks) {
            supplies += m.kind == MarkKind::Supply;
            returns += m.kind == MarkKind::Return;
            equipment += m.kind == MarkKind::Equipment;
        }
        QCOMPARE(equipment, 1);
        QVERIFY(supplies >= 10);
        QVERIFY(returns >= 3);  // the central return plus a jump duct in each bedroom
        const HvacSizing size = hvacSizing(ranch);
        QVERIFY(size.fromLoads);  // from the room-by-room loads (see test_mep)
        QVERIFY(size.coolingTons >= 1.5 && size.coolingTons <= 3.0);

        // Two floors: the upstairs stack lands on the ground floor's drain.
        const Project two = buildTemplate(StarterTemplate::TwoStory);
        bool fromAbove = false;
        for (const Mark &m : plumbingPlan(two, two.levels().front().id).marks)
            fromAbove |= m.text.contains(QStringLiteral("from above"));
        QVERIFY(fromAbove);

        bool pex = false, heatPump = false, allowance = false;
        for (const CostLine &c : estimateCost(ranch).lines) {
            pex |= c.line.item.startsWith(QStringLiteral("PEX pipe")) && c.unitPrice > 0;
            heatPump |= c.line.item.startsWith(QStringLiteral("Heat pump system, ")) && c.unitPrice > 3000;
            allowance |= c.line.item == QStringLiteral("Plumbing rough-in and supply") || c.line.item == QStringLiteral("Heating and cooling");
        }
        QVERIFY(pex);
        QVERIFY(heatPump);
        QVERIFY(!allowance);
    }

    void walkThroughDoorsNotWalls()
    {
        const Project p = buildTemplate(StarterTemplate::Ranch);
        const WalkPose start = walkStart(p);
        const Polygon outline = exteriorOutline(p, start.level);
        QVERIFY(!containsPoint(outline, start.position));  // outside the front door
        QVERIFY(!walkBlocked(p, start.level, start.position));
        // Straight ahead goes in through the door.
        const Vec2 in = walkStep(p, start.level, start.position, start.position + start.facing * 5000.0);
        QVERIFY(containsPoint(outline, in));
        // Off to the side of the door, the wall stops you outside.
        const Vec2 side = start.facing.perpendicular() * 1500.0;
        const Vec2 beside = walkStep(p, start.level, start.position, start.position + side);
        const Vec2 stopped = walkStep(p, start.level, beside, beside + start.facing * 5000.0);
        QVERIFY(!containsPoint(outline, stopped));
        QVERIFY(distance(stopped, beside) > 1000.0);  // got right up to the wall
    }

    void walkUpAndDownStairs()
    {
        const Project p = buildTemplate(StarterTemplate::TwoStory);
        QVERIFY(!p.stairs().empty());
        const Stair &s = p.stairs().front();
        const Id ground = s.level;
        const Level *above = levelAbove(p, ground);
        QVERIFY(above);
        // A step back from the bottom tread, walking up the flight.
        Vec2 at = s.start - s.direction * 600.0;
        Id level = ground;
        QVERIFY(!walkBlocked(p, level, at));
        double highest = 0;
        for (int i = 0; i < 400 && level == ground; ++i) {
            at = walkMove(p, level, at, at + s.direction * 50.0);
            if (level == ground)
                highest = std::max(highest, walkStairHeight(p, level, at));
        }
        QCOMPARE(level, above->id);  // off the top onto the floor above
        QVERIFY(highest > above->elevation - p.level(ground)->elevation - units::inches(16));
        QVERIFY(!walkOverStairHole(p, level, at));
        // Turn round and walk back down: into the hole, onto the stair, down to the bottom.
        bool wentDown = false;
        for (int i = 0; i < 400; ++i) {
            at = walkMove(p, level, at, at - s.direction * 50.0);
            if (level == ground) {
                wentDown = true;
                if (walkStairHeight(p, level, at) <= 0)
                    break;
            }
        }
        QVERIFY(wentDown);
        QCOMPARE(walkStairHeight(p, level, at), 0.0);
        // Page Down from somewhere upstairs lands in a room on the ground floor.
        const Vec2 landed = walkLanding(p, ground, Vec2{-1e5, -1e5});
        QVERIFY(std::any_of(p.rooms().begin(), p.rooms().end(),
                            [&](const Room &r) { return r.level == ground && containsPoint(r.boundary, landed); }));
    }

    void walkingOpensDoorsAndTrimsRooms()
    {
        const Project p = buildTemplate(StarterTemplate::Ranch);
        MeshOptions open;
        open.openDoors = true;
        const Mesh shut = buildMesh(p, 0, {}), walking = buildMesh(p, 0, open);
        auto count = [](const Mesh &m, Surface s) {
            return std::count_if(m.triangles.begin(), m.triangles.end(), [&](const Triangle &t) { return t.surface == s; });
        };
        QVERIFY(count(shut, Surface::Glass) > 0);
        QCOMPARE(count(walking, Surface::Glass), count(shut, Surface::Glass));
        // A hinged door shut lies along its wall; open, a slab stands square to it.
        for (const Opening &o : p.openings()) {
            if (o.kind != OpeningKind::Door || o.doorStyle != DoorStyle::Hinged)
                continue;
            const Wall *w = p.wall(o.wallId);
            const Vec2 dir = (w->end - w->start).normalized();
            const Vec2 mid = w->start + dir * o.offset;
            auto across = [&](const Mesh &m) {
                // The biggest stretch, across the wall, of door-slab corners near this doorway.
                double most = 0;
                for (const Triangle &t : m.triangles)
                    if (t.surface == Surface::Trim && t.color == (w->kind == WallKind::Exterior ? 0x6e4a2fu : 0xf3f1ebu))
                        for (const Vec3 &v : t.p)
                            if (distance(Vec2{v.x, v.y}, mid) < o.width * 1.5)
                                most = std::max(most, std::abs(dot(Vec2{v.x, v.y} - mid, dir.perpendicular())));
                return most;
            };
            QVERIFY(across(walking) > across(shut) + o.width * 0.5);
            break;
        }
        // Baseboard and casings inside: painted trim boards low on the inside faces.
        const auto low = std::count_if(shut.triangles.begin(), shut.triangles.end(), [](const Triangle &t) {
            return t.surface == Surface::Trim && t.color == 0xf4f2ecu && t.p[0].z < units::inches(4) + 1;
        });
        QVERIFY(low > 100);
    }

    void remodelPhases()
    {
        Project p = buildTemplate(StarterTemplate::Ranch);
        QVERIFY(!p.isRemodel());
        QVERIFY(remodelNotes(p).isEmpty());
        auto has = [](const std::vector<MaterialLine> &lines, const QString &cat, const QString &start = {}) {
            return std::any_of(lines.begin(), lines.end(),
                               [&](const MaterialLine &l) { return l.category == cat && l.item.startsWith(start); });
        };
        const auto before = materialsList(p);
        QVERIFY(has(before, "Roofing"));
        QVERIFY(has(before, "Foundation"));
        QVERIFY(!has(before, "Demolition"));

        // Everything is existing; one interior wall (with its door) comes out, plus a window and a toilet.
        Id insideWall = 0, window = 0, toilet = 0;
        for (Wall w : p.walls()) {
            w.phase = Phase::Existing;
            p.replaceWall(w);
        }
        for (Opening o : p.openings()) {
            o.phase = Phase::Existing;
            p.replaceOpening(o);
        }
        for (Fixture f : p.fixtures()) {
            f.phase = Phase::Existing;
            p.replaceFixture(f);
            if (f.kind == FixtureKind::Toilet && !toilet)
                toilet = f.id;
        }
        for (Room r : p.rooms()) {
            r.phase = Phase::Existing;
            p.replaceRoom(r);
        }
        QVERIFY(p.isRemodel());
        QVERIFY(!p.hasDemolition());
        const auto existingOnly = materialsList(p);
        QVERIFY(!has(existingOnly, "Roofing"));
        QVERIFY(!has(existingOnly, "Foundation"));
        QVERIFY(!has(existingOnly, "Doors and windows"));
        QVERIFY(!has(existingOnly, "Flooring"));
        QVERIFY(!has(existingOnly, "Demolition"));
        p.remodel.keepRoof = false;  // a re-roof brings the roofing back
        QVERIFY(has(materialsList(p), "Roofing"));

        for (const Wall &w : p.walls())
            if (w.kind == WallKind::Interior && !p.openingsOnWall(w.id).empty() && !insideWall)
                insideWall = w.id;
        for (const Opening &o : p.openings())
            if (o.kind == OpeningKind::Window && !window)
                window = o.id;
        QVERIFY(insideWall && window && toilet);
        Wall gone = *p.wall(insideWall);
        gone.phase = Phase::Demolish;
        p.replaceWall(gone);
        Opening out = *p.opening(window);
        out.phase = Phase::Demolish;
        p.replaceOpening(out);
        Fixture loo = *p.fixture(toilet);
        loo.phase = Phase::Demolish;
        p.replaceFixture(loo);
        // A new exterior wall with a new door: an addition.
        const Vec2 a = p.walls().front().start;
        Wall added = p.makeWall(a + Vec2{0, -4000}, a + Vec2{4000, -4000});
        p.addWall(added);
        p.addOpening(p.makeOpening(added.id, OpeningKind::Door, 2000));

        QVERIFY(p.hasDemolition());
        const DemolitionTakeoff t = demolitionTakeoff(p);
        QVERIFY(std::abs(t.insideWall - gone.length()) < 1);
        QCOMPARE(t.windows, 1);
        QCOMPARE(t.doors, 0);  // the door in the removed wall goes with it
        QCOMPARE(t.fixtures, 1);
        const auto lines = materialsList(p);
        QVERIFY(has(lines, "Demolition", "Remove interior wall"));
        QVERIFY(has(lines, "Demolition", "Remove window"));
        QVERIFY(has(lines, "Demolition", "Remove toilet"));
        QVERIFY(has(lines, "Demolition", "10 yd roll-off"));
        QVERIFY(has(lines, "Framing"));  // the new wall
        int doors = 0;
        for (const MaterialLine &l : lines)
            if (l.category == "Doors and windows")
                doors += int(l.quantity);
        QCOMPARE(doors, 1);
        const CostEstimate cost = estimateCost(p, lines);
        QVERIFY(cost.total > 0);

        // As built: the wall, window and toilet are gone; the walk goes through where the wall was.
        const Project built = asBuilt(p);
        QVERIFY(!built.wall(insideWall));
        QVERIFY(!built.opening(window));
        QVERIFY(!built.fixture(toilet));
        QCOMPARE(built.walls().size(), p.walls().size() - 1);
        const Vec2 mid = (gone.start + gone.end) * 0.5;
        QVERIFY(walkBlocked(built, gone.level, mid) == walkBlocked(p, gone.level, mid));
        QVERIFY(!buildMesh(p).empty());

        QVERIFY(!remodelNotes(p).isEmpty());

        // Saved and loaded.
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QCOMPARE(loaded.wall(insideWall)->phase, Phase::Demolish);
        QCOMPARE(loaded.opening(window)->phase, Phase::Demolish);
        QCOMPARE(loaded.fixture(toilet)->phase, Phase::Demolish);
        QCOMPARE(loaded.wall(added.id)->phase, Phase::New);
        QCOMPARE(loaded.rooms().front().phase, Phase::Existing);
        QVERIFY(!loaded.remodel.keepRoof);
        QVERIFY(loaded.remodel.keepFoundation);
    }

    void dxfWriter()
    {
        DxfWriter dxf(units::System::Imperial);
        for (const DxfLayerSpec &l : planDxfLayers())
            dxf.addLayer(QString::fromLatin1(l.name), l.colour, l.dashed);
        dxf.addLayer("A-WALL", 1);  // no duplicate
        dxf.line("A-WALL", {0, 0}, {units::feet(10), 0});
        dxf.polyline("A-AREA-IDEN", {{0, 0}, {254, 0}, {254, 254}}, true);
        dxf.circle("A-DOOR", {0, 0}, 25.4);
        dxf.text("A-AREA-IDEN", {127, 127}, 228.6, QString::fromUtf8("Kitchen 12\u2032 \u00d7 14\u2032, 45\u00b0"));
        QCOMPARE(dxf.entityCount(), 4);
        const QString out = QString::fromLatin1(dxf.finish());
        QVERIFY(out.contains("AC1009"));
        QVERIFY(out.trimmed().endsWith("EOF"));
        QCOMPARE(out.count("\nSECTION\n"), 3);
        QCOMPARE(out.count("\nENDSEC\n"), 3);
        QCOMPARE(out.count("\nLAYER\n"), int(planDxfLayers().size()) + 2);  // the table, layer 0 and the plan layers
        QVERIFY(out.contains("\n120.0000\n"));  // 10 feet in inches
        QVERIFY(out.contains("\n10.0000\n"));   // 254 mm in inches
        QVERIFY(out.contains("%%d"));
        QVERIFY(!out.contains(QChar(0x00d7)));
        QCOMPARE(out.count("\nSEQEND\n"), 1);
        QCOMPARE(dxfText(QString::fromUtf8("caf\u00e9")), QString("caf?"));
    }

    void kitchenAndBathElevations()
    {
        QVERIFY(interiorElevations(Project{}).empty());
        const Project p = buildTemplate(StarterTemplate::Ranch);
        const auto els = interiorElevations(p);
        QStringList titles;
        for (const InteriorElevation &e : els)
            titles << e.title;
        qInfo() << titles;
        QVERIFY(els.size() >= 3);
        QCOMPARE(QSet<QString>(titles.begin(), titles.end()).size(), titles.size());
        bool kitchen = false, bath = false;
        for (const InteriorElevation &e : els) {
            QVERIFY(e.length > 0 && e.height > 0);
            QVERIFY(e.breaks.size() >= 2);
            QCOMPARE(e.breaks.front(), 0.0);
            QVERIFY(std::abs(e.breaks.back() - e.length) < 1.0);
            QVERIFY(!e.heights.empty() && std::abs(e.heights.back() - e.height) < 1.0);
            auto has = [&](ElevPart part) { return std::any_of(e.shapes.begin(), e.shapes.end(), [&](const ElevShape &s) { return s.part == part; }); };
            // Everything stays on the wall.
            for (const ElevShape &s : e.shapes)
                for (Vec2 v : s.shape)
                    QVERIFY(v.x > -1 && v.x < e.length + 1 && v.y > -1 && v.y < e.height + 1);
            if (e.title.startsWith("Kitchen") && has(ElevPart::Counter) && has(ElevPart::Cabinet))
                kitchen = true;
            if (e.title.contains("bath", Qt::CaseInsensitive) && has(ElevPart::Fixture))
                bath = true;
            QVERIFY(e.notes.join(' ').contains("Floor"));
        }
        QVERIFY(kitchen);
        QVERIFY(bath);
        // Every room is drawn, not just the kitchen and baths: bedrooms too, with trimmed windows.
        bool bedroomWindow = false;
        for (const InteriorElevation &e : els)
            if (e.title.startsWith("Bedroom") && std::any_of(e.shapes.begin(), e.shapes.end(), [](const ElevShape &s) { return s.part == ElevPart::Glass; }))
                bedroomWindow = true;
        QVERIFY(bedroomWindow);
        for (const InteriorElevation &e : els)
            QVERIFY(!e.title.startsWith("Porch"));
    }

    void vaultedInteriorElevation()
    {
        Project p = buildTemplate(StarterTemplate::Ranch);
        std::optional<Room> living;
        for (const Room &r : p.rooms())
            if (roomTypeOf(r) == RoomType::Living || r.name.startsWith("Living"))
                living = r;
        QVERIFY(living);
        living->ceiling = CeilingKind::Vaulted;
        QVERIFY(p.replaceRoom(*living));
        bool peaked = false;
        for (const InteriorElevation &e : interiorElevations(p))
            if (e.room == living->id && e.top > e.height + units::feet(1))
                peaked = true;
        QVERIFY(peaked);  // the gable-end walls of the vault rise to its ridge
    }

    void autoWallSections()
    {
        QVERIFY(wallSectionTypes(Project{}).empty());
        // A two-story house with gables: the eave walls and the gable walls are different assemblies.
        Project p = buildTemplate(StarterTemplate::TwoStory);
        const auto types = wallSectionTypes(p);
        QVERIFY(types.size() >= 2);
        QSet<QString> keys;
        for (const WallSectionType &t : types) {
            keys.insert(t.key);
            QCOMPARE(t.spec.stories.size(), size_t(2));
            QVERIFY(t.title.startsWith("Two-story"));
            QVERIFY(!t.walls.empty() && t.markLevel != 0);
            const SectionDrawing d = wallSectionDrawing(p, t);
            QVERIFY(!d.empty());
            QString all;
            for (const SectionCallout &c : d.callouts)
                all += c.text + '\n';
            QVERIFY(all.contains("floor joists"));  // the floor between the stories
            QVERIFY(all.contains(sidingName(p.exterior.siding)));
            // Broken: far shorter than two stories of wall.
            QVERIFY(d.yMax - d.yMin < 2 * p.defaults.wallHeight);
        }
        QCOMPARE(keys.size(), int(types.size()));
        QVERIFY(std::any_of(types.begin(), types.end(), [](const WallSectionType &t) { return t.spec.top == WallTop::Gable; }));
        QVERIFY(std::any_of(types.begin(), types.end(), [](const WallSectionType &t) { return t.spec.top == WallTop::Eave; }));

        // Their details come from the library and join the plan set.
        const QStringList ids = wallSectionDetails(p);
        QVERIFY(ids.contains("FL-13") && ids.contains("FD-10") && ids.contains("FD-02"));
        for (const QString &id : ids) {
            QVERIFY(detailIsDrawn(id));
            QVERIFY(detailsOnSheets(p).contains(id));
            QVERIFY(!buildDetail(p, id).empty());
        }
        SectionDrawing d = wallSectionDrawing(p, types.front());
        addDetailReferences(d, detailRefs(p));
        QVERIFY(std::any_of(d.callouts.begin(), d.callouts.end(), [](const SectionCallout &c) { return c.text.contains("(see "); }));

        // The sections run to a second sheet, and each section knows its sheet.
        QCOMPARE(sectionsPages(p), 2);
        const auto sheets = wallSectionSheets(p);
        QVERIFY(sheets.at(types[0].key) != sheets.at(types[1].key));
        QVERIFY(!wallSectionDrawing(p, types[1].key).empty());

        // A crawlspace changes the foundation callouts and details.
        p.foundation.kind = FoundationKind::Crawlspace;
        QVERIFY(wallSectionDetails(p).contains("FD-04") && wallSectionDetails(p).contains("FL-01"));

        // A garage stands on its slab: its own assembly, with the frost wall detail under a framed house.
        Project g = buildTemplate(StarterTemplate::Garage);
        const auto gt = wallSectionTypes(g);
        QVERIFY(!gt.empty() && gt.front().spec.slab && gt.front().title.contains("garage slab"));
        g.foundation.kind = FoundationKind::Crawlspace;
        QVERIFY(wallSectionDetails(g).contains("FD-24"));
    }

    void sectionsAndWallDetail()
    {
        // A square cut by a line through it.
        const Polygon sq{{0, 0}, {100, 0}, {100, 100}, {0, 100}};
        const auto iv = cutIntervals(sq, {-50, 50}, {1, 0}, 200);
        QCOMPARE(iv.size(), size_t(1));
        QVERIFY(std::abs(iv[0].first - 50) < 1e-6 && std::abs(iv[0].second - 150) < 1e-6);
        QVERIFY(cutIntervals(sq, {-50, 150}, {1, 0}, 200).empty());

        QVERIFY(!defaultSectionCut(Project{}).valid());
        Project p = buildTemplate(StarterTemplate::TwoStory);
        const SectionCut cut = defaultSectionCut(p);
        QVERIFY(cut.valid());
        const SectionDrawing s = buildingSection(p, cut);
        QVERIFY(!s.empty());
        auto count = [](const SectionDrawing &d, SectionPart part) {
            return std::count_if(d.shapes.begin(), d.shapes.end(), [&](const SectionShape &x) { return x.part == part; });
        };
        QVERIFY(count(s, SectionPart::Roofing) >= 2);   // both slopes
        QVERIFY(count(s, SectionPart::Insulation) >= 3);  // two exterior walls and the attic
        QVERIFY(count(s, SectionPart::Concrete) >= 3);
        QVERIFY(s.storyPole && s.marks.size() >= 5);     // the story pole: grade, two floors, plates, ridge...
        QVERIFY(std::is_sorted(s.marks.begin(), s.marks.end(), [](const auto &a, const auto &b) { return a.first < b.first; }));
        QVERIFY(!s.labels.empty());
        QVERIFY(s.yMax > p.levels().back().elevation + p.defaults.wallHeight);  // the roof is above the top floor
        QVERIFY(s.yMin < floorSystem(p).grade - p.foundation.frostDepth);

        SectionDrawing w = wallSectionDetail(p);
        QVERIFY(!w.empty());
        QString all;
        for (const SectionCallout &c : w.callouts)
            all += c.text + '\n';
        QVERIFY(all.contains(sidingName(p.exterior.siding)));
        QVERIFY(all.contains(roofingName(p.exterior.roofing)));
        QVERIFY(all.contains("slab"));
        QVERIFY(all.contains("R-21"));
        p.foundation.kind = FoundationKind::Crawlspace;
        p.exterior.siding = SidingKind::Brick;
        w = wallSectionDetail(p);
        all.clear();
        for (const SectionCallout &c : w.callouts)
            all += c.text + '\n';
        QVERIFY(all.contains("stem wall"));
        QVERIFY(all.contains(sidingName(SidingKind::Brick)));
        // The wall is drawn with a break: the detail is shorter than the wall.
        QVERIFY(w.yMax - w.yMin < p.defaults.wallHeight - floorSystem(p).footingBottom + units::feet(2));
        QVERIFY(!buildingSection(p, defaultSectionCut(p)).empty());
    }

    void sitePlanAndSetbacks()
    {
        QVERIFY(sitePlan(Project{}).empty());
        Project p = buildTemplate(StarterTemplate::Garage);
        SitePlan plan = sitePlan(p);
        QVERIFY(!plan.empty());
        // Until the lot is set, it is centred on the house inside the setbacks.
        QVERIFY(std::abs(plan.left - plan.right) < 1.0);
        QVERIFY(std::abs(plan.front - units::feet(30)) < 1.0);
        QVERIFY(plan.problems.isEmpty());
        QVERIFY(plan.lotArea > plan.houseArea);
        qInfo() << "driveway points" << plan.driveway.size() << "front" << plan.front / 304.8;
        QVERIFY2(plan.driveway.size() == 4, "the garage door faces the street");
        QVERIFY(plan.coveredArea > plan.houseArea);
        for (const MaterialLine &m : materialsList(p))
            QVERIFY(m.category != QLatin1String("Site work"));

        // Place the house 3' from the left line and 12' back from the street.
        p.site.placed = true;
        p.site.lotCorner = lotCornerFor(p, {units::feet(3), units::feet(12)});
        const Vec2 off = houseOffset(p, p.site);
        QVERIFY(std::abs(off.x - units::feet(3)) < 1e-6 && std::abs(off.y - units::feet(12)) < 1e-6);
        plan = sitePlan(p);
        QCOMPARE(plan.problems.size(), qsizetype(2));  // front and left
        QVERIFY(plan.problems.join(' ').contains("front"));
        QVERIFY(plan.problems.join(' ').contains("left"));
        QVERIFY(siteNotes(p, plan).join(' ').contains("setback is"));
        bool concrete = false;
        for (const MaterialLine &m : materialsList(p))
            concrete |= m.category == QLatin1String("Site work") && m.item.startsWith("Ready-mix") && m.quantity > 0;
        QVERIFY(concrete);
        QVERIFY(std::abs(area(plan.driveway) - (units::feet(18) * units::feet(12) - 0)) < units::feet(1) * units::feet(20));

        p.site.northAngle = 30;
        p.site.street = QStringLiteral("Elm St");
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QVERIFY(loaded.site == p.site);
    }

    void traceSketch()
    {
        Project p;
        const Id level = p.levels().front().id;
        TraceImage t;
        t.level = level;
        t.image = QByteArray("fake image bytes");
        fitTraceWidth(t, 1000, {0, 0}, 500, units::feet(40));
        QCOMPARE(tracePixelToModel(t, {500, 250}).x, 0.0);
        QVERIFY(std::abs(tracePixelToModel(t, {500, 250}).y) < 1e-9);
        QVERIFY(std::abs(tracePixelToModel(t, {1000, 0}).x - units::feet(20)) < 1e-6);
        // A line drawn 100 px long on the sketch is really 10 feet.
        const Vec2 a = tracePixelToModel(t, {100, 100}), b = tracePixelToModel(t, {200, 100});
        QVERIFY(calibrateTrace(t, a, b, units::feet(10)));
        QVERIFY(std::abs(t.mmPerPixel - units::feet(10) / 100) < 1e-9);
        // The first picked point stays put, so the sketch doesn't jump.
        const Vec2 a2 = tracePixelToModel(t, {100, 100});
        QVERIFY((a2 - a).length() < 1e-6);
        QVERIFY(std::abs((tracePixelToModel(t, {200, 100}) - a).length() - units::feet(10)) < 1e-6);
        QVERIFY(!calibrateTrace(t, a, a, units::feet(10)));
        const Vec2 px = traceModelToPixel(t, tracePixelToModel(t, {37, 81}));
        QVERIFY(std::abs(px.x - 37) < 1e-9 && std::abs(px.y - 81) < 1e-9);

        setTrace(p, t);
        t.opacity = 0.3;
        setTrace(p, t);
        QCOMPARE(p.traces.size(), size_t(1));
        QCOMPARE(traceFor(p, level)->opacity, 0.3);

        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QCOMPARE(loaded.traces.size(), size_t(1));
        QVERIFY(loaded.traces.front() == p.traces.front());
        QVERIFY(removeTrace(p, level));
        QVERIFY(!traceFor(p, level));
    }

    void roomPresetsAndFurniture()
    {
        // Furniture is its own layer, not electrical, and stays off the materials list.
        QVERIFY(isFurniture(FixtureKind::Sofa) && !isElectrical(FixtureKind::Sofa));
        QVERIFY(isElectrical(FixtureKind::ExhaustFan) && !isFurniture(FixtureKind::ExhaustFan));
        Project p;
        QCOMPARE(p.layers().size(), size_t(15));
        QCOMPARE(p.makeFixture(FixtureKind::QueenBed, {0, 0}, {0, -1}).layer, p.furnitureLayer());

        const double f = units::feet(1);
        for (const RoomPreset &r : roomPresets()) {
            Project q;
            addRoomPreset(q, r, {0, 0}, false, true, true);
            QCOMPARE(q.rooms().size(), size_t(1));
            QCOMPARE(q.walls().size(), size_t(4));
            QVERIFY(std::abs(area(q.rooms().front().boundary) - r.width * r.depth * f * f) < 1);
            QCOMPARE(q.fixtures().size(), r.items.size());
            // Everything lands inside the room.
            for (const Fixture &x : q.fixtures())
                for (Vec2 v : x.outline())
                    QVERIFY2(v.x > -1 && v.y > -1 && v.x < r.width * f + 1 && v.y < r.depth * f + 1,
                             qPrintable(r.name + QStringLiteral(": ") + fixtureSpec(x.kind).name));
            // Turned a quarter turn, it is depth wide.
            Project t;
            addRoomPreset(t, r, {0, 0}, true, true, true);
            double maxX = 0;
            for (Vec2 v : t.rooms().front().boundary)
                maxX = std::max(maxX, v.x);
            QVERIFY(std::abs(maxX - r.depth * f) < 1);
        }

        // A bedroom: queen bed against the far wall, and no furniture when asked.
        const RoomPreset *bedroom = nullptr;
        for (const RoomPreset &r : roomPresets())
            if (r.name == QStringLiteral("Bedroom"))
                bedroom = &r;
        QVERIFY(bedroom);
        addRoomPreset(p, *bedroom, {0, 0}, false, true, true);
        QCOMPARE(p.rooms().front().floor, FloorFinish::Carpet);
        bool bed = false;
        for (const Fixture &x : p.fixtures())
            bed |= x.kind == FixtureKind::QueenBed && x.facing.y < -0.99;  // headboard on the north wall
        QVERIFY(bed);
        for (const MaterialLine &l : materialsList(p))
            QVERIFY2(!l.item.contains(QStringLiteral("bed")) && !l.item.contains(QStringLiteral("Dresser")), qPrintable(l.item));
        Project bare;
        addRoomPreset(bare, *bedroom, {0, 0}, false, true, false);
        QVERIFY(bare.fixtures().empty());

        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QCOMPARE(loaded.fixtures().size(), p.fixtures().size());
        QCOMPARE(loaded.fixtures().front().kind, p.fixtures().front().kind);
    }

    static void addLoop(Project &p, const Polygon &pts)
    {
        for (size_t i = 0; i < pts.size(); ++i)
            p.addWall(p.makeWall(pts[i], pts[(i + 1) % pts.size()]));
    }
    static double faceArea(const RoofModel &r)
    {
        double a = 0;
        for (const RoofFace &f : r.faces) {
            Polygon poly;
            for (const Vec3 &v : f.outline)
                poly.push_back({v.x, v.y});
            a += area(poly);
        }
        return a;
    }

    // Every tricky footprint gets a roof that covers its eave line once (no
    // gaps, no overlaps), with no fallback to a convex outline.
    void roofEngineCoversTrickyFootprints()
    {
        for (const RoofCase &c : roofCases()) {
            const RoofModel r = buildRoof(c.project);
            QVERIFY2(r.valid(), qPrintable(c.name));
            QVERIFY2(!r.simplified, qPrintable(c.name));
            QVERIFY2(r.ridgeHeight > r.eaveHeight, qPrintable(c.name));
            if (!c.project.dormers.empty()) {
                QCOMPARE(r.dormers.size(), c.project.dormers.size());
                continue;
            }
            if (c.name.startsWith(QLatin1String("offset")) || c.name.startsWith(QLatin1String("step")))
                continue;  // a higher overhang runs over the lower roof there
            const double a = faceArea(r), e = area(r.eaves);
            QVERIFY2(std::abs(a - e) < 2e-3 * e, qPrintable(QStringLiteral("%1: faces %2 eaves %3").arg(c.name).arg(a).arg(e)));
        }
    }

    void straightSkeletonBasics()
    {
        // A 20 x 10 box: hips meet a 10' ridge 5' up; with gable ends the ridge runs end to end.
        const Polygon box{{0, 0}, {2000, 0}, {2000, 1000}, {0, 1000}};
        Skeleton s = straightSkeleton(box, std::vector<SkeletonEdge>(4), 0);
        QVERIFY(s.ok);
        QCOMPARE(s.faces.size(), size_t(4));
        QVERIFY(std::abs(s.topZ - 500) < 1e-6);
        const SkeletonEdge hip{}, gable{0};
        s = straightSkeleton(box, {hip, gable, hip, gable}, 0);
        QVERIFY(s.ok);
        bool ridge = false;
        for (const SkeletonArc &a : s.arcs)
            ridge = ridge || (std::abs(a.a.z - 500) < 1e-6 && std::abs(a.b.z - 500) < 1e-6 && std::hypot(a.a.x - a.b.x, a.a.y - a.b.y) > 1999);
        QVERIFY(ridge);
        // An L with an angled end: every face accounted for.
        const Polygon l{{0, 0}, {4000, 0}, {4800, 800}, {4800, 2000}, {2000, 2000}, {2000, 4000}, {0, 4000}};
        s = straightSkeleton(l, std::vector<SkeletonEdge>(l.size()), 0);
        QVERIFY(s.ok);
        double total = 0;
        for (const SkeletonFace &f : s.faces) {
            Polygon q;
            for (const Vec3 &v : f.loop)
                q.push_back({v.x, v.y});
            total += signedArea(q);
        }
        QVERIFY(std::abs(total - signedArea(l)) < 1e-3 * signedArea(l));
    }

    void dormersAndWallPitchesSave()
    {
        const auto cases = roofCases();
        const auto it = std::find_if(cases.begin(), cases.end(), [](const RoofCase &c) { return c.name == QLatin1String("dormers-gable-roof"); });
        QVERIFY(it != cases.end());
        Project p = it->project;
        const RoofModel r = buildRoof(p);
        QCOMPARE(r.dormers.size(), size_t(4));
        for (const auto &d : r.dormers) {
            QVERIFY(!d.walls.empty());
            QVERIFY(d.zPlate > d.zBase + units::feet(2));
            // Its roof is above the main roof over its front wall.
            double z = 0;
            QVERIFY(roofHeightAt(r, d.front + d.up * 50.0, z));
            QVERIFY(z > d.zPlate);
        }
        Wall w = p.walls().front();
        w.roofPitch = 4;
        p.replaceWall(w);
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QCOMPARE(back.dormers.size(), p.dormers.size());
        QVERIFY(back.dormers[1].kind == DormerKind::Hip);
        QVERIFY(std::abs(back.dormers[3].width - p.dormers[3].width) < 0.01);
        QCOMPARE(back.walls().front().roofPitch, 4.0);
        // The framing view frames them.
        MeshOptions o;
        o.framing = true;
        QVERIFY(buildMesh(p, 0, o).triangles.size() > buildMesh(it->project, 0, o).triangles.size() / 2);
    }

    void guttersSizedAndDrawn()
    {
        const auto cases = roofCases();
        auto get = [&](const char *name) {
            return std::find_if(cases.begin(), cases.end(), [&](const RoofCase &c) { return c.name == QLatin1String(name); })->project;
        };
        // A long gable: gutters on the two eaves, none on the rakes; a downspout for every 40' of gutter.
        Project p = get("gutters-long-gable");
        RoofModel r = buildRoof(p);
        QCOMPARE(r.gutters.size(), size_t(2));
        for (size_t i = 0; i < r.gutters.size(); ++i) {
            std::vector<double> at;
            for (const auto &d : r.downspouts)
                if (d.run == int(i))
                    at.push_back(dot(d.outlet - r.gutters[i].a, (r.gutters[i].b - r.gutters[i].a).normalized()));
            QVERIFY(at.size() >= size_t(std::ceil(r.gutters[i].length() / units::feet(40))));  // one per 40' of gutter
            QVERIFY(r.gutters[i].area > 0);
        }
        for (const auto &d : r.downspouts) {
            QVERIFY(d.zTop > d.zBottom + units::feet(6));
            QVERIFY(d.zTop < r.gutters[size_t(d.run)].z);
        }
        // Heavier rain: bigger gutters or more downspouts.
        const size_t before = r.downspouts.size();
        const QString sizeBefore = r.gutters.front().size;
        p.roof.rainfall = 12;
        r = buildRoof(p);
        QVERIFY(r.downspouts.size() > before || r.gutters.front().size != sizeBefore);
        // The materials list sizes them; the 3D has them; the file keeps them.
        const auto lines = materialsList(p);
        QVERIFY(std::any_of(lines.begin(), lines.end(), [](const MaterialLine &l) { return l.item.startsWith(QLatin1String("Gutters, ")) && l.item.contains(QLatin1String("K-style")); }));
        QVERIFY(std::any_of(lines.begin(), lines.end(), [](const MaterialLine &l) { return l.item.startsWith(QLatin1String("Downspouts, ")); }));
        QCOMPARE(estimateCost(p, lines).unpriced, 0);
        Project noGutters = p;
        noGutters.roof.gutters = false;
        QVERIFY(buildMesh(p).triangles.size() > buildMesh(noGutters).triangles.size());
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QVERIFY(back.roof.gutters);
        QCOMPARE(back.roof.rainfall, 12.0);
        const auto outlets = downspoutOutlets(p);
        QCOMPARE(outlets.size(), r.downspouts.size());
        for (const DownspoutOutlet &o : outlets)
            QVERIFY(!containsPoint(r.eaves, o.at));  // out past the eaves, away from the house
        // An L hip: every eave edge gets a gutter, and corners share downspouts.
        r = buildRoof(get("gutters-L-hip"));
        QCOMPARE(r.gutters.size(), size_t(6));
        for (size_t i = 0; i < r.downspouts.size(); ++i)
            for (size_t j = i + 1; j < r.downspouts.size(); ++j)
                QVERIFY(distance(r.downspouts[i].outlet, r.downspouts[j].outlet) > units::feet(2));
    }

    void trussOrderForSupplier()
    {
        const auto cases = roofCases();
        auto get = [&](const char *name) {
            const auto it = std::find_if(cases.begin(), cases.end(), [&](const RoofCase &c) { return c.name == QLatin1String(name); });
            Project p = it->project;
            p.roof.framing = RoofFraming::Trusses;
            return p;
        };
        auto qty = [](const TrussOrder &o, TrussRow::Type t) {
            int n = 0;
            for (const TrussRow &r : o.rows)
                n += r.type == t ? r.quantity : 0;
            return n;
        };
        using T = TrussRow::Type;
        const double f = units::feet(1);
        // A gable box: commons at 24" and a gable end at each end.
        {
            const TrussOrder o = trussOrder(get("rect-gable"));
            QVERIFY(o.valid);
            QCOMPARE(qty(o, T::GableEnd), 2);
            QVERIFY(qty(o, T::Common) >= 18 && qty(o, T::Common) <= 20);
            const TrussRow &t1 = o.rows.front();
            QCOMPARE(t1.mark, QStringLiteral("T1"));
            QVERIFY(std::abs(t1.span - (30 * f + units::inches(6.5))) < units::inches(0.5));  // outside to outside of 2x6 walls
            QCOMPARE(t1.pitchLeft, 6.0);
            QCOMPARE(t1.pitchRight, 6.0);
            QVERIFY(std::abs(t1.overhangLeft - units::inches(12)) < 1.0);
            QVERIFY(t1.heel > units::inches(4) && t1.heel < units::inches(12));
            const QString csv = trussOrderCsv(o, units::System::Imperial);
            QVERIFY(csv.contains(QLatin1String("Mark,Type,Qty,Plies,Span")));
            QVERIFY(csv.contains(QLatin1String("T1,Common,")));
            QVERIFY(trussOrderHtml(o, QStringLiteral("Test"), units::System::Imperial).contains(QLatin1String("GE1")));
        }
        // A hip: a girder each end with step-downs, corner and end jacks.
        {
            const TrussOrder o = trussOrder(get("rect-hip-one-gable"));
            QVERIFY(o.valid);
            QCOMPARE(qty(o, T::Girder), 1);
            QCOMPARE(qty(o, T::GableEnd), 1);
            QVERIFY(qty(o, T::EndJack) > 4);
            QVERIFY(qty(o, T::CornerJack) >= 4);
            for (const TrussRow &r : o.rows)
                if (r.type == T::Girder)
                    QVERIFY(r.plies >= 2 && r.flatTop > 0);
        }
        // An L: one wing runs through; the other's trusses over it are a valley set.
        {
            const TrussOrder o = trussOrder(get("L-gable"));
            QVERIFY(o.valid);
            QVERIFY(qty(o, T::Valley) >= 3);
            QVERIFY(qty(o, T::Common) > 30);
        }
        // Rafters: nothing to order, and says why.
        Project r = get("rect-gable");
        r.roof.framing = RoofFraming::Rafters;
        const TrussOrder none = trussOrder(r);
        QVERIFY(!none.valid);
        QVERIFY(!none.problem.isEmpty());
    }

    void wallFramingDetailsAndElevations()
    {
        const auto cases = roofCases();
        const auto it = std::find_if(cases.begin(), cases.end(), [](const RoofCase &c) { return c.name == QLatin1String("framing-details"); });
        QVERIFY(it != cases.end());
        const Project &p = it->project;
        const auto walls = wallFramingElevations(p);
        QCOMPARE(walls.size(), size_t(6));
        using K = FramePiece::Kind;
        auto count = [](const WallFramingElevation &e, K kind) {
            return std::count_if(e.pieces.begin(), e.pieces.end(), [&](const FramePiece &pc) { return pc.kind == kind; });
        };
        const WallFramingElevation &front = walls[0];
        QVERIFY(front.title.contains(QLatin1String("exterior")));
        QCOMPARE(front.openings.size(), size_t(3));
        QCOMPARE(count(front, K::Header), 3);
        QCOMPARE(count(front, K::Jack), 6);
        QCOMPARE(count(front, K::Sill), 2);
        QVERIFY(count(front, K::Cripple) >= 8);
        QCOMPARE(count(front, K::TBacker), 2);       // the interior wall teed in
        QVERIFY(count(front, K::FireBlock) > 10);   // 12' walls get a row
        // At each corner one wall runs through with a backer; the other butts into it.
        int backers = 0;
        for (const WallFramingElevation &e : walls)
            backers += int(count(e, K::CornerBacker));
        QCOMPARE(backers, 4);
        const double f = units::feet(1);
        QVERIFY(std::abs(front.length - (32 * f + units::inches(6.5))) < 1.0);  // through both corners to the outside faces
        // The interior walls stop at the faces of the walls they tee into.
        QVERIFY(std::abs(walls[4].length - (24 * f - 2 * p.walls().front().thickness / 2)) < 1.0);
        QCOMPARE(count(walls[4], K::FireBlock), 0);  // 9' interior walls
        QCOMPARE(count(walls[4], K::TBacker), 2);
        // No two uprights overlap.
        for (const WallFramingElevation &e : walls) {
            std::vector<std::pair<double, double>> up;
            for (const FramePiece &pc : e.pieces)
                if (pc.vertical() && pc.z0 < units::inches(12))
                    up.push_back({pc.from, pc.to});
            std::sort(up.begin(), up.end());
            for (size_t i = 0; i + 1 < up.size(); ++i)
                QVERIFY2(up[i + 1].first >= up[i].second - 0.5, qPrintable(e.mark));
        }
        // Fire block rows: none to 10', one up to 20'.
        QVERIFY(fireBlockHeights(units::feet(10)).empty());
        QCOMPARE(fireBlockHeights(units::feet(12)).size(), size_t(1));
        QCOMPARE(fireBlockHeights(units::feet(22)).size(), size_t(2));
        // The plan set offers the sheets, left out until asked for.
        Project q = p;
        const auto sheets = planSheets(q);
        const auto ws = std::find_if(sheets.begin(), sheets.end(), [](const PlanSheet &s) { return s.kind == SheetKind::WallFraming; });
        QVERIFY(ws != sheets.end());
        QVERIFY(!ws->include);
        QCOMPARE(sheetKindFromKey(sheetKindKey(SheetKind::WallFraming)), SheetKind::WallFraming);
    }

    void chimneysGetCricketsAndSave()
    {
        const auto cases = roofCases();
        const auto it = std::find_if(cases.begin(), cases.end(), [](const RoofCase &c) { return c.name == QLatin1String("chimneys-cricket"); });
        QVERIFY(it != cases.end());
        const Project &p = it->project;
        const RoofModel r = buildRoof(p);
        QCOMPARE(r.chimneys.size(), size_t(2));
        QVERIFY(r.chimneys[0].cricket);   // 48" wide
        QVERIFY(!r.chimneys[1].cricket);  // 24" wide
        for (const auto &c : r.chimneys) {
            QCOMPARE(c.outline.size(), size_t(4));
            double z = 0;
            // The flue clears the roof it passes through by at least 3'.
            const Vec2 mid = (c.outline[0] + c.outline[2]) * 0.5;
            Project noChimney = p;
            noChimney.chimneys.clear();
            QVERIFY(roofHeightAt(buildRoof(noChimney), mid, z));
            QVERIFY(c.zTop >= z + units::feet(3) - 1);
        }
        // More roof faces with the cricket than without.
        Project bare = p;
        bare.chimneys.clear();
        QVERIFY(r.faces.size() > buildRoof(bare).faces.size());
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QCOMPARE(back.chimneys.size(), size_t(2));
        QVERIFY(std::abs(back.chimneys[0].width - p.chimneys[0].width) < 0.01);
        QVERIFY(std::abs(back.chimneys[1].at.x - p.chimneys[1].at.x) < 0.01);
    }

    void hipRoofOnRectangle()
    {
        Project p;
        addLoop(p, {{0, 0}, {units::feet(40), 0}, {units::feet(40), units::feet(30)}, {0, units::feet(30)}});
        QVERIFY(!buildRoof(p).valid());  // off until asked for
        p.roof.enabled = true;
        const RoofModel r = buildRoof(p);
        QVERIFY(r.valid());
        QVERIFY(!r.simplified);
        QCOMPARE(r.faces.size(), size_t(4));
        QCOMPARE(r.lines.size(), size_t(5));  // ridge and four hips
        QVERIFY(std::abs(faceArea(r) - area(r.eaves)) < 1.0);
        // 6 in 12 over half of 30' + wall + 2' of overhang, from the eave.
        const double halfSpan = (units::feet(30) + units::inches(6.5) + 2 * units::inches(12)) / 2;
        QVERIFY(std::abs(r.ridgeHeight - (r.eaveHeight + halfSpan / 2)) < 1.0);
        QVERIFY(std::abs(r.wallTop - units::feet(9)) < 0.01);
        // Trusses bear on the top plate: the roof sits a heel above it at the wall face.
        QVERIFY(r.heel > units::inches(6) && r.heel < units::inches(10));
        QVERIFY(std::abs(r.eaveHeight - (units::feet(9) + r.heel - units::inches(6))) < 0.01);
    }

    void ridgeCapOnShingleRidgesAndHips()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}});
        p.roof.enabled = true;
        // A hip roof: capped along the ridge and all four hips, on the roof surface.
        RoofModel r = buildRoof(p);
        std::vector<RidgeCapRun> runs = ridgeCapRuns(r);
        QCOMPARE(runs.size(), size_t(5));
        double total = 0, lines = 0;
        for (const RidgeCapRun &c : runs) {
            total += c.length();
            double z = 0;
            QVERIFY(roofHeightAt(r, {(c.a.x + c.b.x) / 2, (c.a.y + c.b.y) / 2}, z));
            QVERIFY(std::abs(z - (c.a.z + c.b.z) / 2) < 1.0);
        }
        for (double l : r.lineLengths)
            lines += l;
        QVERIFY(std::abs(total - lines) < 1.0);
        QCOMPARE(std::count_if(runs.begin(), runs.end(), [](const RidgeCapRun &c) { return c.kind == RoofLineKind::Hip; }), 4L);
        // It stands on the roof in 3D, above the field shingles.
        Mesh m;
        addRidgeCapToMesh(r, m);
        QVERIFY(!m.triangles.empty());
        for (const Triangle &t : m.triangles)
            for (const Vec3 &v : t.p) {
                double z = 0;
                if (roofHeightAt(r, {v.x, v.y}, z))
                    QVERIFY(v.z > z - 1.0);
            }

        // An L: the valley is not capped.
        Project l;
        addLoop(l, {{0, 0}, {40 * f, 0}, {40 * f, 20 * f}, {20 * f, 20 * f}, {20 * f, 40 * f}, {0, 40 * f}});
        l.roof.enabled = true;
        r = buildRoof(l);
        runs = ridgeCapRuns(r);
        const auto kinds = roofLineKinds(r);
        QVERIFY(std::count(kinds.begin(), kinds.end(), RoofLineKind::Valley) > 0);
        QCOMPARE(long(runs.size()), long(std::count_if(kinds.begin(), kinds.end(), [](RoofLineKind k) { return k != RoofLineKind::Valley; })));

        // A gambrel's slope breaks are not ridges.
        p.roof.style = RoofStyle::Gambrel;
        r = buildRoof(p);
        runs = ridgeCapRuns(r);
        for (const RidgeCapRun &c : runs)
            QVERIFY(std::abs(c.a.z - r.ridgeHeight) < 1.0 || c.kind == RoofLineKind::Hip);

        // The materials list counts bundles of cap for shingles only.
        p.roof.style = RoofStyle::Hip;
        auto capLine = [](const Project &q) {
            for (const MaterialLine &m : materialsList(q))
                if (m.item.startsWith(QLatin1String("Hip and ridge cap shingles")))
                    return m;
            return MaterialLine{};
        };
        const MaterialLine cap = capLine(p);
        QCOMPARE(cap.unit, QStringLiteral("bundles"));
        QCOMPARE(cap.quantity, std::ceil(lines / units::feet(1) * 1.1 / kRidgeCapFeetPerBundle));
        QVERIFY(cap.note.contains(QLatin1String("lin ft of hips")));
        QVERIFY(typicalUnitPrice(cap) > 0);
        auto roofTriangles = [](const Project &q) {
            const Mesh mesh = buildMesh(q);
            return std::count_if(mesh.triangles.begin(), mesh.triangles.end(), [](const Triangle &t) { return t.surface == Surface::Roof; });
        };
        const auto shingled = roofTriangles(p);
        p.exterior.roofing = RoofingKind::StandingSeamMetal;
        QVERIFY(roofTriangles(p) < shingled);  // no shingle cap on a metal roof
        QVERIFY(capLine(p).item.isEmpty());
    }

    void hipRoofOnLShapeCoversItOnce()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 20 * f}, {20 * f, 20 * f}, {20 * f, 40 * f}, {0, 40 * f}});
        p.roof.enabled = true;
        const RoofModel r = buildRoof(p);
        QVERIFY(r.valid());
        QVERIFY(std::abs(faceArea(r) - area(r.eaves)) < 1e-4 * area(r.eaves));  // no gaps, no overlaps
        // Two equal wings: one ridge each... meeting in hips and one valley.
        QVERIFY(r.lines.size() >= 6);
        QVERIFY(std::abs(r.ridgeHeight - (r.eaveHeight + (20 * f + units::inches(6.5) + 2 * units::inches(12)) / 4)) < 1.0);
    }

    void gableRoofHasGableWalls()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}});
        p.roof.enabled = true;
        p.roof.style = RoofStyle::Gable;
        RoofModel r = buildRoof(p);
        QCOMPARE(r.faces.size(), size_t(2));
        QCOMPARE(r.gableWalls.size(), size_t(2));
        QCOMPARE(r.lines.size(), size_t(1));  // the ridge
        // Gable walls are flush with the outside face of the short walls below.
        const double face = 20 * f + p.walls().front().thickness / 2;
        for (const auto &t : r.gableEnds) {
            if (std::max({t[0].z, t[1].z, t[2].z}) < r.wallTop + r.heel + 1.0)
                continue;  // the heel band along every wall
            for (const Vec3 &v : t)
                QVERIFY(std::abs(std::abs(v.x - 20 * f) - face) < 1.0);
        }
        for (const auto &g : r.gableWalls) {
            QVERIFY2(std::abs(g.length - 30 * f) < 120.0, qPrintable(QString::number(g.length)));
            QVERIFY(std::abs(g.rise - (r.ridgeHeight - r.wallTop - r.heel)) < 60.0);
        }

        // An L: the main roof keeps both gables and the wing adds one.
        Project q;
        addLoop(q, {{0, 0}, {40 * f, 0}, {40 * f, 24 * f}, {24 * f, 24 * f}, {24 * f, 44 * f}, {0, 44 * f}});
        q.roof.enabled = true;
        q.roof.style = RoofStyle::Gable;
        r = buildRoof(q);
        QVERIFY(std::abs(faceArea(r) - area(r.eaves)) < 1e-4 * area(r.eaves));
        QCOMPARE(r.gableWalls.size(), size_t(3));
    }

    void everyRoofStyleCoversTheHouse()
    {
        const double f = units::feet(1);
        for (int s = 0; s <= int(kLastRoofStyle); ++s) {
            Project p;
            addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 24 * f}, {24 * f, 24 * f}, {24 * f, 44 * f}, {0, 44 * f}});
            p.roof.enabled = true;
            p.roof.style = RoofStyle(s);
            const RoofModel r = buildRoof(p);
            QVERIFY2(r.valid(), qPrintable(roofStyleName(p.roof.style)));
            QVERIFY2(std::abs(faceArea(r) - area(r.eaves)) < 1e-3 * area(r.eaves), qPrintable(roofStyleName(p.roof.style)));
            QVERIFY(r.ridgeHeight >= r.eaveHeight);
        }
    }

    // Brandon's plan: a wide block with a narrower one beside it sharing its
    // front wall, so the wide block's gable end stands over the narrow
    // block's lower roof. The wide block ends in a gable truss flush with its
    // wall, eave to eave; the narrow block's first truss is right beside it;
    // nothing stands out in the wide roof's rake overhang over the low roof.
    void steppedGableTrussesAtTheJunction()
    {
        const double f = units::feet(1), in = units::inches(1);
        auto loop = [&](Project &p, const std::vector<Vec2> &pts) {
            Polygon poly;
            for (Vec2 v : pts)
                poly.push_back(v * f);
            addLoop(p, poly);
        };
        for (int drawn = 0; drawn < 2; ++drawn) {
            Project p;
            p.roof.enabled = true;
            p.roof.style = RoofStyle::Gable;
            if (drawn == 0) {  // one outline, and the wall between as an interior wall
                loop(p, {{0, 0}, {43, 0}, {43, 13.5}, {25, 13.5}, {25, 23.5}, {0, 23.5}});
                p.addWall(p.makeWall(Vec2{25, 0} * f, Vec2{25, 13.5} * f, WallKind::Interior));
            } else {  // two boxes of exterior walls
                loop(p, {{0, 0}, {25, 0}, {25, 23.5}, {0, 23.5}});
                loop(p, {{25, 0}, {43, 0}, {43, 13.5}, {25, 13.5}});
            }
            const RoofModel r = buildRoof(p);
            QVERIFY(r.valid());
            QVERIFY(!roofStepRakes(r).empty());
            const double wallFace = 25 * f + units::inches(6.5) / 2;  // outside face of the wide block's end wall
            const auto members = roofMembers(r, RoofFraming::Trusses);
            std::vector<const RoofMember *> end, first;
            for (const RoofMember &m : members) {
                QVERIFY(std::abs(m.a.x - m.b.x) < 1.0);  // every truss runs across the ridges
                const double x = m.a.x;
                QVERIFY2(x < wallFace - 1.0 || x > wallFace + 1.5 * in + 1.0 ||
                             std::abs(x - (wallFace - 0.75 * in)) < 1.0 || std::abs(x - (wallFace + 0.75 * in)) < 1.0,
                         qPrintable(QStringLiteral("a truss in the overhang at %1 ft").arg(x / f)));
                if (std::abs(x - (wallFace - 0.75 * in)) < 1.0)
                    end.push_back(&m);
                if (std::abs(x - (wallFace + 0.75 * in)) < 1.0)
                    first.push_back(&m);
                // Each half meets the other half of its truss at the ridge.
                bool paired = false;
                for (const RoofMember &o : members)
                    paired = paired || (&o != &m && distance(o.a, m.a) < 30.0 && dot(o.b - o.a, m.b - m.a) < 0);
                QVERIFY2(paired, qPrintable(QStringLiteral("a half truss on its own at %1 ft").arg(x / f)));
            }
            // The wide block's end truss: both halves, eave to eave across its 23' 6".
            QCOMPARE(end.size(), size_t(2));
            double y0 = 1e18, y1 = -1e18;
            for (const RoofMember *m : end)
                y0 = std::min({y0, m->a.y, m->b.y}), y1 = std::max({y1, m->a.y, m->b.y});
            QVERIFY(y0 < 0 && y1 > 23.5 * f);
            // The narrow block's first truss: its own 13' 6" span and its own lower
            // roof, not the wide roof's overhang above it.
            QCOMPARE(first.size(), size_t(2));
            for (const RoofMember *m : first) {
                QVERIFY(m->a.y > 0 && m->a.y < 13.5 * f && std::abs(m->a.y - 6.75 * f) < 0.5 * f);
                if (m->b.y < m->a.y)
                    continue;  // in front, the two roofs are one plane
                // Behind the low ridge the wide roof's overhang stands well above it.
                const Vec2 mid = (m->a + m->b) * 0.5;
                double zWide = 0;
                QVERIFY(roofHeightAt(r, mid, zWide));
                QVERIFY(m->zAt(mid) < zWide - 300);
            }
            // The 3D framing builds with the trusses in place.
            MeshOptions o;
            o.framing = true;
            QVERIFY(!buildMesh(p, 0, o).triangles.empty());
        }
    }

    // The two halves of every truss line up at the ridge on gable roofs of
    // more than one block: a face split by a valley or a step on the other
    // side is laid out on the same grid as the rest of its roof plane.
    void trussHalvesMeetAtTheRidge()
    {
        for (const RoofCase &c : roofCases()) {
            if (c.project.roof.style != RoofStyle::Gable || !c.project.dormers.empty() || c.name.contains(QLatin1String("angled")) ||
                c.name.contains(QLatin1String("hip")) || c.name.contains(QLatin1String("shed")) || c.name.contains(QLatin1String("shallow")) ||
                c.name.contains(QLatin1String("chimney")))
                continue;
            const RoofModel r = buildRoof(c.project);
            const auto members = roofMembers(r, RoofFraming::Trusses);
            int alone = 0;
            for (const RoofMember &m : members) {
                bool paired = false;
                for (const RoofMember &o : members)
                    paired = paired || (&o != &m && distance(o.a, m.a) < 30.0 && dot(o.b - o.a, m.b - m.a) < 0);
                alone += paired ? 0 : 1;
            }
            QVERIFY2(alone == 0, qPrintable(QStringLiteral("%1: %2 half trusses on their own").arg(c.name).arg(alone)));
        }
    }

    void roofFramingRaftersOrTrusses()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}});
        p.roof.enabled = true;
        p.roof.style = RoofStyle::Gable;
        const RoofModel r = buildRoof(p);
        // Rafters at 16" run both ways from the ridge and line up across it.
        const auto rafters = roofMembers(r, RoofFraming::Rafters);
        QVERIFY(rafters.size() > 2 * 30);
        QVERIFY(rafters.size() % 2 == 0);
        const auto kinds = roofLineKinds(r);
        QCOMPARE(kinds.size(), size_t(1));
        QVERIFY(kinds.front() == RoofLineKind::Ridge);
        QCOMPARE(rafterSize(15 * f), QStringLiteral("2x8"));

        auto find = [](const std::vector<MaterialLine> &lines, const QString &start) {
            for (const MaterialLine &l : lines)
                if (l.item.startsWith(start))
                    return l.quantity;
            return 0.0;
        };
        p.roof.framing = RoofFraming::Trusses;
        auto lines = materialsList(p);
        // Listed by mark from the truss order: commons and two gable ends.
        double trusses = 0, gableEnds = 0;
        for (const MaterialLine &l : lines) {
            if (l.item.startsWith(QLatin1String("Truss T")))
                trusses += l.quantity;
            if (l.item.startsWith(QLatin1String("Truss GE")))
                gableEnds += l.quantity;
        }
        QVERIFY2(trusses >= 18 && trusses <= 24, qPrintable(QString::number(trusses)));  // 44' of eave at 24"
        QCOMPARE(gableEnds, 2.0);
        QCOMPARE(find(lines, QStringLiteral("Hurricane ties")), 2 * (trusses + gableEnds));
        QVERIFY(estimateCost(p, lines).total > 0);

        p.roof.framing = RoofFraming::Rafters;
        lines = materialsList(p);
        QCOMPARE(find(lines, QStringLiteral("Truss ")), 0.0);
        QVERIFY(find(lines, QStringLiteral("2x8 x ")) + find(lines, QStringLiteral("2x10 x ")) > 0);
        QVERIFY(find(lines, QStringLiteral("2x6 x ")) > 0);  // gable studs and ceiling joists
        QVERIFY(overheadFraming(p, roofLevel(p)).text.contains(QStringLiteral("rafters")));

        // Hips are told from valleys.
        Project h;
        addLoop(h, {{0, 0}, {40 * f, 0}, {40 * f, 24 * f}, {24 * f, 24 * f}, {24 * f, 44 * f}, {0, 44 * f}});
        h.roof.enabled = true;
        const RoofModel hr = buildRoof(h);
        int hips = 0, valleys = 0;
        for (RoofLineKind k : roofLineKinds(hr))
            if (k == RoofLineKind::Hip)
                ++hips;
            else if (k == RoofLineKind::Valley)
                ++valleys;
        QCOMPARE(valleys, 1);
        QCOMPARE(hips, 5);
    }

    void customRoofPlanesBuildAndSave()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {20 * f, 0}, {20 * f, 20 * f}, {0, 20 * f}});
        p.roof.enabled = false;
        CustomRoofPlane c;
        c.level = roofLevel(p);
        c.outline = {{-f, -f}, {21 * f, -f}, {21 * f, 21 * f}, {-f, 21 * f}};
        c.baseEdge = 0;
        c.pitch = 4;
        c.baseHeight = p.defaults.wallHeight;
        p.roofPlanes.push_back(c);
        const RoofModel r = buildRoof(p);
        QVERIFY(r.valid());
        QCOMPARE(r.customOutlines.size(), size_t(1));
        // Rises 4 in 12 away from the base edge.
        double z0 = 0, z1 = 0;
        QVERIFY(roofHeightAt(r, {10 * f, 0}, z0));
        QVERIFY(roofHeightAt(r, {10 * f, 12 * f}, z1));
        QVERIFY(std::abs((z1 - z0) - 4 * units::inches(12)) < 2.0);

        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("roofplanes.hewn"));
        p.roof.style = RoofStyle::Gambrel;
        p.roof.framing = RoofFraming::Rafters;
        QVERIFY(saveProject(p, path));
        Project loaded;
        QVERIFY(loadProject(path, loaded));
        QCOMPARE(loaded.roofPlanes.size(), size_t(1));
        QCOMPARE(loaded.roofPlanes.front().pitch, 4.0);
        QCOMPARE(loaded.roofPlanes.front().outline.size(), size_t(4));
        QVERIFY(loaded.roof.style == RoofStyle::Gambrel);
        QVERIFY(loaded.roof.framing == RoofFraming::Rafters);
    }

    void foundationTypesAndFloorSystem()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}});
        auto has = [](const Project &q, const QString &start) {
            for (const MaterialLine &l : materialsList(q))
                if (l.item.startsWith(start))
                    return true;
            return false;
        };
        for (int k = 0; k <= int(kLastFoundationKind); ++k) {
            p.foundation.kind = FoundationKind(k);
            const FloorSystem s = floorSystem(p);
            QVERIFY(s.grade < 0);                 // the floor is above the ground
            QVERIFY(s.footingBottom < s.footingTop);
            QVERIFY(s.footingTop <= s.wallTop);
            QVERIFY(s.framed == hasFramedFloor(p.foundation.kind));
            const Mesh m = buildMesh(p);
            QCOMPARE(m.groundZ, s.grade);
            QVERIFY(m.min.z <= s.footingBottom + 1);  // footings are in the 3D model
            QVERIFY(std::any_of(m.triangles.begin(), m.triangles.end(), [](const Triangle &t) { return t.surface == Surface::Concrete; }));
            QVERIFY(!foundationNotes(p, foundationPlan(p)).isEmpty());
            QVERIFY(!buildingSection(p, defaultSectionCut(p)).empty());
            QVERIFY(!wallSectionDetail(p).empty());
        }
        // A crawlspace: the floor sits on the stem wall, a sill, 2x10 joists and subfloor.
        p.foundation.kind = FoundationKind::Crawlspace;
        p.foundation.stemHeight = units::inches(24);
        FloorSystem s = floorSystem(p);
        QVERIFY(std::abs(s.aboveGrade() - units::inches(24 + 1.5 + 9.25 + 0.75)) < 1.0);
        QVERIFY(has(p, QStringLiteral("2x10 x ")));
        // A basement: full-height walls, a slab at the bottom, drain tile and damp-proofing.
        p.foundation.kind = FoundationKind::Basement;
        s = floorSystem(p);
        QVERIFY(std::abs((s.wallTop - s.footingTop) - p.foundation.basementWallHeight) < 1.0);
        QVERIFY(s.slab && s.slabTop < s.grade);
        QVERIFY(has(p, QStringLiteral("Perforated drain tile")));
        QVERIFY(has(p, QStringLiteral("Damp-proofing")));
        QVERIFY(has(p, QStringLiteral("Adjustable steel columns")));
        // Slab on grade with a stem wall: footing, wall and an isolation joint.
        p.foundation.kind = FoundationKind::StemWallSlab;
        QVERIFY(has(p, QStringLiteral("Expansion joint")));
        QVERIFY(has(p, QStringLiteral("Wall forms")));

        // Saves and loads.
        p.foundation.kind = FoundationKind::Basement;
        p.foundation.wallThickness = units::inches(10);
        p.foundation.basementWallHeight = units::inches(108);
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QVERIFY(loaded.foundation == p.foundation);
    }

    // The guided start: a blank house with its outside walls on each floor, one from
    // a brief and one from a template, all on the foundation picked up front.
    void guidedStartHouse()
    {
        NewHouseOptions o;
        QCOMPARE(o.foundation.kind, FoundationKind::Crawlspace);
        QCOMPARE(o.foundation.wallHeight, units::inches(48));
        QCOMPARE(o.foundation.stemHeight, units::inches(6));
        QCOMPARE(o.foundation.footingWidth, units::inches(24));
        QCOMPARE(o.foundation.footingDepth, units::inches(8));

        o.name = QStringLiteral("  Smith residence ");
        o.width = units::feet(36);
        o.depth = units::feet(24);
        o.stories = 2;
        o.wallHeight = units::feet(8);
        o.foundation = NewHouseOptions::guidedFoundation(FoundationKind::Basement);
        Project p = buildNewHouse(o);
        QCOMPARE(p.info.projectName, QStringLiteral("Smith residence"));
        QCOMPARE(int(p.levels().size()), 2);
        QCOMPARE(p.activeLevel(), p.levels().front().id);
        QCOMPARE(int(p.walls().size()), 8);
        for (const Wall &w : p.walls()) {
            QCOMPARE(w.kind, WallKind::Exterior);
            QCOMPARE(w.height, units::feet(8));
        }
        QCOMPARE(p.levels()[1].elevation, units::feet(8) + p.defaults.floorStructure);
        QCOMPARE(p.foundation.kind, FoundationKind::Basement);
        QVERIFY(!foundationPlan(p).empty());
        // The footprint is to the outside of the walls, like the templates.
        double minX = 1e9, maxX = -1e9;
        for (const Wall &w : p.walls()) {
            minX = std::min({minX, w.start.x - dimensionFaceOffset(p, w), w.end.x - dimensionFaceOffset(p, w)});
            maxX = std::max({maxX, w.start.x + dimensionFaceOffset(p, w), w.end.x + dimensionFaceOffset(p, w)});
        }
        QVERIFY(std::abs(maxX - minX - units::feet(36)) < 1);
        QVERIFY(std::abs(foundationPlan(p).area - units::feet(36) * units::feet(24)) < units::feet(1) * units::feet(1) * 40);

        o.drawOutline = false;
        o.stories = 3;
        p = buildNewHouse(o);
        QVERIFY(p.walls().empty());
        QCOMPARE(int(p.levels().size()), 3);

        // From a brief: the size and floors picked first; three floors are two.
        o.start = HouseStart::Brief;
        o.width = units::feet(60);
        o.depth = units::feet(30);
        o.stories = 3;
        HouseBrief brief;
        brief.bedrooms = 4;
        QStringList notes;
        p = buildNewHouse(o, brief, &notes);
        QCOMPARE(int(p.levels().size()), 2);
        QVERIFY(notes.join(QLatin1Char(' ')).contains(QStringLiteral("two floors")));
        QVERIFY(p.rooms().size() > 6);
        QCOMPARE(p.foundation.kind, FoundationKind::Basement);

        // From a template: its own size and floors, the chosen foundation.
        o.start = HouseStart::Template;
        o.starter = StarterTemplate::TwoStory;
        o.foundation = NewHouseOptions::guidedFoundation(FoundationKind::StemWallSlab);
        p = buildNewHouse(o);
        const Project templ = buildTemplate(StarterTemplate::TwoStory);
        QCOMPARE(p.walls().size(), templ.walls().size());
        QCOMPARE(p.foundation.kind, FoundationKind::StemWallSlab);
        QCOMPARE(p.foundation.wallHeight, units::inches(48));

        const TemplateSize ranch = templateSize(StarterTemplate::Ranch);
        QCOMPARE(ranch.stories, 1);
        QVERIFY(std::abs(ranch.width - units::feet(56)) < 1 && std::abs(ranch.depth - units::feet(28)) < 1);
        QCOMPARE(templateSize(StarterTemplate::TwoStory).stories, 2);
    }

    void guidedStartBarn()
    {
        using namespace barn;
        NewBarnOptions o;
        o.name = QStringLiteral("Shop");
        o.width = units::feet(40);
        o.length = units::feet(60);
        o.eaveHeight = units::feet(16);
        o.pitch = 3;
        o.slab = false;
        o.start = BarnStart::EmptyShell;
        barn::PoleBarn b = buildNewBarn(o);
        QCOMPARE(b.name, QStringLiteral("Shop"));
        QCOMPARE(b.width, units::feet(40));
        QCOMPARE(b.length, units::feet(60));
        QCOMPARE(b.eaveHeight, units::feet(16));
        QCOMPARE(b.pitch, 3.0);
        QVERIFY(!b.slab);
        QVERIFY(b.openings.empty() && b.addOns.empty());

        // Doors and windows fit the walls whatever the size, from a 12' shed to a 60' building.
        for (BarnStart start : {BarnStart::Shop, BarnStart::EquipmentShed})
            for (double size : {12.0, 24.0, 40.0, 60.0}) {
                o.start = start;
                o.width = o.length = units::feet(size);
                o.eaveHeight = units::feet(size < 20 ? 8 : 14);
                b = buildNewBarn(o);
                QVERIFY(!b.openings.empty());
                for (const barn::Opening &op : b.openings) {
                    QVERIFY2(op.offset >= 0 && op.offset + op.width <= wallLength(b, op.wall) + 0.5,
                             qPrintable(QStringLiteral("%1 %2").arg(int(start)).arg(size)));
                    QVERIFY(op.sill + op.height < b.eaveHeight);
                }
                QCOMPARE(b.addOns.size(), size_t(start == BarnStart::EquipmentShed ? 1 : 0));
            }
        QVERIFY(buildNewBarn({}).openings.size() == 4);  // the usual shop
    }

    void foundationDefaults()
    {
        // New plans: a 48" foundation wall, 6" of it above grade, on a 24" x 8" footing.
        Project p;
        QCOMPARE(p.foundation.footingWidth, units::inches(24));
        QCOMPARE(p.foundation.footingDepth, units::inches(8));
        auto near = [](double a, double b) { return std::abs(a - b) < 1.0; };
        for (FoundationKind k : {FoundationKind::Crawlspace, FoundationKind::StemWallSlab}) {
            p.foundation.kind = k;
            const FloorSystem s = floorSystem(p);
            QVERIFY(near(s.wallTop - s.footingTop, units::inches(48)));
            QVERIFY(near(s.wallTop - s.grade, units::inches(6)));
            QVERIFY(near(s.footingTop - s.footingBottom, units::inches(8)));
        }
        // The crawlspace is dug out inside for 24" under the joists, not left 7 1/2" high.
        p.foundation.kind = FoundationKind::Crawlspace;
        FloorSystem s = floorSystem(p);
        QVERIFY(near(s.joistBottom - s.crawlFloor, units::inches(24)));
        QVERIFY(s.crawlFloor < s.grade && s.crawlFloor > s.footingTop);
        // Plans saved before the wall height was a setting keep their footings where they were.
        QJsonObject json = toJson(p);
        QJsonObject f = json.value("foundation").toObject();
        f.remove(QStringLiteral("wallHeight"));
        f.insert(QStringLiteral("stemHeight"), units::inches(24));
        f.insert(QStringLiteral("frostDepth"), units::inches(30));
        json.insert(QStringLiteral("foundation"), f);
        Project old;
        QVERIFY(fromJson(json, old));
        s = floorSystem(old);
        QVERIFY(near(s.grade - s.footingBottom, units::inches(30)));
        QVERIFY(near(s.crawlFloor, s.grade));
        // The sill and rim are sided on the outside: no bare framing shows between the
        // siding and the concrete. The starter ranch, on a crawlspace.
        Project h = buildTemplate(StarterTemplate::Ranch);
        h.foundation.kind = FoundationKind::Crawlspace;
        s = floorSystem(h);
        const Polygon outline = foundationPlan(h).outline;
        auto onOutline = [&](Vec3 v) {
            for (size_t i = 0; i < outline.size(); ++i) {
                const Vec2 a = outline[i], b = outline[(i + 1) % outline.size()];
                if (distance(Vec2{v.x, v.y}, closestPointOnSegment({v.x, v.y}, a, b)) < 1.0)
                    return true;
            }
            return false;
        };
        const Mesh m = buildMesh(h);
        const bool bare = std::any_of(m.triangles.begin(), m.triangles.end(), [&](const Triangle &t) {
            return t.surface == Surface::Lumber && std::abs(t.normal.z) < 0.1 &&
                   std::all_of(t.p.begin(), t.p.end(), [&](Vec3 v) { return v.z >= s.wallTop - 1 && v.z <= 1 && onOutline(v); });
        });
        QVERIFY(!bare);
        const bool sided = std::any_of(m.triangles.begin(), m.triangles.end(), [&](const Triangle &t) {
            return t.surface == Surface::Siding && std::all_of(t.p.begin(), t.p.end(), [&](Vec3 v) { return v.z < s.joistBottom + 1 && v.z > s.wallTop - 1; });
        });
        QVERIFY(sided);
    }

    // A garage teed into the side of the house with its front stepped back: the
    // piece of the house wall past the garage is outside, so it is sided (and its
    // gable above), and it stands on the house floor, not down at the garage slab.
    void sidingOnHouseWallPastGarage()
    {
        const auto cases = roofCases();
        auto it = std::find_if(cases.begin(), cases.end(), [](const RoofCase &c) { return c.name == QLatin1String("step-garage-slab"); });
        QVERIFY(it != cases.end());
        const Project &p = it->project;
        const double f = units::feet(1);
        const Room &garage = p.rooms().front();
        QVERIFY(roomOnSlab(p, garage));
        const double drop = roomStepDown(p, garage);
        QVERIFY(drop > 1);
        MeshOptions o;
        o.furniture = false;
        const Mesh m = buildMesh(p, 0, o);
        const double face = 40 * f + p.walls().front().thickness / 2;
        bool sidedPast = false, bareOutside = false, droppedPast = false, sidedInHouse = false, sidedInGarage = false, gableEast = false, gableWest = false;
        for (const Triangle &t : m.triangles) {
            const Vec3 c = (t.p[0] + t.p[1] + t.p[2]) * (1.0 / 3);
            if (std::abs(t.normal.x) < 0.9 || std::abs(c.x - face) > 2 && std::abs(c.x - (face - p.walls().front().thickness)) > 2)
                continue;
            const bool east = t.normal.x > 0 && std::abs(c.x - face) < 2;
            if (east && c.y > 0 && c.y < 6 * f && c.z < 2000) {
                sidedPast |= t.surface == Surface::Siding;
                bareOutside |= t.surface == Surface::Wall;
                droppedPast |= (t.surface == Surface::Siding || t.surface == Surface::Wall) && std::min({t.p[0].z, t.p[1].z, t.p[2].z}) < -drop + 1;
            }
            if (t.normal.x < 0 && c.y > 8 * f && c.y < 32 * f && c.z < 2000)
                sidedInHouse |= t.surface == Surface::Siding;
            if (east && c.y > 8 * f && c.y < 32 * f && c.z < 2000)
                sidedInGarage |= t.surface == Surface::Siding;
            // Above the walls: the gable end over the garage roof faces the garage side.
            if (c.z > p.walls().front().height + 100 && t.surface == Surface::Siding)
                (t.normal.x > 0 ? gableEast : gableWest) = true;
        }
        QVERIFY(sidedPast);
        QVERIFY(!bareOutside);
        QVERIFY(!droppedPast);
        QVERIFY(!sidedInHouse);
        QVERIFY(!sidedInGarage);
        QVERIFY(gableEast);
        QVERIFY(!gableWest);
    }

    void roomTypesAndGarageSlab()
    {
        QVERIFY(roomTypeFromName(QStringLiteral("Primary bath")) == RoomType::Bathroom);
        QVERIFY(roomTypeFromName(QStringLiteral("Two-car garage")) == RoomType::Garage);
        QVERIFY(roomTypeFromName(QStringLiteral("Bedroom 2")) == RoomType::Bedroom);
        QVERIFY(usualFloorForType(RoomType::Garage) == FloorFinish::Concrete);

        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {64 * f, 0}, {64 * f, 24 * f}, {0, 24 * f}});
        p.addRoom(p.makeRoom({{0, 0}, {40 * f, 0}, {40 * f, 24 * f}, {0, 24 * f}}, QStringLiteral("Living")));
        p.addRoom(p.makeRoom({{40 * f, 0}, {64 * f, 0}, {64 * f, 24 * f}, {40 * f, 24 * f}}, QStringLiteral("Garage")));
        p.foundation.kind = FoundationKind::Crawlspace;
        const Room living = p.rooms()[0], garage = p.rooms()[1];
        QVERIFY(!roomOnSlab(p, living));
        QVERIFY(roomOnSlab(p, garage));
        const double drop = roomStepDown(p, garage);
        QVERIFY(std::abs(drop - (floorSystem(p).aboveGrade() - units::inches(4))) < 1.0);

        // The garage floor in 3D is down at its slab; no subfloor over it.
        const Mesh m = buildMesh(p);
        bool garageFloorLow = false, subfloorOverGarage = false;
        for (const Triangle &t : m.triangles) {
            const double cx = (t.p[0].x + t.p[1].x + t.p[2].x) / 3, cz = (t.p[0].z + t.p[1].z + t.p[2].z) / 3;
            if (t.surface == Surface::Floor && cx > 41 * f && std::abs(cz - (-drop + 2)) < 1)
                garageFloorLow = true;
            if (t.surface == Surface::Lumber && t.normal.z > 0.9 && cx > 42 * f && cx < 62 * f && std::abs(cz) < 1)
                subfloorOverGarage = true;
        }
        QVERIFY(garageFloorLow);
        QVERIFY(!subfloorOverGarage);

        // Hung joists: the garage is on the house floor.
        Room level = garage;
        level.floorKind = RoomFloor::House;
        p.replaceRoom(level);
        QCOMPARE(roomStepDown(p, *p.room(garage.id)), 0.0);

        // Type, floor kind and step down save.
        Room set = garage;
        set.type = RoomType::Garage;
        set.floorKind = RoomFloor::Slab;
        set.stepDown = units::inches(6);
        p.replaceRoom(set);
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        const Room *back = loaded.room(garage.id);
        QVERIFY(back && back->type == RoomType::Garage && back->floorKind == RoomFloor::Slab);
        QCOMPARE(roomStepDown(loaded, *back), units::inches(6));
    }

    void headerChoicesAndFramingView()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}});
        p.roof.enabled = true;
        const Wall front = p.walls().front();
        Opening win = p.makeOpening(front.id, OpeningKind::Window, 10 * f);
        p.addOpening(win);
        Opening door = p.makeOpening(front.id, OpeningKind::Door, 25 * f);
        door.header = QStringLiteral("1 3/4\" x 11 7/8\" LVL, 2 ply");
        p.addOpening(door);
        // Automatic headers come from the span table; a chosen one wins.
        QVERIFY(headerOption(headerFor(p, p.openings().at(0))) != nullptr);
        QCOMPARE(headerFor(p, p.openings().at(1)), door.header);
        const WallFraming wf = wallFraming(p, p.walls().front());
        bool found = false;
        for (const HeaderSpec &h : wf.headers)
            if (h.opening == door.id) {
                found = true;
                QCOMPARE(h.size, door.header);
                QVERIFY(std::abs(h.depth - units::inches(11.875)) < 1);
            }
        QVERIFY(found);
        // The LVL is listed by the foot.
        bool lvl = false;
        for (const MaterialLine &l : materialsList(p))
            if (l.item.startsWith(QStringLiteral("LVL, 1 3/4\" x 11 7/8\"")))
                lvl = l.quantity > 0;
        QVERIFY(lvl);
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QCOMPARE(loaded.openings().at(1).header, door.header);
        QVERIFY(loaded.openings().at(0).header.isEmpty());
        // Framing view: lumber, no siding or finished walls.
        MeshOptions o;
        o.framing = true;
        const Mesh fm = buildMesh(p, 0, o);
        auto count = [](const Mesh &m, Surface s) {
            return std::count_if(m.triangles.begin(), m.triangles.end(), [s](const Triangle &t) { return t.surface == s; });
        };
        QVERIFY(count(fm, Surface::Lumber) > 1000);
        QCOMPARE(count(fm, Surface::Siding), 0L);
        // Siding off shows sheathing; roof off drops the roof.
        o = MeshOptions();
        o.siding = false;
        o.roof = false;
        const Mesh sm = buildMesh(p, 0, o);
        QCOMPARE(count(sm, Surface::Siding), 0L);
        QVERIFY(count(sm, Surface::Sheathing) > 0);
        QCOMPARE(count(sm, Surface::Roof), 0L);
        QVERIFY(count(buildMesh(p), Surface::Roof) > 0);
    }

    void partColoursSaveAndShow()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {20 * f, 0}, {20 * f, 20 * f}, {0, 20 * f}});
        p.addRoom(p.makeRoom({{0, 0}, {20 * f, 0}, {20 * f, 20 * f}, {0, 20 * f}}, QStringLiteral("Kitchen")));
        Room r = p.rooms().front();
        r.floorColor = 0x123456;
        p.replaceRoom(r);
        p.exterior.partColors[surfaceKey(Surface::Cabinet)] = 0x224466;
        p.exterior.sidingProduct = QStringLiteral("hardie-plank-select-cedarmill");
        QCOMPARE(surfaceColor(Surface::Cabinet, p.exterior), 0x224466u);
        QCOMPARE(surfaceColor(Surface::Siding, p.exterior), p.exterior.sidingColor);
        QVERIFY(surfaceColor(Surface::Counter, p.exterior) != 0);
        const Mesh m = buildMesh(p);
        QVERIFY(std::any_of(m.triangles.begin(), m.triangles.end(), [](const Triangle &t) {
            return t.surface == Surface::Floor && t.color == 0x123456u;
        }));
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QCOMPARE(loaded.rooms().front().floorColor, 0x123456u);
        QCOMPARE(loaded.exterior.partColors.at(QStringLiteral("cabinet")), 0x224466u);
        QCOMPARE(loaded.exterior.sidingProduct, p.exterior.sidingProduct);
    }

    void productCatalog()
    {
        QVERIFY(catalogProducts(ProductPart::Siding).size() >= 15);
        const CatalogProduct *hardie = catalogProduct(QStringLiteral("hardie-plank-select-cedarmill-8"));
        QVERIFY(hardie && hardie->brand == QLatin1String("James Hardie"));
        QVERIFY(!productColorName(hardie, 0xf1f0ea).isEmpty());  // Arctic White
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}});
        p.roof.enabled = true;
        p.exterior.siding = SidingKind::FiberCementLap;
        p.exterior.sidingProduct = QStringLiteral("lp-smartside-38-lap-8");
        p.exterior.sidingColor = 0x4c6478;  // Rapids Blue
        p.exterior.roofProduct = QStringLiteral("gaf-timberline-hdz");
        QCOMPARE(sidingPattern(p.exterior).courses, units::inches(6.875));
        double lp = 0, generic = 0, roof = 0;
        QString note;
        for (const MaterialLine &l : materialsList(p)) {
            if (l.item.startsWith(QStringLiteral("LP SmartSide"))) {
                lp = l.quantity;
                note = l.note;
            }
            if (l.item.startsWith(QStringLiteral("Fiber cement lap siding")))
                generic = l.quantity;
            if (l.item.startsWith(QStringLiteral("GAF Timberline")))
                roof = l.quantity;
        }
        QVERIFY(lp > 0);
        QCOMPARE(generic, 0.0);
        QVERIFY(note.contains(QStringLiteral("Rapids Blue")));
        QVERIFY(roof > 0);
        MaterialLine priced;
        priced.item = QStringLiteral("LP SmartSide 38 Series lap siding, Cedar texture, 8\" x 16'");
        QCOMPARE(typicalUnitPrice(priced), 28.0);
        // A product for another kind is ignored.
        p.exterior.siding = SidingKind::Brick;
        QVERIFY(sidingProduct(p.exterior) == nullptr);
        // Catalogs can be added from JSON.
        const QJsonArray extra = QJsonDocument::fromJson(
            "[{\"id\":\"acme-lap\",\"brand\":\"Acme\",\"line\":\"Lap\",\"name\":\"8 in\",\"part\":\"siding\","
            "\"kind\":\"vinyl-lap\",\"exposureIn\":4,\"coverageSqFt\":8,\"price\":12,"
            "\"colors\":[{\"name\":\"Harbor Gray\",\"hex\":\"#6f7477\"}]}]").array();
        QCOMPARE(addCatalogProducts(extra), 1);
        const CatalogProduct *acme = catalogProduct(QStringLiteral("acme-lap"));
        QVERIFY(acme && acme->siding == SidingKind::VinylLap && acme->colors.size() == 1);
        QCOMPARE(acme->colors.front().rgb, 0x6f7477u);
    }

    void doorAndWindowSchedules()
    {
        const Project p = buildTemplate(StarterTemplate::Ranch);
        const auto doors = doorSchedule(p), windows = windowSchedule(p);
        QVERIFY(!doors.empty() && !windows.empty());
        int count = 0;
        for (const auto &e : doors)
            count += e.count;
        for (const auto &e : windows)
            count += e.count;
        QCOMPARE(size_t(count), p.openings().size());
        QCOMPARE(doors.front().mark, QStringLiteral("D1"));
        QVERIFY(doors.front().exterior);
        QVERIFY(!scheduleMark(p, p.openings().front().id).isEmpty());
        const QString csv = schedulesCsv(p);
        QVERIFY(csv.section(QStringLiteral("\n\n"), 0, 0).count(QLatin1Char('\n')) + 1 == int(doors.size() + windows.size()) + 1);
        const auto cabinets = cabinetSchedule(p);
        QVERIFY(!cabinets.empty());  // the ranch has a kitchen
        QVERIFY(csv.contains(cabinets.front().code));
        QVERIFY(schedulesHtml(p, QStringLiteral("Ranch")).contains(QStringLiteral("Cabinets")));
        QVERIFY(schedulesHtml(p, QStringLiteral("Ranch")).contains(QStringLiteral("W1")));
        // Named rooms start on their usual floor: garages on concrete.
        Project g;
        QVERIFY(g.makeRoom({{0, 0}, {6000, 0}, {6000, 6000}, {0, 6000}}, QStringLiteral("Garage")).floor == FloorFinish::Concrete);
    }

    void planSetSheets()
    {
        Project p = buildTemplate(StarterTemplate::Ranch);
        const auto sheets = numberedSheets(p);
        QVERIFY(sheets.size() >= 6);
        QCOMPARE(sheets.front().number, QStringLiteral("G-0"));
        QVERIFY(std::any_of(sheets.begin(), sheets.end(), [](const NumberedSheet &n) { return n.number == QLatin1String("S-1"); }));
        QVERIFY(std::none_of(sheets.begin(), sheets.end(), [](const NumberedSheet &n) { return n.sheet.kind == SheetKind::Picture3D; }));
        // Turn a sheet off, rename one, pick a scale; it all saves.
        p.planSet.sheets = defaultPlanSheets(p);
        p.planSet.sheets[1].include = false;
        p.planSet.sheets[2].title = QStringLiteral("Main floor plan");
        p.planSet.sheets[2].scale = 1;
        p.planSet.paper = PaperSize::ArchD;
        p.planSet.company = QStringLiteral("Acme Builders");
        QCOMPARE(numberedSheets(p).size(), sheets.size() - 1);
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QVERIFY(loaded.planSet == p.planSet);
        QCOMPARE(generalNotes(loaded), standardGeneralNotes());
        loaded.planSet.generalNotes = QStringLiteral("One\n\nTwo");
        QCOMPARE(generalNotes(loaded).size(), qsizetype(2));
    }

    void plotPlanSurvey()
    {
        QCOMPARE(*parseBearing(QStringLiteral("N 45°30'00\" E")), 45.5);
        QCOMPARE(*parseBearing(QStringLiteral("S45-30-00E")), 134.5);
        QCOMPARE(*parseBearing(QStringLiteral("S 10 W")), 190.0);
        QCOMPARE(*parseBearing(QStringLiteral("N 0 W")), 0.0);
        QCOMPARE(*parseBearing(QStringLiteral("270")), 270.0);
        QVERIFY(!parseBearing(QStringLiteral("east-ish")));
        QCOMPARE(formatBearing(134.5), QStringLiteral("S 45°30'00\" E"));
        QCOMPARE(*parseBearing(formatBearing(301.2575)), std::round(301.2575 * 3600) / 3600);

        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}});
        SiteSettings s = effectiveSite(p);
        s.placed = true;
        s.lotCorner = {-30 * f, -30 * f};
        // A 100' x 120' lot from survey calls, going round anticlockwise from the front-left corner.
        s.courses = {{90, 100 * f}, {0, 120 * f}, {270, 100 * f}, {180, 120 * f}};
        s.easements = {{2, 10 * f, QStringLiteral("10' utility easement")}};
        s.cornerElevations = {100 * f, 100 * f, 106 * f, 106 * f};
        s.showWater = true;
        p.site = s;
        const SitePlan plan = sitePlan(p);
        QVERIFY(plan.closureError < 1);
        QVERIFY(std::abs(plan.lotArea - 12000 * f * f) < f * f);
        QCOMPARE(plan.edges.size(), size_t(4));
        QVERIFY(plan.edges[0].role == SitePlan::Edge::Front && plan.edges[2].role == SitePlan::Edge::Rear);
        QVERIFY(std::abs(plan.front - 30 * f) < units::inches(6) && std::abs(plan.left - 30 * f) < units::inches(6));
        QVERIFY(std::abs(plan.edges[1].distance - 30 * f) < units::inches(6));  // 100 - 30 - 40
        QVERIFY(plan.problems.isEmpty());
        QCOMPARE(plan.easements.size(), size_t(1));
        QVERIFY(plan.contours.size() >= 5 && plan.contours.size() <= 7);  // 100 to 106, less any lying on a lot line
        QCOMPARE(plan.services.size(), size_t(1));
        QVERIFY(plan.buildable.size() >= 4);
        // Moving the house into the side setback is caught.
        p.site.lotCorner = {-2 * f, -30 * f};
        QVERIFY(!sitePlan(p).problems.isEmpty());
        // A shed counts toward lot coverage, and everything saves.
        p.addDeck(p.makeDeck({{50 * f, 60 * f}, {60 * f, 60 * f}, {60 * f, 70 * f}, {50 * f, 70 * f}}, OutdoorKind::Outbuilding));
        QVERIFY(sitePlan(p).coveredArea > plan.coveredArea + 99 * f * f);
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QVERIFY(loaded.site == p.site);
        QVERIFY(loaded.decks().back().kind == OutdoorKind::Outbuilding);
        QCOMPARE(loaded.decks().back().thickness, units::feet(8));
    }

    void outdoorFlatwork()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}});
        p.foundation.kind = FoundationKind::Crawlspace;
        p.addDeck(p.makeDeck({{40 * f, 5 * f}, {52 * f, 5 * f}, {52 * f, 20 * f}, {40 * f, 20 * f}}, OutdoorKind::ConcretePatio));
        p.addDeck(p.makeDeck({{18 * f, -12 * f}, {22 * f, -12 * f}, {22 * f, 0}, {18 * f, 0}}, OutdoorKind::Walkway));
        p.addDeck(p.makeDeck({{0, 30 * f}, {12 * f, 30 * f}, {12 * f, 40 * f}, {0, 40 * f}}, OutdoorKind::PaverPatio));
        p.addDeck(p.makeDeck({{-20 * f, -20 * f}, {-2 * f, -20 * f}, {-2 * f, 0}, {-20 * f, 0}}, OutdoorKind::Driveway));
        QCOMPARE(p.decks()[2].name, QStringLiteral("Paver patio"));
        QCOMPARE(p.decks()[3].thickness, units::inches(5));
        double concrete = 0, pavers = 0, decking = 0;
        for (const MaterialLine &l : materialsList(p)) {
            if (l.category == QLatin1String("Flatwork") && l.item.startsWith(QStringLiteral("Ready-mix")))
                concrete = l.quantity;
            if (l.item.startsWith(QStringLiteral("Concrete pavers")))
                pavers = l.quantity;
            if (l.item.contains(QStringLiteral("deck boards")))
                decking = l.quantity;
        }
        // 180 + 48 sq ft at 4" and 360 sq ft at 5" is about 8.4 cu yd, plus 5%.
        QVERIFY2(concrete >= 8.5 && concrete <= 9.5, qPrintable(QString::number(concrete)));
        QVERIFY(pavers >= 120 && pavers <= 135);
        QCOMPARE(decking, 0.0);  // flatwork is not framed like a deck
        // In 3D the flatwork sits at grade, below the raised floor.
        const Mesh m = buildMesh(p);
        const double top = flatworkTop(p);
        QVERIFY(top < -units::inches(12));
        QVERIFY(std::any_of(m.triangles.begin(), m.triangles.end(), [&](const Triangle &t) {
            return t.surface == Surface::Concrete && t.normal.z > 0.9 && std::abs(t.p[0].z - top) < 1 && t.p[0].x > 41 * f;
        }));
        // A drawn driveway replaces the site plan's automatic one, and everything saves.
        p.site.placed = true;
        QVERIFY(sitePlan(p).driveway.empty());
        QCOMPARE(sitePlan(p).flatwork.size(), size_t(4));
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QCOMPARE(loaded.decks().size(), size_t(4));
        QVERIFY(loaded.decks()[1].kind == OutdoorKind::Walkway);
        QCOMPARE(loaded.decks()[3].thickness, units::inches(5));
    }

    void angledWallsGetSimplifiedRoof()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {30 * f, 0}, {40 * f, 10 * f}, {40 * f, 30 * f}, {0, 30 * f}});
        p.roof.enabled = true;
        const RoofModel r = buildRoof(p);
        QVERIFY(r.valid());
        QVERIFY(std::abs(faceArea(r) - area(r.eaves)) < 1e-4 * area(r.eaves));
        QCOMPARE(r.faces.size(), size_t(5));
    }

    void roofFollowsTopFloorAndSaves()
    {
        Project p;
        const double f = units::feet(1);
        const Polygon box{{0, 0}, {30 * f, 0}, {30 * f, 20 * f}, {0, 20 * f}};
        addLoop(p, box);
        // A wall ending part way along another (a T) does not confuse the outline.
        p.addWall(p.makeWall({10 * f, 20 * f}, {10 * f, 28 * f}));
        p.addWall(p.makeWall({10 * f, 28 * f}, {0, 28 * f}));
        p.addWall(p.makeWall({0, 28 * f}, {0, 20 * f}));
        const Polygon outline = exteriorOutline(p, p.activeLevel());
        QCOMPARE(outline.size(), size_t(6));
        QVERIFY(std::abs(area(outline) - (600 + 80) * f * f) < 1000);

        const Id upstairs = p.addLevelAbove();
        p.setActiveLevel(upstairs);
        addLoop(p, box);
        QCOMPARE(roofLevel(p), upstairs);
        p.roof = {true, RoofStyle::Gable, 8, units::inches(18)};
        const RoofModel r = buildRoof(p);
        QVERIFY(r.wallTop > units::feet(19));

        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QVERIFY(loaded.roof.enabled);
        QVERIFY(loaded.roof.style == RoofStyle::Gable);
        QCOMPARE(loaded.roof.pitch, 8.0);
        QCOMPARE(loaded.roof.overhang, units::inches(18));
        QVERIFY(loaded.isLayerVisible(loaded.roofLayer()));
    }

    void materialsListCountsFraming()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}});
        const Id south = p.walls().front().id;
        p.addOpening(p.makeOpening(south, OpeningKind::Door, 10 * f));
        p.addOpening(p.makeOpening(south, OpeningKind::Window, 30 * f));
        p.addRoom(p.makeRoom({{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}}, "Great room"));

        auto find = [](const std::vector<MaterialLine> &lines, const QString &start) -> const MaterialLine * {
            for (const MaterialLine &l : lines)
                if (l.item.startsWith(start))
                    return &l;
            return nullptr;
        };
        std::vector<MaterialLine> list = materialsList(p);
        // 108 studs at 16", 16 at the corners, 4 jacks; plus 10%.
        const MaterialLine *studs = find(list, "2x6 studs, 104 5/8\"");
        QVERIFY(studs);
        QCOMPARE(studs->quantity, 141.0);
        // 140' of wall, three plates, 10% extra, in 16' boards.
        QCOMPARE(find(list, "2x6 x 16' plates")->quantity, 29.0);
        QVERIFY(find(list, "Hinged door, 32\" x 80\""));
        QVERIFY(find(list, "Luxury vinyl plank, Great room"));
        QCOMPARE(find(list, "Luxury vinyl plank, Great room")->quantity, 1320.0);
        QVERIFY(!find(list, "Architectural shingles"));  // no roof yet

        p.roof.enabled = true;
        list = materialsList(p);
        const MaterialLine *shingles = find(list, "Architectural shingles");
        QVERIFY(shingles);
        // Hip roof over 42' 6 1/2" x 32' 6 1/2" at 6 in 12 is about 1,545 sq ft: 17 squares, 51 bundles.
        QVERIFY(shingles->quantity >= 50 && shingles->quantity <= 53);

        const QString csv = materialsCsv(list);
        QVERIFY(csv.startsWith("Category,Item,Quantity,Unit,Notes\n"));
        QVERIFY(csv.contains("\"2x6 studs, 104 5/8\"\" precut (9' walls)\""));
    }

    void fixturesBackUpToWalls()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {20 * f, 0}, {20 * f, 12 * f}, {0, 12 * f}});
        // Click a foot inside the north wall: the cabinet's back goes on the wall's inside face.
        Fixture cab = p.makeFixture(FixtureKind::BaseCabinet, {}, {0, -1});
        QVERIFY(placeAgainstWall(p, cab, {10 * f, 11 * f}, units::inches(24)));
        QVERIFY(std::abs(cab.facing.y + 1) < 1e-9);  // faces south, into the room
        const double face = 12 * f - units::inches(6.5) / 2;
        QVERIFY(std::abs(cab.position.y - (face - units::inches(12))) < 0.01);
        QVERIFY(std::abs(cab.position.x - 10 * f) < 0.01);
        // Near a corner it stays fully on the wall.
        QVERIFY(placeAgainstWall(p, cab, {0.9 * f, 11.5 * f}, units::inches(24)));
        QVERIFY(std::abs(cab.position.x - units::inches(12 + 3.25)) < 0.01);
        // Islands stand where you click.
        Fixture island = p.makeFixture(FixtureKind::Island, {}, {0, -1});
        QVERIFY(!placeAgainstWall(p, island, {10 * f, 6 * f}, units::inches(24)));
        QCOMPARE(island.position, Vec2(10 * f, 6 * f));

        p.addFixture(cab);
        p.addFixture(island);
        // A second cabinet clicked a few inches away closes up against the first.
        Fixture next = p.makeFixture(FixtureKind::SinkBase, {}, {0, -1});
        QVERIFY(placeAgainstWall(p, next, {cab.position.x + units::inches(12 + 18 + 4), 11 * f}, units::inches(24)));
        QVERIFY(std::abs(next.position.x - (cab.position.x + units::inches(12 + 18))) < 0.01);
        QCOMPARE(hitTest(p, cab.position, 1).kind, HitKind::Fixture);
        QVERIFY(std::abs(area(cab.outline()) - units::inches(24) * units::inches(24)) < 1);

        // Saved and loaded, mirrored with the room, and shown in 3D.
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QCOMPARE(loaded.fixtures().size(), size_t(2));
        QVERIFY(loaded.fixtures()[0].kind == FixtureKind::BaseCabinet);
        QCOMPARE(loaded.fixtures()[0].facing, cab.facing);

        p.addRoom(p.makeRoom({{0, 0}, {20 * f, 0}, {20 * f, 12 * f}, {0, 12 * f}}));
        const Selection sel = gather(p, {p.rooms().front().id});
        QCOMPARE(sel.fixtures.size(), size_t(2));
        transformInPlace(p, sel, mirrorTopBottom(6 * f), true);
        QVERIFY(std::abs(p.fixture(cab.id)->facing.y - 1) < 1e-9);  // now on the south wall, facing north

        const Mesh m = buildMesh(p);
        QVERIFY(std::any_of(m.triangles.begin(), m.triangles.end(), [](const Triangle &t) { return t.surface == Surface::Counter; }));
        const auto list = materialsList(p);
        QVERIFY(std::any_of(list.begin(), list.end(), [](const MaterialLine &l) { return l.item == "Base cabinet, 24\" wide"; }));
    }

    void newRoomsOnlyFillGapsInWalls()
    {
        Project p;
        const double f = units::feet(1);
        p.addWall(p.makeWall({0, 0}, {20 * f, 0}));
        p.addWall(p.makeWall({20 * f, 0}, {34 * f, 0}));
        QVERIFY(uncoveredStretches(p, {0, 0}, {34 * f, 0}).empty());  // covered by two walls together
        const auto gaps = uncoveredStretches(p, {-6 * f, 0}, {40 * f, 0});
        QCOMPARE(gaps.size(), size_t(2));
        QVERIFY(distance(gaps[0].first, {-6 * f, 0}) < 0.01 && distance(gaps[0].second, {0, 0}) < 0.01);
        QVERIFY(distance(gaps[1].first, {34 * f, 0}) < 0.01 && distance(gaps[1].second, {40 * f, 0}) < 0.01);
        QCOMPARE(uncoveredStretches(p, {0, f}, {10 * f, f}).size(), size_t(1));  // a parallel line is not covered
    }

    void roomDividers()
    {
        // An open kitchen and living room: a 30 x 14 box with a divider across it.
        Project p;
        const double f = units::feet(1);
        const Polygon box{{0, 0}, {30 * f, 0}, {30 * f, 14 * f}, {0, 14 * f}};
        for (size_t i = 0; i < 4; ++i)
            p.addWall(p.makeWall(box[i], box[(i + 1) % 4]));
        p.addRoom(p.makeRoom(box, "Great room"));
        const auto before = materialsList(p);
        const size_t triangles = buildMesh(p).triangles.size();

        const Wall d = p.makeDivider({12 * f, 0}, {12 * f, 14 * f});
        QVERIFY(d.divider);
        QCOMPARE(d.layer, p.dividerLayer());
        QCOMPARE(d.thickness, 0.0);
        p.addWall(d);
        // Built things never see it; the plan and editing do.
        QCOMPARE(p.walls().size(), size_t(4));
        QCOMPARE(p.allWalls().size(), size_t(5));
        QVERIFY(p.wall(d.id));
        QCOMPARE(buildMesh(p).triangles.size(), triangles);
        const auto after = materialsList(p);
        QCOMPARE(after.size(), before.size());
        for (size_t i = 0; i < after.size(); ++i) {
            QCOMPARE(after[i].item, before[i].item);
            QCOMPARE(after[i].quantity, before[i].quantity);
        }
        QCOMPARE(hitTest(p, {12 * f, 7 * f}, 50).kind, HitKind::Wall);
        QCOMPARE(hitTest(p, {12 * f, 7 * f}, 50).id, d.id);

        // It splits the room, and closes off an area for a new room.
        QCOMPARE(splitRoomsAlong(p, d.start, d.end, units::inches(4)), 1);
        QCOMPARE(p.rooms().size(), size_t(2));
        QVERIFY(std::abs(p.rooms()[0].area() - 18 * 14 * f * f) < 1);
        QVERIFY(std::abs(p.rooms()[1].area() - 12 * 14 * f * f) < 1);
        const auto area = enclosedArea(p, p.activeLevel(), {6 * f, 7 * f});
        QVERIFY(area);
        QVERIFY(std::abs(std::abs(hewn::area(*area)) - 12 * 14 * f * f) < f * f);

        // Saved and opened again, it is still a divider.
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QCOMPARE(loaded.walls().size(), size_t(4));
        QCOMPARE(loaded.allWalls().size(), size_t(5));
        QVERIFY(loaded.wall(d.id)->divider);
        QCOMPARE(loaded.wall(d.id)->layer, loaded.dividerLayer());

        // Turning it into a wall builds it; back again hides it; deleting removes it.
        Wall w = *p.wall(d.id);
        w.divider = false;
        p.replaceWall(w);
        QCOMPARE(p.walls().size(), size_t(5));
        w.divider = true;
        p.replaceWall(w);
        QCOMPARE(p.walls().size(), size_t(4));
        QVERIFY(p.removeWall(d.id));
        QCOMPARE(p.allWalls().size(), size_t(4));

        // Permit and framing plans leave dividers off.
        const auto permit = layerSetHidden(p, QStringLiteral("*permit"));
        QVERIFY(permit && std::count(permit->begin(), permit->end(), p.dividerLayer()) == 1);
        const auto client = layerSetHidden(p, QStringLiteral("*client"));
        QVERIFY(client && std::count(client->begin(), client->end(), p.dividerLayer()) == 0);
    }

    void wallAcrossRoomSplitsIt()
    {
        Project p;
        const double f = units::feet(1);
        // An L: 34 x 14 with a 12 x 4 notch out of one corner.
        p.addRoom(p.makeRoom({{0, 0}, {34 * f, 0}, {34 * f, 14 * f}, {12 * f, 14 * f}, {12 * f, 10 * f}, {0, 10 * f}}, "Upstairs"));
        QCOMPARE(splitRoomsAlong(p, {24 * f, 0}, {24 * f, 14 * f}), 1);
        QCOMPARE(p.rooms().size(), size_t(2));
        QCOMPARE(p.rooms()[0].name, QString("Upstairs"));
        QVERIFY(std::abs(p.rooms()[0].area() - (24 * 14 - 12 * 4) * f * f) < 1);
        QVERIFY(std::abs(p.rooms()[1].area() - 10 * 14 * f * f) < 1);
        // From a wall to the notch corner, within half a wall's thickness.
        QCOMPARE(splitRoomsAlong(p, {12 * f, 30}, {12 * f, 10 * f}, 60), 1);
        QCOMPARE(p.rooms().size(), size_t(3));
        double total = 0;
        for (const Room &r : p.rooms())
            total += r.area();
        QVERIFY(std::abs(total - (34 * 14 - 12 * 4) * f * f) < 1);
        // A wall that stops short, or runs along an edge, splits nothing.
        QCOMPARE(splitRoomsAlong(p, {5 * f, 0}, {5 * f, 5 * f}), 0);
        QCOMPARE(splitRoomsAlong(p, {0, 0}, {6 * f, 0}), 0);
        QCOMPARE(p.rooms().size(), size_t(3));
    }

    void notesAndDimensions()
    {
        Project p;
        const double f = units::feet(1);
        p.addAnnotation(p.makeNote({5 * f, 5 * f}, "New 200 A panel\nverify location"));
        p.addAnnotation(p.makeDimension({0, 0}, {12 * f, 0}, -2 * f));
        QCOMPARE(p.annotations().size(), size_t(2));
        QCOMPARE(p.annotations()[0].layer, p.noteLayer());
        QCOMPARE(p.annotations()[1].layer, p.dimensionLayer());
        QCOMPARE(dimensionText(p.annotations()[1], units::System::Imperial), QString("12' 0\""));

        // Offset is to the left of start-to-end: negative puts it below a left-to-right line.
        const auto [s, e] = dimensionLine(p.annotations()[1]);
        QVERIFY(std::abs(s.y + 2 * f) < 0.01 && std::abs(e.x - 12 * f) < 0.01);

        // Hits: the note's text and the dimension's line, but not empty space.
        QCOMPARE(hitTest(p, {5 * f, 5 * f}, 10).kind, HitKind::Annotation);
        QCOMPARE(hitTest(p, {6 * f, -2 * f}, 10).id, p.annotations()[1].id);
        QCOMPARE(hitTest(p, {6 * f, 2 * f}, 10).kind, HitKind::None);

        // Save and load keep them.
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QCOMPARE(q.annotations().size(), size_t(2));
        QCOMPARE(q.annotations()[0].text, p.annotations()[0].text);
        QCOMPARE(q.annotations()[1].kind, AnnotationKind::Dimension);
        QCOMPARE(q.annotations()[1].offset, -2 * f);

        // They move with the selection, and mirroring keeps the dimension on the same side.
        const Selection sel = gather(p, {p.annotations()[1].id});
        transformInPlace(p, sel, mirrorLeftRight(6 * f), true);
        const auto [s2, e2] = dimensionLine(p.annotations()[1]);
        QVERIFY(std::abs(s2.y + 2 * f) < 0.01 && std::abs(e2.y + 2 * f) < 0.01);

        // Removing a floor removes its notes.
        const Id up = p.addLevelAbove();
        p.setActiveLevel(up);
        p.addAnnotation(p.makeNote({0, 0}, "Attic access"));
        QVERIFY(p.removeLevel(up));
        QCOMPARE(p.annotations().size(), size_t(2));
    }

    void electricalDevices()
    {
        Project p;
        const double f = units::feet(1);
        p.addWall(p.makeWall({0, 0}, {12 * f, 0}, WallKind::Interior));
        // A base cabinet and an outlet on the same wall: the outlet is not pushed along the run.
        Fixture cab = p.makeFixture(FixtureKind::BaseCabinet, {}, {0, 1});
        QVERIFY(placeAgainstWall(p, cab, {6 * f, 1 * f}, 2 * f));
        p.addFixture(cab);
        Fixture outlet = p.makeFixture(FixtureKind::Outlet, {}, {0, 1});
        QVERIFY(placeAgainstWall(p, outlet, {6 * f, 1 * f}, 2 * f));
        QVERIFY(std::abs(outlet.position.x - 6 * f) < 1);
        QCOMPARE(outlet.layer, p.electricalLayer());
        p.addFixture(outlet);
        Fixture fan = p.makeFixture(FixtureKind::CeilingFan, {6 * f, 6 * f}, {0, 1});
        QVERIFY(!placeAgainstWall(p, fan, {6 * f, 6 * f}, 2 * f));  // ceiling items stay where clicked
        p.addFixture(fan);
        p.addFixture(p.makeFixture(FixtureKind::Switch, {1 * f, 0.5 * f}, {0, 1}));

        // Not built in 3D, but listed with their boxes.
        Project noElectrical = p;
        for (const Fixture &x : p.fixtures())
            if (isElectrical(x.kind))
                noElectrical.removeFixture(x.id);
        QCOMPARE(buildMesh(p).triangles.size(), buildMesh(noElectrical).triangles.size());
        bool fanBox = false, wallBoxes = false;
        for (const MaterialLine &l : materialsList(p)) {
            fanBox = fanBox || (l.item == "Fan-rated ceiling box" && l.quantity == 1);
            wallBoxes = wallBoxes || (l.item == "Single-gang wall box" && l.quantity == 2);
        }
        QVERIFY(fanBox);
        QVERIFY(wallBoxes);

        // Hiding the Electrical layer hides them from picking but not the cabinets.
        p.setLayerVisible(p.electricalLayer(), false);
        QCOMPARE(hitTest(p, {6 * f, 6 * f}, 10).kind, HitKind::None);
    }

    void decksAndPorches()
    {
        Project p;
        const double f = units::feet(1);
        const Wall house = p.makeWall({0, 0}, {20 * f, 0});
        p.addWall(house);
        p.foundation.kind = FoundationKind::Basement;  // the floor well up, room to frame under the deck
        const double face = -house.thickness / 2;
        // A 12' x 12' deck off the house wall.
        p.addDeck(p.makeDeck({{4 * f, face}, {4 * f, face - 12 * f}, {16 * f, face - 12 * f}, {16 * f, face}}));
        const Deck &d = p.decks().front();
        QCOMPARE(d.layer, p.deckLayer());
        QCOMPARE(d.name, QString("Deck"));
        QVERIFY(!d.railing);  // 24" up: no railing needed
        p.decks().front();
        { Deck r = d; r.railing = true; p.replaceDeck(r); }
        int against = 0;
        for (size_t i = 0; i < 4; ++i)
            against += deckEdgeAgainstHouse(p, d, i);
        QCOMPARE(against, 1);
        const Vec2 boards = deckBoardDirection(p, d);
        QVERIFY(std::abs(boards.y) < 1e-9);  // boards run along the house

        const DeckFraming fr = deckFraming(p, d);
        QCOMPARE(fr.joists, 10);  // 12' at 16" on centre, plus the last
        QVERIFY(std::abs(fr.ledger - 12 * f) < 1);
        QVERIFY(std::abs(fr.railing - 36 * f) < 1);
        QCOMPARE(fr.beamRows, 1);
        QCOMPARE(fr.posts, 3);

        bool hasBoards = false, hasHangers = false;
        for (const MaterialLine &l : materialsList(p)) {
            hasBoards = hasBoards || (l.item.contains("deck boards") && l.quantity > 0);
            hasHangers = hasHangers || (l.item == "2x8 joist hangers" && l.quantity == 10);
        }
        QVERIFY(hasBoards);
        QVERIFY(hasHangers);

        const Mesh mesh = buildMesh(p);
        QVERIFY(std::any_of(mesh.triangles.begin(), mesh.triangles.end(), [](const Triangle &t) { return t.surface == Surface::Railing; }));

        // Dragging a deck corner stretches it.
        Project q = p;
        moveCorner(q, {16 * f, face - 12 * f}, {18 * f, face - 12 * f});
        QVERIFY(q.decks().front().area() > d.area());

        // Save and load.
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QCOMPARE(loaded.decks().size(), size_t(1));
        QCOMPARE(loaded.decks().front().boundary.size(), size_t(4));
        QCOMPARE(loaded.decks().front().height, d.height);
    }

    void exteriorFinishes()
    {
        Project p;
        const double f = units::feet(1);
        // A 20' x 16' box with a window on the south wall.
        const Vec2 c[4] = {{0, 0}, {20 * f, 0}, {20 * f, 16 * f}, {0, 16 * f}};
        Id south = 0;
        for (int i = 0; i < 4; ++i) {
            const Wall w = p.makeWall(c[i], c[(i + 1) % 4]);
            if (i == 0)
                south = w.id;
            p.addWall(w);
        }
        p.addOpening(p.makeOpening(south, OpeningKind::Window, 10 * f));
        p.roof.enabled = true;

        // Siding goes on the outside faces only.
        const Mesh m = buildMesh(p);
        int siding = 0;
        for (const Triangle &t : m.triangles)
            if (t.surface == Surface::Siding) {
                ++siding;
                const Vec2 mid{(t.p[0].x + t.p[1].x + t.p[2].x) / 3, (t.p[0].y + t.p[1].y + t.p[2].y) / 3};
                QVERIFY(!containsPoint(Polygon(c, c + 4), mid));  // outside faces and wall ends, never inside
            }
        QVERIFY(siding > 0);

        const ExteriorTakeoff t = exteriorTakeoff(p);
        QCOMPARE(t.outsideCorners, 4);
        QVERIFY(t.eaveLength > 2 * (20 + 16) * f);
        QVERIFY(t.wallArea > 0 && t.openingPerimeter > 0);

        auto has = [&](const QString &needle) {
            for (const MaterialLine &l : materialsList(p))
                if (l.item.contains(needle) && l.quantity > 0)
                    return true;
            return false;
        };
        QVERIFY(has("Fiber cement lap siding"));
        QVERIFY(has("Architectural shingles"));
        QVERIFY(has("fascia"));
        p.exterior.siding = SidingKind::Brick;
        p.exterior.roofing = RoofingKind::StandingSeamMetal;
        QVERIFY(has("Modular brick"));
        QVERIFY(has("Standing seam"));
        QVERIFY(!has("Architectural shingles"));

        // Saved and loaded with the colours.
        p.exterior.sidingColor = 0x2f3e55;
        p.exterior.trimColor = 0;
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QCOMPARE(q.exterior.siding, SidingKind::Brick);
        QCOMPARE(q.exterior.roofing, RoofingKind::StandingSeamMetal);
        QCOMPARE(q.exterior.sidingColor, 0x2f3e55u);
        QCOMPARE(q.exterior.trimColor, 0u);
    }

    void interiorFinishes()
    {
        Project p;
        const double f = units::feet(1);
        Room kitchen = p.makeRoom({{0, 0}, {12 * f, 0}, {12 * f, 10 * f}, {0, 10 * f}}, "Kitchen");
        kitchen.floor = FloorFinish::Tile;
        kitchen.wallColor = 0xc9d1bd;
        p.addRoom(kitchen);
        p.addRoom(p.makeRoom({{12 * f, 0}, {24 * f, 0}, {24 * f, 10 * f}, {12 * f, 10 * f}}, "Bedroom"));
        p.addWall(p.makeWall({12 * f, 0}, {12 * f, 10 * f}, WallKind::Interior));

        QCOMPARE(usualFloorFor("Primary bath"), std::optional<FloorFinish>(FloorFinish::Tile));
        QCOMPARE(usualFloorFor("Bedroom 2"), std::optional<FloorFinish>(FloorFinish::Carpet));
        QVERIFY(!usualFloorFor("Room 3"));

        // The wall between them is painted each room's colour on its own side.
        const Mesh m = buildMesh(p);
        bool sage = false, white = false;
        for (const Triangle &t : m.triangles) {
            if (t.surface != Surface::Wall)
                continue;
            sage = sage || (t.color == 0xc9d1bd && t.normal.x < -0.9);  // faces the kitchen, to the west
            white = white || (t.color == 0xefebe3 && t.normal.x > 0.9);
        }
        QVERIFY(sage);
        QVERIFY(white);

        bool thinset = false, sagePaint = false, tileLine = false;
        for (const MaterialLine &l : materialsList(p)) {
            thinset = thinset || l.item.startsWith("Thinset");
            sagePaint = sagePaint || l.item == "Wall paint, Soft sage";
            tileLine = tileLine || l.item == "Tile, Kitchen";
        }
        QVERIFY(thinset);
        QVERIFY(sagePaint);
        QVERIFY(tileLine);

        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QCOMPARE(q.rooms().front().floor, FloorFinish::Tile);
        QCOMPARE(q.rooms().front().wallColor, 0xc9d1bdu);
    }

    void rejectsForeignFiles()
    {
        Project p;
        QString error;
        QVERIFY(!fromJson(QJsonObject{{"format", "something-else"}}, p, &error));
        QVERIFY(!error.isEmpty());
    }

    void roomCeilings()
    {
        Project p;
        p.roof.enabled = false;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {16 * f, 0}, {16 * f, 12 * f}, {0, 12 * f}});
        p.addRoom(p.makeRoom({{0, 0}, {16 * f, 0}, {16 * f, 12 * f}, {0, 12 * f}}, QStringLiteral("Great room")));
        Room r = p.rooms().front();
        const double floorArea = r.area();

        CeilingShape flat = roomCeiling(p, r);
        QVERIFY(std::abs(flat.area - floorArea) < 1);
        QCOMPARE(flat.low, flat.high);
        QVERIFY(ceilingNote(p, r).isEmpty());

        r.ceiling = CeilingKind::Tray;
        r.trayDepth = units::inches(12);
        r.trayInset = units::inches(18);
        CeilingShape tray = roomCeiling(p, r);
        QCOMPARE(tray.trayOutline.size(), size_t(4));
        QVERIFY(std::abs(tray.high - tray.low - units::inches(12)) < 1);
        // The step adds its own drywall: the inner ring's perimeter times the depth.
        const double inner = 2 * (13 * f + 9 * f);
        QVERIFY(std::abs(tray.area - floorArea - inner * units::inches(12)) < f * f);

        r.ceiling = CeilingKind::Vaulted;
        r.vaultPitch = 4;
        CeilingShape vault = roomCeiling(p, r);
        // 12' wide, 6' to the ridge at 4/12: 2' higher in the middle.
        QVERIFY(std::abs(vault.high - vault.low - 2 * f) < 1);
        QVERIFY(vault.area > floorArea * 1.05 && vault.area < floorArea * 1.06);
        QVERIFY(std::abs(distance(vault.ridgeA, vault.ridgeB) - 16 * f) < 1);
        QVERIFY(ceilingNote(p, r).startsWith(QStringLiteral("Vaulted ceiling")));

        // Saved and opened again.
        p.replaceRoom(r);
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QCOMPARE(back.rooms().front().ceiling, CeilingKind::Vaulted);
        QCOMPARE(back.rooms().front().vaultPitch, 4.0);

        // Ceilings show in 3D with the roof on, not without.
        auto count = [](const Mesh &m) {
            return std::count_if(m.triangles.begin(), m.triangles.end(), [](const Triangle &t) { return t.surface == Surface::Ceiling; });
        };
        QVERIFY(count(buildMesh(p)) > 0);
        MeshOptions noRoof;
        noRoof.roof = false;
        QCOMPARE(count(buildMesh(p, 0, noRoof)), 0);
    }

    void wallSideFinishes()
    {
        Project p;
        p.roof.enabled = false;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {16 * f, 0}, {16 * f, 12 * f}, {0, 12 * f}});
        p.addRoom(p.makeRoom({{0, 0}, {16 * f, 0}, {16 * f, 12 * f}, {0, 12 * f}}, QStringLiteral("Den")));
        // The wall along y = 0: find which side faces the room.
        Wall w;
        for (const Wall &x : p.walls())
            if (std::abs(x.start.y) < 1 && std::abs(x.end.y) < 1)
                w = x;
        QVERIFY(w.id);
        const int inside = wallSideFacing(w, {0, 1});
        w.sides[inside].color = 0x2f4f6f;  // accent
        p.replaceWall(w);
        unsigned accent = 0;
        for (const Triangle &t : buildMesh(p).triangles)
            if (t.surface == Surface::Wall && t.normal.y > 0.9 && t.p[0].y < 200)
                accent = t.color;
        QCOMPARE(accent, 0x2f4f6fu);

        // Beadboard wainscot to 36": panels and a cap rail, and the materials count them.
        w.sides[inside].finish = WallFinish::Beadboard;
        w.sides[inside].finishHeight = units::inches(36);
        p.replaceWall(w);
        int panels = 0;
        for (const Triangle &t : buildMesh(p).triangles)
            panels += t.finish == 100 + int(WallFinish::Beadboard);
        QVERIFY(panels > 0);
        bool bead = false, cap = false, accentPaint = false;
        for (const MaterialLine &l : materialsList(p)) {
            bead |= l.item.startsWith(QStringLiteral("Beadboard panel")) && l.quantity == 2;  // 16' x 3' = 48 sq ft
            cap |= l.item == QStringLiteral("Wainscot cap rail") && l.quantity >= 16 && l.quantity < 19;
            accentPaint |= l.item.startsWith(QStringLiteral("Wall paint")) && l.item.contains(QStringLiteral("2f4f6f"));
        }
        QVERIFY(bead);
        QVERIFY(cap);
        QVERIFY(accentPaint);
        QCOMPARE(wallSideNote(w.sides[inside], units::System::Imperial).left(17), QStringLiteral("Beadboard to 3' 0"));

        Project back;
        QVERIFY(fromJson(toJson(p), back));
        const Wall *bw = back.wall(w.id);
        QCOMPARE(bw->sides[inside].finish, WallFinish::Beadboard);
        QCOMPARE(bw->sides[inside].color, 0x2f4f6fu);
        QCOMPARE(bw->sides[inside].finishHeight, units::inches(36));
        QVERIFY(bw->sides[1 - inside].isDefault());
    }

    void offsetGableRoofsJoin()
    {
        // A main block with a lower, narrower block beside it, set back 5',
        // and a wing off that: the main roof's rake hangs over the lower roof.
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {27.5 * f, 0}, {27.5 * f, 5 * f}, {47.5 * f, 5 * f}, {47.5 * f, 43 * f}, {35 * f, 43 * f},
                    {35 * f, 23.5 * f}, {0, 23.5 * f}});
        p.addWall(p.makeWall({27.5 * f, 5 * f}, {27.5 * f, 23.5 * f}, WallKind::Interior));
        p.roof.enabled = true;
        p.roof.style = RoofStyle::Gable;
        p.roof.pitch = 5;
        const RoofModel r = buildRoof(p);
        QVERIFY(r.valid());
        // No gable on the lower block's eave wall under the main roof's rake.
        for (const auto &g : r.gableWalls) {
            const Wall *w = p.wall(g.wall);
            QVERIFY(!(std::abs(w->start.y - 5 * f) < 1 && std::abs(w->end.y - 5 * f) < 1));
        }
        // The lower roof runs on under the main roof's overhang back to the
        // wall face, and the step is walled in there, not out at the overhang.
        const double face = 27.5 * f + p.defaults.exteriorWallThickness / 2;  // flush with the exterior wall below
        bool stepAtWall = false, roofToWall = false;
        for (const auto &t : r.gableEnds)
            stepAtWall |= std::abs(t[0].x - face) < 5 && std::abs(t[1].x - face) < 5 && t[0].y > 5 * f && t[2].z > t[0].z + 100;
        for (const RoofFace &rf : r.faces)
            for (const Vec3 &v : rf.outline)
                roofToWall |= std::abs(v.x - face) < 5 && v.y > 6 * f && v.y < 23 * f;
        QVERIFY(stepAtWall);
        QVERIFY(roofToWall);

        // Each rake-to-eave detail adds its own trim.
        size_t last = 0;
        for (EaveReturn er : {EaveReturn::Flush, EaveReturn::BirdBox, EaveReturn::Hip}) {
            p.roof.eaveReturn = er;
            Mesh m;
            addRoofToMesh(buildRoof(p), m);
            QVERIFY(m.triangles.size() != last);
            last = m.triangles.size();
            size_t roofTris = 0;
            for (const Triangle &t : m.triangles)
                roofTris += t.surface == Surface::Roof;
            QVERIFY(roofTris > 0);
        }
        p.roof.eaveReturn = EaveReturn::BirdBox;
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QVERIFY(back.roof.eaveReturn == EaveReturn::BirdBox);
    }

    // A gable's siding and its painted back used to share a plane, and with no
    // face culling they fought for the depth buffer: the wall colour flashed
    // white through the siding as the camera turned. The siding faces out and
    // the back sits behind it.
    void gableEndsFaceOutWithBackBehind()
    {
        const double f = units::feet(1);
        for (RoofStyle style : {RoofStyle::Gable, RoofStyle::DutchHip, RoofStyle::Gambrel}) {
            Project p;
            addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}});
            p.roof.enabled = true;
            p.roof.style = style;
            const RoofModel r = buildRoof(p);
            QVERIFY(!r.gableEnds.empty());
            for (const auto &t : r.gableEnds) {
                const Vec3 n = cross(t[1] - t[0], t[2] - t[0]);
                const Vec3 c = (t[0] + t[1] + t[2]) * (1.0 / 3);
                QVERIFY2(n.x * (c.x - 20 * f) + n.y * (c.y - 15 * f) > 0, qPrintable(roofStyleName(style)));
            }
            Mesh m;
            addRoofToMesh(r, m);
            size_t sided = 0;
            for (size_t i = 0; i + 1 < m.triangles.size(); ++i) {
                const Triangle &a = m.triangles[i], &b = m.triangles[i + 1];
                if (a.surface != Surface::Siding || b.surface != Surface::Wall)
                    continue;
                ++sided;
                const Vec3 n = normalize(a.normal);
                for (const Vec3 &v : b.p) {
                    const Vec3 d = v - a.p[0];
                    const double behind = -(d.x * n.x + d.y * n.y + d.z * n.z);
                    QVERIFY2(behind > 5.0 && behind < 30.0, qPrintable(QString::number(behind)));
                }
            }
            QCOMPARE(sided, r.gableEnds.size());
        }
    }

    void gableDirectionAndStraightWalls()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}});
        p.roof.enabled = true;
        p.roof.style = RoofStyle::Gable;
        auto gableWallsAlong = [&](bool alongY) {  // gables on the short (x = 0, 40') walls when alongY
            int n = 0;
            for (const auto &g : buildRoof(p).gableWalls) {
                const Wall *w = p.wall(g.wall);
                n += (std::abs(w->start.x - w->end.x) < 1) == alongY;
            }
            return n;
        };
        QCOMPARE(gableWallsAlong(true), 2);   // ridge along the 40' length
        p.roof.turnRidge = true;
        QCOMPARE(gableWallsAlong(false), 2);  // turned: gables on the long walls
        QCOMPARE(gableWallsAlong(true), 0);

        // A hip roof with one wall marked as a gable end: that wall gets a gable, the rest stay hipped.
        p.roof.turnRidge = false;
        p.roof.style = RoofStyle::Hip;
        QCOMPARE(int(buildRoof(p).gableWalls.size()), 0);
        Wall west;
        for (const Wall &w : p.walls())
            if (std::abs(w.start.x) < 1 && std::abs(w.end.x) < 1)
                west = w;
        west.roofRole = RoofRole::Gable;
        p.replaceWall(west);
        const RoofModel hip = buildRoof(p);
        QCOMPARE(int(hip.gableWalls.size()), 1);
        QCOMPARE(hip.gableWalls.front().wall, west.id);
        // On a gable roof, marking a long wall turns the ridge toward it.
        p.roof.style = RoofStyle::Gable;
        west.roofRole = RoofRole::Auto;
        p.replaceWall(west);
        for (Wall w : std::vector<Wall>(p.walls().begin(), p.walls().end()))
            if (std::abs(w.start.y) < 1 && std::abs(w.end.y) < 1) {
                w.roofRole = RoofRole::Gable;
                p.replaceWall(w);
            }
        QCOMPARE(gableWallsAlong(false), 2);
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        int marked = 0;
        for (const Wall &w : back.walls())
            marked += w.roofRole == RoofRole::Gable;
        QCOMPARE(marked, 1);

        // Drawing a wall straight up into another: it stays plumb and stops on the wall's line.
        SnapSettings s;
        s.tolerance = units::inches(12);
        s.midpoints = false;  // the wall's middle is right there too; this is about the line
        const Vec2 anchor{20 * f, 10 * f};
        const SnapResult r = snapPoint(p, {20 * f + units::inches(5), 30 * f - units::inches(4)}, s, &anchor);
        QCOMPARE(r.kind, SnapKind::OnWall);
        QVERIFY(std::abs(r.point.x - 20 * f) < 0.01);
        QVERIFY(std::abs(r.point.y - 30 * f) < 0.01);
        // An endpoint straight in line still wins.
        const Vec2 cornerAnchor{40 * f, 10 * f};
        const SnapResult c = snapPoint(p, {40 * f + units::inches(3), 30 * f - units::inches(3)}, s, &cornerAnchor);
        QCOMPARE(c.kind, SnapKind::Endpoint);
    }

    void storyPoleMarks()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}});
        p.foundation.kind = FoundationKind::Crawlspace;
        p.roof.enabled = true;
        p.roof.style = RoofStyle::Gable;
        const Wall &w = p.walls().front();
        Opening win = p.makeOpening(w.id, OpeningKind::Window, w.length() / 2);
        p.addOpening(win);
        auto has = [](const std::vector<StoryMark> &m, StoryMarkKind k) {
            return std::any_of(m.begin(), m.end(), [k](const StoryMark &x) { return x.kind == k; });
        };
        const auto marks = storyPole(p);
        QVERIFY(std::is_sorted(marks.begin(), marks.end(), [](const StoryMark &a, const StoryMark &b) { return a.z < b.z; }));
        for (StoryMarkKind k : {StoryMarkKind::Footing, StoryMarkKind::Grade, StoryMarkKind::Foundation, StoryMarkKind::Subfloor,
                                StoryMarkKind::Floor, StoryMarkKind::Head, StoryMarkKind::Plate, StoryMarkKind::Ridge})
            QVERIFY(has(marks, k));
        QCOMPARE(marks.front().kind, StoryMarkKind::Footing);
        QCOMPARE(marks.back().kind, StoryMarkKind::Ridge);
        // Each kind can be turned off, and the whole pole too.
        StoryPoleSettings s;
        s.heads = false;
        s.footing = false;
        const auto fewer = storyPole(p, s);
        QVERIFY(!has(fewer, StoryMarkKind::Head) && !has(fewer, StoryMarkKind::Footing));
        s.show = false;
        QVERIFY(storyPole(p, s).empty());
        p.storyPole.ridge = false;
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QVERIFY(!back.storyPole.ridge && back.storyPole.show);
    }

    void wallCornersAndDeckEdits()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {20 * f, 0}, {20 * f, 10 * f}, {0, 10 * f}});
        const double h = p.walls().front().thickness / 2;
        const auto corners = wallFaceCorners(p, p.activeLevel());
        auto has = [&](Vec2 c) { return std::any_of(corners.begin(), corners.end(), [&](Vec2 o) { return distance(o, c) < 1.0; }); };
        QVERIFY(has({-h, -h}));                  // outside corner
        QVERIFY(has({h, h}));                    // inside corner
        QVERIFY(has({20 * f + h, 10 * f + h}));
        QVERIFY(!has({h, -h}));                  // along a face, not a corner
        QCOMPARE(corners.size(), size_t(8));

        // Decks: slide a side out 2', then type a new size.
        Deck d = p.makeDeck({{0, -14 * f}, {12 * f, -14 * f}, {12 * f, -2 * f}, {0, -2 * f}});
        p.addDeck(d);
        pushDeckEdge(p, d.id, 0, 2 * f);  // the south side, outward
        QVERIFY(std::abs(p.deck(d.id)->boundary[0].y - -16 * f) < 1.0);
        QVERIFY(std::abs(p.deck(d.id)->area() - 12 * f * 14 * f) < 10.0);
        QVERIFY(resizeDeckRect(p, d.id, 16 * f, 10 * f));
        QVERIFY(std::abs(p.deck(d.id)->area() - 16 * f * 10 * f) < 10.0);
        QVERIFY(!p.deck(d.id)->railing);  // low decks start without a railing
    }

    void closingWallsSquare()
    {
        const double f = units::feet(1);
        // A 30' x 20' box whose third wall came up 6" short: the last wall is stretched, not angled.
        const auto corner = squaredClosingCorner({30 * f, 20 * f}, {0.5 * f, 20 * f}, {0, 0});
        QVERIFY(corner);
        QVERIFY(distance(*corner, Vec2{0, 20 * f}) < 0.01);
        QVERIFY(!squaredClosingCorner({30 * f, 20 * f}, {0, 20 * f}, {0, 0}));       // already square
        QVERIFY(!squaredClosingCorner({30 * f, 20 * f}, {10 * f, 20 * f}, {0, 0}));  // an angled wall on purpose
    }

    void enclosedRooms()
    {
        const double f = units::feet(1);
        Project p;
        const Vec2 c[] = {{0, 0}, {30 * f, 0}, {30 * f, 20 * f}, {0, 20 * f}};
        for (int i = 0; i < 4; ++i)
            p.addWall(p.makeWall(c[i], c[(i + 1) % 4]));
        p.addWall(p.makeWall({12 * f, 0}, {12 * f, 20 * f}, WallKind::Interior));  // splits the box in two
        const auto left = enclosedArea(p, p.activeLevel(), {5 * f, 10 * f});
        QVERIFY(left);
        QVERIFY(std::abs(std::abs(area(*left)) - 12 * f * 20 * f) < f * f);
        const auto right = enclosedArea(p, p.activeLevel(), {20 * f, 10 * f});
        QVERIFY(right);
        QVERIFY(std::abs(std::abs(area(*right)) - 18 * f * 20 * f) < f * f);
        QVERIFY(!enclosedArea(p, p.activeLevel(), {40 * f, 10 * f}));  // outside the walls

        // An open run of walls encloses nothing.
        Project open;
        open.addWall(open.makeWall({0, 0}, {30 * f, 0}));
        open.addWall(open.makeWall({30 * f, 0}, {30 * f, 20 * f}));
        QVERIFY(!enclosedArea(open, open.activeLevel(), {10 * f, 5 * f}));
    }

    void wallSpanEdit()
    {
        const double f = units::feet(1);
        Project p;
        const Vec2 c[] = {{0, 0}, {30 * f, 0}, {30 * f, 20 * f}, {0, 20 * f}};
        std::vector<Id> ids;
        for (int i = 0; i < 4; ++i) {
            const Wall w = p.makeWall(c[i], c[(i + 1) % 4]);
            ids.push_back(w.id);
            p.addWall(w);
        }
        const Wall inner = p.makeWall({12 * f, 0}, {12 * f, 20 * f}, WallKind::Interior);
        p.addWall(inner);
        // The left wall reaches the inside wall, 12' centre to centre, along both the top and bottom walls.
        const Id left = ids[3];
        auto spans = wallSpans(p, left);
        QCOMPARE(int(spans.size()), 2);
        QCOMPARE(spans[0].other, inner.id);
        QVERIFY(std::abs(spans[0].centre - 12 * f) < 1);
        QVERIFY(!spans[0].exterior);
        // ...and, being an outside wall, the whole building to the right wall.
        QCOMPARE(spans[1].other, ids[1]);
        QVERIFY(spans[1].exterior && std::abs(spans[1].centre - 30 * f) < 1);
        // The inside wall reaches both outside walls, and has no building size.
        QCOMPARE(int(wallSpans(p, inner.id).size()), 2);
        // The bottom wall spans the 20' depth to the top wall, outside to outside.
        spans = wallSpans(p, ids[0]);
        QCOMPARE(int(spans.size()), 1);
        QVERIFY(spans[0].exterior);
        const Wall &bottom = *p.wall(ids[0]);
        QVERIFY(std::abs(spans[0].overall - (20 * f + bottom.thickness)) < 1);
        // Typing a bigger size moves the bottom wall out; the side walls stretch.
        growWallSpan(p, ids[0], spans[0], 2 * f);
        QVERIFY(std::abs(p.wall(ids[0])->start.y + 2 * f) < 1);
        QVERIFY(std::abs(p.wall(ids[1])->length() - 22 * f) < 1);
        QVERIFY(std::abs(wallSpans(p, ids[0])[0].centre - 22 * f) < 1);
    }

    void wallCentrePoints()
    {
        const double f = units::feet(1);
        Project p;
        const Vec2 c[] = {{0, 0}, {30 * f, 0}, {30 * f, 20 * f}, {0, 20 * f}};
        std::vector<Id> ids;
        for (int i = 0; i < 4; ++i) {
            const Wall w = p.makeWall(c[i], c[(i + 1) % 4]);
            ids.push_back(w.id);
            p.addWall(w);
        }
        p.addWall(p.makeWall({12 * f, 0}, {12 * f, 20 * f}, WallKind::Interior));
        const Wall &bottom = *p.wall(ids[0]);
        const auto centres = wallCentres(p, bottom);
        // The wall's middle, and the middle of each room's stretch of it.
        auto has = [&](double x) {
            return std::any_of(centres.begin(), centres.end(), [&](double c) { return std::abs(c - x) < 1.0; });
        };
        const double tIn = p.walls().back().thickness, tOut = bottom.thickness;
        QVERIFY(has(15 * f));
        QVERIFY(has((tOut / 2 + 12 * f - tIn / 2) / 2));           // the left room, face to face
        QVERIFY(has((12 * f + tIn / 2 + 30 * f - tOut / 2) / 2));  // the right room
        // A window put off to one side slides to the middle of its room.
        const Opening win = p.makeOpening(ids[0], OpeningKind::Window, 25 * f);
        p.addOpening(win);
        QVERIFY(centreBetweenWalls(p, win.id));
        const Wall *inner = &p.walls().back();
        const double expect = (12 * f + inner->thickness / 2 + 30 * f - p.wall(ids[1])->thickness / 2) / 2;
        QVERIFY(std::abs(p.opening(win.id)->offset - expect) < 1.0);
        // A cabinet against the wall does the same.
        Fixture cab = p.makeFixture(FixtureKind::BaseCabinet, {3 * f, 1 * f}, {0, 1});
        cab.position = Vec2{3 * f, bottom.thickness / 2 + cab.depth / 2};
        p.addFixture(cab);
        QVERIFY(wallBehind(p, *p.fixture(cab.id)));
        QVERIFY(centreBetweenWalls(p, cab.id));
        const double leftMid = (p.wall(ids[3])->thickness / 2 + 12 * f - inner->thickness / 2) / 2;
        QVERIFY(std::abs(p.fixture(cab.id)->position.x - leftMid) < 1.0);
    }

    void revisionClouds()
    {
        Project p = buildTemplate(starterTemplates().front().kind);
        QCOMPARE(currentRevision(p), QStringLiteral("1"));
        p.info.revisions.push_back({QStringLiteral("A"), QStringLiteral("2026-12-13"), QStringLiteral("Moved the island")});
        const Annotation a = makeRevisionCloud(p, {0, 0}, {units::feet(10), units::feet(6)});
        QCOMPARE(a.kind, AnnotationKind::Revision);
        QCOMPARE(a.text, QStringLiteral("A"));
        p.addAnnotation(a);
        double r = 0;
        const auto sc = revisionScallops(a, &r);
        QVERIFY(sc.size() >= 8 && r > 0);
        QVERIFY(annotationHit(a, revisionDelta(a), 1));
        QVERIFY(annotationHit(a, Vec2{units::feet(5), -r}, 1));       // on the bottom edge's scallops
        QVERIFY(!annotationHit(a, Vec2{units::feet(5), units::feet(3)}, 1));  // the middle stays free for what's inside
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QCOMPARE(q.annotation(a.id)->kind, AnnotationKind::Revision);
        QVERIFY(scheduleHtml(p, QStringLiteral("revisions")).contains(QStringLiteral("Moved the island")));
    }

    void windowAndDoorOrder()
    {
        Project p = buildTemplate(starterTemplates().front().kind);
        p.info.windowSupplier = QStringLiteral("Acme Windows");
        // One window to another supplier splits its schedule line.
        Opening w;
        for (const Opening &o : p.openings())
            if (o.kind == OpeningKind::Window) {
                w = o;
                break;
            }
        w.supplier = QStringLiteral("Other Glass");
        w.model = QStringLiteral("Series 5");
        p.replaceOpening(w);
        const auto lines = openingOrder(p);
        int windows = 0, doors = 0, hinged = 0;
        bool other = false, unassignedDoors = false;
        for (const OrderLine &l : lines) {
            (l.kind == OpeningKind::Window ? windows : doors) += l.count;
            other |= l.supplier == QStringLiteral("Other Glass") && l.model == QStringLiteral("Series 5") && l.count == 1;
            unassignedDoors |= l.kind == OpeningKind::Door && l.supplier == QStringLiteral("Unassigned");
            if (!l.handing.isEmpty())
                hinged += l.count;
            QVERIFY(l.roWidth >= l.width && l.roHeight >= l.height);
        }
        int drawnWindows = 0, drawnDoors = 0;
        for (const Opening &o : p.openings())
            (o.kind == OpeningKind::Window ? drawnWindows : drawnDoors)++;
        QCOMPARE(windows, drawnWindows);
        QCOMPARE(doors, drawnDoors);
        QVERIFY(other && unassignedDoors && hinged > 3);
        // A hinged door flipped to the other side changes hand.
        for (const Opening &o : p.openings())
            if (o.kind == OpeningKind::Door && o.doorStyle == DoorStyle::Hinged) {
                Opening f = o;
                f.swingFlipped = !f.swingFlipped;
                QVERIFY(doorHanding(p, o) != doorHanding(p, f));
                break;
            }
        // A prehung 32" x 80" interior door: 34" x 82 1/2".
        Opening d;
        d.kind = OpeningKind::Door;
        d.width = units::inches(32);
        d.height = units::inches(80);
        const auto ro = roughOpening(d, false);
        QVERIFY(std::abs(ro.first - units::inches(34)) < 0.1 && std::abs(ro.second - units::inches(82.5)) < 0.1);
        QVERIFY(openingOrderCsv(p).contains(QStringLiteral("Other Glass")));
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QCOMPARE(q.opening(w.id)->supplier, QStringLiteral("Other Glass"));
        QCOMPARE(q.info.windowSupplier, QStringLiteral("Acme Windows"));
    }

    void houseWizard()
    {
        for (int stories : {1, 2})
            for (int cars : {0, 2, 3})
                for (bool left : {false, true}) {
                    HouseBrief b;
                    b.stories = stories;
                    b.garageCars = cars;
                    b.garageLeft = left;
                    b.bedrooms = 4;
                    b.halfBaths = 1;
                    b.office = true;
                    b.mudroom = cars > 0;
                    b.pantry = true;
                    QStringList notes;
                    const Project p = buildHouse(b, &notes);
                    QCOMPARE(int(p.levels().size()), stories);
                    int beds = 0;
                    for (const Room &r : p.rooms())
                        beds += roomTypeOf(r) == RoomType::Bedroom;
                    QCOMPARE(beds, 4);
                    QCOMPARE(int(p.stairs().size()), stories == 2 ? 1 : 0);
                    // Rooms don't overlap, and every walled room has a way in.
                    for (const Room &r : p.rooms()) {
                        const Vec2 c = labelPoint(r.boundary);
                        for (const Room &o : p.rooms())
                            if (o.id != r.id && o.level == r.level)
                                QVERIFY2(!containsPoint(o.boundary, c), qPrintable(r.name + " inside " + o.name));
                        const RoomType t = roomTypeOf(r);
                        if (t == RoomType::Kitchen || t == RoomType::Dining || t == RoomType::Living || t == RoomType::Hallway || r.name == "Loft")
                            continue;
                        bool door = false;
                        for (const Opening &op : p.openings()) {
                            const Wall *w = p.wall(op.wallId);
                            if (op.kind != OpeningKind::Door || !w || w->level != r.level)
                                continue;
                            const Vec2 at = w->start + (w->end - w->start).normalized() * op.offset;
                            for (size_t i = 0; i < r.boundary.size(); ++i)
                                if (distance(closestPointOnSegment(at, r.boundary[i], r.boundary[(i + 1) % r.boundary.size()]), at) < units::inches(6))
                                    door = true;
                        }
                        QVERIFY2(door, qPrintable(r.name + " has no door"));
                        if (t == RoomType::Bedroom)
                            QVERIFY(std::abs(r.area()) > units::feet(9) * units::feet(10));
                    }
                }
    }

    void autoElectricalPlan()
    {
        Project p = buildTemplate(starterTemplates().front().kind);
        // Start clean so the counts come from the rooms alone.
        ElectricalOptions o;
        o.replace = true;
        const ElectricalLayout layout = autoElectrical(p, p.activeLevel(), o);
        int outlets = 0, gfci = 0, lights = 0, switches = 0, alarms = 0;
        for (const Fixture &f : layout.add) {
            outlets += f.kind == FixtureKind::Outlet;
            gfci += f.kind == FixtureKind::GfciOutlet;
            lights += isLightFixture(f.kind);
            switches += isSwitchFixture(f.kind);
            alarms += f.kind == FixtureKind::SmokeAlarm;
        }
        QVERIFY(outlets >= 10);
        QVERIFY(gfci >= 3);
        QVERIFY(lights >= 8);
        QVERIFY(switches >= 5);
        QVERIFY(alarms >= 3);
        applyElectrical(p, layout);
        // Every new light is wired, and the legs reach a switch in its room.
        const auto legs = switchLegs(p, p.activeLevel());
        QVERIFY(int(legs.size()) >= lights - 2);
        for (const Fixture &f : p.fixtures())
            if (isLightFixture(f.kind) && f.switchedBy)
                QVERIFY(p.fixture(f.switchedBy) && isSwitchFixture(p.fixture(f.switchedBy)->kind));
        // Ids stay unique after applying.
        std::set<Id> ids;
        for (const Fixture &f : p.fixtures())
            QVERIFY(ids.insert(f.id).second);
        QVERIFY(p.nextId() > *ids.rbegin());
        // Living room walls: no point along the wall more than 6' from an outlet.
        for (const Room &r : p.rooms()) {
            if (roomTypeOf(r) != RoomType::Bedroom)
                continue;
            int here = 0;
            for (const Fixture &f : p.fixtures())
                here += f.kind == FixtureKind::Outlet && containsPoint(r.boundary, f.position);
            double perim = 0;
            for (size_t i = 0; i < r.boundary.size(); ++i)
                perim += distance(r.boundary[i], r.boundary[(i + 1) % r.boundary.size()]);
            QVERIFY(here >= int(std::floor(perim / units::feet(12) - 1)));
        }
        // Saved and read back with the switch links.
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QCOMPARE(switchLegs(q, q.activeLevel()).size(), legs.size());
        // Running it again adds nothing new to rooms that have it all.
        QVERIFY(autoElectrical(p, p.activeLevel()).add.size() < layout.add.size() / 4);
    }

    void countertopTakeoffAndSeating()
    {
        const double in = units::inches(1);
        Project k;
        Fixture isl = k.makeFixture(FixtureKind::Island, {0, 0}, {0, -1});
        isl.width = 72 * in;
        isl.depth = 36 * in;
        isl.seatingOverhang = 12 * in;
        isl.counterEdge = CounterEdge::Ogee;
        k.addFixture(isl);
        QCOMPARE(seatingStools(isl), 3);
        const auto pieces = countertopTakeoff(k);
        QCOMPARE(int(pieces.size()), 1);
        QVERIFY(std::abs(pieces[0].area / (in * in) - 72 * 48) < 30);
        QVERIFY(std::abs(pieces[0].finishedEdge / in - 240) < 4);
        QCOMPARE(pieces[0].seats, 3);
        QCOMPARE(pieces[0].edge, CounterEdge::Ogee);
        // A run of two base cabinets and a sink base: one top, one cutout, the shared seams not finished.
        Fixture a = k.makeFixture(FixtureKind::BaseCabinet, {0, 3000}, {0, -1});
        a.width = 30 * in;
        Fixture b = k.makeFixture(FixtureKind::SinkBase, a.position + Vec2{30 * in, 0}, {0, -1});
        b.width = 30 * in;
        k.addFixture(a);
        k.addFixture(b);
        const auto two = countertopTakeoff(k);
        QCOMPARE(int(two.size()), 2);
        const CountertopPiece &run = two[0].cabinets.size() == 2 ? two[0] : two[1];
        QCOMPARE(run.sinkCutouts, 1);
        // Free-standing: the front, back and two ends are finished (60 + 60 + 2 x depth), not the seam.
        QVERIFY(run.finishedEdge / in < 120 + 2 * a.depth / in + 4);
        QVERIFY(scheduleHtml(k, QStringLiteral("countertops")).contains(QStringLiteral("Ogee")));
        Project q;
        QVERIFY(fromJson(toJson(k), q));
        QVERIFY(std::abs(q.fixtures().front().seatingOverhang - 12 * in) < 0.01);
    }

    void roomFinishSchedule()
    {
        const Project p = buildTemplate(starterTemplates().front().kind);
        const auto rooms = hewn::roomFinishSchedule(p);
        QVERIFY(!rooms.empty());
        QCOMPARE(rooms.front().number, QStringLiteral("101"));
        QVERIFY(!rooms.front().floor.isEmpty());
        QVERIFY(rooms.front().ceilingHeight > 0);
        QVERIFY(scheduleHtml(p, QStringLiteral("rooms")).contains(QStringLiteral("Room finishes")));
        QVERIFY(scheduleHtml(p, QStringLiteral("doors")).contains(QStringLiteral("D1")));
    }

    void gradingAndSwales()
    {
        Project p = buildTemplate(starterTemplates().front().kind);
        p.site.placed = false;  // the lot centred on the house
        SitePlan plan = sitePlan(p);
        QVERIFY(!plan.empty());
        // No grades: arrows but nothing checked, and no swales.
        GradingPlan g = gradingPlan(p, plan);
        QVERIFY(!g.hasGround);
        QVERIFY(g.arrows.size() >= 4);
        QVERIFY(g.problems.isEmpty());
        QVERIFY(suggestSwales(p, plan).empty());
        // The rear of the lot 10' higher than the street: the ground runs toward the back wall.
        QCOMPARE(int(plan.lot.size()), 4);
        p.site.cornerElevations = {units::feet(100), units::feet(100), units::feet(110), units::feet(110)};
        plan = sitePlan(p);
        const Vec2 front = (plan.lot[0] + plan.lot[1]) * 0.5, back = (plan.lot[2] + plan.lot[3]) * 0.5;
        QVERIFY(std::abs(*siteGround(plan, front) - units::feet(100)) < 1);
        QVERIFY(std::abs(*siteGround(plan, back) - units::feet(110)) < 1);
        QVERIFY(std::abs(*siteGround(plan, (front + back) * 0.5) - units::feet(105)) < 1);
        g = gradingPlan(p, plan);
        QVERIFY(g.hasGround);
        bool rearWrong = false, frontOk = false;
        for (const DrainageArrow &ar : g.arrows) {
            if (ar.side == QStringLiteral("rear"))
                rearWrong = rearWrong || (ar.known && !ar.ok && ar.existingFall < 0);
            if (ar.side == QStringLiteral("front"))
                frontOk = frontOk || (ar.known && ar.ok);
        }
        QVERIFY(rearWrong);
        QVERIFY(frontOk);
        QVERIFY(g.problems.join(' ').contains(QStringLiteral("toward the house")));
        // Behind the house, about 10' off the back wall: level along the wall, so it splits
        // in the middle and runs off both ends, each with a tail running downhill.
        const auto sw = suggestSwales(p, plan);
        QCOMPARE(int(sw.size()), 2);
        QVERIFY(sw[1].size() >= 3);
        QVERIFY(sw[0].size() >= 3);
        double backWall = -1e18;
        for (Vec2 v : plan.footprint)
            backWall = std::max(backWall, v.y);
        QVERIFY(std::abs(sw[0][1].y - (backWall + units::feet(10))) < units::inches(1) ||
                std::abs(sw[0][0].y - (backWall + units::feet(10))) < units::inches(1));
        QVERIFY(*siteGround(plan, sw[0].back()) < *siteGround(plan, sw[0].front()));
        // A drawn driveway from the house to the street: it falls toward the street.
        double frontWall = 1e18, x0 = 1e18;
        for (Vec2 v : plan.footprint)
            frontWall = std::min(frontWall, v.y), x0 = std::min(x0, v.x);
        Deck d;
        d.kind = OutdoorKind::Driveway;
        d.name = QStringLiteral("Driveway");
        d.level = p.levels().front().id;
        d.boundary = {{x0, plan.lot[0].y}, {x0 + units::feet(12), plan.lot[0].y}, {x0 + units::feet(12), frontWall}, {x0, frontWall}};
        p.addDeck(d);
        plan = sitePlan(p);
        g = gradingPlan(p, plan);
        QCOMPARE(int(g.driveways.size()), 1);
        QVERIFY(g.driveways[0].known);
        QVERIFY(g.driveways[0].percent > 5 && g.driveways[0].percent < 12);
        QVERIFY(g.driveways[0].problem.isEmpty());
        // A steep lot: the driveway is flagged.
        p.site.cornerElevations = {units::feet(100), units::feet(100), units::feet(140), units::feet(140)};
        plan = sitePlan(p);
        g = gradingPlan(p, plan);
        QVERIFY(g.driveways[0].percent > 12);
        QVERIFY(!g.driveways[0].problem.isEmpty());
        // Gutters on: each downspout's water is checked against the ground.
        p.roof.enabled = true;
        p.roof.gutters = true;
        g = gradingPlan(p, sitePlan(p));
        QVERIFY(!g.downspouts.empty());
        for (const DownspoutFlow &f : g.downspouts)
            QVERIFY(f.known);
        // Downspouts at the back let out onto ground that rises: flagged.
        QVERIFY(std::any_of(g.downspouts.begin(), g.downspouts.end(), [](const DownspoutFlow &f) { return !f.ok; }));
        QVERIFY(g.problems.join(' ').contains(QStringLiteral("Downspouts")));
        // Saved and read back.
        p.site.swales = sw;
        p.site.showDrainage = true;
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QCOMPARE(q.site.swales.size(), sw.size());
        QVERIFY(q.site.showDrainage);
        QVERIFY(siteNotes(q, sitePlan(q)).join(' ').contains(QStringLiteral("IRC R401.3")));
    }

    void landscapeAndLighting()
    {
        HouseBrief b;
        b.garageCars = 2;
        Project p = buildHouse(b);
        SitePlan plan = sitePlan(p);
        QVERIFY(!plan.empty());
        // A walk from the street toward the house.
        double frontWall = 1e18, x0 = 1e18, x1 = -1e18;
        for (Vec2 v : plan.footprint)
            frontWall = std::min(frontWall, v.y), x0 = std::min(x0, v.x), x1 = std::max(x1, v.x);
        double lotFront = 1e18;
        for (Vec2 v : plan.lot)
            lotFront = std::min(lotFront, v.y);
        const double ft = 304.8, mid = (x0 + x1) / 2;
        p.addDeck(p.makeDeck({{mid - 2 * ft, lotFront}, {mid + 2 * ft, lotFront}, {mid + 2 * ft, frontWall}, {mid - 2 * ft, frontWall}},
                             OutdoorKind::Walkway));
        // Planting: shrubs along the front, trees, none on paving.
        const int planted = autoPlanting(p);
        QVERIFY(planted >= 6);
        plan = sitePlan(p);
        int shrubs = 0, trees = 0;
        for (const LandscapeItem &it : p.site.landscape) {
            QVERIFY(it.autoPlaced);
            QVERIFY(containsPoint(plan.lot, it.at));
            QVERIFY(!containsPoint(plan.footprint, it.at));
            for (const SitePlan::Flat &f : plan.flatwork)
                QVERIFY(!containsPoint(f.outline, it.at));
            if (plan.driveway.size() >= 3)
                QVERIFY(!containsPoint(plan.driveway, it.at));
            shrubs += it.kind == LandscapeKind::Shrub;
            trees += isTree(it.kind);
        }
        QVERIFY(shrubs >= 4);
        QVERIFY(trees >= 2);
        // Running it again replaces its own planting, and keeps one placed by hand.
        const Id mine = addLandscapeItem(p, LandscapeKind::Evergreen, plan.lot[2] + Vec2{-10 * ft, -10 * ft});
        QCOMPARE(autoPlanting(p), planted);
        QCOMPARE(int(p.site.landscape.size()), planted + 1);
        QVERIFY(landscapeItem(p, mine));
        // Lighting: wall lights by the entry and garage, path lights and a post light.
        const ExteriorLighting lit = autoExteriorLighting(p);
        QVERIFY(lit.wallLights >= 3);
        QVERIFY(lit.pathLights >= 2);
        QCOMPARE(lit.postLights, 1);
        int outsideLights = 0;
        for (const Fixture &f : p.fixtures())
            outsideLights += f.kind == FixtureKind::WallLight && !containsPoint(plan.footprint, f.position);
        QCOMPARE(outsideLights, lit.wallLights);
        // Again: no doubles.
        autoExteriorLighting(p);
        int again = 0;
        for (const Fixture &f : p.fixtures())
            again += f.kind == FixtureKind::WallLight && !containsPoint(plan.footprint, f.position);
        QCOMPARE(again, outsideLights);
        // Schedule, keys, materials, hits and save.
        const auto rows = plantSchedule(p);
        QVERIFY(rows.size() >= 4);
        QStringList keys;
        for (const PlantRow &r : rows) {
            QVERIFY(!r.key.isEmpty());
            QVERIFY(!keys.contains(r.key));
            keys << r.key;
        }
        QVERIFY(scheduleHtml(p, QStringLiteral("plants")).contains(QStringLiteral("Boxwood")));
        bool mulch = false, transformer = false, shrubLine = false;
        for (const MaterialLine &l : materialsList(p)) {
            if (l.category != QLatin1String("Landscaping"))
                continue;
            mulch = mulch || l.item.startsWith(QLatin1String("Shredded bark mulch"));
            transformer = transformer || l.item.startsWith(QLatin1String("Low-voltage transformer"));
            shrubLine = shrubLine || l.item.startsWith(QLatin1String("Shrub: Boxwood"));
        }
        QVERIFY(mulch && transformer && shrubLine);
        QCOMPARE(hitLandscape(p, landscapeItem(p, mine)->at, 100), mine);
        QCOMPARE(landscapeKey(*landscapeItem(p, mine)), QStringLiteral("CS"));
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QCOMPARE(q.site.landscape.size(), p.site.landscape.size());
        QCOMPARE(q.site.landscape.back().kind, p.site.landscape.back().kind);
        QVERIFY(removeLandscapeItem(p, mine));
        QVERIFY(!landscapeItem(p, mine));
    }

    void presentationLooks()
    {
        Project p = buildTemplate(starterTemplates().front().kind);
        const ExteriorFinish start = p.exterior;
        QVERIFY(presetLooks().size() >= 6);
        const FinishOption farm = presetLooks().front();
        applyLook(p.exterior, farm);
        QVERIFY(sameLook(p.exterior, farm));
        QVERIFY(!sameLook(start, farm));
        // A saved look goes with the plan.
        p.exterior.options.push_back(currentLook(p.exterior, QStringLiteral("Option A")));
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QCOMPARE(int(q.exterior.options.size()), 1);
        QCOMPARE(q.exterior.options[0], p.exterior.options[0]);
        QCOMPARE(q.exterior.siding, farm.siding);
        // Trees go into the 3D model only when asked, after the house's bounds.
        addLandscapeItem(p, LandscapeKind::ShadeTree, {-20000, -20000});
        MeshOptions with;
        with.landscape = true;
        const Mesh plain = buildMesh(p), trees = buildMesh(p, 0, with);
        QVERIFY(trees.triangles.size() > plain.triangles.size());
        QCOMPARE(trees.min.x, plain.min.x);
    }

    void surveyPointsAndGrades()
    {
        // A CSV in PNEZD order with a header, in feet: a plane rising 1' per 10' east.
        QString csv = QStringLiteral("P,N,E,Z,D\n");
        int n = 1;
        for (int i = 0; i <= 10; ++i)
            for (int j = 0; j <= 10; ++j)
                csv += QStringLiteral("%1,%2,%3,%4,GS\n").arg(n++).arg(5000 + j * 20).arg(1000 + i * 20).arg(100.0 + i * 2.0);
        QString order, error;
        const auto raw = parseSurveyCsv(csv, 304.8, &order, &error);
        QCOMPARE(int(raw.size()), 121);
        QVERIFY(!order.isEmpty());
        QCOMPARE(raw[1].code, QStringLiteral("GS"));
        // No header: still read as PNEZD.
        QCOMPARE(int(parseSurveyCsv(QStringLiteral("1,500,200,98.5,TP\n2,520,200,99\n3,500,230,97\n"), 304.8).size()), 3);
        QCOMPARE(int(delaunay({{0, 0}, {10, 0}, {0, 10}, {10, 10}}).size()), 2);

        Project p = buildTemplate(starterTemplates().front().kind);
        p.site.placed = true;
        const SitePlan plan = sitePlan(p);
        Vec2 c;
        for (Vec2 v : plan.lot)
            c = c + v;
        c = c * (1.0 / double(plan.lot.size()));
        p.site.surveyPoints = placeSurveyPoints(raw, p.site, c);
        QCOMPARE(int(p.site.surveyPoints.size()), 121);
        // The ground at the lot centre is the middle of the plane.
        const auto mid = groundElevation(p.site, c);
        QVERIFY(mid);
        QVERIFY(std::abs(*mid - units::feet(110)) < units::inches(1));
        // East is uphill: contours run north-south, every foot.
        p.site.contourInterval = units::feet(1);
        const auto lines = surveyContours(p.site, units::feet(1));
        QVERIFY(lines.size() >= 18);
        // Grades at the house: a floor above the highest corner.
        const HouseGrades g = houseGrades(p);
        QVERIFY(g.valid);
        QVERIFY(g.highest > g.lowest);
        QVERIFY(g.suggestedFloor > g.highest);
        QVERIFY(g.suggestedGarage < g.suggestedFloor);
        // Saved and read back.
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QCOMPARE(q.site.surveyPoints.size(), p.site.surveyPoints.size());
    }

    void editableFoundationSupports()
    {
        Project p = buildTemplate(starterTemplates().front().kind);
        p.foundation.kind = FoundationKind::Crawlspace;
        const FoundationPlan autoPlan = foundationPlan(p);
        QVERIFY(!autoPlan.beams.empty());
        QVERIFY(!autoPlan.posts.empty());
        QCOMPARE(autoPlan.pockets.size(), autoPlan.beams.size() * 2);  // each girder in a pocket at both ends
        // Editable: the same supports, now with ids.
        makeSupportsEditable(p);
        QVERIFY(p.foundation.customSupports);
        QCOMPARE(p.foundation.beams.size(), autoPlan.beams.size());
        QCOMPARE(p.foundation.posts.size(), autoPlan.posts.size());
        QVERIFY(p.foundation.beams.front().id != 0);
        // A new girder run to the walls bears in two pockets; posts fill its spans.
        const FoundationPlan before = foundationPlan(p);
        Vec2 lo{1e18, 1e18}, hi{-1e18, -1e18};
        for (Vec2 v : before.wallInner)
            lo = {std::min(lo.x, v.x), std::min(lo.y, v.y)}, hi = {std::max(hi.x, v.x), std::max(hi.y, v.y)};
        const double x = lo.x + (hi.x - lo.x) * 0.3;
        const Id beam = addFoundationBeam(p, {x, lo.y + units::feet(4)}, {x, lo.y + units::feet(8)});
        extendBeamToWalls(p, beam);
        const FoundationBeam *b = foundationBeam(p, beam);
        QVERIFY(std::abs(b->a.y - lo.y) < 1 || std::abs(b->b.y - lo.y) < 1);
        QVERIFY(std::abs(distance(b->a, b->b) - (hi.y - lo.y)) < 1);
        QCOMPARE(addPostsUnderBeam(p, beam, units::feet(8)) > 0, true);
        const FoundationPlan after = foundationPlan(p);
        const BeamBearing bearing = beamBearing(after, *foundationBeam(p, beam));
        QVERIFY(bearing.startSupported && bearing.endSupported);
        QVERIFY(bearing.longestSpan <= units::feet(8) + 1);
        // Sizes and kinds; steel and posts reach the materials list.
        foundationBeam(p, beam)->size = QStringLiteral("W8x18");
        foundationPost(p, p.foundation.posts.back().id)->kind = SupportKind::WoodPost;
        std::vector<MaterialLine> lines;
        addFoundationMaterials(p, lines);
        bool steel = false, posts = false;
        for (const MaterialLine &l : lines) {
            steel |= l.item.contains(QStringLiteral("W8x18"));
            posts |= l.item.contains(QStringLiteral("6x6"));
        }
        QVERIFY(steel && posts);
        // Saved and loaded.
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QCOMPARE(q.foundation.beams.size(), p.foundation.beams.size());
        QCOMPARE(q.foundation.beams.back().size, QStringLiteral("W8x18"));
        QCOMPARE(q.foundation.posts.back().kind, SupportKind::WoodPost);
        QVERIFY(q.foundation.beams.front().id != 0);
        // Joists turned: the automatic girders turn with them.
        resetSupports(p);
        p.foundation.joistRun = JoistRun::EastWest;
        const FoundationPlan turned = foundationPlan(p);
        QCOMPARE(turned.joistDirection.x, 1.0);
        for (const FoundationBeam &g : turned.beams)
            QVERIFY(std::abs(g.a.x - g.b.x) < 1);  // girders run up and down
        QVERIFY(removeFoundationSupport(q, q.foundation.posts.front().id));
    }

    void layoutSheetsAndTemplates()
    {
        // Paper: ARCH D is 24 x 36, landscape swaps; unknown keys fall back to ARCH D.
        QCOMPARE(layoutPaper(QStringLiteral("archD")).width, 24.0);
        QCOMPARE(layoutPaper(QStringLiteral("nope")).key, QStringLiteral("archD"));
        for (const char *k : {"archA", "archB", "archC", "archE", "archE1", "ansiB", "ansiE", "letter", "legal"})
            QCOMPARE(layoutPaper(QString::fromLatin1(k)).key, QString::fromLatin1(k));
        LayoutSettings s;
        s.paper = QStringLiteral("archC");
        s.landscape = true;
        QCOMPARE(layoutSheetSize(s), std::make_pair(24.0, 18.0));
        // The usual set for a house: cover first, plans, details numbered on their sheet.
        Project p = buildTemplate(starterTemplates().front().kind);
        s.sheets = defaultLayoutSheets(p, s);
        QVERIFY(s.sheets.size() >= 8);
        QCOMPARE(s.sheets.front().number, QStringLiteral("G1"));
        const LayoutRect area = layoutDrawingArea(s);
        for (const LayoutSheet &sh : s.sheets)
            for (const LayoutView &v : sh.views) {
                QVERIFY(v.x >= area.x - 1e-9 && v.y >= area.y - 1e-9);
                QVERIFY(v.x + v.w <= area.x + area.w + 1e-9 && v.y + v.h <= area.y + area.h + 1e-9);
            }
        // Detail callouts follow the views on the laid-out sheets.
        p.layout = s;
        LayoutSheet custom{QStringLiteral("D9"), QStringLiteral("Details"), {}};
        LayoutView a, b;
        a.kind = b.kind = LayoutViewKind::Detail;
        a.arg = QStringLiteral("FD-01"), b.arg = QStringLiteral("RF-21");
        custom.views = {a, b};
        p.layout.sheets = {custom};
        QCOMPARE(detailRef(p, QStringLiteral("RF-21")).sheet, QStringLiteral("D9"));
        QCOMPARE(detailRef(p, QStringLiteral("RF-21")).number, 2);
        QCOMPARE(detailRefs(p).size(), size_t(2));
        // Saved with the plan, and templates on their own.
        p.layout.tmpl.firmName = QStringLiteral("Hewn Builders");
        p.layout.tmpl.style = TitleBlockStyle::Header;
        p.layout.tmpl.logo = QByteArray("png");
        p.layout.tmpl.border = BorderStyle::Crossed;
        p.layout.tmpl.titleFont = QStringLiteral("Didot");
        p.layout.tmpl.dimensionColor = QStringLiteral("#1f4e9a");
        p.layout.sheets.front().views.front().panX = 1.5;
        p.layout.sheets.front().views.front().scale = 6;
        p.layout.sheets.front().views.front().clientColour = true;
        p.layout.tmpl.drafterWeights = false;
        p.layout.tmpl.wallPoche = false;
        p.layout.tmpl.dimensionMark = 2;
        p.layout.tmpl.dimensionTextAbove = false;
        p.layout.tmpl.fixedTextHeights = false;
        p.layout.tmpl.materialCallouts = false;
        p.layout.tmpl.pdfLayers = false;
        p.planSet.status = QStringLiteral("ISSUED FOR PERMIT");
        p.planSet.keyPlan = false;
        p.planSet.stampBox = false;
        p.planSet.coverCamera = {1, 2, 3, -120, 18, 22.5};
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QVERIFY(q.layout == p.layout);
        QVERIFY(q.planSet == p.planSet);
        QString paper;
        bool landscape = false;
        const LayoutTemplate t = layoutTemplateFromJson(layoutTemplateToJson(p.layout.tmpl, QStringLiteral("ansiD"), true), &paper, &landscape);
        QVERIFY(t == p.layout.tmpl);
        QCOMPARE(paper, QStringLiteral("ansiD"));
        QVERIFY(landscape);
    }

    void tradeLayersAndSectionCut()
    {
        Project p;
        QCOMPARE(p.layers().size(), size_t(15));
        QCOMPARE(p.layerForFixture(FixtureKind::Toilet), p.plumbingLayer());
        QCOMPARE(p.layerForFixture(FixtureKind::Vanity), p.fixtureLayer());
        QCOMPARE(p.layerForFixture(FixtureKind::Outlet), p.electricalLayer());
        p.sectionCutSet = true;
        p.sectionCutA = {100, 200};
        p.sectionCutB = {100, 9000};
        Wall w = p.makeWall({0, 0}, {5000, 0});
        w.hideDimension = true;
        p.addWall(w);
        QTemporaryDir dir;
        const QString path = dir.filePath("t.hewn");
        QVERIFY(saveProject(p, path));
        Project loaded;
        QVERIFY(loadProject(path, loaded));
        QVERIFY(loaded.sectionCutSet);
        QCOMPARE(defaultSectionCut(loaded).b.y, 9000.0);
        QVERIFY(loaded.walls().front().hideDimension);
        QCOMPARE(loaded.layers().size(), size_t(15));
    }

    void eaveReturnFramingAndLayout()
    {
        const double f = units::feet(1);
        Project p;
        const Vec2 c[] = {{0, 0}, {40 * f, 0}, {40 * f, 24 * f}, {0, 24 * f}};
        for (int i = 0; i < 4; ++i)
            p.addWall(p.makeWall(c[i], c[(i + 1) % 4]));
        p.roof.enabled = true;
        p.roof.style = RoofStyle::Gable;
        p.roof.framing = RoofFraming::Trusses;
        const RoofModel roof = buildRoof(p);
        // Trusses: an end truss at each gable and the rest at 24" from the wall face, never closer than 1".
        std::vector<double> xs;
        for (const RoofMember &m : roofMembers(roof, p.roof.framing))
            if (m.b.y < m.a.y)
                xs.push_back(m.a.x);
        std::sort(xs.begin(), xs.end());
        QVERIFY(xs.size() >= 20);
        for (size_t i = 1; i < xs.size(); ++i)
            QVERIFY2(xs[i] - xs[i - 1] > 20 && xs[i] - xs[i - 1] < roofMemberSpacing(p.roof.framing) + 1, qPrintable(QString::number(xs[i] - xs[i - 1])));
        QVERIFY(eaveReturnFraming(roof, EaveReturn::Flush).empty());
        for (EaveReturn kind : {EaveReturn::BirdBox, EaveReturn::Hip}) {
            const auto frames = eaveReturnFraming(roof, kind);
            QCOMPARE(frames.size(), size_t(4));  // a box at the foot of each of the four rakes
            QStringList parts;
            for (const auto &pc : frames[0].pieces)
                parts << pc.part;
            QVERIFY(parts.contains("Sub-fascia"));
            QVERIFY(parts.contains(kind == EaveReturn::Hip ? "Hip rafter" : "Soffit nailer"));
            p.roof.eaveReturn = kind;
            bool listed = false;
            for (const MaterialLine &m : materialsList(p))
                listed |= m.item.contains(kind == EaveReturn::Hip ? "hip returns" : "bird boxes");
            QVERIFY(listed);
        }
    }

    void wallRoofRoles()
    {
        const double f = units::feet(1);
        auto house = [&](RoofStyle style, int wall, RoofRole role) {
            Project p;
            const Vec2 c[] = {{0, 0}, {32 * f, 0}, {32 * f, 22 * f}, {0, 22 * f}};
            for (int i = 0; i < 4; ++i)
                p.addWall(p.makeWall(c[i], c[(i + 1) % 4]));
            p.roof.enabled = true;
            p.roof.style = style;
            p.roof.pitch = 6;
            Wall w = p.walls()[size_t(wall)];
            w.roofRole = role;
            p.replaceWall(w);
            return buildRoof(p);
        };
        auto z = [](const RoofModel &r, Vec2 at) {
            double h = 0;
            return roofHeightAt(r, at, h) ? h : -1.0;
        };
        // Gable roof with the east wall (wall 1) as a hip: low over the east wall, high over the west gable.
        const RoofModel hipEast = house(RoofStyle::Gable, 1, RoofRole::Hip);
        QVERIFY(hipEast.valid());
        QVERIFY(z(hipEast, {32 * f, 11 * f}) < z(hipEast, {0, 11 * f}) - f);
        // Hip roof with the east wall as a gable: high over the east wall.
        const RoofModel gableEast = house(RoofStyle::Hip, 1, RoofRole::Gable);
        QVERIFY(z(gableEast, {32 * f, 11 * f}) > z(gableEast, {0, 11 * f}) + f);
        // Low shed on the south wall (wall 0): rises to the north. High shed on the south: rises to the south.
        const RoofModel low = house(RoofStyle::Gable, 0, RoofRole::LowShed);
        QCOMPARE(low.style, RoofStyle::Shed);
        QVERIFY(z(low, {16 * f, 1 * f}) < z(low, {16 * f, 21 * f}) - f);
        const RoofModel high = house(RoofStyle::Hip, 0, RoofRole::HighShed);
        QVERIFY(z(high, {16 * f, 1 * f}) > z(high, {16 * f, 21 * f}) + f);
    }

    void detailLibrary()
    {
        QCOMPARE(int(detailCatalog().size()), 241);
        Project p;
        const double f = units::feet(1);
        const Vec2 c[] = {{0, 0}, {30 * f, 0}, {30 * f, 20 * f}, {0, 20 * f}};
        for (int i = 0; i < 4; ++i)
            p.addWall(p.makeWall(c[i], c[(i + 1) % 4]));
        for (const QString &id : drawnDetails()) {
            QVERIFY2(detailInfo(id), qPrintable(id));
            const SectionDrawing d = buildDetail(p, id);
            QVERIFY2(!d.empty() && !d.callouts.empty(), qPrintable(id));
            QVERIFY(d.xMax > d.xMin && d.yMax > d.yMin);
        }
        QVERIFY(buildDetail(p, QStringLiteral("OT-26")).empty() || detailIsDrawn(QStringLiteral("OT-26")));
        p.foundation.kind = FoundationKind::Crawlspace;
        const QStringList sug = suggestedDetails(p);
        QVERIFY(sug.contains(QStringLiteral("FD-04")) && sug.contains(QStringLiteral("FL-01")));
        // On the plan set: a details sheet, numbered, and bubbles that point at it.
        p.details = sug;
        bool sheet = false;
        for (const NumberedSheet &n : numberedSheets(p))
            sheet = sheet || n.sheet.kind == SheetKind::Details;
        QVERIFY(sheet);
        const DetailRef ref = detailRef(p, sug.at(1));
        QCOMPARE(ref.number, 2);
        QVERIFY(ref.sheet.startsWith(QLatin1Char('A')));
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QCOMPARE(q.details, p.details);
    }

    void layerSetsSaved()
    {
        Project p;
        p.layerSets[QStringLiteral("Electrical")] = {p.furnitureLayer(), p.deckLayer()};
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QCOMPARE(q.layerSets.size(), size_t(1));
        QCOMPARE(q.layerSets[QStringLiteral("Electrical")], (std::vector<Id>{p.furnitureLayer(), p.deckLayer()}));
    }

    void alignAndSpace()
    {
        Project p;
        std::vector<Id> ids;
        const double xs[] = {0, 1000, 5000};
        const double ys[] = {0, 300, 900};
        for (int i = 0; i < 3; ++i) {
            Fixture f = p.makeFixture(FixtureKind::BaseCabinet, {xs[i], ys[i]}, {0, 1});
            p.addFixture(f);
            ids.push_back(f.id);
        }
        QCOMPARE(alignPieces(p, ids, AlignEdge::Bottom), 2);
        const double y0 = bounds(gather(p, {ids[0]})).min.y;
        for (Id id : ids)
            QVERIFY(std::abs(bounds(gather(p, {id})).min.y - y0) < 0.01);
        QCOMPARE(distributePieces(p, ids, true), 1);
        const Bounds a = bounds(gather(p, {ids[0]})), b = bounds(gather(p, {ids[1]})), c = bounds(gather(p, {ids[2]}));
        QVERIFY(std::abs((b.min.x - a.max.x) - (c.min.x - b.max.x)) < 0.01);
        spacePieces(p, ids, true, 600);
        const Bounds b2 = bounds(gather(p, {ids[1]})), c2 = bounds(gather(p, {ids[2]}));
        QVERIFY(std::abs(b2.min.x - a.max.x - 600) < 0.01);
        QVERIFY(std::abs(c2.min.x - b2.max.x - 600) < 0.01);

        // Offset a wall 36" clear to its left.
        const Wall w = p.makeWall({0, 0}, {4000, 0}, WallKind::Interior);
        p.addWall(w);
        const Id copy = offsetWall(p, w.id, units::inches(36), true);
        QVERIFY(copy);
        const Wall *o = p.wall(copy);
        QVERIFY(std::abs(o->start.y - (units::inches(36) + w.thickness)) < 0.01);
        QCOMPARE(o->kind, WallKind::Interior);
    }

    void placedExteriorDimensions()
    {
        const double f = units::feet(1);
        Project p;
        const Vec2 c[] = {{0, 0}, {30 * f, 0}, {30 * f, 20 * f}, {0, 20 * f}};
        for (int i = 0; i < 4; ++i)
            p.addWall(p.makeWall(c[i], c[(i + 1) % 4]));
        const Id lvl = p.activeLevel();
        const auto auto1 = exteriorDimensions(p, lvl);
        QVERIFY(!auto1.empty());
        const int n = placeExteriorDimensions(p, lvl);
        QCOMPARE(n, int(auto1.size()));
        QVERIFY(p.level(lvl)->placedExteriorDims);
        int placed = 0;
        for (const Annotation &a : p.annotations())
            placed += a.autoExterior && a.kind == AnnotationKind::Dimension;
        QCOMPARE(placed, n);
        // Placing again replaces, and a hand-drawn dimension stays.
        p.addAnnotation(p.makeDimension({0, 0}, {5 * f, 0}, -f));
        QCOMPARE(placeExteriorDimensions(p, lvl), n);
        QCOMPARE(int(p.annotations().size()), n + 1);
        // Saved and opened.
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QVERIFY(q.level(lvl)->placedExteriorDims);
        QCOMPARE(int(std::count_if(q.annotations().begin(), q.annotations().end(), [](const Annotation &a) { return a.autoExterior; })), n);
        unplaceExteriorDimensions(p, lvl);
        QVERIFY(!p.level(lvl)->placedExteriorDims);
        QCOMPARE(int(p.annotations().size()), 1);
    }

    void bonusRoomInTrusses()
    {
        const double f = units::feet(1);
        Project p;
        const Vec2 c[] = {{0, 0}, {32 * f, 0}, {32 * f, 24 * f}, {0, 24 * f}};
        for (int i = 0; i < 4; ++i)
            p.addWall(p.makeWall(c[i], c[(i + 1) % 4]));
        p.roof.enabled = true;
        p.roof.style = RoofStyle::Gable;
        p.roof.pitch = 10;
        p.roof.bonus.enabled = true;
        p.roof.bonus.width = 12 * f;
        p.roof.bonus.ceiling = units::inches(90);
        const BonusRoomLayout L = bonusRoomLayout(p);
        QVERIFY2(L.valid, qPrintable(L.problem));
        QVERIFY(std::abs(std::abs(L.along.x) - 1) < 1e-6);  // along the 32' ridge
        QVERIFY(L.kneeHeight > units::feet(3) && L.kneeHeight < units::feet(6));
        QVERIFY(std::abs(L.ceiling - units::inches(90)) < 1);
        QVERIFY(L.floorZ > p.defaults.wallHeight + units::inches(11));
        QVERIFY(L.area5 <= L.area && L.area7 < L.area5);
        QVERIFY(std::abs(L.width - 12 * f) < 1);

        QVERIFY(applyBonusRoom(p));
        const Id lvl = bonusRoomLevel(p);
        QVERIFY(lvl != 0);
        QVERIFY(p.level(lvl)->attic);
        QCOMPARE(p.levels().back().id, lvl);  // the top storey
        QCOMPARE(roofLevel(p), p.levels().front().id);  // the roof still sits on the house walls
        int knees = 0;
        for (const Wall &w : p.walls())
            knees += w.level == lvl && w.kneeWall;
        QCOMPARE(knees, 2);
        const Room *room = nullptr;
        for (const Room &r : p.rooms())
            if (r.level == lvl)
                room = &r;
        QVERIFY(room);
        QCOMPARE(room->ceiling, CeilingKind::Vaulted);
        const CeilingShape shape = roomCeiling(p, *room);
        QVERIFY(std::abs(shape.high - L.ceiling) < 1);  // flat on the collar ties
        // Rebuilt, not duplicated; turning it off removes the storey.
        p.roof.bonus.width = 10 * f;
        QVERIFY(applyBonusRoom(p));
        knees = 0;
        for (const Wall &w : p.walls())
            knees += w.level == bonusRoomLevel(p) && w.kneeWall;
        QCOMPARE(knees, 2);
        QCOMPARE(int(p.levels().size()), 2);
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QVERIFY(back.roof.bonus == p.roof.bonus && back.level(lvl) && back.level(lvl)->attic);
        p.roof.bonus.enabled = false;
        QVERIFY(applyBonusRoom(p));
        QCOMPARE(int(p.levels().size()), 1);
        // A low roof says why it can't.
        p.roof.bonus.enabled = true;
        p.roof.pitch = 4;
        QVERIFY(!bonusRoomLayout(p).valid);
        QVERIFY(!bonusRoomLayout(p).problem.isEmpty());
    }

    void bathFixtures()
    {
        const double f = units::feet(1);
        const FixtureKind kinds[] = {FixtureKind::FreestandingTub, FixtureKind::TubShower, FixtureKind::WalkInShower,
                                     FixtureKind::NeoAngleShower, FixtureKind::PedestalSink, FixtureKind::WallSink,
                                     FixtureKind::WallHungToilet, FixtureKind::Bidet, FixtureKind::MedicineCabinet,
                                     FixtureKind::TowelBar, FixtureKind::GrabBar, FixtureKind::PaperHolder};
        for (FixtureKind k : kinds) {
            Project p;
            QCOMPARE(fixtureSpec(k).kind, k);
            QCOMPARE(fixtureSpec(k).group, QStringLiteral("Bath"));
            p.addFixture(p.makeFixture(k, {5 * f, 5 * f}, {0, -1}));
            QVERIFY2(!buildMesh(p).triangles.empty(), qPrintable(fixtureSpec(k).name));  // built in 3D
            QVERIFY(!isCabinet(k));
        }
        // Plumbed as what they are: drains and water where they need them.
        QCOMPARE(plumbingRole(FixtureKind::WallHungToilet), FixtureKind::Toilet);
        QCOMPARE(plumbingRole(FixtureKind::NeoAngleShower), FixtureKind::Shower);
        QCOMPARE(plumbingRole(FixtureKind::PedestalSink), FixtureKind::Vanity);
        QVERIFY(drainageUnits(FixtureKind::FreestandingTub) > 0);
        QVERIFY(!needsHotWater(FixtureKind::WallHungToilet) && needsColdWater(FixtureKind::WallHungToilet));
        QVERIFY(drainageUnits(FixtureKind::TowelBar) == 0);
        // Accessories hang on the wall at their usual heights.
        QVERIFY(isWallHung(FixtureKind::MedicineCabinet) && isWallHung(FixtureKind::GrabBar));
        QVERIFY(fixtureSpec(FixtureKind::GrabBar).elevation > units::inches(30));
    }

    void cabinetLibrary()
    {
        const double in = units::inches(1);
        Project p;
        // Every library item is a fixture, not furniture, and has a shape.
        for (int k = int(FixtureKind::DrawerBase); k <= int(FixtureKind::TallFiller); ++k) {
            QVERIFY(!isFurniture(FixtureKind(k)));
            const Fixture f = p.makeFixture(FixtureKind(k), {0, 0}, {0, -1});
            QVERIFY(!cabinetShape(f).body.empty());
        }
        QVERIFY(fixtureSpec(FixtureKind::BaseCabinet).widths.size() >= 14);  // 9" to 48" by 3"
        QVERIFY(!fixtureSpec(FixtureKind::WallCabinet).heights.empty());

        // Fronts fill each face edge to edge.
        auto covered = [](const CabinetFace &face) {
            double area = 0;
            for (const CabinetFront &c : face.fronts)
                area += (c.x1 - c.x0) * (c.z1 - c.z0);
            return area;
        };
        Fixture base = p.makeFixture(FixtureKind::BaseCabinet, {0, 0}, {0, -1});
        base.width = 36 * in;
        CabinetShape s = cabinetShape(base);
        QCOMPARE(s.faces.size(), size_t(1));
        QVERIFY(std::abs(covered(s.faces[0]) - 36 * in * (s.bodyTop - s.toe)) < 1);
        int drawers = 0, doors = 0;
        for (const CabinetFront &c : s.faces[0].fronts)
            (c.part == FrontPart::Drawer ? drawers : doors) += 1;
        QCOMPARE(drawers, 2);  // two drawers over a pair of doors on a 36"
        QCOMPARE(doors, 2);

        // The Lazy Susan is an L with a door each side of the notch; mirroring
        // moves its corner to the right.
        Fixture susan = p.makeFixture(FixtureKind::LazySusanBase, {0, 0}, {0, -1});
        s = cabinetShape(susan);
        QCOMPARE(s.faces.size(), size_t(2));
        QCOMPARE(s.outline.size(), size_t(6));
        QVERIFY(s.outline[0].x < 1);
        susan.mirrored = true;
        const CabinetShape m = cabinetShape(susan);
        double minX = 1e9;
        for (const CabinetFace &face : m.faces)
            minX = std::min({minX, face.a.x, face.b.x});
        QVERIFY(minX < 13 * in);  // the notch is now on the left

        // Built in 3D, with a counter; glass doors show in the elevation.
        Fixture glass = p.makeFixture(FixtureKind::WallCabinet, {0, 0}, {0, -1});
        glass.cabinetStyle = CabinetStyle::Glass;
        Mesh mesh;
        addCabinetToMesh(p, glass, 0, mesh);
        bool hasGlass = false;
        for (const Triangle &t : mesh.triangles)
            hasGlass |= t.surface == Surface::Glass;
        QVERIFY(hasGlass);

        // Style and corner side are saved.
        susan.cabinetStyle = CabinetStyle::RaisedPanel;
        p.addFixture(susan);
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QCOMPARE(loaded.fixtures().front().cabinetStyle, CabinetStyle::RaisedPanel);
        QVERIFY(loaded.fixtures().front().mirrored);

        // Trim: two base cabinets side by side get end panels only on their open
        // ends; crown and tops show up on the materials list.
        Project k;
        Fixture a = k.makeFixture(FixtureKind::BaseCabinet, {0, 0}, {0, -1});
        a.width = 24 * in;
        Fixture b = a;
        b.id = k.nextId();
        b.position = a.position + cabinetDirToPlan(a, {1, 0}) * (24 * in);
        b.counter = CounterKind::Granite;
        k.addFixture(a);
        k.addFixture(b);
        const CabinetSides sa = cabinetSides(k, a), sb = cabinetSides(k, b);
        QVERIFY(sa.panel[0] && !sa.panel[1]);
        QVERIFY(!sb.panel[0] && sb.panel[1]);
        Fixture upper = k.makeFixture(FixtureKind::WallCabinet, a.position, {0, -1});
        upper.crown = true;
        k.addFixture(upper);
        bool crown = false, granite = false, panels = false;
        for (const MaterialLine &l : materialsList(k)) {
            crown |= l.item.startsWith("Crown molding");
            granite |= l.item == "Countertop, granite";
            panels |= l.item == "Finished end panel, base" && l.quantity == 2;
        }
        QVERIFY(crown && granite && panels);
    }

    void stairShapes()
    {
        Project p;
        p.addLevelAbove();
        p.setActiveLevel(p.levels().front().id);
        const double f = units::feet(1);
        for (int k = 0; k <= int(kLastStairShape); ++k) {
            Stair s = p.makeStair({0, 0}, {1, 0});
            s.shape = StairShape(k);
            const StairLayout l = layoutStair(p, s);
            QVERIFY2(!l.steps.empty(), qPrintable(shapeName(s.shape)));
            // Every step one riser above the last, and the top step a riser below the floor above.
            for (size_t i = 0; i < l.steps.size(); ++i) {
                QVERIFY(std::abs(l.steps[i].top - (i + 1) * l.riser) < 0.01);
                QVERIFY(area(l.steps[i].footprint) > 0.05 * f * f);
            }
            QVERIFY(std::abs(l.steps.back().top - (l.rise - l.riser)) < 0.01);
            if (s.shape == StairShape::UTurnLeft) {
                // Back the way it came: the top step is beside the bottom one.
                Vec2 c;
                for (Vec2 v : l.steps.back().footprint)
                    c = c + v * 0.25;
                QVERIFY(c.x < 4 * f && c.y > 2 * f);
            }
        }
    }

    void noteLeaders()
    {
        Project p;
        const double f = units::feet(1);
        Wall w = p.makeWall({0, 0}, {20 * f, 0});
        p.addWall(w);
        Annotation n = p.makeNote({10 * f, 6 * f}, QStringLiteral("New 200 A panel"));
        n.leader = true;
        n.end = {12 * f, 0};
        attachLeader(p, n);
        QCOMPARE(n.host, w.id);
        p.addAnnotation(n);
        // The wall moves 2' north: the arrow's tip goes with it, the words stay.
        Wall moved = *p.wall(w.id);
        moved.start.y += 2 * f;
        moved.end.y += 2 * f;
        p.replaceWall(moved);
        QVERIFY(resolveReferences(p));
        const Annotation *after = p.annotation(n.id);
        QVERIFY(std::abs(after->end.y - 2 * f) < 1.0 && std::abs(after->end.x - 12 * f) < 1.0);
        QVERIFY(std::abs(after->start.y - 6 * f) < 1.0);
        // The line leaves the text toward the tip, and clicking it picks the note.
        const auto [from, tip] = leaderLine(*after);
        QVERIFY(from.y < after->start.y && distance(tip, after->end) < 1e-6);
        QVERIFY(annotationHit(*after, (from + tip) * 0.5, 10.0));
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QVERIFY(back.annotation(n.id)->leader);
        QCOMPARE(back.annotation(n.id)->host, w.id);
    }

    void referencePoints()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {20 * f, 0}, {20 * f, 12 * f}, {0, 12 * f}});
        Wall south;
        for (const Wall &w : p.walls())
            if (std::abs(w.start.y) < 1 && std::abs(w.end.y) < 1)
                south = w;
        // A point on the inside face of the south wall, 5' along; another on a sink base.
        Annotation a = p.makePoint({5 * f, south.thickness / 2}, nextPointName(p));
        attachPoint(p, a);
        QCOMPARE(a.host, south.id);
        QCOMPARE(a.text, QStringLiteral("A"));
        p.addAnnotation(a);
        Fixture sink = p.makeFixture(FixtureKind::SinkBase, {14 * f, 11 * f}, {0, -1});
        p.addFixture(sink);
        Annotation b = p.makePoint(sink.position, nextPointName(p));
        attachPoint(p, b);
        QCOMPARE(b.host, sink.id);
        QCOMPARE(b.text, QStringLiteral("B"));
        b.height = units::inches(36);
        p.addAnnotation(b);
        Annotation dim = p.makeDimension(a.start, b.start, units::feet(1));
        dim.startPoint = a.id;
        dim.endPoint = b.id;
        p.addAnnotation(dim);
        QVERIFY(!resolveReferences(p));  // nothing moved yet

        // Move the wall 2' south and the sink 3' east: the points and the dimension follow.
        south.start.y -= 2 * f;
        south.end.y -= 2 * f;
        p.replaceWall(south);
        sink.position.x += 3 * f;
        p.replaceFixture(sink);
        QVERIFY(resolveReferences(p));
        QVERIFY(std::abs(p.annotation(a.id)->start.y - (-2 * f + south.thickness / 2)) < 0.1);
        QVERIFY(std::abs(p.annotation(a.id)->start.x - 5 * f) < 0.1);
        QVERIFY(std::abs(p.annotation(b.id)->start.x - 17 * f) < 0.1);
        QCOMPARE(p.annotation(dim.id)->start, p.annotation(a.id)->start);
        QCOMPARE(p.annotation(dim.id)->end, p.annotation(b.id)->start);
        QCOMPARE(pointAt(p, p.annotation(b.id)->start + Vec2{20, 0}, 50), b.id);

        // A point with a height shows on the story pole.
        const auto pole = storyPole(p);
        QVERIFY(std::any_of(pole.begin(), pole.end(), [](const StoryMark &m) {
            return m.kind == StoryMarkKind::Point && m.label.contains(QStringLiteral("B")) && std::abs(m.z - units::inches(36)) < 1;
        }));

        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QCOMPARE(back.annotation(a.id)->kind, AnnotationKind::Point);
        QCOMPARE(back.annotation(a.id)->host, south.id);
        QCOMPARE(back.annotation(b.id)->height, units::inches(36));
        QCOMPARE(back.annotation(dim.id)->endPoint, b.id);

        // The sink goes: its point stays where it was and lets go.
        p.removeFixture(sink.id);
        resolveReferences(p);
        QCOMPARE(p.annotation(b.id)->host, Id(0));
        QVERIFY(std::abs(p.annotation(b.id)->start.x - 17 * f) < 0.1);
    }

    void wallAndOpeningDimensionsMeasureToStudFaces()
    {
        // A 30' x 20' box on centre lines with a partition across it, 12' from the west wall.
        Project p;
        const double f = units::feet(1), in = units::inches(1);
        addLoop(p, {{0, 0}, {30 * f, 0}, {30 * f, 20 * f}, {0, 20 * f}});
        Wall part = p.makeWall({12 * f, 0}, {12 * f, 20 * f}, WallKind::Interior);
        p.addWall(part);
        // The partition, on either face: stud face of the south wall to stud face of the north.
        for (double side : {1.0, -1.0}) {
            const FaceSpan s = wallFaceSpan(p, *p.wall(part.id), side);
            QVERIFY(std::abs(s.length - (20 * f - 5.5 * in)) < 0.5);
            QVERIFY(std::abs(std::abs(s.a.x - 12 * f) - 1.75 * in) < 0.5);  // on a stud face, not the centre
        }
        // An exterior wall: outside of the studs corner to corner, or inside to inside.
        const Wall *south = nullptr;
        for (const Wall &w : p.walls())
            if (w.kind == WallKind::Exterior && std::abs(w.start.y) < 1 && std::abs(w.end.y) < 1)
                south = &w;
        QVERIFY(south);
        const Vec2 n = (south->end - south->start).normalized().perpendicular();
        const double outSide = n.y < 0 ? 1.0 : -1.0;  // the face toward -y is outside
        QVERIFY(std::abs(wallFaceSpan(p, *south, outSide).length - (30 * f + 5.5 * in)) < 0.5);
        QVERIFY(std::abs(wallFaceSpan(p, *south, -outSide).length - (30 * f - 5.5 * in)) < 0.5);
        // Finish faces when asked.
        p.planDims.face = DimensionFace::Finish;
        QVERIFY(std::abs(wallFaceSpan(p, *p.wall(part.id), 1).length - (20 * f - p.defaults.exteriorWallThickness)) < 0.5);
        p.planDims.face = DimensionFace::Framing;

        // A 3' door in the south wall, centred 6' from the west wall's centre line.
        const double at = south->start.x < south->end.x ? 6 * f : 30 * f - 6 * f;
        Opening door = p.makeOpening(south->id, OpeningKind::Door, at);
        door.width = 36 * in;
        p.addOpening(door);
        const OpeningBounds b = openingBounds(p, *p.opening(door.id));
        const double toWest = south->start.x < south->end.x ? b.roStart - b.before : b.after - b.roEnd;
        const double toPartition = south->start.x < south->end.x ? b.after - b.roEnd : b.roStart - b.before;
        // Outside corner of the west wall's studs to the rough opening (18 1/2" in from the centre).
        QVERIFY(std::abs(toWest - (6 * f + 2.75 * in - 18.5 * in)) < 0.5);
        // Rough opening to the partition's near stud face.
        QVERIFY(std::abs(toPartition - (6 * f - 1.75 * in - 18.5 * in)) < 0.5);
    }

    void planDimensionStringsAroundHouse()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}});
        const Wall *south = nullptr;
        for (const Wall &w : p.walls())
            if (std::abs(w.start.y) < 1 && std::abs(w.end.y) < 1)
                south = &w;
        const Id southId = south->id;
        // Two windows on the south wall, and an interior wall meeting it 16' along.
        for (double at : {8 * f, 28 * f}) {
            const Wall *s = p.wall(southId);
            const double off = s->start.x < s->end.x ? at : 40 * f - at;
            p.addOpening(p.makeOpening(southId, OpeningKind::Window, off));
        }
        p.addWall(p.makeWall({16 * f, 0}, {16 * f, 30 * f}, WallKind::Interior));
        const auto strings = planDimensionStrings(p, p.activeLevel());
        QVERIFY(!strings.empty());
        // Framing dimensions: to the outside of the 2x6 studs, and one face of the 2x4 partition.
        const double t = units::inches(5.5);
        const double partitionFace = 16 * f - units::inches(1.75);
        int overall = 0, openingStrings = 0;
        for (const DimensionString &ds : strings) {
            // Every string's left points away from the house.
            const Vec2 out = ds.dir.perpendicular();
            const Vec2 mid = (ds.points.front() + ds.points.back()) * 0.5;
            QVERIFY(dot(mid - Vec2{20 * f, 15 * f}, out) > 0);
            if (ds.tier == 2) {
                ++overall;
                const double len = distance(ds.points.front(), ds.points.back());
                QVERIFY(std::abs(len - 40 * f - t) < 1 || std::abs(len - 30 * f - t) < 1);  // outside of the studs
            }
            if (ds.tier == 0) {
                ++openingStrings;
                QCOMPARE(ds.points.size(), size_t(4));  // both ends and two window centres
            }
            if (ds.tier == 1) {
                QVERIFY(ds.points.size() == 3);  // ends and one face of the interior wall, never its centre
                QVERIFY(std::any_of(ds.points.begin(), ds.points.end(), [&](Vec2 v) { return std::abs(v.x - partitionFace) < 1; }));
                QVERIFY(std::none_of(ds.points.begin(), ds.points.end(), [&](Vec2 v) { return std::abs(v.x - 16 * f) < 1; }));
            }
        }
        QCOMPARE(overall, 4);
        QCOMPARE(openingStrings, 1);
        // Finish dimensions: to the outside of the wall.
        p.planDims.face = DimensionFace::Finish;
        for (const DimensionString &ds : planDimensionStrings(p, p.activeLevel()))
            if (ds.tier == 2) {
                const double len = distance(ds.points.front(), ds.points.back());
                QVERIFY(std::abs(len - 40 * f - p.defaults.exteriorWallThickness) < 1 ||
                        std::abs(len - 30 * f - p.defaults.exteriorWallThickness) < 1);
            }
        p.planDims.face = DimensionFace::Framing;
        p.planDims.on = false;
        QVERIFY(planDimensionStrings(p, p.activeLevel()).empty());
    }

    void coveredPorch()
    {
        Project p;
        const double f = units::feet(1);
        addLoop(p, {{0, 0}, {40 * f, 0}, {40 * f, 30 * f}, {0, 30 * f}});
        p.roof.enabled = true;
        p.roof.style = RoofStyle::Gable;
        const double t = p.defaults.exteriorWallThickness / 2;
        // A 24' x 8' porch along the front, against the outside face.
        Deck d = p.makeDeck({{8 * f, -t - 8 * f}, {32 * f, -t - 8 * f}, {32 * f, -t}, {8 * f, -t}});
        d.covered = true;
        d.columns = ColumnStyle::Tapered;
        p.addDeck(d);
        const PorchCover pc = porchCover(p, d);
        QVERIFY(pc.valid);
        QCOMPARE(int(pc.columns.size()), 4);  // 24' needs three bays at 10' or less
        QVERIFY(pc.beamBottom - pc.floor >= units::inches(90) - 1);  // headroom
        for (Vec2 c : pc.columns)
            QVERIFY(c.y < -t - 7 * f);                                 // along the open front
        int roofTris = 0;
        Mesh m;
        addPorchCoverToMesh(p, d, m);
        for (const Triangle &tr : m.triangles)
            roofTris += tr.surface == Surface::Roof;
        QCOMPARE(roofTris, 2);
        bool columns = false, rafters = false;
        for (const MaterialLine &l : materialsList(p)) {
            columns |= l.item.startsWith(QStringLiteral("Tapered craftsman column")) && l.quantity == 4;
            rafters |= l.item.contains(QStringLiteral("rafters")) && l.category == QStringLiteral("Covered porches");
        }
        QVERIFY(columns);
        QVERIFY(rafters);
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QVERIFY(back.decks().front().covered);
        QCOMPARE(back.decks().front().columns, ColumnStyle::Tapered);
    }
};

QTEST_GUILESS_MAIN(TestCore)
#include "test_core.moc"
