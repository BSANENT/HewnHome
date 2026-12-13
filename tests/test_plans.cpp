// Whole-plan checks: every starter template and a spread of generated houses
// (rectangles, L, T and U shapes, one and two storeys, every roof style) are
// built, checked for broken references, saved and loaded, meshed and roofed.
// These catch the regressions that unit tests of one function miss: trusses
// skipped on one wing, stairs lost on a floor, a NaN that turns the 3D white.
#include "materials.h"
#include "mesh.h"
#include "model.h"
#include "roof.h"
#include "serialization.h"
#include "stairs.h"
#include "templates.h"
#include "units.h"
#include "validate.h"

#include <QElapsedTimer>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>

using namespace hewn;

namespace {

QString describe(const QStringList &problems) { return problems.join(QStringLiteral("\n  ")); }

#define VERIFY_VALID(project)                                                                 \
    do {                                                                                      \
        const QStringList problems_ = validateProject(project);                               \
        if (!problems_.isEmpty())                                                             \
            QFAIL(qPrintable(QStringLiteral("plan is broken:\n  ") + describe(problems_)));  \
    } while (0)

QByteArray jsonBytes(const Project &p) { return QJsonDocument(toJson(p)).toJson(QJsonDocument::Indented); }

// Walls (exterior, closed, counter-clockwise) and one room around a polygon.
void addHouse(Project &p, const Polygon &outline, Id level)
{
    for (size_t i = 0; i < outline.size(); ++i) {
        Wall w = p.makeWall(outline[i], outline[(i + 1) % outline.size()]);
        w.level = level;
        p.addWall(w);
    }
    Room r = p.makeRoom(outline, QStringLiteral("Living"));
    r.level = level;
    p.addRoom(r);
}

Polygon rotated(const Polygon &poly, double degrees)
{
    const double a = degrees * M_PI / 180, c = std::cos(a), s = std::sin(a);
    Polygon out;
    for (Vec2 v : poly)
        out.push_back({v.x * c - v.y * s, v.x * s + v.y * c});
    return out;
}

double ft(double f) { return units::feet(f); }

struct Footprint {
    const char *name;
    Polygon outline;
};

std::vector<Footprint> footprints()
{
    return {
        {"rect 40x28", {{0, 0}, {ft(40), 0}, {ft(40), ft(28)}, {0, ft(28)}}},
        {"rect 24x24", {{0, 0}, {ft(24), 0}, {ft(24), ft(24)}, {0, ft(24)}}},
        {"narrow 60x16", {{0, 0}, {ft(60), 0}, {ft(60), ft(16)}, {0, ft(16)}}},
        {"L", {{0, 0}, {ft(48), 0}, {ft(48), ft(24)}, {ft(24), ft(24)}, {ft(24), ft(44)}, {0, ft(44)}}},
        {"L offset wing", {{0, 0}, {ft(40), 0}, {ft(40), ft(26)}, {ft(30), ft(26)}, {ft(30), ft(40)}, {ft(14), ft(40)}, {ft(14), ft(26)}, {0, ft(26)}}},
        {"T", {{0, 0}, {ft(50), 0}, {ft(50), ft(24)}, {ft(33), ft(24)}, {ft(33), ft(44)}, {ft(17), ft(44)}, {ft(17), ft(24)}, {0, ft(24)}}},
        {"U", {{0, 0}, {ft(50), 0}, {ft(50), ft(40)}, {ft(36), ft(40)}, {ft(36), ft(20)}, {ft(14), ft(20)}, {ft(14), ft(40)}, {0, ft(40)}}},
        {"jogged", {{0, 0}, {ft(36), 0}, {ft(36), ft(4)}, {ft(44), ft(4)}, {ft(44), ft(30)}, {0, ft(30)}}},
    };
}

Project houseFrom(const Polygon &outline, int storeys, RoofStyle style, RoofFraming framing)
{
    Project p;
    addHouse(p, outline, p.activeLevel());
    for (int i = 1; i < storeys; ++i) {
        const Id up = p.addLevelAbove();
        addHouse(p, outline, up);
    }
    p.roof.enabled = true;
    p.roof.style = style;
    p.roof.framing = framing;
    return p;
}

bool finite(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

void verifyMesh(const Mesh &m, const char *what)
{
    QVERIFY2(!m.empty(), what);
    for (const Triangle &t : m.triangles) {
        for (const Vec3 &v : t.p)
            if (!finite(v))
                QFAIL(qPrintable(QStringLiteral("%1: a 3D point is not a number").arg(QLatin1String(what))));
        if (!finite(t.normal))
            QFAIL(qPrintable(QStringLiteral("%1: a normal is not a number (shading goes white)").arg(QLatin1String(what))));
    }
    QVERIFY2(finite(m.min) && finite(m.max), what);
    // The house is a few dozen metres at most; a huge box means a stray point.
    QVERIFY2(m.max.x - m.min.x < 200000 && m.max.y - m.min.y < 200000 && m.max.z - m.min.z < 50000, what);
}

double distanceToSegment(Vec2 p, Vec2 a, Vec2 b) { return distance(p, closestPointOnSegment(p, a, b)); }

} // namespace

class TestPlans : public QObject {
    Q_OBJECT
private slots:
    void templates_data()
    {
        QTest::addColumn<int>("kind");
        for (const TemplateInfo &t : starterTemplates())
            QTest::newRow(qPrintable(t.name)) << int(t.kind);
    }

    // Every starter template is sound, round-trips through a file unchanged,
    // and builds a finite 3D model and a roof.
    void templates()
    {
        QFETCH(int, kind);
        Project p = buildTemplate(StarterTemplate(kind));
        VERIFY_VALID(p);

        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("t.hewn"));
        QString error;
        QVERIFY2(saveProject(p, path, &error), qPrintable(error));
        Project loaded;
        QVERIFY2(loadProject(path, loaded, &error), qPrintable(error));
        VERIFY_VALID(loaded);
        QCOMPARE(jsonBytes(loaded), jsonBytes(p));
        QCOMPARE(loaded.stairs().size(), p.stairs().size());
        QCOMPARE(loaded.walls().size(), p.walls().size());

        verifyMesh(buildMesh(p), "finished");
        MeshOptions framing;
        framing.framing = true;
        verifyMesh(buildMesh(p, 0, framing), "framing");
        for (const Level &l : p.levels())
            verifyMesh(buildMesh(p, l.id), "up to a floor");

        if (p.roof.enabled) {
            const RoofModel roof = buildRoof(p);
            QVERIFY(roof.valid());
            QVERIFY(roof.ridgeHeight >= roof.eaveHeight);
        }
        QVERIFY(!materialsList(p).empty());
    }

    // Stairs stay put whichever floor is active, and survive a save and load:
    // they used to vanish from the plan after switching floors.
    void stairsSurviveFloorSwitchAndSave()
    {
        Project p = buildTemplate(StarterTemplate::TwoStory);
        QVERIFY(!p.stairs().empty());
        QVERIFY(p.levels().size() >= 2);
        const size_t count = p.stairs().size();
        const Id stairLevel = p.stairs().front().level;
        QVERIFY(levelAbove(p, stairLevel));
        QVERIFY(!floorOpenings(p, levelAbove(p, stairLevel)->id).empty());

        for (const Level &l : p.levels()) {
            p.setActiveLevel(l.id);
            QCOMPARE(p.stairs().size(), count);
        }
        p.setActiveLevel(p.levels().back().id);
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QCOMPARE(loaded.stairs().size(), count);
        QCOMPARE(loaded.stairs().front().level, stairLevel);

        int stairTriangles = 0;
        for (const Triangle &t : buildMesh(loaded).triangles)
            stairTriangles += t.surface == Surface::Stair;
        QVERIFY2(stairTriangles > 0, "the stairs are missing from 3D");
    }

    void generatedHouses_data()
    {
        QTest::addColumn<Polygon>("outline");
        QTest::addColumn<int>("storeys");
        QTest::addColumn<int>("style");
        QTest::addColumn<int>("framing");
        for (const Footprint &f : footprints())
            for (int storeys : {1, 2})
                for (int style = 0; style <= int(kLastRoofStyle); ++style)
                    for (int framing : {int(RoofFraming::Trusses), int(RoofFraming::Rafters)})
                        for (double turn : {0.0, 90.0, 30.0}) {
                            const QString name = QStringLiteral("%1, %2 storey, %3, %4, %5°")
                                                     .arg(QLatin1String(f.name)).arg(storeys)
                                                     .arg(roofStyleName(RoofStyle(style)))
                                                     .arg(framing == int(RoofFraming::Trusses) ? "trusses" : "rafters")
                                                     .arg(turn);
                            QTest::newRow(qPrintable(name)) << rotated(f.outline, turn) << storeys << style << framing;
                        }
    }

    // Every footprint, with every roof style, gets a roof that covers the
    // whole house, a finite 3D model, and framing members everywhere under
    // the roof with no gaps wider than the spacing.
    void generatedHouses()
    {
        QFETCH(Polygon, outline);
        QFETCH(int, storeys);
        QFETCH(int, style);
        QFETCH(int, framing);
        Project p = houseFrom(outline, storeys, RoofStyle(style), RoofFraming(framing));
        VERIFY_VALID(p);

        const RoofModel roof = buildRoof(p);
        QVERIFY2(roof.valid(), "no roof");
        QVERIFY(std::isfinite(roof.ridgeHeight) && roof.ridgeHeight >= roof.eaveHeight - 1);
        for (const RoofFace &f : roof.faces)
            for (const Vec3 &v : f.outline)
                QVERIFY2(finite(v), "a roof corner is not a number");

        // The roof covers every point inside the walls.
        const Polygon walls = exteriorOutline(p, roofLevel(p));
        QVERIFY(walls.size() >= 3);
        const Vec2 lo = {std::min_element(walls.begin(), walls.end(), [](Vec2 a, Vec2 b) { return a.x < b.x; })->x,
                         std::min_element(walls.begin(), walls.end(), [](Vec2 a, Vec2 b) { return a.y < b.y; })->y};
        const Vec2 hi = {std::max_element(walls.begin(), walls.end(), [](Vec2 a, Vec2 b) { return a.x < b.x; })->x,
                         std::max_element(walls.begin(), walls.end(), [](Vec2 a, Vec2 b) { return a.y < b.y; })->y};
        const double step = ft(2);
        int uncovered = 0, inside = 0;
        std::vector<Vec2> samples;
        for (double x = lo.x + step / 2; x < hi.x; x += step)
            for (double y = lo.y + step / 2; y < hi.y; y += step) {
                const Vec2 pt{x, y};
                if (!containsPoint(walls, pt))
                    continue;
                ++inside;
                double z = 0;
                if (!roofHeightAt(roof, pt, z) || !std::isfinite(z))
                    ++uncovered;
                // Away from the walls, for the framing check below.
                bool nearEdge = false;
                for (size_t i = 0; i < walls.size() && !nearEdge; ++i)
                    nearEdge = distanceToSegment(pt, walls[i], walls[(i + 1) % walls.size()]) < ft(3);
                if (!nearEdge)
                    samples.push_back(pt);
            }
        QVERIFY(inside > 0);
        QVERIFY2(uncovered == 0, qPrintable(QStringLiteral("%1 of %2 points inside the walls have no roof over them").arg(uncovered).arg(inside)));

        verifyMesh(buildMesh(p), "finished");
        MeshOptions fo;
        fo.framing = true;
        verifyMesh(buildMesh(p, 0, fo), "framing");

        // Members: no point under a sloped roof is further than one spacing
        // from a truss or rafter. A skipped truss leaves a gap twice as wide.
        if (RoofStyle(style) == RoofStyle::Flat)
            return;
        const std::vector<RoofMember> members = roofMembers(roof, RoofFraming(framing));
        QVERIFY2(!members.empty(), "no trusses or rafters");
        const double spacing = roofMemberSpacing(RoofFraming(framing));
        for (const RoofMember &m : members) {
            QVERIFY(std::isfinite(m.length) && m.length > 0);
        }
        int gaps = 0;
        Vec2 firstGap;
        for (Vec2 pt : samples) {
            double best = 1e18;
            for (const RoofMember &m : members)
                best = std::min(best, distanceToSegment(pt, m.a, m.b));
            if (best > spacing * 1.05) {
                if (!gaps)
                    firstGap = pt;
                ++gaps;
            }
        }
        QVERIFY2(gaps == 0, qPrintable(QStringLiteral("%1 of %2 points under the roof are more than %3\" from any member (first at %4, %5 ft)")
                                           .arg(gaps).arg(samples.size()).arg(spacing / 25.4).arg(firstGap.x / 304.8, 0, 'f', 1).arg(firstGap.y / 304.8, 0, 'f', 1)));
    }

    // A long, many-room two-storey plan builds its 3D model and materials in
    // reasonable time. The limits are generous: they catch a slip into
    // quadratic or worse, not a few per cent.
    void largePlanPerformance()
    {
        Project p;
        const int across = 8, down = 5;
        const double room = ft(12);
        for (int storey = 0; storey < 2; ++storey) {
            const Id level = storey == 0 ? p.activeLevel() : p.addLevelAbove();
            Polygon outline{{0, 0}, {across * room, 0}, {across * room, down * room}, {0, down * room}};
            for (size_t i = 0; i < outline.size(); ++i) {
                Wall w = p.makeWall(outline[i], outline[(i + 1) % outline.size()]);
                w.level = level;
                p.addWall(w);
            }
            for (int i = 1; i < across; ++i) {
                Wall w = p.makeWall({i * room, 0}, {i * room, down * room}, WallKind::Interior);
                w.level = level;
                p.addWall(w);
                Opening o = p.makeOpening(w.id, OpeningKind::Door, room / 2);
                p.addOpening(o);
            }
            for (int j = 1; j < down; ++j) {
                Wall w = p.makeWall({0, j * room}, {across * room, j * room}, WallKind::Interior);
                w.level = level;
                p.addWall(w);
            }
            for (int i = 0; i < across; ++i)
                for (int j = 0; j < down; ++j) {
                    Room r = p.makeRoom({{i * room, j * room}, {(i + 1) * room, j * room}, {(i + 1) * room, (j + 1) * room}, {i * room, (j + 1) * room}},
                                        QStringLiteral("Room %1").arg(i * down + j));
                    r.level = level;
                    p.addRoom(r);
                }
        }
        p.roof.enabled = true;
        VERIFY_VALID(p);

        QElapsedTimer t;
        t.start();
        const Mesh m = buildMesh(p);
        const qint64 meshMs = t.restart();
        MeshOptions fo;
        fo.framing = true;
        const Mesh framing = buildMesh(p, 0, fo);
        const qint64 framingMs = t.restart();
        const auto mats = materialsList(p);
        const qint64 materialsMs = t.restart();
        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        const qint64 jsonMs = t.restart();
        qInfo("80 rooms on two floors: mesh %lld ms (%zu triangles), framing %lld ms (%zu), materials %lld ms, save+load %lld ms",
              meshMs, m.triangles.size(), framingMs, framing.triangles.size(), materialsMs, jsonMs);
        QVERIFY(!m.empty() && !framing.empty() && !mats.empty());
        QVERIFY2(meshMs < 5000 && framingMs < 10000 && materialsMs < 5000 && jsonMs < 2000, "a large plan is too slow");
    }
};

QTEST_GUILESS_MAIN(TestPlans)
#include "test_plans.moc"
