#pragma once
// The foundation under the lowest floor, worked out from its exterior walls:
// the footing and stem wall (or the slab's thickened edge) around the
// outline, anchor bolts in the sill, and for a crawlspace the girders and
// piers that carry the floor joists.
#include "model.h"
#include "stairs.h"  // Segment

#include <QString>
#include <vector>

namespace hewn {

QString foundationKindName(FoundationKind kind);
bool isSlabFoundation(FoundationKind kind);  // the first floor is a concrete slab
bool hasFramedFloor(FoundationKind kind);    // joists and subfloor over a crawlspace or basement

constexpr double kSillThickness = 38.1;     // 2x6 sill, 1 1/2"
constexpr double kFloorJoistDepth = 235.0;  // 2x10, 9 1/4"
constexpr double kSubfloorThickness = 19.05;  // 3/4"

// The framed floor's joists: "2x10", "11 7/8\" I-joist"; their depth; and how far
// they can span at the chosen spacing (40 psf live load, L/360; the girders
// are placed so no joist spans farther). Check the joist maker's tables.
QString floorJoistName(FloorJoist joist);
bool isIJoist(FloorJoist joist);
double floorJoistDepth(FloorJoist joist);
double maxJoistSpan(const FoundationSettings &f);
QString subfloorName(double thickness);  // "3/4\" T&G"

// Heights of the foundation and floor system, relative to the first floor's
// finished floor (z = 0), in millimetres; below the floor is negative.
struct FloorSystem {
    double grade = 0;          // the ground outside the house
    double wallTop = 0;        // top of the stem or basement wall (slab: top of slab)
    double footingTop = 0, footingBottom = 0;
    double slabTop = 0, slabBottom = 0;  // the slab: the floor itself, or the basement floor
    double joistTop = 0, joistBottom = 0;  // framed floors
    bool framed = false;
    bool slab = false;         // a concrete floor slab (the first floor or the basement)
    double aboveGrade() const { return -grade; }
};
FloorSystem floorSystem(const Project &project);

// The storey the foundation carries: the lowest one with closed exterior walls.
Id foundationLevel(const Project &project);
// A room on a concrete slab below the house floor (a garage, usually).
bool roomOnSlab(const Project &project, const Room &room);
// How far a room's floor sits below its storey's floor: 0 unless it is on a slab.
double roomStepDown(const Project &project, const Room &room);
// The usual step down to a garage or porch slab: about 4" above grade, at least 4" down.
double usualStepDown(const Project &project);

// Offsets a simple polygon by `d` (positive grows a counter-clockwise polygon), mitring the corners.
Polygon offsetPolygon(const Polygon &poly, double d);

struct FoundationPlan {
    Id level = 0;              // the floor it carries
    Polygon outline;           // outside face of the walls (counter-clockwise)
    Polygon wallOuter, wallInner;        // stem wall, or the slab's thickened edge
    Polygon footingOuter, footingInner;  // footing under it
    std::vector<Segment> girders;        // crawlspace: beams on piers
    std::vector<Vec2> piers;             // crawlspace: pier centres
    std::vector<Vec2> anchorBolts;
    double joistSpan = 0.0;              // crawlspace: longest joist span between supports
    Vec2 joistDirection{0, 1};           // crawlspace: the way the joists run
    double perimeter = 0.0;              // of the outline
    double area = 0.0;                   // inside the outline
    double wallThickness = 0.0;          // stem wall or thickened edge width
    bool empty() const { return outline.size() < 3; }
};

// Where the line y = c (or x = c when `alongX` is false) runs inside the polygon.
std::vector<Segment> polygonChords(const Polygon &poly, double c, bool alongX);

// Adds footings, foundation walls, slabs, sill, rim, joists, girders and
// subfloor to a 3D mesh, and sets its ground height.
struct Mesh;
void addFoundationToMesh(const Project &project, Mesh &mesh, bool subfloor = true);

// Empty when the lowest floor's exterior walls do not close.
FoundationPlan foundationPlan(const Project &project);

// Plain-words notes for the plan sheet: concrete, rebar, bolts, vapour barrier.
QStringList foundationNotes(const Project &project, const FoundationPlan &plan);

// Adds the "Foundation" section of the materials list.
struct MaterialLine;
void addFoundationMaterials(const Project &project, std::vector<MaterialLine> &lines);

constexpr double kPierSpacing = 2438.4;     // 8' between piers along a girder
constexpr double kMaxJoistSpan = 4267.2;    // 14': 2x10 joists at 16" on centre (see maxJoistSpan)
constexpr double kAnchorSpacing = 1828.8;   // 6' between anchor bolts

} // namespace hewn
