#pragma once
// The automatic roof, built from the outside walls of the top floor.
//
// How it works: the outline of the outside walls is pushed out by the overhang
// to get the eave line. A rectangular outline (in any rotation) is split into
// rectangles. For a hip roof every largest rectangle gets a hip roof and the
// house roof is the highest of them at each point, which is how intersecting
// hips are framed. For a gable roof the outline is split into wings; the
// biggest wing gets gable ends and each smaller wing runs its ridge into it.
// Outlines with angled walls get a hip roof over their convex outline.
#include "model.h"
#include "mesh.h"

#include <vector>

namespace hewn {

// z = a*x + b*y + c, in model millimetres.
struct RoofPlane {
    double a = 0, b = 0, c = 0;
    double at(Vec2 p) const { return a * p.x + b * p.y + c; }
};

struct RoofFace {
    std::vector<Vec3> outline;  // convex, counter-clockwise seen from above
    RoofPlane plane;
};

struct RoofModel {
    Id level = 0;
    Polygon wallOutline;  // centre line of the outside walls, counter-clockwise
    Polygon eaves;        // the eave line (outline plus overhang)
    std::vector<RoofFace> faces;
    std::vector<std::array<Vec3, 3>> gableEnds;  // wall triangles under gable ends
    std::vector<std::pair<Vec2, Vec2>> lines;    // ridges, hips and valleys, for the plan
    std::vector<double> lineLengths;  // true (sloped) length of each line
    double eaveHeight = 0;  // height of the eave line
    double wallTop = 0;     // top of the outside walls
    double ridgeHeight = 0; // highest point
    bool simplified = false;  // angled walls: the roof follows the convex outline
    bool valid() const { return !faces.empty(); }
    double surfaceArea() const;  // area of the roof surface itself, along the slope
};

// The storey that carries the roof: the top one with outside walls.
Id roofLevel(const Project &p);

// The outside of the house on a storey: the outer loop of its outside walls'
// centre lines, counter-clockwise. Empty if the walls do not close.
Polygon exteriorOutline(const Project &p, Id level);

RoofModel buildRoof(const Project &p);

// Adds the roof surfaces, fascia and gable walls to a 3D mesh.
void addRoofToMesh(const RoofModel &roof, Mesh &mesh);

QString roofStyleName(RoofStyle s);

} // namespace hewn
