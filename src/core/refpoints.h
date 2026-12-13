#pragma once
// Reference points: marks the user places to measure to (a spot on a wall, a
// fixture's centre line, anywhere on the plan). A point on a wall or fixture
// rides along with it, and dimensions tied to points follow them.
#include "model.h"

namespace hewn {

// Ties a point to the wall or fixture under it (on its level), or to nothing.
void attachPoint(const Project &project, Annotation &point);

// Ties a note's leader tip (its `end`) to the reference point, wall or
// fixture under it, so the arrow follows it.
void attachLeader(const Project &project, Annotation &note);

// Moves points with their walls and fixtures, and dimension ends with their
// points. Points whose host is gone stay where they were. Returns whether anything moved.
bool resolveReferences(Project &project);

// The reference point at `p` on the active level, within `tolerance`, or 0.
Id pointAt(const Project &project, Vec2 p, double tolerance);

// "A", "B", ... the next free single-letter name for a new point.
QString nextPointName(const Project &project);

} // namespace hewn
