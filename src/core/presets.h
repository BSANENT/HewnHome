#pragma once
// Ready-made rooms: a name, a usual size, the floor that suits it, and the
// fixtures and furniture that make it work. Dropped with one click.
#include "model.h"

#include <QString>
#include <vector>

namespace hewn {

struct PresetItem {
    FixtureKind kind;
    Vec2 at;              // feet from the room's lower-left corner (before turning)
    Vec2 facing{0, 0};    // for free-standing items; zero means back up against the nearest wall
};

struct RoomPreset {
    QString name;
    QString group;   // "Bedrooms", "Baths", "Kitchen and living", "Utility"
    double width;    // feet, along x
    double depth;    // feet, along y
    std::vector<PresetItem> items;
};

const std::vector<RoomPreset> &roomPresets();

// The room's outline with its lower-left corner at `corner`, turned a
// quarter turn when `turned` (width and depth swap).
Polygon presetOutline(const RoomPreset &preset, Vec2 corner, bool turned);

// Adds the room, the walls it needs (sharing any already there when
// `buildWalls`), and its items. `furnish` false leaves furniture out but keeps
// cabinets and plumbing fixtures. Returns the new room's id.
Id addRoomPreset(Project &project, const RoomPreset &preset, Vec2 corner, bool turned, bool buildWalls, bool furnish);

} // namespace hewn
