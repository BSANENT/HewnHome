#include "fixtures.h"

#include <algorithm>
#include <cmath>

namespace hewn {

namespace {
double in(double v) { return units::inches(v); }
std::vector<double> ins(std::initializer_list<double> v)
{
    std::vector<double> out;
    for (double x : v)
        out.push_back(in(x));
    return out;
}
// Every 3" from `from` to `to` inches.
std::vector<double> steps(int from, int to)
{
    std::vector<double> out;
    for (int w = from; w <= to; w += 3)
        out.push_back(in(w));
    return out;
}
} // namespace

const std::vector<FixtureSpec> &fixtureCatalog()
{
    static const std::vector<FixtureSpec> catalog = {
        // Cabinets in the usual stock sizes: base cabinets 24" deep and 34 1/2" tall
        // plus a 1 1/2" top; wall cabinets 12" deep; tall cabinets 84" to 96".
        {FixtureKind::BaseCabinet, QStringLiteral("Base cabinet"), QStringLiteral("Base cabinets"), in(24), in(24), in(36), 0, steps(9, 48)},
        {FixtureKind::DrawerBase, QStringLiteral("Drawer base"), QStringLiteral("Base cabinets"), in(18), in(24), in(36), 0, steps(12, 36)},
        {FixtureKind::SinkBase, QStringLiteral("Sink base"), QStringLiteral("Base cabinets"), in(36), in(24), in(36), 0, ins({24, 27, 30, 33, 36, 42, 48})},
        {FixtureKind::BlindCornerBase, QStringLiteral("Blind corner base"), QStringLiteral("Base cabinets"), in(42), in(24), in(36), 0, steps(36, 48)},
        {FixtureKind::LazySusanBase, QStringLiteral("Lazy Susan corner base"), QStringLiteral("Base cabinets"), in(36), in(36), in(36), 0, ins({33, 36})},
        {FixtureKind::Island, QStringLiteral("Island"), QStringLiteral("Base cabinets"), in(72), in(36), in(36), 0, {}, false},
        {FixtureKind::WallCabinet, QStringLiteral("Wall cabinet"), QStringLiteral("Wall cabinets"), in(30), in(12), in(30), in(54), steps(9, 48), true,
         ins({12, 15, 18, 24, 30, 36, 42})},
        {FixtureKind::WallBlindCorner, QStringLiteral("Wall blind corner"), QStringLiteral("Wall cabinets"), in(27), in(12), in(30), in(54), steps(24, 36), true,
         ins({30, 36, 42})},
        {FixtureKind::WallCorner, QStringLiteral("Wall corner, angled"), QStringLiteral("Wall cabinets"), in(24), in(24), in(30), in(54), ins({24}), true,
         ins({30, 36, 42})},
        {FixtureKind::WallOverFridge, QStringLiteral("Over-refrigerator cabinet"), QStringLiteral("Wall cabinets"), in(36), in(24), in(15), in(69), ins({30, 33, 36}), true,
         ins({12, 15, 18, 24})},
        {FixtureKind::TallCabinet, QStringLiteral("Pantry cabinet"), QStringLiteral("Tall cabinets"), in(24), in(24), in(84), 0, ins({12, 15, 18, 24, 30, 33, 36}), true,
         ins({84, 90, 96})},
        {FixtureKind::OvenCabinet, QStringLiteral("Wall oven cabinet"), QStringLiteral("Tall cabinets"), in(30), in(24), in(84), 0, ins({27, 30, 33}), true,
         ins({84, 90, 96})},
        {FixtureKind::LinenCabinet, QStringLiteral("Linen cabinet"), QStringLiteral("Tall cabinets"), in(18), in(21), in(84), 0, ins({12, 15, 18, 24}), true,
         ins({84, 90, 96})},
        {FixtureKind::BaseFiller, QStringLiteral("Base filler"), QStringLiteral("Fillers"), in(3), in(24), in(36), 0, ins({1, 1.5, 2, 3, 4, 6})},
        {FixtureKind::WallFiller, QStringLiteral("Wall filler"), QStringLiteral("Fillers"), in(3), in(12), in(30), in(54), ins({1, 1.5, 2, 3, 4, 6}), true,
         ins({12, 15, 18, 24, 30, 36, 42})},
        {FixtureKind::TallFiller, QStringLiteral("Tall filler"), QStringLiteral("Fillers"), in(3), in(24), in(84), 0, ins({1, 1.5, 2, 3, 4, 6}), true,
         ins({84, 90, 96})},
        {FixtureKind::Refrigerator, QStringLiteral("Refrigerator"), QStringLiteral("Kitchen appliances"), in(36), in(30), in(70), 0, ins({30, 33, 36})},
        {FixtureKind::Range, QStringLiteral("Range"), QStringLiteral("Kitchen appliances"), in(30), in(26), in(36), 0, ins({30, 36})},
        {FixtureKind::Dishwasher, QStringLiteral("Dishwasher"), QStringLiteral("Kitchen appliances"), in(24), in(24), in(34.5), 0, ins({18, 24})},
        {FixtureKind::RangeHood, QStringLiteral("Range hood"), QStringLiteral("Kitchen appliances"), in(30), in(20), in(6), in(60), ins({30, 36})},
        {FixtureKind::Microwave, QStringLiteral("Microwave over the range"), QStringLiteral("Kitchen appliances"), in(30), in(16), in(17), in(54), ins({30})},
        {FixtureKind::Toilet, QStringLiteral("Toilet"), QStringLiteral("Bath"), in(20), in(28), in(30), 0, {}},
        {FixtureKind::Vanity, QStringLiteral("Vanity"), QStringLiteral("Bath"), in(30), in(21), in(34), 0, ins({18, 24, 30, 36, 42, 48}), true, ins({32, 34, 36})},
        {FixtureKind::DoubleVanity, QStringLiteral("Double vanity"), QStringLiteral("Bath"), in(60), in(21), in(34), 0, ins({60, 72}), true, ins({32, 34, 36})},
        {FixtureKind::VanityDrawers, QStringLiteral("Vanity drawer base"), QStringLiteral("Bath"), in(18), in(21), in(34), 0, ins({12, 15, 18, 21, 24}), true, ins({32, 34, 36})},
        {FixtureKind::Bathtub, QStringLiteral("Bathtub"), QStringLiteral("Bath"), in(60), in(30), in(20), 0, ins({60, 66, 72})},
        {FixtureKind::Shower, QStringLiteral("Shower"), QStringLiteral("Bath"), in(36), in(36), in(80), 0, ins({32, 36, 42, 48, 60})},
        {FixtureKind::TubShower, QStringLiteral("Tub and shower"), QStringLiteral("Bath"), in(60), in(32), in(20), 0, ins({60, 66, 72})},
        {FixtureKind::FreestandingTub, QStringLiteral("Freestanding tub"), QStringLiteral("Bath"), in(66), in(32), in(24), 0, ins({55, 60, 66, 72}), false},
        {FixtureKind::WalkInShower, QStringLiteral("Walk-in shower"), QStringLiteral("Bath"), in(60), in(36), in(80), 0, ins({48, 54, 60, 72})},
        {FixtureKind::NeoAngleShower, QStringLiteral("Neo-angle shower"), QStringLiteral("Bath"), in(38), in(38), in(80), 0, ins({36, 38, 42})},
        {FixtureKind::WallHungToilet, QStringLiteral("Wall-hung toilet"), QStringLiteral("Bath"), in(15), in(22), in(16), 0, {}},
        {FixtureKind::Bidet, QStringLiteral("Bidet"), QStringLiteral("Bath"), in(15), in(24), in(15), 0, {}},
        {FixtureKind::PedestalSink, QStringLiteral("Pedestal sink"), QStringLiteral("Bath"), in(22), in(18), in(34), 0, ins({20, 22, 24, 27})},
        {FixtureKind::WallSink, QStringLiteral("Wall-mount sink"), QStringLiteral("Bath"), in(20), in(17), in(34), 0, ins({16, 18, 20, 24})},
        {FixtureKind::MedicineCabinet, QStringLiteral("Medicine cabinet"), QStringLiteral("Bath"), in(16), in(5), in(26), in(48), ins({15, 16, 20, 24, 30, 36})},
        {FixtureKind::TowelBar, QStringLiteral("Towel bar"), QStringLiteral("Bath"), in(24), in(3), in(2), in(42), ins({18, 24, 30, 36})},
        {FixtureKind::GrabBar, QStringLiteral("Grab bar"), QStringLiteral("Bath"), in(36), in(3), in(2), in(34), ins({18, 24, 32, 36, 42})},
        {FixtureKind::PaperHolder, QStringLiteral("Paper holder"), QStringLiteral("Bath"), in(7), in(4), in(4), in(26), {}},
        {FixtureKind::Washer, QStringLiteral("Washer"), QStringLiteral("Laundry and utility"), in(27), in(30), in(38), 0, {}},
        {FixtureKind::Dryer, QStringLiteral("Dryer"), QStringLiteral("Laundry and utility"), in(27), in(30), in(38), 0, {}},
        {FixtureKind::WaterHeater, QStringLiteral("Water heater"), QStringLiteral("Laundry and utility"), in(24), in(24), in(60), 0, {}},
        // Electrical: the footprint is the plan symbol; elevation is the box's height on the wall.
        {FixtureKind::Outlet, QStringLiteral("Outlet"), QStringLiteral("Electrical"), in(8), in(6), in(4), in(16), {}},
        {FixtureKind::GfciOutlet, QStringLiteral("GFCI outlet"), QStringLiteral("Electrical"), in(8), in(6), in(4), in(42), {}},
        {FixtureKind::Switch, QStringLiteral("Light switch"), QStringLiteral("Electrical"), in(6), in(6), in(4), in(46), {}},
        {FixtureKind::ThreeWaySwitch, QStringLiteral("3-way switch"), QStringLiteral("Electrical"), in(6), in(6), in(4), in(46), {}},
        {FixtureKind::CeilingLight, QStringLiteral("Ceiling light"), QStringLiteral("Electrical"), in(12), in(12), in(4), 0, {}, false},
        {FixtureKind::RecessedLight, QStringLiteral("Recessed light"), QStringLiteral("Electrical"), in(8), in(8), in(4), 0, {}, false},
        {FixtureKind::WallLight, QStringLiteral("Wall light"), QStringLiteral("Electrical"), in(10), in(6), in(4), in(66), {}},
        {FixtureKind::CeilingFan, QStringLiteral("Ceiling fan"), QStringLiteral("Electrical"), in(52), in(52), in(12), 0, ins({42, 52, 60}), false},
        {FixtureKind::SmokeAlarm, QStringLiteral("Smoke alarm"), QStringLiteral("Electrical"), in(9), in(9), in(2), 0, {}, false},
        {FixtureKind::ExhaustFan, QStringLiteral("Bath fan"), QStringLiteral("Electrical"), in(12), in(12), in(4), 0, {}, false},
        // Furniture: standard US sizes, to check that rooms work. Not on the materials list.
        {FixtureKind::QueenBed, QStringLiteral("Queen bed"), QStringLiteral("Furniture"), in(60), in(80), in(24), 0, {}},
        {FixtureKind::KingBed, QStringLiteral("King bed"), QStringLiteral("Furniture"), in(76), in(80), in(24), 0, {}},
        {FixtureKind::TwinBed, QStringLiteral("Twin bed"), QStringLiteral("Furniture"), in(39), in(75), in(22), 0, ins({39, 54})},
        {FixtureKind::Sofa, QStringLiteral("Sofa"), QStringLiteral("Furniture"), in(84), in(36), in(34), 0, ins({72, 84, 96})},
        {FixtureKind::Loveseat, QStringLiteral("Loveseat"), QStringLiteral("Furniture"), in(60), in(36), in(34), 0, {}},
        {FixtureKind::Armchair, QStringLiteral("Armchair"), QStringLiteral("Furniture"), in(32), in(34), in(34), 0, {}, false},
        {FixtureKind::DiningTable, QStringLiteral("Dining table"), QStringLiteral("Furniture"), in(72), in(40), in(30), 0, ins({48, 60, 72, 84, 96}), false},
        {FixtureKind::CoffeeTable, QStringLiteral("Coffee table"), QStringLiteral("Furniture"), in(48), in(24), in(18), 0, {}, false},
        {FixtureKind::Desk, QStringLiteral("Desk"), QStringLiteral("Furniture"), in(54), in(24), in(30), 0, ins({48, 54, 60})},
        {FixtureKind::Dresser, QStringLiteral("Dresser"), QStringLiteral("Furniture"), in(60), in(20), in(34), 0, ins({36, 48, 60, 72})},
        {FixtureKind::Nightstand, QStringLiteral("Nightstand"), QStringLiteral("Furniture"), in(22), in(18), in(26), 0, {}},
        {FixtureKind::TvConsole, QStringLiteral("TV console"), QStringLiteral("Furniture"), in(60), in(18), in(24), 0, ins({48, 60, 72})},
        {FixtureKind::Bookshelf, QStringLiteral("Bookshelf"), QStringLiteral("Furniture"), in(36), in(12), in(72), 0, {}},
        // Closets: the footprint is the 24" hanging space in front of the wall; the shelf is 12" deep.
        {FixtureKind::ClosetShelfRod, QStringLiteral("Shelf and rod"), QStringLiteral("Closets"), in(48), in(24), in(68), 0, {}},
        {FixtureKind::ClosetDoubleRod, QStringLiteral("Double hanging rods"), QStringLiteral("Closets"), in(48), in(24), in(84), 0, {}},
        {FixtureKind::ClosetShelves, QStringLiteral("Closet shelf tower"), QStringLiteral("Closets"), in(24), in(14), in(84), 0, ins({18, 24, 30, 36})},
        // Fireplaces: the footprint is the surround; the hearth is in front of it.
        {FixtureKind::Fireplace, QStringLiteral("Fireplace"), QStringLiteral("Fireplaces and built-ins"), in(60), in(24), in(54), 0, ins({48, 54, 60, 66, 72})},
        {FixtureKind::FireplaceChase, QStringLiteral("Fireplace in a chase"), QStringLiteral("Fireplaces and built-ins"), in(60), in(4), in(54), 0,
         ins({48, 54, 60, 66, 72})},
        {FixtureKind::BuiltInBookcase, QStringLiteral("Built-in bookcase"), QStringLiteral("Fireplaces and built-ins"), in(36), in(14), in(84), 0,
         ins({24, 30, 36, 42, 48}), true, ins({36, 48, 84, 96})},
        {FixtureKind::BuiltInBench, QStringLiteral("Built-in bench"), QStringLiteral("Fireplaces and built-ins"), in(48), in(18), in(18), 0, {}},
    };
    return catalog;
}

const FixtureSpec &fixtureSpec(FixtureKind kind)
{
    const auto &c = fixtureCatalog();
    auto it = std::find_if(c.begin(), c.end(), [kind](const FixtureSpec &s) { return s.kind == kind; });
    return it != c.end() ? *it : c.front();
}

Fixture Project::makeFixture(FixtureKind kind, Vec2 position, Vec2 facing)
{
    const FixtureSpec &s = fixtureSpec(kind);
    Fixture f;
    f.id = nextId();
    f.level = activeLevel();
    f.kind = kind;
    f.position = position;
    f.facing = facing.length() > 0 ? facing.normalized() : Vec2{0, -1};
    f.width = s.width;
    f.depth = s.depth;
    f.height = s.height;
    f.elevation = s.elevation;
    f.cabinetStyle = defaults.cabinetDoors;
    f.layer = layerForFixture(kind);
    return f;
}

FixtureKind plumbingRole(FixtureKind k)
{
    switch (k) {
    case FixtureKind::WallHungToilet: return FixtureKind::Toilet;
    case FixtureKind::FreestandingTub: case FixtureKind::TubShower: return FixtureKind::Bathtub;
    case FixtureKind::WalkInShower: case FixtureKind::NeoAngleShower: return FixtureKind::Shower;
    case FixtureKind::PedestalSink: case FixtureKind::WallSink: case FixtureKind::Bidet: return FixtureKind::Vanity;
    default: return k;
    }
}

bool placeAgainstWall(const Project &project, Fixture &f, Vec2 cursor, double reach)
{
    f.position = cursor;
    if (!fixtureSpec(f.kind).againstWall)
        return false;
    const Wall *best = nullptr;
    double bestDist = reach;
    for (const Wall &w : project.walls()) {
        if (w.level != f.level || w.length() < 1)
            continue;
        const double d = distance(closestPointOnSegment(cursor, w.start, w.end), cursor) - w.thickness / 2;
        if (d < bestDist) {
            bestDist = d;
            best = &w;
        }
    }
    if (!best)
        return false;
    const Vec2 dir = (best->end - best->start).normalized();
    Vec2 n = dir.perpendicular();
    if (dot(cursor - best->start, n) < 0)
        n = n * -1;  // face the side the cursor is on
    // Slide along the wall with the cursor, but keep the whole item clear of
    // the walls at either end (taken as the same thickness).
    double along = dot(cursor - best->start, dir);
    const double len = best->length(), inset = best->thickness / 2 + f.width / 2;
    if (len > 2 * inset)
        along = std::clamp(along, inset, len - inset);
    f.facing = n;
    f.position = best->start + dir * along + n * (best->thickness / 2 + f.depth / 2);

    // Butt up against a neighbour on the same wall, so cabinet runs close up
    // and never overlap. Two passes settle a item squeezed between two others.
    if (isElectrical(f.kind))
        return true;  // outlets and switches can sit anywhere along a wall
    for (int pass = 0; pass < 2; ++pass)
    for (const Fixture &o : project.fixtures()) {
        if (o.id == f.id || isElectrical(o.kind) || o.level != f.level || dot(o.facing, n) < 0.999 || o.elevation != f.elevation)
            continue;
        const Vec2 oBack = o.position - o.facing * (o.depth / 2), back = f.position - n * (f.depth / 2);
        if (std::abs(dot(oBack - back, n)) > 1.0)
            continue;  // not on the same wall face
        const double gapAlong = dot(f.position - o.position, dir);
        const double touching = (o.width + f.width) / 2;
        const double gap = std::abs(gapAlong) - touching;
        if (gap < units::inches(6))
            f.position = f.position + dir * ((gapAlong >= 0 ? touching : -touching) - gapAlong);
    }
    return true;
}

} // namespace hewn
