#include "wizard.h"
#include "electrical.h"

#include "finishes.h"
#include "fixtures.h"
#include "stairs.h"
#include "units.h"

#include <QObject>
#include <algorithm>
#include <cmath>
#include <limits>

namespace hewn {

namespace {

// Lays out in feet, x to the east and y to the north (the front is y = 0).
// With `flip` the plan is mirrored so the garage lands on the left.
struct Draw {
    Project &p;
    bool flip = false;
    double total = 0;  // the whole width, garage included, for mirroring

    Vec2 pt(double x, double y) const { return {units::feet(flip ? total - x : x), units::feet(y)}; }

    void outline(const std::vector<Vec2> &feet)
    {
        for (size_t i = 0; i < feet.size(); ++i) {
            const Vec2 a = feet[i], b = feet[(i + 1) % feet.size()];
            p.addWall(p.makeWall(pt(a.x, a.y), pt(b.x, b.y), WallKind::Exterior));
        }
    }
    void wall(double x0, double y0, double x1, double y1)
    {
        if (std::abs(x1 - x0) + std::abs(y1 - y0) < 0.5)
            return;
        p.addWall(p.makeWall(pt(x0, y0), pt(x1, y1), WallKind::Interior));
    }
    void room(const QString &name, double x0, double y0, double x1, double y1)
    {
        roomShape(name, {pt(x0, y0), pt(x1, y0), pt(x1, y1), pt(x0, y1)});
    }
    void roomShape(const QString &name, Polygon outline)
    {
        Room r = p.makeRoom(std::move(outline), name);
        if (signedArea(r.boundary) < 0)
            std::reverse(r.boundary.begin(), r.boundary.end());
        if (auto floor = usualFloorFor(name))
            r.floor = *floor;
        p.addRoom(r);
    }
    const Wall *wallAt(double x, double y) const
    {
        const Vec2 q = pt(x, y);
        const Wall *best = nullptr;
        double bestD = units::inches(4);
        for (const Wall &w : p.walls()) {
            if (w.level != p.activeLevel())
                continue;
            const double d = distance(closestPointOnSegment(q, w.start, w.end), q);
            if (d < bestD)
                bestD = d, best = &w;
        }
        return best;
    }
    void opening(OpeningKind kind, double x, double y, double widthIn, DoorStyle door, WindowStyle window, double heightIn = 0)
    {
        const Wall *w = wallAt(x, y);
        if (!w)
            return;
        const double len = distance(w->start, w->end);
        const double half = units::inches(widthIn) / 2;
        if (len < 2 * half + units::inches(4))
            return;  // the wall is too short for it
        Opening o = p.makeOpening(w->id, kind, std::clamp(dot(pt(x, y) - w->start, (w->end - w->start).normalized()), half + units::inches(2), len - half - units::inches(2)));
        o.width = units::inches(widthIn);
        if (heightIn > 0)
            o.height = units::inches(heightIn);
        o.doorStyle = door;
        o.windowStyle = window;
        if (kind == OpeningKind::Door) {
            const Vec2 dir = (w->end - w->start).normalized(), n = dir.perpendicular();
            const Vec2 c = w->start + dir * o.offset;
            auto roomArea = [&](Vec2 q) {
                for (const Room &r : p.rooms())
                    if (r.level == p.activeLevel() && containsPoint(r.boundary, q)) {
                        const QString nm = r.name.toLower();
                        const bool passage = nm.contains(QLatin1String("hall")) || nm.contains(QLatin1String("living")) || nm.contains(QLatin1String("kitchen"));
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
    void fixture(FixtureKind kind, double x, double y)
    {
        Fixture f = p.makeFixture(kind, pt(x, y), {0, -1});
        placeAgainstWall(p, f, pt(x, y), units::feet(3));
        p.addFixture(f);
    }
};

enum class Kind { Bed, PrimarySuite, Bath, Half, Laundry, Office, Closet, Flex };
struct Item {
    Kind kind;
    QString name;
    double w;  // nominal width along the hall, feet
};

const double kHall = 3.5;

// A wing of rooms either side of a hall running east-west, x0 to x1.
// Hall from y = hy to hy + kHall; rooms in front (y 0 to hy) and behind (to D).
void wingRow(Draw &d, double x0, double x1, double D, double hy, std::vector<Item> items, int side, double houseRight);

// A wing of rooms either side of a hall running east-west, x0 to x1. With a
// stair slot (slotA to slotB), the front row leaves it open: the stair comes
// up there into the hall.
void wing(Draw &d, double x0, double x1, double D, double hy, std::vector<Item> front, std::vector<Item> back, double houseRight,
          double slotA = -1, double slotB = -1)
{
    const double hb = hy + kHall;
    if (slotA > x0) {
        d.wall(x0, hy, slotA, hy);
        d.wall(slotB, hy, x1, hy);
        d.wall(slotA, 0, slotA, hy);
        d.wall(slotB, 0, slotB, hy);
        // The front rooms either side of the stair, as many as fit on the left.
        std::vector<Item> left, right;
        double sum = 0;
        for (const Item &it : front)
            if (left.empty() || sum + it.w <= (slotA - x0) * 1.2)
                left.push_back(it), sum += it.w;
            else
                right.push_back(it);
        auto fill = [](std::vector<Item> &v, double len) {
            if (v.empty() && len > 3)
                v.push_back(len >= 8 ? Item{Kind::Flex, QObject::tr("Loft"), len} : Item{Kind::Closet, QObject::tr("Linen closet"), len});
        };
        fill(left, slotA - x0);
        fill(right, x1 - slotB);
        if (!left.empty())
            wingRow(d, x0, slotA, D, hy, left, 0, -1);
        if (!right.empty())
            wingRow(d, slotB, x1, D, hy, right, 0, houseRight);
    } else {
        d.wall(x0, hy, x1, hy);
        wingRow(d, x0, x1, D, hy, front, 0, houseRight);
    }
    d.wall(x0, hb, x1, hb);
    if (slotA > x0)  // the hall takes in the stairwell, closed by the slot's walls
        d.roomShape(QObject::tr("Hall"), {d.pt(x0, hy), d.pt(slotA, hy), d.pt(slotA, 0), d.pt(slotB, 0), d.pt(slotB, hy),
                                          d.pt(x1, hy), d.pt(x1, hb), d.pt(x0, hb)});
    else
        d.room(QObject::tr("Hall"), x0, hy, x1, hb);
    wingRow(d, x0, x1, D, hy, back, 1, houseRight);
}

// One row of the wing: side 0 in front of the hall, 1 behind it.
void wingRow(Draw &d, double x0, double x1, double D, double hy, std::vector<Item> items, int side, double houseRight)
{
    const double L = x1 - x0, hb = hy + kHall;
    {
        if (items.empty())
            items.push_back({Kind::Flex, QObject::tr("Flex room"), L});
        double sum = 0;
        for (const Item &it : items)
            sum += it.w;
        const double k = L / sum;
        const double y0 = side ? hb : 0, y1 = side ? D : hy;
        const double outer = side ? D : 0;   // the exterior wall's y
        const double hallY = side ? hb : hy;  // the hall wall's y
        const double inward = side ? -1 : 1;  // from the exterior wall into the room
        double xs = x0;
        for (const Item &it : items) {
            const double xe = std::min(x1, xs + it.w * k);
            if ((xe < x1 - 0.01 || x1 < houseRight - 0.01) && houseRight >= 0)
                d.wall(xe, y0, xe, y1);
            else if (xe < x1 - 0.01)
                d.wall(xe, y0, xe, y1);
            const double mid = (xs + xe) / 2;
            switch (it.kind) {
            case Kind::PrimarySuite: {
                const double col = std::min(9.0, (xe - xs) * 0.4), xb = xe - col;
                const double depth = y1 - y0, cl = depth * 0.42;
                // Closet on the hall side, bath on the outside wall.
                const double yc0 = side ? y0 : y1 - cl, yc1 = side ? y0 + cl : y1;
                const double yb0 = side ? y0 + cl : y0, yb1 = side ? y1 : y1 - cl;
                d.wall(xb, y0, xb, y1);
                d.wall(xb, side ? y0 + cl : y1 - cl, xe, side ? y0 + cl : y1 - cl);
                d.room(it.name, xs, y0, xb, y1);
                d.room(QObject::tr("Walk-in closet"), xb, yc0, xe, yc1);
                d.room(QObject::tr("Primary bath"), xb, yb0, xe, yb1);
                d.door(xb - 2.5, hallY);
                d.door(xb, (yc0 + yc1) / 2, 30, DoorStyle::Pocket);
                d.door(xb, (yb0 + yb1) / 2, 30, DoorStyle::Pocket);
                d.window((xs + xb) / 2, outer, 60);
                if (xs < 0.01)
                    d.window(xs, (y0 + y1) / 2, 48);
                d.window((xb + xe) / 2, outer, 24);
                d.fixture(FixtureKind::Shower, xe - 2, outer + inward * 1);
                d.fixture(FixtureKind::DoubleVanity, xb + 0.8, (yb0 + yb1) / 2);
                d.fixture(FixtureKind::Toilet, xe - 0.6, side ? yb0 + 1.5 : yb1 - 1.5);
                break;
            }
            case Kind::Bed:
                d.room(it.name, xs, y0, xe, y1);
                d.door(xs + 2.6, hallY);
                d.window(mid, outer, 48);
                if (xs < 0.01)
                    d.window(xs, (y0 + y1) / 2, 36);
                break;
            case Kind::Bath:
                d.room(it.name, xs, y0, xe, y1);
                d.door(xe - 1.8, hallY, 30);
                d.window(mid, outer, 24);
                d.fixture(FixtureKind::Bathtub, mid, outer + inward * 0.5);
                d.fixture(FixtureKind::Toilet, xs + 0.6, hallY - inward * 2.5);
                d.fixture(FixtureKind::Vanity, xe - 0.6, (y0 + y1) / 2);
                break;
            case Kind::Half:
                d.room(it.name, xs, y0, xe, y1);
                d.door(mid, hallY, 28);
                d.fixture(FixtureKind::Toilet, mid, outer + inward * 0.5);
                d.fixture(FixtureKind::Vanity, xe - 0.6, hallY - inward * 2.2);
                break;
            case Kind::Laundry:
                d.room(it.name, xs, y0, xe, y1);
                d.door(mid, hallY, 30);
                d.fixture(FixtureKind::Washer, xs + 1.5, outer + inward * 0.5);
                d.fixture(FixtureKind::Dryer, xs + 4.2, outer + inward * 0.5);
                break;
            case Kind::Office:
            case Kind::Flex:
                d.room(it.name, xs, y0, xe, y1);
                d.door(xs + 2.6, hallY);
                d.window(mid, outer, 48);
                break;
            case Kind::Closet:
                d.room(it.name, xs, y0, xe, y1);
                d.door(mid, hallY, std::min(24.0, (xe - xs) * 12 - 8), DoorStyle::Bifold);
                break;
            }
            xs = xe;
        }
    }
}

// Splits the wing's rooms between the two sides, the primary suite at the back.
void split(std::vector<Item> items, std::vector<Item> &front, std::vector<Item> &back)
{
    double f = 0, b = 0;
    for (auto it = items.begin(); it != items.end();)
        if (it->kind == Kind::PrimarySuite) {
            back.push_back(*it);
            b += it->w;
            it = items.erase(it);
        } else {
            ++it;
        }
    std::stable_sort(items.begin(), items.end(), [](const Item &a, const Item &c) { return a.w > c.w; });
    for (const Item &it : items)
        (f <= b ? (f += it.w, front) : (b += it.w, back)).push_back(it);
    // Bedrooms at the ends, baths and closets between them.
    auto order = [](std::vector<Item> &v) {
        std::stable_sort(v.begin(), v.end(), [](const Item &a, const Item &c) {
            auto rank = [](Kind k) { return k == Kind::PrimarySuite ? 0 : k == Kind::Bed || k == Kind::Office ? 1 : 2; };
            return rank(a.kind) < rank(c.kind);
        });
    };
    order(front);
    order(back);
}

double sumOf(const std::vector<Item> &v)
{
    double s = 0;
    for (const Item &i : v)
        s += i.w;
    return s;
}

// Kitchen, dining and living, open to each other, from x1 to x2; pantry and
// mudroom walled off at the back corner by the garage.
void publicZone(Draw &d, HouseBrief b, double x1, double x2, double D, double garageDepth)
{
    const double W = x2 - x1;
    const double fy = std::round(D * 0.48 * 2) / 2;
    d.room(QObject::tr("Living"), x1, 0, x2, fy);
    double xe = x2;
    if (b.mudroom) {
        const double mx = xe - 7;
        d.wall(mx, fy, mx, D);
        d.wall(mx, fy, xe, fy);
        d.room(QObject::tr("Mudroom"), mx, fy, xe, D);
        d.door(mx, (fy + D) / 2, 32);
        if (b.garageCars > 0 && garageDepth > fy + 3)
            d.door(xe, (fy + std::min(garageDepth, D)) / 2, 36);
        else
            d.door((mx + xe) / 2, D, 36);
        xe = mx;
    }
    if (b.pantry && xe - x1 < 23) {
        b.pantry = false;  // no room: the kitchen comes first
    }
    if (b.pantry) {
        const double px = xe - 5;
        d.wall(px, fy, px, D);
        d.wall(px, fy, xe, fy);
        d.room(QObject::tr("Pantry"), px, fy, xe, D);
        d.door(px, (fy + D) / 2, 28);
        xe = px;
    }
    const double room = xe - x1;
    const double kw = std::clamp(room * 0.55, 10.0, 18.0);
    const double kx = std::max(x1 + 8.0, xe - kw);
    d.room(QObject::tr("Dining"), x1, fy, kx, D);
    d.room(QObject::tr("Kitchen"), kx, fy, xe, D);
    // Front door, living windows, dining slider.
    const double door = x1 + W / 2;
    d.door(door, 0, 36);
    d.window(x1 + W * 0.2, 0, 60, WindowStyle::Fixed);
    d.window(x1 + W * 0.8, 0, 60, WindowStyle::Fixed);
    if (b.garageCars == 0)
        d.window(x2, fy / 2, 48);
    d.door((x1 + kx) / 2, D, 72, DoorStyle::Sliding);
    // The kitchen run along the back wall, west to east.
    struct Part { FixtureKind k; double w; };
    std::vector<Part> run{{FixtureKind::Refrigerator, 3}, {FixtureKind::BaseCabinet, 1.5}, {FixtureKind::Range, 2.5}, {FixtureKind::BaseCabinet, 1.5},
                          {FixtureKind::SinkBase, 3}, {FixtureKind::Dishwasher, 2}, {FixtureKind::BaseCabinet, 2}};
    double cursor = kx + 0.3, sinkX = 0;
    for (const Part &part : run) {
        if (cursor + part.w > xe - 0.2)
            break;
        d.fixture(part.k, cursor + part.w / 2, D - 0.5);
        if (part.k == FixtureKind::SinkBase)
            sinkX = cursor + part.w / 2;
        cursor += part.w;
    }
    if (sinkX > 0)
        d.window(sinkX, D, 36, WindowStyle::Casement);
    if (b.island && xe - kx >= 12 && D - fy >= 11.5) {
        Fixture isl = d.p.makeFixture(FixtureKind::Island, d.pt((kx + xe) / 2, fy + (D - fy) * 0.38), {0, 1});
        isl.width = units::feet(std::min(7.0, (xe - kx) - 5));
        isl.seatingOverhang = units::inches(12);
        d.p.addFixture(isl);
    }
}

} // namespace

Project buildHouse(const HouseBrief &in, QStringList *notes)
{
    HouseBrief b = in;
    b.stories = std::clamp(b.stories, 1, 2);
    b.bedrooms = std::clamp(b.bedrooms, 1, 6);
    b.fullBaths = std::clamp(b.fullBaths, 1, 4);
    b.halfBaths = std::clamp(b.halfBaths, 0, 2);
    b.garageCars = std::clamp(b.garageCars, 0, 3);
    b.width = std::clamp(b.width, 24.0, 120.0);
    b.depth = std::clamp(b.depth, 22.0, 60.0);
    auto note = [&](const QString &s) {
        if (notes)
            *notes << s;
    };
    // Who goes where.
    std::vector<Item> privateItems, serviceItems;
    const bool suite = b.primarySuite && b.fullBaths >= 1;
    privateItems.push_back(suite ? Item{Kind::PrimarySuite, QObject::tr("Primary bedroom"), 24}
                                 : Item{Kind::Bed, QObject::tr("Primary bedroom"), 13});
    for (int i = 2; i <= b.bedrooms; ++i)
        privateItems.push_back({Kind::Bed, QObject::tr("Bedroom %1").arg(i), 11.5});
    const int hallBaths = b.fullBaths - (suite ? 1 : 0);
    for (int i = 0; i < hallBaths; ++i)
        privateItems.push_back({Kind::Bath, hallBaths > 1 ? QObject::tr("Bath %1").arg(i + 1) : QObject::tr("Bath"), 8.5});
    auto &down = b.stories == 2 ? serviceItems : privateItems;
    for (int i = 0; i < b.halfBaths; ++i)
        down.push_back({Kind::Half, b.halfBaths > 1 ? QObject::tr("Powder room %1").arg(i + 1) : QObject::tr("Powder room"), 5.5});
    if (b.office)
        down.push_back({Kind::Office, QObject::tr("Office"), 10.5});
    if (b.laundry)
        privateItems.push_back({Kind::Laundry, QObject::tr("Laundry"), 7});
    if (b.stories == 2)
        serviceItems.push_back({Kind::Closet, QObject::tr("Coat closet"), 4});

    Project p;
    const double D = std::round(b.depth * 2) / 2;
    double W = std::round(b.width * 2) / 2;
    const double hy = std::round((D - kHall) / 2 * 2) / 2;
    // Wide enough for the rooms asked for: grow the house rather than squeeze them.
    std::vector<Item> front, back, f1, b1;
    double L = 0, L1 = 0;
    const double minPublic = 24 + (b.mudroom ? 7 : 0) + (b.pantry ? 5 : 0);
    if (b.stories == 1) {
        split(privateItems, front, back);
        L = std::round(std::max(sumOf(front), sumOf(back)) * 2) / 2;
        if (W < L + minPublic) {
            W = L + minPublic;
            note(QObject::tr("Widened to %1' so the rooms asked for fit at their usual sizes.").arg(W));
        }
    } else {
        split(serviceItems, f1, b1);
        split(privateItems, front, back);
        L1 = std::round(std::max({sumOf(f1), sumOf(b1), 15.0}) * 2) / 2;
        const double up = std::round(std::max(sumOf(front), sumOf(back)) * 2) / 2;
        const double need = std::max(up + 4, L1 + minPublic - 4);
        if (W < need) {
            W = need;
            note(QObject::tr("Widened to %1' so the rooms asked for fit at their usual sizes.").arg(W));
        }
    }
    const double gw = b.garageCars == 0 ? 0 : b.garageCars == 1 ? 12 : b.garageCars == 2 ? 22 : 32;
    const double gd = b.garageCars == 0 ? 0 : std::min(D, 24.0);
    Draw d{p, b.garageLeft, W + gw};

    auto addGarage = [&] {
        if (gw <= 0)
            return;
        d.room(QObject::tr("Garage"), W, 0, W + gw, gd);
        if (b.garageCars == 3) {
            d.opening(OpeningKind::Door, W + 9.5, 0, 16 * 12, DoorStyle::Garage, WindowStyle::Sliding, 84);
            d.opening(OpeningKind::Door, W + 25.5, 0, 9 * 12, DoorStyle::Garage, WindowStyle::Sliding, 84);
        } else {
            d.opening(OpeningKind::Door, W + gw / 2, 0, (b.garageCars == 1 ? 9 : 16) * 12, DoorStyle::Garage, WindowStyle::Sliding, 84);
        }
        d.door(W + gw - 3, gd, 36);
        if (!b.mudroom)
            d.door(W, gd - 3, 36);
    };
    auto shell = [&](bool withGarage) {
        if (withGarage && gw > 0 && gd < D)
            d.outline({{0, 0}, {W + gw, 0}, {W + gw, gd}, {W, gd}, {W, D}, {0, D}});
        else if (withGarage && gw > 0)
            d.outline({{0, 0}, {W + gw, 0}, {W + gw, D}, {0, D}});
        else
            d.outline({{0, 0}, {W, 0}, {W, D}, {0, D}});
    };

    if (b.stories == 1) {
        shell(true);
        if (gw > 0)
            d.wall(W, 0, W, gd);  // between the house and the garage, before the doors that go in it
        // The hall opens into the living area; the wing's end wall either side of it.
        wing(d, 0, L, D, hy, front, back, W);
        publicZone(d, b, L, W, D, gd);
        addGarage();
    } else {
        // Downstairs: a short wing of the office and powder room; the stair
        // climbs along its end wall from the living room and arrives in the
        // upstairs hall; upstairs: the bedrooms either side of that hall.
        shell(true);
        if (gw > 0)
            d.wall(W, 0, W, gd);
        wing(d, 0, L1, D, hy, f1, b1, W);
        publicZone(d, b, L1, W, D, gd);
        addGarage();
        const Id first = p.activeLevel();
        const Id second = p.addLevelAbove();
        const double sw = 40.0 / 12;
        Stair s = p.makeStair(d.pt(L1 + 0.25 + sw / 2, 0), {0, 1});
        s.level = first;
        s.width = units::inches(40);
        const StairLayout lay = layoutStair(p, s);
        const double run = lay.risers > 1 ? (lay.risers - 1) * lay.tread / units::feet(1) : 12.5;
        s.start = d.pt(L1 + 0.25 + sw / 2, std::max(0.5, hy - run));
        if (hy - run < 2.5)
            note(QObject::tr("The stair starts close to the front wall: step onto it from the side, or make the house deeper."));
        p.addStair(s);

        p.setActiveLevel(second);
        shell(false);
        wing(d, 0, W, D, hy, front, back, W, L1, L1 + 0.5 + sw);
        p.setActiveLevel(first);
    }
    p.roof = {true, b.roof, b.pitch, units::inches(12)};
    note(QObject::tr("A first draft: drag walls to adjust room sizes; rooms, doors and windows move with them."));
    addSmokeAlarms(p);  // bedrooms, outside them and each floor (IRC R314)
    return p;
}

} // namespace hewn
