#pragma once
// Whole-selection edits: copy and paste, duplicate, mirror, rotate and nudge.
#include "model.h"

#include <functional>
#include <vector>

namespace hewn {

struct Selection {
    std::vector<Wall> walls;
    std::vector<Opening> openings;  // only those hosted by walls in `walls`
    std::vector<Room> rooms;
    std::vector<Fixture> fixtures;  // picked directly, or standing in a picked room
    std::vector<Annotation> annotations;  // notes and dimensions, picked directly
    std::vector<Deck> decks;

    bool empty() const { return walls.empty() && rooms.empty() && fixtures.empty() && annotations.empty() && decks.empty(); }
};

// What a set of selected ids means for editing. A selected room brings the
// walls that run along its edges, and walls bring their doors and windows.
Selection gather(const Project &project, const std::vector<Id> &ids);

struct Bounds {
    Vec2 min, max;
    Vec2 center() const { return (min + max) * 0.5; }
    double width() const { return max.x - min.x; }
    double height() const { return max.y - min.y; }
};
Bounds bounds(const Selection &selection);

using PointMap = std::function<Vec2(Vec2)>;

// Moves the selected items (already in the project) through `map`. Set
// `mirrors` for reflections so doors keep swinging into the same room.
void transformInPlace(Project &project, const Selection &selection, const PointMap &map, bool mirrors = false);

// Adds a copy of `selection` passed through `map`, with fresh ids.
// Returns the ids of the new walls, openings and rooms.
std::vector<Id> insertCopy(Project &project, const Selection &selection, const PointMap &map);

// Common maps.
PointMap translateBy(Vec2 delta);
PointMap mirrorLeftRight(double centerX);
PointMap mirrorTopBottom(double centerY);
PointMap rotateQuarter(Vec2 center, bool clockwise);

} // namespace hewn
