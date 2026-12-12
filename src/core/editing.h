#pragma once
// Direct-manipulation edits: dragging wall corners, pushing walls and sliding
// doors and windows. Rooms whose corners sit on a moved point move with it,
// so walls and rooms stay in step.
#include "model.h"

#include <optional>
#include <vector>

namespace hewn {

// One end of one wall.
struct WallEnd {
    Id wall = 0;
    bool atStart = true;
};

enum class HitKind { None, Corner, Opening, Fixture, Stair, Wall };

struct Hit {
    HitKind kind = HitKind::None;
    Id id = 0;              // opening or wall id
    Vec2 point;             // the corner position for HitKind::Corner
};

// What is under `p`. Corners win over doors and windows, then stairs, then walls.
Hit hitTest(const Project &project, Vec2 p, double tolerance);

// Every wall end at `p` on the active floor (walls that meet at a corner).
std::vector<WallEnd> wallEndsAt(const Project &project, Vec2 p, double tolerance = 1.0);

// Moves a corner: every wall end and room corner at `from` goes to `to`.
void moveCorner(Project &project, Vec2 from, Vec2 to);

// Moves a wall sideways by `distance` (along its normal). Walls joined to its
// ends stretch to follow, and so do room corners.
void pushWall(Project &project, Id wallId, double distance);

// Changes a wall's length by moving its end. A wall joined square to that end
// slides along with it, so rectangles stay rectangles; otherwise the joined
// walls stretch.
void setWallLength(Project &project, Id wallId, double length);

// The offset along the host wall that puts an opening's centre nearest `p`,
// rounded to the inch and kept fully inside the wall.
double slideOffset(const Wall &wall, const Opening &opening, Vec2 p);

// Keeps openings inside their walls after the walls change length.
void clampOpenings(Project &project);

} // namespace hewn
