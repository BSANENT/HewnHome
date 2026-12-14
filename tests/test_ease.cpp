// "Make the app easier" helpers in the core: sums in length boxes, select
// similar and plain-words counts of a selection.
#include "similar.h"
#include "units.h"

#include <QtTest>

using namespace hewn;

class TestEase : public QObject {
    Q_OBJECT

private slots:
    void lengthSums_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<double>("mm");
        QTest::newRow("plus") << "12' 6\" + 3'" << units::feet(15.5);
        QTest::newRow("spaced minus") << "14' - 6\"" << units::feet(13.5);
        QTest::newRow("hyphen is one length") << "12'-6\"" << units::feet(12.5);
        QTest::newRow("divide") << "10'/2" << units::feet(5);
        QTest::newRow("divide fraction") << "5' 6 1/2\" / 2" << (units::feet(5) + units::inches(6.5)) / 2;
        QTest::newRow("times after") << "2' 6\" * 3" << units::feet(7.5);
        QTest::newRow("times before") << "3 * 2' 6\"" << units::feet(7.5);
        QTest::newRow("several") << "10' + 2' + 6\"" << units::feet(12.5);
        QTest::newRow("mixed") << "10' + 2' * 2 - 1'" << units::feet(13);
        QTest::newRow("equals") << "= 8' + 1'" << units::feet(9);
        QTest::newRow("metric") << "3.5m + 200mm" << 3700.0;
        QTest::newRow("inches only") << "36\" + 1 1/2\"" << units::inches(37.5);
        QTest::newRow("plain still works") << "12' 6 1/2\"" << units::feet(12) + units::inches(6.5);
    }
    void lengthSums()
    {
        QFETCH(QString, text);
        QFETCH(double, mm);
        const auto parsed = units::parseLength(text);
        QVERIFY2(parsed.has_value(), qPrintable(text));
        QVERIFY2(qAbs(*parsed - mm) < 1e-6, qPrintable(QStringLiteral("%1 -> %2").arg(text).arg(*parsed)));
    }
    void lengthSumsRejectJunk()
    {
        for (const char *bad : {"12' +", "+", "10'/0", "3' * 2'", "abc + 2'", "1'//2"})
            QVERIFY2(!units::parseLength(QString::fromLatin1(bad)).has_value(), bad);
    }
    void lengthChange()
    {
        const double cur = units::feet(10);
        QCOMPARE(*units::parseLengthChange(QStringLiteral("+6\""), cur), units::feet(10.5));
        QCOMPARE(*units::parseLengthChange(QStringLiteral("-1'"), cur), units::feet(9));
        QCOMPARE(*units::parseLengthChange(QStringLiteral("8'"), cur), units::feet(8));
        QCOMPARE(*units::parseLengthChange(QStringLiteral("+ 1' + 6\""), cur), units::feet(11.5));
        QVERIFY(!units::parseLengthChange(QStringLiteral("+"), cur).has_value());
    }

    void similarWallsAndOpenings()
    {
        Project p;
        auto wall = [&](Vec2 a, Vec2 b, WallKind kind) {
            Wall w = p.makeWall(a, b, kind);
            p.addWall(w);
            return w.id;
        };
        const Id e1 = wall({0, 0}, {6000, 0}, WallKind::Exterior);
        const Id e2 = wall({6000, 0}, {6000, 4000}, WallKind::Exterior);
        const Id i1 = wall({3000, 0}, {3000, 4000}, WallKind::Interior);
        auto opening = [&](Id w, OpeningKind kind, double offset, double width) {
            Opening o = p.makeOpening(w, kind, offset);
            o.width = width;
            p.addOpening(o);
            return o.id;
        };
        const Id w1 = opening(e1, OpeningKind::Window, 1000, units::inches(36));
        const Id w2 = opening(e2, OpeningKind::Window, 2000, units::inches(36));
        const Id w3 = opening(e1, OpeningKind::Window, 4000, units::inches(48));
        const Id d1 = opening(i1, OpeningKind::Door, 2000, units::inches(32));

        auto has = [](const std::vector<Id> &ids, Id id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
        const auto walls = similarItems(p, {e1});
        QVERIFY(has(walls, e1) && has(walls, e2) && !has(walls, i1));
        const auto windows = similarItems(p, {w1});
        QVERIFY(has(windows, w1) && has(windows, w2) && !has(windows, w3) && !has(windows, d1));
        // Seeds of two kinds bring both kinds.
        const auto both = similarItems(p, {i1, w3});
        QVERIFY(has(both, i1) && has(both, w3) && !has(both, e1) && !has(both, w1));

        QCOMPARE(describeItems(p, {e1, e2}), QStringLiteral("2 walls"));
        QCOMPARE(describeItems(p, {e1, w1, w2, d1}), QStringLiteral("1 wall, 1 door and 2 windows"));
        QCOMPARE(describeItems(p, {d1}), QStringLiteral("1 door"));
    }
};

QTEST_GUILESS_MAIN(TestEase)
#include "test_ease.moc"
