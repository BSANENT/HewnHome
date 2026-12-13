#pragma once
// Snapping turns a rough mouse position into the point the user meant.
#include "geometry.h"
#include "model.h"

namespace hewn {

enum class SnapKind { None, Grid, Endpoint, OnWall, Angle };

struct SnapResult {
    Vec2 point;
    SnapKind kind = SnapKind::None;
};

struct SnapSettings {
    double gridSpacing = units::inches(6);
    double tolerance = units::inches(9);  // in model mm; the view scales this by zoom
    double angleStepDegrees = 15.0;
    bool grid = true;
    bool endpoints = true;
    bool onWall = true;
    bool angles = true;
    bool faceCorners = false;  // the corners of the wall faces, inside and out (for measuring and moving)
    std::vector<Id> ignoreWalls;  // walls being dragged never snap to themselves
};

// Priority: wall endpoints, then the nearest point on a wall, then angle lock
// relative to `anchor` (when given), then the grid.
SnapResult snapPoint(const Project &project, Vec2 raw, const SnapSettings &settings,
                     const Vec2 *anchor = nullptr);

Vec2 snapToGrid(Vec2 p, double spacing);

// Every corner of the walls' faces on a level: outside and inside corners
// where walls meet, the corners of T joints, and the square ends of walls
// that stop free.
std::vector<Vec2> wallFaceCorners(const Project &project, Id level);

// Keeps the distance from anchor but rounds the direction to the nearest step.
Vec2 snapAngle(Vec2 anchor, Vec2 p, double stepDegrees);

} // namespace hewn
