#pragma once
// Snapping turns a rough mouse position into the point the user meant.
#include "geometry.h"
#include "model.h"

namespace hewn {

enum class SnapKind { None, Grid, Endpoint, OnWall, Angle, Midpoint, Face, Opening };

// A short name for what was snapped to ("end", "midpoint", "face"...), for the cursor read-out.
const char *snapKindName(SnapKind kind);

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
    bool midpoints = true;     // the middle of each wall
    bool wallFaces = true;     // along the faces of walls, and their corners
    bool openings = true;      // the edges and centre of each door and window
    bool preferCentreLine = true;  // near a wall: its centre line before its faces (drawing walls)
    // Ortho lock: from an anchor the point always stays on a line at a whole
    // number of steps (15, 45 or 90 degrees); other snaps slide onto that line.
    bool ortho = false;
    double orthoStepDegrees = 90.0;
    std::vector<Id> ignoreWalls;  // walls being dragged never snap to themselves
};

// Priority: wall endpoints, wall midpoints and opening edges, then the nearest
// point on a wall (its centre line, or a face), then angle lock relative to
// `anchor` (when given), then the grid. With ortho on and an anchor, the
// result is always on an ortho line from the anchor.
SnapResult snapPoint(const Project &project, Vec2 raw, const SnapSettings &settings,
                     const Vec2 *anchor = nullptr);

Vec2 snapToGrid(Vec2 p, double spacing);

// Every corner of the walls' faces on a level: outside and inside corners
// where walls meet, the corners of T joints, and the square ends of walls
// that stop free.
std::vector<Vec2> wallFaceCorners(const Project &project, Id level);

// Keeps the distance from anchor but rounds the direction to the nearest step.
Vec2 snapAngle(Vec2 anchor, Vec2 p, double stepDegrees);

// The point on the ortho line from anchor nearest p, the line picked by `toward`'s direction.
Vec2 projectOnOrtho(Vec2 anchor, Vec2 toward, Vec2 p, double stepDegrees);

} // namespace hewn
