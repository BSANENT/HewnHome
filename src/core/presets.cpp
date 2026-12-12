#include "presets.h"

#include "editing.h"
#include "finishes.h"
#include "fixtures.h"

namespace hewn {

const std::vector<RoomPreset> &roomPresets()
{
    using K = FixtureKind;
    static const std::vector<RoomPreset> presets{
        {QStringLiteral("Bedroom"), QStringLiteral("Bedrooms"), 11, 12,
         {{K::QueenBed, {5.5, 11.5}}, {K::Nightstand, {2.5, 11.5}}, {K::Nightstand, {8.5, 11.5}}, {K::Dresser, {5.5, 0.5}}}},
        {QStringLiteral("Primary bedroom"), QStringLiteral("Bedrooms"), 14, 16,
         {{K::KingBed, {7, 15.5}}, {K::Nightstand, {3.4, 15.5}}, {K::Nightstand, {10.6, 15.5}}, {K::Dresser, {7, 0.5}},
          {K::Armchair, {11.5, 4}, {-1, 1}}}},
        {QStringLiteral("Kid's bedroom"), QStringLiteral("Bedrooms"), 10, 11,
         {{K::TwinBed, {0.5, 7.5}}, {K::Desk, {7, 10.5}}, {K::Dresser, {9.5, 3}}}},
        {QStringLiteral("Bath"), QStringLiteral("Baths"), 8, 5,
         {{K::Bathtub, {0.5, 2.5}}, {K::Toilet, {4.2, 0.5}}, {K::Vanity, {6.4, 4.5}}}},
        {QStringLiteral("Half bath"), QStringLiteral("Baths"), 5, 5, {{K::Toilet, {1.5, 4.5}}, {K::Vanity, {4.5, 2}}}},
        {QStringLiteral("Primary bath"), QStringLiteral("Baths"), 10, 9,
         {{K::DoubleVanity, {5, 8.5}}, {K::Shower, {1.5, 1.5}}, {K::Toilet, {9.5, 2}}, {K::Bathtub, {6, 0.5}}}},
        {QStringLiteral("Kitchen"), QStringLiteral("Kitchen and living"), 12, 14,
         {{K::Refrigerator, {1.8, 13.5}}, {K::BaseCabinet, {4.3, 13.5}}, {K::SinkBase, {6.8, 13.5}}, {K::Dishwasher, {9.2, 13.5}},
          {K::BaseCabinet, {11.5, 10.8}}, {K::Range, {11.5, 8.5}}, {K::BaseCabinet, {11.5, 6.3}},
          {K::WallCabinet, {4.3, 13.5}}, {K::WallCabinet, {9, 13.5}}}},
        {QStringLiteral("Living room"), QStringLiteral("Kitchen and living"), 14, 16,
         {{K::Sofa, {7, 15.5}}, {K::CoffeeTable, {7, 11}, {0, -1}}, {K::Armchair, {2.2, 8}, {1, 0}}, {K::Armchair, {11.8, 8}, {-1, 0}},
          {K::TvConsole, {7, 0.5}}}},
        {QStringLiteral("Dining room"), QStringLiteral("Kitchen and living"), 11, 12, {{K::DiningTable, {5.5, 6}, {0, -1}}}},
        {QStringLiteral("Office"), QStringLiteral("Kitchen and living"), 10, 11,
         {{K::Desk, {5, 10.5}}, {K::Bookshelf, {9.5, 5}}, {K::Armchair, {2, 2.5}, {1, 1}}}},
        {QStringLiteral("Laundry"), QStringLiteral("Utility"), 8, 6, {{K::Washer, {1.5, 5.5}}, {K::Dryer, {3.9, 5.5}}, {K::BaseCabinet, {6.5, 5.5}}}},
        {QStringLiteral("Walk-in closet"), QStringLiteral("Utility"), 6, 8, {}},
        {QStringLiteral("Mudroom"), QStringLiteral("Utility"), 6, 8, {}},
        {QStringLiteral("Two-car garage"), QStringLiteral("Utility"), 22, 22, {{K::WaterHeater, {1, 21}}}},
    };
    return presets;
}

namespace {
// Local feet (x along the width, y along the depth) to model millimetres.
Vec2 place(const RoomPreset &r, Vec2 corner, bool turned, Vec2 local)
{
    const Vec2 v = turned ? Vec2{r.depth - local.y, local.x} : local;
    return corner + Vec2{units::feet(v.x), units::feet(v.y)};
}
Vec2 turn(Vec2 d, bool turned) { return turned ? Vec2{-d.y, d.x} : d; }
} // namespace

Polygon presetOutline(const RoomPreset &r, Vec2 corner, bool turned)
{
    const double w = units::feet(turned ? r.depth : r.width), d = units::feet(turned ? r.width : r.depth);
    return {corner, corner + Vec2{w, 0}, corner + Vec2{w, d}, corner + Vec2{0, d}};
}

Id addRoomPreset(Project &p, const RoomPreset &preset, Vec2 corner, bool turned, bool buildWalls, bool furnish)
{
    const Polygon outline = presetOutline(preset, corner, turned);
    Room room = p.makeRoom(outline, preset.name);
    if (auto floor = usualFloorFor(preset.name))
        room.floor = *floor;
    p.addRoom(room);
    if (buildWalls)
        for (size_t i = 0; i < outline.size(); ++i)
            for (const auto &[a, b] : uncoveredStretches(p, outline[i], outline[(i + 1) % outline.size()]))
                p.addWall(p.makeWall(a, b));
    for (const PresetItem &item : preset.items) {
        if (!furnish && isFurniture(item.kind))
            continue;
        const Vec2 at = place(preset, corner, turned, item.at);
        const bool free = item.facing.length() > 0;
        Fixture f = p.makeFixture(item.kind, at, free ? turn(item.facing, turned) : Vec2{0, -1});
        if (!free)
            placeAgainstWall(p, f, at, units::feet(2));
        p.addFixture(f);
    }
    return room.id;
}

} // namespace hewn
