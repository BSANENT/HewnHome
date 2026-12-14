#pragma once
// Snapping turns a rough mouse position into the point the user meant.
#include "geometry.h"
#include "model.h"

namespace hewn {

enum class SnapKind { None, Grid, Endpoint, OnWall, Angle, Midpoint, Face, Opening, Guide };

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
    // Keep straight: a line from an anchor holds square (0 or 90 degrees), or
    // to the angle of a wall already drawn (or square to it), until the mouse
    // is clearly off that line: more than straightToleranceDegrees away and
    // more than `tolerance` to the side. Past that the usual angle snap applies.
    bool keepStraight = true;
    // Guides from any corner: when the mouse lines up across or down the plan with
    // a wall end or face corner, the point lines up exactly and a dotted guide shows.
    bool cornerGuides = true;
    double straightToleranceDegrees = 7.0;
    // Angle steps count from this angle (0: east). A wall's own angle, say.
    double angleBaseDegrees = 0.0;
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

// Keeps the distance from anchor but rounds the direction to the nearest step
// (steps counted from baseDegrees).
Vec2 snapAngle(Vec2 anchor, Vec2 p, double stepDegrees, double baseDegrees = 0.0);

// The point on the ortho line from anchor nearest p, the line picked by `toward`'s direction.
Vec2 projectOnOrtho(Vec2 anchor, Vec2 toward, Vec2 p, double stepDegrees, double baseDegrees = 0.0);

// Keep straight: when the line from anchor to raw is near square, or near the
// angle of a straight wall on the active floor (or square to it), the angle
// (degrees, 0 to 90) its square set of lines starts from: 0 for plain square.
// Nothing when the mouse is clearly off every such line. `prefer`, when given,
// is an angle tried first (a dragged wall's own line).
std::optional<double> straightBase(const Project &project, Vec2 anchor, Vec2 raw, const SnapSettings &settings,
                                   const double *preferDegrees = nullptr);

// Guides from any corner (cornerGuides): `snapped` is where the usual snaps put
// the mouse at `raw`. When it lines up across or down the plan with a wall end
// or face corner on the active floor (or one of `extra`, such as the first corner
// of the run being drawn) within the tolerance, the point moves onto that line:
// where the line from `anchor` crosses it when `onLine` (a wall held straight or
// at an angle), or else where two guides cross, or straight across onto one.
// `from` holds the corners the guides run from.
struct CornerGuide {
    Vec2 point;
    std::vector<Vec2> from;
};
std::optional<CornerGuide> cornerGuide(const Project &project, Vec2 raw, Vec2 snapped, const SnapSettings &settings,
                                       const Vec2 *anchor, bool onLine, const std::vector<Vec2> &extra = {});

} // namespace hewn
