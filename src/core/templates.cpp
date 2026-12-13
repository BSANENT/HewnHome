#include "templates.h"
#include "electrical.h"

#include "beams.h"
#include "finishes.h"
#include "fixtures.h"

#include <limits>

namespace hewn {

const std::vector<TemplateInfo> &starterTemplates()
{
    static const std::vector<TemplateInfo> list{
        {StarterTemplate::Ranch, QStringLiteral("Ranch, 3 bed 2 bath"),
         QStringLiteral("One storey, 56' x 28' (1,568 sq ft). Open kitchen, dining and living; primary suite with walk-in closet; laundry and mudroom.")},
        {StarterTemplate::TwoStory, QStringLiteral("Two-story, 3 bed 2.5 bath"),
         QStringLiteral("32' x 26' on two floors (1,664 sq ft). Living, dining and kitchen downstairs with a powder room; bedrooms, bath and laundry up a straight stair.")},
        {StarterTemplate::Garage, QStringLiteral("Detached two-car garage"),
         QStringLiteral("24' x 24' (576 sq ft) with a 16' overhead door, a side door and a gable roof.")},
        {StarterTemplate::Adu, QStringLiteral("Backyard cottage (ADU), 1 bed"),
         QStringLiteral("20' x 30' (600 sq ft). Open living and kitchen, one bedroom, a full bath and a laundry closet.")},
    };
    return list;
}

namespace {

// Lays out a plan in feet, x to the east and y to the north.
struct Builder {
    Project &p;

    static Vec2 pt(double x, double y) { return {units::feet(x), units::feet(y)}; }

    void outline(const std::vector<Vec2> &feet)
    {
        for (size_t i = 0; i < feet.size(); ++i) {
            const Vec2 a = feet[i], b = feet[(i + 1) % feet.size()];
            p.addWall(p.makeWall(pt(a.x, a.y), pt(b.x, b.y), WallKind::Exterior));
        }
    }

    void wall(double x0, double y0, double x1, double y1)
    {
        p.addWall(p.makeWall(pt(x0, y0), pt(x1, y1), WallKind::Interior));
    }

    void room(const QString &name, double x0, double y0, double x1, double y1)
    {
        Room r = p.makeRoom({pt(x0, y0), pt(x1, y0), pt(x1, y1), pt(x0, y1)}, name);
        if (auto floor = usualFloorFor(name))
            r.floor = *floor;
        p.addRoom(r);
    }

    // The wall on this floor that runs through the point (in feet), or 0.
    const Wall *wallAt(double x, double y) const
    {
        const Vec2 q = pt(x, y);
        const Wall *best = nullptr;
        double bestD = units::inches(4);
        for (const Wall &w : p.walls()) {
            if (w.level != p.activeLevel())
                continue;
            const double d = distance(closestPointOnSegment(q, w.start, w.end), q);
            if (d < bestD) {
                bestD = d;
                best = &w;
            }
        }
        return best;
    }

    void opening(OpeningKind kind, double x, double y, double widthIn, DoorStyle door, WindowStyle window, double heightIn = 0)
    {
        const Wall *w = wallAt(x, y);
        if (!w)
            return;
        Opening o = p.makeOpening(w->id, kind, dot(pt(x, y) - w->start, (w->end - w->start).normalized()));
        o.width = units::inches(widthIn);
        if (heightIn > 0)
            o.height = units::inches(heightIn);
        o.doorStyle = door;
        o.windowStyle = window;
        if (kind == OpeningKind::Door) {
            // Swing into the smaller room (a bedroom rather than the hall), and into the house from outside.
            const Vec2 dir = (w->end - w->start).normalized(), n = dir.perpendicular();
            const Vec2 c = w->start + dir * o.offset;
            auto roomArea = [&](Vec2 q) {
                for (const Room &r : p.rooms())
                    if (r.level == p.activeLevel() && containsPoint(r.boundary, q)) {
                        const QString n = r.name.toLower();
                        const bool passage = n.contains(QLatin1String("hall")) || n.contains(QLatin1String("foyer"));
                        return passage ? std::numeric_limits<double>::max() / 2 : area(r.boundary);
                    }
                return std::numeric_limits<double>::max();
            };
            o.swingFlipped = roomArea(c - n * units::feet(2)) < roomArea(c + n * units::feet(2));
        }
        p.addOpening(o);
    }

    void door(double x, double y, double widthIn = 32, DoorStyle style = DoorStyle::Hinged)
    {
        opening(OpeningKind::Door, x, y, widthIn, style, WindowStyle::Sliding);
    }

    void window(double x, double y, double widthIn = 36, WindowStyle style = WindowStyle::Sliding)
    {
        opening(OpeningKind::Window, x, y, widthIn, DoorStyle::Hinged, style);
    }

    // Pushed back against the nearest wall, facing into the room.
    void fixture(FixtureKind kind, double x, double y)
    {
        Fixture f = p.makeFixture(kind, pt(x, y), {0, -1});
        placeAgainstWall(p, f, pt(x, y), units::feet(3));
        p.addFixture(f);
    }

    void freestanding(FixtureKind kind, double x, double y, Vec2 facing)
    {
        p.addFixture(p.makeFixture(kind, pt(x, y), facing));
    }
};

void ranch(Builder &b)
{
    b.outline({{0, 0}, {56, 0}, {56, 28}, {0, 28}});
    // Bedroom wing on the west, open living on the east.
    b.wall(0, 12, 31, 12);
    b.wall(12, 0, 12, 12);
    b.wall(20, 0, 20, 12);
    b.wall(0, 15, 31, 15);
    b.wall(16, 15, 16, 28);
    b.wall(24, 15, 24, 28);
    b.wall(16, 20, 24, 20);
    b.wall(24, 22, 31, 22);
    b.wall(31, 0, 31, 12);
    b.wall(31, 15, 31, 28);

    b.room(QStringLiteral("Bedroom 2"), 0, 0, 12, 12);
    b.room(QStringLiteral("Bath"), 12, 0, 20, 12);
    b.room(QStringLiteral("Bedroom 3"), 20, 0, 31, 12);
    b.room(QStringLiteral("Hall"), 0, 12, 31, 15);
    b.room(QStringLiteral("Primary bedroom"), 0, 15, 16, 28);
    b.room(QStringLiteral("Walk-in closet"), 16, 15, 24, 20);
    b.room(QStringLiteral("Primary bath"), 16, 20, 24, 28);
    b.room(QStringLiteral("Laundry"), 24, 15, 31, 22);
    b.room(QStringLiteral("Mudroom"), 24, 22, 31, 28);
    b.room(QStringLiteral("Living"), 31, 0, 56, 15);
    b.room(QStringLiteral("Dining"), 31, 15, 41, 28);
    b.room(QStringLiteral("Kitchen"), 41, 15, 56, 28);

    b.door(42, 0, 36);                                      // front door
    b.door(27.5, 28, 32);                                   // mudroom
    b.door(36, 28, 72, DoorStyle::Sliding);                 // dining to the yard
    b.door(9, 12);
    b.door(16, 12, 30);
    b.door(25.5, 12);
    b.door(5, 15);
    b.door(27.5, 15, 30);
    b.door(27.5, 22, 30);
    b.door(16, 17.5, 30, DoorStyle::Pocket);
    b.door(16, 24, 30, DoorStyle::Pocket);
    b.window(6, 0, 48);
    b.window(0, 6, 36);
    b.window(16, 0, 24);
    b.window(25.5, 0, 48);
    b.window(36, 0, 48, WindowStyle::Fixed);
    b.window(49, 0, 72, WindowStyle::Fixed);
    b.window(56, 8, 48);
    b.window(8, 28, 60);
    b.window(0, 21.5, 36);
    b.window(20, 28, 24);
    b.window(48.5, 28, 48, WindowStyle::Casement);

    b.fixture(FixtureKind::Toilet, 13.5, 10);
    b.fixture(FixtureKind::Vanity, 18.5, 6);
    b.fixture(FixtureKind::Bathtub, 16, 1);
    b.fixture(FixtureKind::Toilet, 17, 26);
    b.fixture(FixtureKind::DoubleVanity, 20, 20.5);
    b.fixture(FixtureKind::Shower, 22.2, 27.5);
    b.fixture(FixtureKind::Washer, 25.5, 16);
    b.fixture(FixtureKind::Dryer, 28, 16);
    b.fixture(FixtureKind::WaterHeater, 30, 21);
    b.fixture(FixtureKind::Refrigerator, 43, 27.5);
    b.fixture(FixtureKind::BaseCabinet, 46, 27.5);
    b.fixture(FixtureKind::SinkBase, 49, 27.5);
    b.fixture(FixtureKind::Dishwasher, 51.5, 27.5);
    b.fixture(FixtureKind::BaseCabinet, 54, 27.5);
    b.fixture(FixtureKind::Range, 55.5, 21);
    b.freestanding(FixtureKind::Island, 48, 20.5, {0, -1});

    b.p.roof = {true, RoofStyle::Hip, 6, units::inches(18)};
}

void twoStory(Builder &b)
{
    Project &p = b.p;
    const std::vector<Vec2> shell{{0, 0}, {32, 0}, {32, 26}, {0, 26}};
    b.outline(shell);
    b.wall(26, 0, 26, 9);
    b.wall(26, 6, 32, 6);
    b.wall(26, 9, 32, 9);
    b.wall(14, 13, 32, 13);
    b.room(QStringLiteral("Living"), 0, 0, 14, 15);
    b.room(QStringLiteral("Dining"), 0, 15, 14, 26);
    b.room(QStringLiteral("Foyer"), 14, 0, 26, 9);
    b.room(QStringLiteral("Powder room"), 26, 0, 32, 6);
    b.room(QStringLiteral("Coat closet"), 26, 6, 32, 9);
    b.room(QStringLiteral("Stair hall"), 14, 9, 32, 13);
    b.room(QStringLiteral("Kitchen"), 14, 13, 32, 26);
    b.door(20, 0, 36);
    b.door(26, 3, 28);
    b.door(26, 7.5, 24, DoorStyle::Bifold);
    b.door(23, 26, 72, DoorStyle::Sliding);
    b.window(5, 0, 60, WindowStyle::Fixed);
    b.window(0, 8, 36, WindowStyle::DoubleHung);
    b.window(0, 20.5, 48, WindowStyle::DoubleHung);
    b.window(7, 26, 48, WindowStyle::DoubleHung);
    b.window(29, 0, 24);
    b.window(32, 19.5, 36, WindowStyle::Casement);
    b.window(16, 0, 24, WindowStyle::Fixed);
    b.fixture(FixtureKind::Toilet, 28, 1);
    b.fixture(FixtureKind::Vanity, 31.5, 3.5);
    b.fixture(FixtureKind::Refrigerator, 31.5, 14.8);
    b.fixture(FixtureKind::BaseCabinet, 31.5, 17);
    b.fixture(FixtureKind::SinkBase, 31.5, 19.5);
    b.fixture(FixtureKind::Dishwasher, 31.5, 22);
    b.fixture(FixtureKind::Range, 28, 25.5);
    b.freestanding(FixtureKind::Island, 23, 19, {-1, 0});
    Stair s = p.makeStair(Builder::pt(15, 11), {1, 0});
    s.width = units::inches(42);
    p.addStair(s);

    p.setActiveLevel(p.addLevelAbove());
    b.outline(shell);
    b.wall(0, 10, 14, 10);
    b.wall(14, 0, 14, 26);
    b.wall(14, 6, 32, 6);
    b.wall(24, 0, 24, 6);
    b.wall(14, 13, 32, 13);
    b.wall(22, 13, 22, 26);
    b.wall(14, 18, 22, 18);
    b.room(QStringLiteral("Bedroom 2"), 0, 0, 14, 10);
    b.room(QStringLiteral("Primary bedroom"), 0, 10, 14, 26);
    b.room(QStringLiteral("Bath"), 14, 0, 24, 6);
    b.room(QStringLiteral("Laundry"), 24, 0, 32, 6);
    b.room(QStringLiteral("Hall"), 14, 6, 32, 13);
    b.room(QStringLiteral("Walk-in closet"), 14, 13, 22, 18);
    b.room(QStringLiteral("Primary bath"), 14, 18, 22, 26);
    b.room(QStringLiteral("Bedroom 3"), 22, 13, 32, 26);
    b.door(14, 8);
    b.door(14, 11.5);
    b.door(19, 6, 30);
    b.door(28, 6, 30);
    b.door(14, 15.5, 30, DoorStyle::Pocket);
    b.door(14, 22, 30, DoorStyle::Pocket);
    b.door(30, 13);
    // A casement in each bedroom for egress (IRC R310); double hungs that size open too little.
    b.window(7, 0, 36, WindowStyle::Casement);
    b.window(0, 5, 36, WindowStyle::DoubleHung);
    b.window(0, 18, 36, WindowStyle::Casement);
    b.window(7, 26, 48, WindowStyle::DoubleHung);
    b.window(19, 0, 24);
    b.window(18, 26, 24);
    b.window(27, 26, 36, WindowStyle::Casement);
    b.window(32, 19.5, 36, WindowStyle::DoubleHung);
    b.window(32, 9.5, 36, WindowStyle::DoubleHung);
    b.fixture(FixtureKind::Bathtub, 17, 0.5);
    b.fixture(FixtureKind::Toilet, 20.5, 1);
    b.fixture(FixtureKind::Vanity, 23.5, 3.5);
    b.fixture(FixtureKind::Washer, 26, 1);
    b.fixture(FixtureKind::Dryer, 28.5, 1);
    b.fixture(FixtureKind::WaterHeater, 31, 1);
    b.fixture(FixtureKind::Shower, 16.5, 25.5);
    b.fixture(FixtureKind::Toilet, 21.5, 23);
    b.fixture(FixtureKind::DoubleVanity, 18, 18.5);
    p.setActiveLevel(p.levels().front().id);
    p.roof = {true, RoofStyle::Gable, 8, units::inches(12)};
    // The upstairs joists would span the whole 26' over the open living and
    // dining room: a beam on the line of the kitchen wall, from the outside
    // wall to that wall's end, takes them in two 13' spans.
    addBeamsForLongSpans(p, p.levels().front().id);
}

void garage(Builder &b)
{
    b.outline({{0, 0}, {24, 0}, {24, 24}, {0, 24}});
    b.room(QStringLiteral("Garage"), 0, 0, 24, 24);
    b.opening(OpeningKind::Door, 12, 0, 16 * 12, DoorStyle::Garage, WindowStyle::Sliding, 84);
    b.door(24, 18, 36);
    b.window(0, 12, 36);
    b.window(12, 24, 48);
    b.fixture(FixtureKind::WaterHeater, 1, 23);
    b.p.roof = {true, RoofStyle::Gable, 6, units::inches(12)};
}

void adu(Builder &b)
{
    b.outline({{0, 0}, {20, 0}, {20, 30}, {0, 30}});
    b.wall(0, 16, 20, 16);
    b.wall(12, 16, 12, 30);
    b.wall(12, 22, 20, 22);
    b.room(QStringLiteral("Living and kitchen"), 0, 0, 20, 16);
    b.room(QStringLiteral("Bedroom"), 0, 16, 12, 30);
    b.room(QStringLiteral("Laundry"), 12, 16, 20, 22);
    b.room(QStringLiteral("Bath"), 12, 22, 20, 30);
    b.door(6, 0, 36);
    b.door(9, 16);
    b.door(16, 16, 48, DoorStyle::Bifold);
    b.door(12, 26, 30);
    b.window(14, 0, 60, WindowStyle::Fixed);
    b.window(0, 8, 48);
    b.window(6, 30, 48);
    b.window(0, 23, 36);
    b.window(16, 30, 24);
    b.fixture(FixtureKind::Refrigerator, 19.5, 3);
    b.fixture(FixtureKind::BaseCabinet, 19.5, 5.5);
    b.fixture(FixtureKind::SinkBase, 19.5, 8);
    b.fixture(FixtureKind::Dishwasher, 19.5, 10.5);
    b.fixture(FixtureKind::Range, 19.5, 13);
    b.fixture(FixtureKind::Washer, 13.5, 21.5);
    b.fixture(FixtureKind::Dryer, 16, 21.5);
    b.fixture(FixtureKind::WaterHeater, 18.6, 21.5);
    b.fixture(FixtureKind::Bathtub, 16, 29.5);
    b.fixture(FixtureKind::Toilet, 19.5, 24);
    b.fixture(FixtureKind::Vanity, 16, 22.5);
    b.p.roof = {true, RoofStyle::Gable, 5, units::inches(12)};
}

} // namespace

Project buildTemplate(StarterTemplate kind)
{
    Project p;
    Builder b{p};
    switch (kind) {
    case StarterTemplate::Ranch: ranch(b); break;
    case StarterTemplate::TwoStory: twoStory(b); break;
    case StarterTemplate::Garage: garage(b); break;
    case StarterTemplate::Adu: adu(b); break;
    }
    if (kind != StarterTemplate::Garage)
        addSmokeAlarms(p);  // bedrooms, outside them and each floor (IRC R314)
    return p;
}

} // namespace hewn
