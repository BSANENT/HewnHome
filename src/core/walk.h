#pragma once
// Walking through the house in 3D: where a walk starts, and moving at eye
// height without passing through walls (doors let you through).
#include "model.h"

namespace hewn {

constexpr double kEyeHeight = 1600.0;    // mm above the floor
constexpr double kWalkRadius = 250.0;    // how close you can get to a wall

struct WalkPose {
    Vec2 position;
    Vec2 facing{0, 1};
    Id level = 0;
};

// Outside the front door looking at it, or the middle of the biggest room.
WalkPose walkStart(const Project &p);

// Moves from `from` towards `to` on a floor, sliding along walls rather than
// passing through them. Doorways are open; windows and walls are not.
Vec2 walkStep(const Project &p, Id level, Vec2 from, Vec2 to, double radius = kWalkRadius);

// True if standing at `at` would put you inside a wall.
bool walkBlocked(const Project &p, Id level, Vec2 at, double radius = kWalkRadius);

} // namespace hewn
