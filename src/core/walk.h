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

// True if standing at `at` would put you inside a wall, or through the guard
// rail round a stair's hole in the floor.
bool walkBlocked(const Project &p, Id level, Vec2 at, double radius = kWalkRadius);

// Standing on a stair that starts on `level`: how far up it you are (the tread
// under you, above that floor), or 0 off the stairs. `rise` and `riser` get the
// stair's floor-to-floor and riser heights when you are on one.
double walkStairHeight(const Project &p, Id level, Vec2 at, double *rise = nullptr, double *riser = nullptr);

// True if `at` is over a stair's hole in `level`'s floor (you'd be on the stair below).
bool walkOverStairHole(const Project &p, Id level, Vec2 at);

// Moves from `from` towards `to` like walkStep, following stairs: off the top
// of a stair onto the floor above, and into a stair's hole down onto the stair
// below. `level` is updated to the floor you end up on.
Vec2 walkMove(const Project &p, Id &level, Vec2 from, Vec2 to, double radius = kWalkRadius);

// Where to stand on another floor, near `near`: there if it is in a room and
// clear of walls, else the middle of the nearest room on that floor.
Vec2 walkLanding(const Project &p, Id level, Vec2 near);

} // namespace hewn
