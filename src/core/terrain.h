#pragma once
// Houses on a slope: walkout basements and split levels.
//
// A walkout basement opens to the yard on its low side. The ground falls across
// the house from the usual grade on the uphill side to just under the basement
// slab at the walkout, so the foundation walls step down with it: full height
// concrete where the ground is high, a short stem and a framed wall where it is
// low, and footings that step down to stay below the frost line.
//
// A split level is a storey that covers only part of the house, a half flight up
// or down from the floor beside it. Where nothing is under it, it gets its own
// foundation (a wing), and a wing below the main floor's grade sets the slope.
#include "foundation.h"
#include "mesh.h"
#include "model.h"

#include <QString>
#include <QStringList>
#include <optional>
#include <vector>

namespace hewn {

QString walkoutName(Walkout w);  // "None", "Front", "Back", "Left side", "Right side"
// Which way the walkout side faces, as a unit vector (the front faces the street).
std::optional<Vec2> walkoutFacing(const Project &project);
// A basement with a walkout side, under closed exterior walls.
bool hasWalkout(const Project &project);

// The ground around the house: level (off) unless there is a walkout or a split
// level wing below the main floor's grade. Heights as in floorSystem().
GroundSlope houseGround(const Project &project);

// One stretch of foundation wall with a level top and a level footing: on a slope
// the walls step down in 1' steps.
struct FoundationRun {
    Vec2 a, b;                // along the outline (outside face of the wall)
    double footingBottom = 0, footingTop = 0;
    double wallTop = 0;       // top of the concrete
    double grade = 0;         // lowest finished grade along it
    bool framedAbove = false; // a framed wall stands on the concrete up to the floor above
};
// The foundation walls with their steps: one run per side of the outline on level
// ground, more where the ground slopes. Empty without a walkout.
std::vector<FoundationRun> foundationRuns(const Project &project, const FoundationPlan &plan);
constexpr double kFoundationStep = 304.8;  // walls and footings step 1' at a time

// The walkout's numbers for the foundation dialog and the notes.
struct WalkoutInfo {
    bool on = false;
    QString side;              // "back"
    double fall = 0;           // the finished grade's fall across the house to the walkout
    double uphillGrade = 0;    // finished grade on the high side (floorSystem's grade)
    double walkoutGrade = 0;   // and at the walkout
    double exposed = 0;        // length of foundation wall with a framed wall on it
    int steps = 0;             // steps in the wall tops and footings
};
WalkoutInfo walkoutInfo(const Project &project);

// What the lot's ground says about a walkout, from the site plan's survey or
// corner grades: the side where it falls most, and how far.
struct LotFall {
    bool known = false;  // the lot has grades
    Walkout low = Walkout::None;
    double fall = 0;     // ground fall across the house toward `low`
    QString text;        // in words, for the foundation dialog
};
LotFall lotFall(const Project &project);

// ---- Split levels

// Adds a split level a half flight above (`up`) or below the storey `from`,
// `rise` apart (0: half the storey's floor-to-floor height). Returns its id.
Id addSplitLevel(Project &project, Id from, bool up, double rise = 0);
// The usual rise to a split level: half the floor-to-floor, to the nearest inch.
double splitRise(const Project &project, Id from);

// A split level with nothing under it: its own footing, wall and floor.
struct FoundationWing {
    Id level = 0;
    Polygon outline;           // outside face of its walls, counter-clockwise
    Polygon wallOuter, wallInner, footingOuter, footingInner;
    double floor = 0;          // its finished floor
    bool slab = false;         // a slab on grade (thickened edge); else stem walls and a framed floor
    double grade = 0;          // the ground around it
    double footingBottom = 0, footingTop = 0, wallTop = 0;
    double slabTop = 0, slabBottom = 0, joistTop = 0, joistBottom = 0;
    double area = 0, perimeter = 0;
};
std::vector<FoundationWing> foundationWings(const Project &project);
// A lower wing on the slope: its concrete walls stepped up to hold back the higher
// ground. Empty on level ground (it keeps its thickened edge).
std::vector<FoundationRun> wingRuns(const Project &project, const FoundationWing &wing);

// Plain-words notes for the foundation plan: the walkout, its steps and the wings.
QStringList slopeNotes(const Project &project);

// Adds the walkout and wing parts of the foundation to the 3D model (the stepped
// walls replace the level ones; see addFoundationToMesh).
void addWingsToMesh(const Project &project, Mesh &mesh);
void addFoundationRunsToMesh(const Project &project, const std::vector<FoundationRun> &runs, double wallThickness,
                             double footingWidth, Mesh &mesh);

// Materials for the wings, and the framed walkout wall when no basement storey is drawn.
struct MaterialLine;
void addSlopeMaterials(const Project &project, std::vector<MaterialLine> &lines);

} // namespace hewn
