// Closets, built-ins and fireplaces, wall openings, ceilings and copying a
// floor up: each built, saved and loaded, meshed and counted.
#include "builtins.h"
#include "ceiling.h"
#include "planset.h"
#include "floorcopy.h"
#include "interior.h"
#include "materials.h"
#include "mesh.h"
#include "model.h"
#include "roof.h"
#include "schedule.h"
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

    void reachInClosetGetsOneShelfAndRod()
    {
        Project p;
        // A bedroom 12' x 12' and a 2' x 6' closet drawn across its back wall, wall to wall... of its own.
        const Polygon bed{{0, 0}, {ft(12), 0}, {ft(12), ft(12)}, {0, ft(12)}};
        for (size_t i = 0; i < bed.size(); ++i)
            p.addWall(p.makeWall(bed[i], bed[(i + 1) % bed.size()]));
        p.addRoom(p.makeRoom(bed, QStringLiteral("Bedroom")));
        const Polygon rect{{ft(3), ft(10)}, {ft(9), ft(10)}, {ft(9), ft(12)}, {ft(3), ft(12)}};
        const Id id = addCloset(p, rect);
        QVERIFY(id);
        const Room *closetRoom = p.room(id);
        QCOMPARE(closetRoom->name, QStringLiteral("Closet"));
        QCOMPARE(closetRoom->type, RoomType::Closet);
        // A bifold door in the front wall, facing the bedroom.
        int bifolds = 0;
        for (const Opening &o : p.openings())
            bifolds += o.doorStyle == DoorStyle::Bifold ? 1 : 0;
        QCOMPARE(bifolds, 1);
        std::vector<const Fixture *> fits;
        for (const Fixture &f : p.fixtures())
            if (isClosetFitting(f.kind))
                fits.push_back(&f);
        QCOMPARE(int(fits.size()), 1);
        QCOMPARE(fits.front()->kind, FixtureKind::ClosetShelfRod);
        QVERIFY(fits.front()->width > ft(5) && fits.front()->width < ft(6));
        QVERIFY(fits.front()->facing.y < -0.99);  // backed on the outside wall, facing the door
        // The bedroom no longer counts the closet's floor.
        double total = 0;
        for (const Room &r : p.rooms())
            total += r.area();
        QVERIFY(std::abs(total - ft(12) * ft(12)) < ft(1) * ft(1));
        VERIFY_VALID(p);
    }

    void walkInClosetKeepsAnAisle()
    {
        Project p;
        const Polygon outline{{0, 0}, {ft(20), 0}, {ft(20), ft(20)}, {0, ft(20)}};
        for (size_t i = 0; i < outline.size(); ++i)
            p.addWall(p.makeWall(outline[i], outline[(i + 1) % outline.size()]));
        p.addRoom(p.makeRoom(outline, QStringLiteral("Bedroom")));
        // 6' wide, 8' deep in the corner: too narrow for both sides, so the back and one side.
        const Id id = addCloset(p, {{ft(14), ft(12)}, {ft(20), ft(12)}, {ft(20), ft(20)}, {ft(14), ft(20)}});
        QVERIFY(id);
        QCOMPARE(p.room(id)->name, QStringLiteral("Walk-in closet"));
        int runs = 0, doubles = 0;
        for (const Fixture &f : p.fixtures())
            if (isClosetFitting(f.kind)) {
                ++runs;
                doubles += f.kind == FixtureKind::ClosetDoubleRod ? 1 : 0;
                QVERIFY(containsPoint(p.room(id)->boundary, f.position));
            }
        QCOMPARE(runs, 2);
        QCOMPARE(doubles, 1);
        int hinged = 0;
        for (const Opening &o : p.openings())
            hinged += o.doorStyle == DoorStyle::Hinged ? 1 : 0;
        QCOMPARE(hinged, 1);
        // An L-shaped bedroom is left around it.
        const Room *bed = nullptr;
        for (const Room &r : p.rooms())
            if (r.name == QStringLiteral("Bedroom"))
                bed = &r;
        QVERIFY(bed);
        QCOMPARE(int(bed->boundary.size()), 6);
        QVERIFY(std::abs(bed->area() - (ft(20) * ft(20) - ft(6) * ft(8))) < ft(1));
        // Wider, shelving goes on both sides and the back.
        Project q;
        const Polygon big{{0, 0}, {ft(8), 0}, {ft(8), ft(10)}, {0, ft(10)}};
        const Id id2 = addCloset(q, big, ClosetStyle::WalkIn);
        QVERIFY(id2);
        QCOMPARE(int(fitClosetShelving(q, *q.room(id2), ClosetStyle::WalkIn).size()), 3);
        QCOMPARE(refitClosetShelving(q, id2, ClosetStyle::ReachIn), 1);
        VERIFY_VALID(p);
        VERIFY_VALID(q);
    }

    void fireplacesAndBuiltInsShowEverywhere()
    {
        Project p = box();
        const Wall &back = p.walls()[2];  // the back wall, y = 28'
        Fixture fp = p.makeFixture(FixtureKind::FireplaceChase, {ft(10), ft(28) - back.thickness / 2 - in(2)}, {0, -1});
        p.addFixture(fp);
        Fixture inner = p.makeFixture(FixtureKind::Fireplace, {ft(4), ft(28) - back.thickness / 2 - in(12)}, {0, -1});
        p.addFixture(inner);
        p.addFixture(p.makeFixture(FixtureKind::BuiltInBookcase, {ft(15), ft(28) - back.thickness / 2 - in(7)}, {0, -1}));
        p.addFixture(p.makeFixture(FixtureKind::BuiltInBench, {ft(10), back.thickness / 2 + in(9)}, {0, 1}));
        p.roof.enabled = true;
        p.roof.style = RoofStyle::Gable;

        const FireplaceParts parts = fireplaceParts(p, fp);
        QCOMPARE(int(parts.chase.size()), 4);
        QCOMPARE(int(parts.hearth.size()), 4);
        QVERIFY(parts.chase[0].y > ft(28));                     // outside the back wall
        QVERIFY(parts.chaseTop > p.defaults.wallHeight + ft(2));  // up through the roof
        QVERIFY(parts.hearth[2].y < fp.position.y - in(15));   // 16" out into the room
        QVERIFY(fireplaceParts(p, inner).chase.empty());

        const Mesh mesh = buildMesh(p);
        QVERIFY(!mesh.empty());
        for (const Triangle &t : mesh.triangles)
            for (const Vec3 &v : t.p)
                QVERIFY(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z));
        QVERIFY(mesh.max.z >= parts.chaseTop - 1);

        QStringList items;
        for (const MaterialLine &l : materialsList(p))
            items << l.item;
        const QString all = items.join(QLatin1Char('|'));
        QVERIFY(all.contains(QStringLiteral("Direct-vent gas fireplace")));
        QVERIFY(all.contains(QStringLiteral("Chase cap, metal")));
        QVERIFY(all.contains(QStringLiteral("Hearth, stone or tile")));
        QVERIFY(all.contains(QStringLiteral("Built-in bookcase, 36\" wide x 84\"")));
        QVERIFY(all.contains(QStringLiteral("Built-in bench, 48\" wide")));
        QVERIFY(!all.contains(QStringLiteral("Fireplace, 60")));  // not also counted as a cabinet

        bool fireplaceDrawn = false;
        for (const InteriorElevation &e : interiorElevations(p))
            for (const ElevText &t : e.texts)
                fireplaceDrawn |= t.text == QStringLiteral("FIREPLACE");
        QVERIFY(fireplaceDrawn);

        Project back2;
        QVERIFY(fromJson(toJson(p), back2));
        int kinds = 0;
        for (const Fixture &f : back2.fixtures())
            kinds += isFireplace(f.kind) || isBuiltIn(f.kind) ? 1 : 0;
        QCOMPARE(kinds, 4);
        VERIFY_VALID(p);
    }

    void doorlessOpenings()
    {
        Project p = box();
        const Wall inner = p.walls()[4];
        QCOMPARE(inner.kind, WallKind::Interior);
        auto put = [&](DoorStyle st, double at) {
            Opening o = p.makeOpening(inner.id, OpeningKind::Door, at);
            o.width = typicalWidth(o.doorStyle);
            setDoorStyle(o, st, p.defaults);
            p.addOpening(o);
            return o;
        };
        const Opening cased = put(DoorStyle::Cased, ft(10));
        const Opening pass = put(DoorStyle::PassThrough, ft(16));
        const Opening niche = put(DoorStyle::Niche, ft(22));
        QCOMPARE(cased.width, in(48));
        QCOMPARE(openingBottom(cased), 0.0);
        QCOMPARE(pass.sill, in(36));
        QCOMPARE(openingBottom(pass), in(36));
        QCOMPARE(pass.sill + pass.height, in(80));
        QCOMPARE(niche.sill, in(48));
        QVERIFY(nicheDepth(inner) > in(2) && nicheDepth(inner) < inner.thickness);
        // Back to a door: the floor again.
        Opening back = pass;
        setDoorStyle(back, DoorStyle::Hinged, p.defaults);
        QCOMPARE(back.sill, 0.0);
        QCOMPARE(back.height, p.defaults.doorHeight);

        // Not on the door schedule; on the materials list as trim, not doors.
        for (const ScheduleEntry &e : doorSchedule(p))
            QVERIFY(!e.type.contains(QStringLiteral("Cased")) && !e.type.contains(QStringLiteral("Niche")));
        QStringList items, doors;
        for (const MaterialLine &l : materialsList(p)) {
            items << l.item;
            if (l.category == QStringLiteral("Doors and windows"))
                doors << l.item;
        }
        QVERIFY(items.contains(QStringLiteral("Cased opening, 48\" x 80\"")));
        QVERIFY(items.contains(QStringLiteral("Pass-through, 36\" x 44\"")));
        QVERIFY(items.contains(QStringLiteral("Wall niche, 14 1/2\" x 24\"")));
        QVERIFY(!doors.join(QLatin1Char('|')).contains(QStringLiteral("Cased")));

        // In 3D the wall closes behind the niche and below the pass-through.
        const Mesh mesh = buildMesh(p);
        const Vec2 dir = (inner.end - inner.start).normalized();
        auto wallAt = [&](double along, double z) {
            const Vec2 c = inner.start + dir * along;
            for (const Triangle &t : mesh.triangles) {
                if (t.surface != Surface::Wall || std::abs(t.normal.z) > 0.1)
                    continue;
                double x0 = 1e18, x1 = -1e18, y0 = 1e18, y1 = -1e18, z0 = 1e18, z1 = -1e18;
                for (const Vec3 &v : t.p) {
                    x0 = std::min(x0, v.x), x1 = std::max(x1, v.x), y0 = std::min(y0, v.y), y1 = std::max(y1, v.y);
                    z0 = std::min(z0, v.z), z1 = std::max(z1, v.z);
                }
                if (c.x >= x0 - inner.thickness && c.x <= x1 + inner.thickness && c.y >= y0 - 1 && c.y <= y1 + 1 && z >= z0 && z <= z1)
                    return true;
            }
            return false;
        };
        QVERIFY(wallAt(ft(22), in(60)));   // the back of the niche
        QVERIFY(wallAt(ft(16), in(20)));   // under the pass-through
        QVERIFY(!wallAt(ft(16), in(60)));  // through the pass-through
        QVERIFY(!wallAt(ft(10), in(40)));  // through the cased opening

        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        int found = 0;
        for (const Opening &o : loaded.openings())
            found += isDoorless(o.doorStyle) ? 1 : 0;
        QCOMPARE(found, 3);
        VERIFY_VALID(p);
    }

    void cofferedAndBeamedCeilings()
    {
        Project p;
        const Polygon o{{0, 0}, {ft(16), 0}, {ft(16), ft(12)}, {0, ft(12)}};
        for (size_t i = 0; i < o.size(); ++i)
            p.addWall(p.makeWall(o[i], o[(i + 1) % o.size()]));
        Room r = p.makeRoom(o, QStringLiteral("Dining"));
        r.ceiling = CeilingKind::Coffered;
        r.beamSpacing = ft(4);
        p.addRoom(r);
        CeilingShape c = roomCeiling(p, r);
        // 16' x 12' at 4': three beams one way, two the other, and four round the edge.
        int coffers = 0;
        for (const CeilingBeam &b : c.beams) {
            coffers += b.coffer ? 1 : 0;
            QCOMPARE(b.a.z, p.defaults.wallHeight);
        }
        QCOMPARE(coffers, 3 + 2 + 4);
        QVERIFY(std::abs(ceilingBeamLength(c, true) - (3 * ft(12) + 2 * ft(16) + 2 * (ft(16) + ft(12)))) < ft(2));
        QVERIFY(ceilingNote(p, r).startsWith(QStringLiteral("Coffered ceiling")));

        // A vault with beams across: each runs up to the ridge and back down, plus the ridge beam.
        r.ceiling = CeilingKind::Vaulted;
        r.beams = CeilingBeams::Across;
        r.vaultPitch = 6;
        p.replaceRoom(r);
        c = roomCeiling(p, r);
        int sloped = 0, level = 0;
        for (const CeilingBeam &b : c.beams) {
            QVERIFY(!b.coffer);
            if (std::abs(b.a.z - b.b.z) > 1)
                ++sloped;
            else
                ++level;
            QVERIFY(std::max(b.a.z, b.b.z) <= p.defaults.wallHeight + c.high - c.low + 1);
        }
        QCOMPARE(sloped, 2 * 3);
        QCOMPARE(level, 1);

        // Flat with beams along: level beams the long way.
        r.ceiling = CeilingKind::Flat;
        r.beams = CeilingBeams::Along;
        p.replaceRoom(r);
        c = roomCeiling(p, r);
        QCOMPARE(int(c.beams.size()), 2);
        for (const CeilingBeam &b : c.beams)
            QVERIFY(std::abs(b.a.y - b.b.y) < 1);  // along the 16' sides

        // Shown in 3D, counted, saved and loaded, and the plan set gets a ceiling plan.
        r.ceiling = CeilingKind::Coffered;
        p.replaceRoom(r);
        const Mesh mesh = buildMesh(p);
        int trim = 0;
        for (const Triangle &t : mesh.triangles)
            trim += t.surface == Surface::Trim && t.p[0].z > p.defaults.wallHeight - r.beamDepth - 1 ? 1 : 0;
        QVERIFY(trim >= 12 * coffers);
        QStringList items;
        for (const MaterialLine &l : materialsList(p))
            items << l.item;
        QVERIFY(items.contains(QStringLiteral("Coffer beams, 2x4 framed and wrapped")));
        Project back;
        QVERIFY(fromJson(toJson(p), back));
        QCOMPARE(back.rooms().front().ceiling, CeilingKind::Coffered);
        QCOMPARE(back.rooms().front().beams, CeilingBeams::Along);
        QCOMPARE(back.rooms().front().beamSpacing, ft(4));
        bool ceilingSheet = false;
        for (const NumberedSheet &n : numberedSheets(p))
            ceilingSheet |= n.sheet.kind == SheetKind::Ceiling;
        QVERIFY(ceilingSheet);
        VERIFY_VALID(p);
    }

    void closetMaterials()
    {
        Project p;
        const Id id = addCloset(p, {{0, 0}, {ft(8), 0}, {ft(8), ft(10)}, {0, ft(10)}}, ClosetStyle::WalkIn);
        QVERIFY(id);
        double shelf = 0, rod = 0;
        for (const MaterialLine &l : materialsList(p)) {
            if (l.item.startsWith(QStringLiteral("Closet shelf, ")))
                shelf = l.quantity;
            if (l.item.startsWith(QStringLiteral("Closet rod")))
                rod = l.quantity;
        }
        QVERIFY(shelf > 15 && shelf < 30);
        QVERIFY(rod > shelf);  // the double-hang side has two rods under one shelf
    }
};

QTEST_GUILESS_MAIN(TestInteriors)
#include "test_interiors.moc"
