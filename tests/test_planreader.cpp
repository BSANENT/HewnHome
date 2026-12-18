// Building a plan from a floor plan picture (planreader.h): walls, openings,
// rooms and straightening, on pictures drawn here pixel by pixel.
#include "model.h"
#include "planreader.h"
#include "units.h"

#include <QTest>

#include <cmath>

using namespace hewn;

namespace {

constexpr double kPxPerFoot = 20;

// A plan drawn the way a CAD print shows one: solid walls on white paper,
// a door with its leaf and swing arc, a window as three thin lines.
struct Sketch {
    GrayImage g;
    double turn = 0;  // degrees, clockwise as seen

    Sketch(int w, int h, double turnDegrees = 0) : turn(turnDegrees)
    {
        g.width = w;
        g.height = h;
        g.pixels.assign(size_t(w) * size_t(h), 255);
    }
    // Paints where `inside` holds for the unturned drawing.
    template <typename F> void paint(F inside, std::uint8_t ink = 0)
    {
        const double a = turn * 3.14159265358979 / 180, c = std::cos(a), s = std::sin(a);
        const double cx = g.width / 2.0, cy = g.height / 2.0;
        for (int y = 0; y < g.height; ++y)
            for (int x = 0; x < g.width; ++x) {
                const double dx = x + 0.5 - cx, dy = y + 0.5 - cy;
                const double ux = dx * c + dy * s + cx, uy = -dx * s + dy * c + cy;
                if (inside(ux, uy))
                    g.pixels[size_t(y) * size_t(g.width) + size_t(x)] = ink;
            }
    }
    static double px(double feet) { return 60 + feet * kPxPerFoot; }
    void rect(double x0, double y0, double x1, double y1, std::uint8_t ink = 0)
    {
        paint([&](double x, double y) { return x >= x0 && x < x1 && y >= y0 && y < y1; }, ink);
    }
    // A wall along a centre line in feet, `t` inches thick.
    void wall(double x0, double y0, double x1, double y1, double t)
    {
        const double h = t / 12 * kPxPerFoot / 2;
        rect(std::min(px(x0), px(x1)) - h, std::min(px(y0), px(y1)) - h, std::max(px(x0), px(x1)) + h, std::max(px(y0), px(y1)) + h);
    }
    void clear(double x0, double y0, double x1, double y1) { rect(x0, y0, x1, y1, 255); }
    void line(double x0, double y0, double x1, double y1)
    {
        paint([&](double x, double y) {
            const double dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
            const double t = std::clamp(((x - x0) * dx + (y - y0) * dy) / len2, 0.0, 1.0);
            return std::hypot(x - (x0 + dx * t), y - (y0 + dy * t)) < 0.8;
        });
    }
    void arc(double cx, double cy, double r, double fromDeg, double toDeg)
    {
        paint([&](double x, double y) {
            const double d = std::hypot(x - cx, y - cy);
            double ang = std::atan2(y - cy, x - cx) * 180 / 3.14159265358979;
            if (ang < 0)
                ang += 360;
            return std::abs(d - r) < 0.8 && ang >= fromDeg && ang <= toDeg;
        });
    }
};

// 30' x 20' to the wall centres: a bedroom and a living room split by a
// wall at 12' with a 3' door, and a 4' window in the top wall.
Sketch house(double turn = 0)
{
    Sketch s(int(Sketch::px(30) + 60), int(Sketch::px(20) + 60), turn);
    s.wall(0, 0, 30, 0, 6.5);
    s.wall(30, 0, 30, 20, 6.5);
    s.wall(0, 20, 30, 20, 6.5);
    s.wall(0, 0, 0, 20, 6.5);
    s.wall(12, 0, 12, 20, 4.5);
    // Window, 4' wide centred 20' along the top wall.
    const double wt = 6.5 / 12 * kPxPerFoot / 2;
    s.clear(Sketch::px(18), Sketch::px(0) - wt - 1, Sketch::px(22), Sketch::px(0) + wt + 1);
    for (double off : {-wt, 0.0, wt - 1})
        s.line(Sketch::px(18), Sketch::px(0) + off, Sketch::px(22), Sketch::px(0) + off);
    // Door, 3' wide from 8' to 11' down the middle wall, swinging into the living room.
    const double it = 4.5 / 12 * kPxPerFoot / 2;
    s.clear(Sketch::px(12) - it - 1, Sketch::px(8), Sketch::px(12) + it + 1, Sketch::px(11));
    const double r = 3 * kPxPerFoot;
    s.line(Sketch::px(12) + it, Sketch::px(8), Sketch::px(12) + it + r, Sketch::px(8));
    s.arc(Sketch::px(12) + it, Sketch::px(8), r, 0, 90);
    // Some lettering and a dimension line that must not become walls.
    s.rect(Sketch::px(3), Sketch::px(9), Sketch::px(3) + 3, Sketch::px(9) + 14);
    s.rect(Sketch::px(3), Sketch::px(9), Sketch::px(3) + 10, Sketch::px(9) + 3);
    s.line(Sketch::px(0), Sketch::px(0) - 40, Sketch::px(30), Sketch::px(0) - 40);
    return s;
}

int count(const PlanReading &r, bool exterior)
{
    return int(std::count_if(r.walls.begin(), r.walls.end(), [&](const ReadWall &w) { return w.exterior == exterior; }));
}

} // namespace

class TestPlanReader : public QObject {
    Q_OBJECT
private slots:
    void findsWallsDoorsAndWindows()
    {
        const PlanReading r = readFloorPlan(house().g);
        QCOMPARE(count(r, true), 4);
        QCOMPARE(count(r, false), 1);
        QVERIFY(!r.outlinedWalls);
        // The outside faces: 30' plus a wall's thickness.
        QVERIFY(std::abs(r.width() - (30 + 6.5 / 12) * kPxPerFoot) < 3);
        QVERIFY(std::abs(r.depth() - (20 + 6.5 / 12) * kPxPerFoot) < 3);
        QCOMPARE(r.openings.size(), size_t(2));
        int windows = 0, doors = 0;
        for (const ReadOpening &o : r.openings) {
            const ReadWall &w = r.walls[size_t(o.wall)];
            QVERIFY(std::abs((o.to - o.from) - (o.window ? 4 : 3) * kPxPerFoot) < 4);
            if (o.window) {
                ++windows;
                QVERIFY(w.exterior);
            } else {
                ++doors;
                QVERIFY(!w.exterior);
                QCOMPARE(o.swing.x, 1.0);  // toward the living room, on the right
            }
        }
        QCOMPARE(windows, 1);
        QCOMPARE(doors, 1);
    }

    void buildsThePlanToScale()
    {
        const PlanReading r = readFloorPlan(house().g);
        Project p;
        const double s = units::feet(30) / (r.width() - 6.5 / 12 * kPxPerFoot);
        const PlanBuildResult built = buildReadPlan(p, r, s, {-r.left * s, r.bottom * s});
        QCOMPARE(built.walls, 5);
        QCOMPARE(built.doors, 1);
        QCOMPARE(built.windows, 1);
        QCOMPARE(built.rooms, 2);
        double total = 0;
        for (const Room &room : p.rooms())
            total += room.area();
        // 30' x 20' to the centre lines.
        QVERIFY(std::abs(total - units::feet(30) * units::feet(20)) < units::feet(1) * units::feet(1) * 6);
        for (const Opening &o : p.openings()) {
            if (o.kind == OpeningKind::Window)
                QVERIFY(std::abs(o.width - units::feet(4)) <= units::inches(2));
            else
                QVERIFY(std::abs(o.width - units::feet(3)) <= units::inches(2));
        }
        // The guess from the wall thickness is near the real scale.
        QVERIFY(std::abs(guessPlanScale(r, p) / s - 1) < 0.2);
    }

    void straightensACrookedPhoto()
    {
        const Sketch turned = house(4);
        QVERIFY(std::abs(planSkewDegrees(turned.g) - 4) < 0.3);
        QVERIFY(std::abs(planSkewDegrees(house().g)) < 0.2);
    }

    void outlinedWalls()
    {
        Sketch s(int(Sketch::px(24) + 60), int(Sketch::px(16) + 60));
        const double h = 6.5 / 12 * kPxPerFoot / 2;
        auto outlined = [&](double x0, double y0, double x1, double y1) {
            s.wall(x0, y0, x1, y1, 6.5);
            s.rect(std::min(Sketch::px(x0), Sketch::px(x1)) - h + 2, std::min(Sketch::px(y0), Sketch::px(y1)) - h + 2,
                   std::max(Sketch::px(x0), Sketch::px(x1)) + h - 2, std::max(Sketch::px(y0), Sketch::px(y1)) + h - 2, 255);
        };
        outlined(0, 0, 24, 0);
        outlined(24, 0, 24, 16);
        outlined(0, 16, 24, 16);
        outlined(0, 0, 0, 16);
        // Clean the corners where the outlines crossed.
        s.rect(Sketch::px(0) - h + 2, Sketch::px(0) - h + 2, Sketch::px(24) + h - 2, Sketch::px(0) + h - 2, 255);
        s.rect(Sketch::px(0) - h + 2, Sketch::px(16) - h + 2, Sketch::px(24) + h - 2, Sketch::px(16) + h - 2, 255);
        s.rect(Sketch::px(0) - h + 2, Sketch::px(0) - h + 2, Sketch::px(0) + h - 2, Sketch::px(16) + h - 2, 255);
        s.rect(Sketch::px(24) - h + 2, Sketch::px(0) - h + 2, Sketch::px(24) + h - 2, Sketch::px(16) + h - 2, 255);
        const PlanReading r = readFloorPlan(s.g);
        QVERIFY(r.outlinedWalls);
        QCOMPARE(count(r, true), 4);
        QVERIFY(std::abs(r.width() - (24 + 6.5 / 12) * kPxPerFoot) < 4);
    }

    void nothingOnABlankPageOrText()
    {
        Sketch blank(400, 300);
        QVERIFY(readFloorPlan(blank.g).empty());
        Sketch text(400, 300);
        for (int i = 0; i < 12; ++i)
            text.rect(20 + i * 30, 50, 22 + i * 30, 60);
        QVERIFY(readFloorPlan(text.g).empty());
        QVERIFY(readFloorPlan(GrayImage()).empty());
    }
};

QTEST_GUILESS_MAIN(TestPlanReader)
#include "test_planreader.moc"
