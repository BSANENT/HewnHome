// Pole barn (post-frame) layout, materials and files.
#include "openingsizes.h"
#include "polebarn.h"
#include "polebarnmesh.h"

#include <QtTest>

using hewn::Mesh;
using hewn::MeshOptions;
using hewn::Surface;
using hewn::Triangle;
namespace units = hewn::units;
using namespace hewn::barn;
using hewn::units::feet;
using hewn::units::inches;

class TestPoleBarn : public QObject {
    Q_OBJECT
private slots:
    void sidewallPostsAtEveryBay()
    {
        PoleBarn b;  // 30 x 40, no openings
        b.openings.clear();
        b.baySpacing = b.endwallPostSpacing = feet(10);
        const BarnLayout l = layout(b);
        // 5 posts on each sidewall, 2 between the corners on each endwall.
        QCOMPARE(int(l.posts.size()), 14);
        QCOMPARE(l.sidewallPostSpacing, feet(10));
        // Trusses on carriers at 4': 40 / 4 + 1 = 11
        QCOMPARE(l.trussCount, 11);
        QVERIFY(!l.carrierSize.isEmpty());
        QVERIFY(l.warnings.isEmpty());
    }
    void trussesAtPosts()
    {
        PoleBarn b;
        b.openings.clear();
        applyRoofSystemB(b);
        const BarnLayout l = layout(b);
        QCOMPARE(l.trussCount, 6);
        QVERIFY(l.carrierSize.isEmpty());
        QCOMPARE(l.purlinSize, QStringLiteral("2x6"));
    }
    void overheadDoorGetsJambPostsAndHeader()
    {
        PoleBarn b = defaultBarn();  // 12' overhead in the right endwall from 9' to 21'
        b.endwallPostSpacing = feet(10);
        const BarnLayout l = layout(b);
        int right = 0, jambs = 0;
        for (const Post &p : l.posts)
            if (p.wall == Wall::Right) {
                ++right;
                jambs += p.jamb;
                // No post stands in the door.
                QVERIFY(p.center.y < feet(9) || p.center.y > feet(21));
            }
        QCOMPARE(right, 2);
        QCOMPARE(jambs, 2);
        QCOMPARE(int(l.headers.size()), 1);
        QCOMPARE(l.headers[0].height, feet(10));
        // Girts on the right endwall stop at the door below its head.
        for (const Girt &g : l.girts)
            if (g.wall == Wall::Right && g.height < feet(10) - inches(4))
                QVERIFY(g.to <= feet(9) + 1 || g.from >= feet(21) - 1);
    }
    void gableGirtsShortenUpTheGable()
    {
        PoleBarn b;
        b.openings.clear();
        const BarnLayout l = layout(b);
        bool gable = false;
        for (const Girt &g : l.girts)
            if (g.wall == Wall::Left && g.height > b.eaveHeight) {
                gable = true;
                QVERIFY(g.from > 0);
                QVERIFY(g.to < b.width);
            }
        QVERIFY(gable);
    }
    void windowAndWalkDoorAreFramedBetweenPosts()
    {
        PoleBarn b;  // 8' bays, 2x4 girts flat at 24"
        b.openings = {{OpeningKind::Window, Wall::Front, feet(10), inches(36), inches(36), inches(48)},
                      {OpeningKind::WalkDoor, Wall::Back, feet(2), inches(36), inches(80), 0}};
        const BarnLayout l = layout(b);
        int headers = 0, sills = 0, jambs = 0;
        for (const OpeningFrame &f : l.openingFrames) {
            if (f.opening != 0)
                continue;
            QCOMPARE(f.wall, Wall::Front);
            switch (f.role) {
            case FrameRole::Header:
                ++headers;
                QCOMPARE(f.bottom, inches(84));
                // Post to post: the posts stand at 8' and 16' (flat girts lap to their centres).
                QVERIFY(std::abs(f.from - feet(8)) < inches(3));
                QVERIFY(std::abs(f.to - feet(16)) < inches(3));
                break;
            case FrameRole::Sill:
                ++sills;
                QCOMPARE(f.top, inches(48));
                break;
            case FrameRole::Jamb:
                ++jambs;
                QCOMPARE(f.bottom, inches(48));
                QCOMPARE(f.top, inches(84));
                QVERIFY(f.to <= feet(10) + 1 || f.from >= feet(13) - 1);
                break;
            }
        }
        QCOMPARE(headers, 1);
        QCOMPARE(sills, 1);
        QCOMPARE(jambs, 2);
        // No girt crosses the window or its framing between those posts.
        for (const Girt &g : l.girts)
            if (g.wall == Wall::Front && g.to > feet(10) - inches(3.5) + 1 && g.from < feet(13) + inches(3.5) - 1)
                QVERIFY(g.height + inches(3.5) <= inches(48) - inches(3.5) + 1 || g.height >= inches(87.5) - 1);
        // The walk door: a header and two jambs down to the slab, no sill.
        int door = 0;
        for (const OpeningFrame &f : l.openingFrames)
            if (f.opening == 1) {
                ++door;
                QVERIFY(f.role != FrameRole::Sill);
                if (f.role == FrameRole::Jamb)
                    QCOMPARE(f.bottom, 0.0);
            }
        QCOMPARE(door, 3);
        // The materials list counts them.
        bool hs = false, jb = false;
        for (const MaterialLine &m : materials(b)) {
            hs |= m.item.startsWith(QStringLiteral("Window and door headers and sills"));
            jb |= m.item.startsWith(QStringLiteral("Window and door jambs"));
        }
        QVERIFY(hs);
        QVERIFY(jb);
        // An overhead door keeps its jamb posts and built-up header, with no girt-size framing.
        for (const OpeningFrame &f : layout(defaultBarn()).openingFrames)
            QVERIFY(f.wall != Wall::Right);
    }
    void tooWideOpeningWarns()
    {
        PoleBarn b;
        b.openings = {{OpeningKind::Sliding, Wall::Front, feet(35), feet(10), feet(10), 0}};
        QVERIFY(!layout(b).warnings.isEmpty());
    }
    void materialsCoverTheBarn()
    {
        const auto lines = materials(defaultBarn());
        auto find = [&](const QString &start) {
            for (const MaterialLine &m : lines)
                if (m.item.startsWith(start))
                    return m.quantity;
            return 0.0;
        };
        QVERIFY(find(QStringLiteral("Roof panels")) > 0);
        QCOMPARE(find(QStringLiteral("Gable end trusses")), 2.0);
        QCOMPARE(find(QStringLiteral("Common trusses")), 9.0);
        QVERIFY(find(QStringLiteral("Concrete slab")) > 14);  // 30 x 40 x 4" = 14.8 yd
        QVERIFY(find(QStringLiteral("Overhead door")) == 1);
        // 40' plus two 1' gable overhangs at 36" coverage: 14 a side.
        QCOMPARE(find(QStringLiteral("Roof panels")), 28.0);
    }
    void meshHasWallsRoofAndFrame()
    {
        const PoleBarn b = defaultBarn();
        const Mesh finished = barnMesh(b);
        QVERIFY(finished.triangles.size() > 100);
        QVERIFY(finished.max.z > b.eaveHeight);
        bool roof = false;
        for (const Triangle &t : finished.triangles)
            roof = roof || t.surface == Surface::Roof;
        QVERIFY(roof);
        MeshOptions framing;
        framing.framing = true;
        const Mesh frame = barnMesh(b, framing);
        for (const Triangle &t : frame.triangles)
            QVERIFY(t.surface != Surface::Siding);
        QVERIFY(frame.triangles.size() > 500);
    }
    void saveAndOpen()
    {
        PoleBarn b = defaultBarn();
        b.name = QStringLiteral("Shop");
        b.pitch = 6;
        b.mount = PostMount::BracketOnPier;
        b.colors.roof = 0x123456;
        PoleBarn back;
        QString error;
        QVERIFY(fromJson(toJson(b), &back, &error));
        QCOMPARE(back.name, b.name);
        QCOMPARE(back.pitch, 6.0);
        QCOMPARE(int(back.mount), int(PostMount::BracketOnPier));
        QCOMPARE(back.colors.roof, 0x123456u);
        QCOMPARE(back.openings.size(), b.openings.size());
        QCOMPARE(back.openings[0].width, b.openings[0].width);
        QVERIFY(!fromJson("{\"format\":\"hewn\"}", &back, &error));
    }
    void leanToGeometryAndMaterials()
    {
        PoleBarn b;
        b.openings.clear();
        AddOn a;
        a.wall = Wall::Back;
        a.depth = feet(12);
        a.pitch = 3;
        b.addOns.push_back(a);
        const auto gs = addOnGeometry(b);
        QCOMPARE(int(gs.size()), 1);
        const AddOnGeometry &g = gs[0];
        QCOMPARE(g.length, feet(40));
        QCOMPARE(g.high, feet(12) - inches(6));
        QCOMPARE(g.low, g.high - feet(3));
        QCOMPARE(int(g.posts.size()), 6);   // 40' at 8' bays
        QCOMPARE(g.rafterSize, QStringLiteral("2x10"));
        QVERIFY(g.posts[0].y > b.width);
        QCOMPARE(addOnReach(b, Wall::Back), feet(13));
        QCOMPARE(addOnReach(b, Wall::Front), 0.0);
        bool section = false;
        for (const MaterialLine &m : materials(b))
            section |= m.section.contains(QStringLiteral("Lean-to"));
        QVERIFY(section);
        // The 3D model reaches out over the lean-to.
        MeshOptions o;
        const Mesh m = barnMesh(b, o);
        QVERIFY(m.max.y > b.width + feet(12));
    }
    void gablePorchStretchesTheRoof()
    {
        PoleBarn b;
        b.openings.clear();
        int panels = 0;
        for (const MaterialLine &m : materials(b))
            if (m.item.contains(QStringLiteral("Roof panel")))
                panels += int(m.quantity);
        AddOn a;
        a.kind = AddOnKind::GablePorch;
        a.wall = Wall::Right;
        a.depth = feet(10);
        b.addOns.push_back(a);
        QCOMPARE(roofRunRight(b), feet(10) + b.gableOverhang);
        QCOMPARE(roofRunLeft(b), b.gableOverhang);
        const auto gs = addOnGeometry(b);
        QCOMPARE(int(gs[0].posts.size()), 4);  // two on each eave line
        int more = 0;
        for (const MaterialLine &m : materials(b))
            if (m.item.contains(QStringLiteral("Roof panel")))
                more += int(m.quantity);
        QVERIFY(more > panels);
        hewn::barn::AddOn bad = a;
        bad.wall = Wall::Front;
        b.addOns = {bad};
        QVERIFY(!layout(b).warnings.isEmpty());
    }
    void addOnsAndInsulationSave()
    {
        PoleBarn b = defaultBarn();
        AddOn a;
        a.wall = Wall::Left;
        a.from = feet(4);
        a.to = feet(20);
        a.enclosed = true;
        b.addOns.push_back(a);
        b.wallInsulation = WallInsulation::Batts;
        b.ceilingInsulation = CeilingInsulation::BlownOnLiner;
        b.wallLiner = true;
        b.linerHeight = feet(8);
        PoleBarn back;
        QString error;
        QVERIFY(fromJson(toJson(b), &back, &error));
        QCOMPARE(int(back.addOns.size()), 1);
        QCOMPARE(int(back.addOns[0].wall), int(Wall::Left));
        QCOMPARE(back.addOns[0].to, feet(20));
        QVERIFY(back.addOns[0].enclosed);
        QCOMPARE(int(back.wallInsulation), int(WallInsulation::Batts));
        QCOMPARE(int(back.ceilingInsulation), int(CeilingInsulation::BlownOnLiner));
        QVERIFY(back.wallLiner);
        QCOMPARE(back.linerHeight, feet(8));
        bool insulation = false;
        for (const MaterialLine &m : materials(b))
            insulation |= m.section.contains(QStringLiteral("Insulation"));
        QVERIFY(insulation);
    }

    // Moving the front wall out keeps everything on the other walls where it was on the ground.
    void resizeKeepsThingsInPlace()
    {
        PoleBarn b = defaultBarn();
        Partition q;
        q.a = {feet(20), 0};
        q.b = {feet(20), feet(10)};
        b.partitions.push_back(q);
        AddOn a;
        a.wall = Wall::Left;
        a.from = feet(4);
        a.to = feet(16);
        b.addOns.push_back(a);
        const PoleBarn before = b;
        resizeBarn(b, Wall::Front, b.width + feet(4));
        QCOMPARE(b.width, before.width + feet(4));
        for (size_t i = 0; i < b.openings.size(); ++i) {
            const Opening &o = b.openings[i], &was = before.openings[i];
            const hewn::Vec2 c = wallPoint(b, o.wall, o.offset + o.width / 2), c0 = wallPoint(before, was.wall, was.offset + was.width / 2);
            if (o.wall == Wall::Front)
                QCOMPARE(o.offset, was.offset);  // on the wall that moved: same place along it
            else
                QVERIFY2(hewn::distance(c, c0 + hewn::Vec2{0, feet(4)}) < 1, qPrintable(wallName(o.wall)));
        }
        QCOMPARE(b.partitions[0].a.y, feet(4));
        // The lean-to on the left endwall is measured from the back corner, which did not move.
        QCOMPARE(b.addOns[0].from, feet(4));
        resizeBarn(b, Wall::Right, feet(60));
        QCOMPARE(b.length, feet(60));
        QCOMPARE(b.partitions[0].a.x, feet(20));
    }

    void insideWallsAreCountedDrawnAndSaved()
    {
        PoleBarn b = defaultBarn();
        Partition q;
        q.a = {feet(28), 0};
        q.b = {feet(28), feet(14)};
        q.height = feet(8);
        q.finish = PartitionFinish::Drywall;
        q.doorWidth = inches(36);
        q.doorAt = feet(5);
        b.partitions.push_back(q);
        bool studs = false, door = false, drywall = false;
        for (const MaterialLine &m : materials(b)) {
            if (m.section != QLatin1String("Inside walls"))
                continue;
            studs |= m.item.startsWith(QLatin1String("Studs, 2x4")) && m.quantity >= 11;
            door |= m.item.contains(QLatin1String("3068"));
            drywall |= m.item.startsWith(QLatin1String("Drywall"));
        }
        QVERIFY(studs);
        QVERIFY(door);
        QVERIFY(drywall);
        const size_t without = barnMesh(defaultBarn()).triangles.size();
        QVERIFY(barnMesh(b).triangles.size() > without);
        MeshOptions framing;
        framing.framing = true;
        QVERIFY(barnMesh(b, framing).triangles.size() > barnMesh(defaultBarn(), framing).triangles.size());
        PoleBarn back;
        QString error;
        QVERIFY(fromJson(toJson(b), &back, &error));
        QCOMPARE(back.partitions.size(), size_t(1));
        QCOMPARE(back.partitions[0].finish, PartitionFinish::Drywall);
        QCOMPARE(back.partitions[0].doorWidth, inches(36));
        QCOMPARE(back.partitions[0].b.y, feet(14));
        QCOMPARE(toJson(back), toJson(b));
    }

    void standardAndTypedSizes()
    {
        using hewn::parseOpeningSize;
        auto is = [](const QString &t, double w, double h) {
            const auto s = parseOpeningSize(t);
            return s && std::abs(s->first - w) < 0.01 && std::abs(s->second - h) < 0.01;
        };
        QVERIFY(is(QStringLiteral("3050"), feet(3), feet(5)));
        QVERIFY(is(QStringLiteral("2868"), feet(2) + inches(8), feet(6) + inches(8)));
        QVERIFY(is(QStringLiteral("9x7"), feet(9), feet(7)));
        QVERIFY(is(QStringLiteral("16 X 8"), feet(16), feet(8)));
        QVERIFY(is(QStringLiteral("36x80"), inches(36), inches(80)));
        QVERIFY(is(QStringLiteral("12' x 14'"), feet(12), feet(14)));
        QVERIFY(is(QStringLiteral("3' 6\" x 6' 8\""), inches(42), inches(80)));
        QVERIFY(is(QStringLiteral("3050  (3' 0\" x 5' 0\")"), feet(3), feet(5)));
        QVERIFY(!parseOpeningSize(QStringLiteral("wide")));
        QVERIFY(!parseOpeningSize(QStringLiteral("12")));
        QCOMPARE(hewn::sizeName(inches(36), inches(80)), QStringLiteral("3068"));
        QCOMPARE(hewn::sizeName(feet(9), feet(7), false), QStringLiteral("9' x 7'"));
        QCOMPARE(hewn::sizeName(feet(16), feet(7)), QStringLiteral("16' x 7'"));
        for (auto f : {hewn::SizeFamily::HouseDoor, hewn::SizeFamily::GarageDoor, hewn::SizeFamily::HouseWindow, hewn::SizeFamily::BarnOverhead,
                       hewn::SizeFamily::BarnSliding, hewn::SizeFamily::BarnWalkDoor, hewn::SizeFamily::BarnWindow})
            for (const hewn::StandardSize &s : hewn::standardSizes(f)) {
                const auto back = parseOpeningSize(s.label);
                QVERIFY2(back && std::abs(back->first - s.width) < 0.01 && std::abs(back->second - s.height) < 0.01, qPrintable(s.label));
            }
        QCOMPARE(steelColorName(0x7a1f1f), QStringLiteral("Barn Red"));
        QVERIFY(steelColorName(0x123456).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestPoleBarn)
#include "test_polebarn.moc"
