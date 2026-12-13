// Pole barn (post-frame) layout, materials and files.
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
};

QTEST_GUILESS_MAIN(TestPoleBarn)
#include "test_polebarn.moc"
