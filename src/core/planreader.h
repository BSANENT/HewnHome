#pragma once
// Reading a floor plan picture: finds the walls, doors and windows in a scan,
// photo, screenshot or PDF page of a floor plan, so they can be built as a
// real, editable plan instead of traced by hand.
//
// It reads walls drawn the usual ways: filled solid or grey, or as two
// parallel lines. Walls must run square to the page (a slightly crooked photo
// is straightened first, see planSkewDegrees). A gap in a wall with lines
// across it is a window; an empty gap is a door or an opening.
#include "model.h"

#include <cstdint>
#include <vector>

namespace hewn {

// A greyscale picture, row by row from the top-left: 0 black, 255 white.
struct GrayImage {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;
    std::uint8_t at(int x, int y) const { return pixels[size_t(y) * size_t(width) + size_t(x)]; }
    bool isNull() const { return width <= 0 || height <= 0; }
};

// Everything below is in the picture's pixels, x right and y down.
struct ReadWall {
    Vec2 a, b;              // centre line ends; a is left of or above b
    double thickness = 0;   // as drawn
    bool exterior = false;  // has the outside on one side
};

struct ReadOpening {
    int wall = 0;            // index into PlanReading::walls
    double from = 0, to = 0; // along the wall from its `a` end
    bool window = false;     // lines across the gap; otherwise an empty gap (door or opening)
    // Doors: the side a swing arc was seen on (a unit vector across the wall,
    // zero if none was seen) and whether the leaf hangs at the `b` end.
    Vec2 swing;
    bool hingeAtB = false;
};

struct PlanReading {
    std::vector<ReadWall> walls;
    std::vector<ReadOpening> openings;
    double wallThickness = 0;  // the outside walls as drawn
    bool outlinedWalls = false; // walls drawn as two lines rather than filled
    // The outside faces of the walls: the house's overall size in pixels.
    double left = 0, top = 0, right = 0, bottom = 0;
    double width() const { return right - left; }
    double depth() const { return bottom - top; }
    bool empty() const { return walls.empty(); }
};

PlanReading readFloorPlan(const GrayImage &image);

// How far a photo's lines lean from level, in degrees (within +/-10;
// positive: counter-clockwise). Turn the picture by minus this to straighten it.
double planSkewDegrees(const GrayImage &image);

// A first guess at the scale (model mm per pixel): the outside walls drawn as
// thick as the project's exterior walls.
double guessPlanScale(const PlanReading &reading, const Project &project);

struct PlanBuildResult {
    int walls = 0, doors = 0, windows = 0, rooms = 0;
};

// Builds the reading on the active floor: walls (exterior or interior, the
// project's usual thicknesses, on the drawn centre lines), and if asked doors,
// windows and the rooms the walls close in. Pixel (0, 0) lands at model point
// `origin`; y flips so the picture reads the right way up.
PlanBuildResult buildReadPlan(Project &project, const PlanReading &reading, double mmPerPixel, Vec2 origin,
                              bool openings = true, bool rooms = true);

} // namespace hewn
