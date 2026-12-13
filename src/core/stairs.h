#pragma once
// Stair layout: risers and treads from the floor-to-floor height, using the
// IRC limits (7 3/4" maximum riser) and a comfortable 10 1/2" tread.
#include "model.h"

#include <vector>

namespace hewn {

struct StairStep {
    Polygon footprint;  // plan outline of this tread or landing
    double top = 0.0;   // height of its walking surface above the floor
    bool landing = false;
    bool winder = false;  // a wedge-shaped tread in a turn (its outline is not a plain box)
};

struct StairLayout {
    int risers = 0;
    double riser = 0.0;      // height of each riser
    double tread = 0.0;      // depth of each tread
    double rise = 0.0;       // total height, floor to floor
    std::vector<StairStep> steps;
    std::vector<Vec2> walkLine;  // centre line from bottom to top, for the UP arrow
};

// The storey above `level`, or nullptr if it is the top floor.
const Level *levelAbove(const Project &project, Id level);

// Lays out a stair. A stair on the top floor uses that floor's own height.
StairLayout layoutStair(const Project &project, const Stair &stair);

QString shapeName(StairShape shape);

// Headroom over a stair (IRC R311.7.2): 6'8" measured up from the tread nosings.
constexpr double kStairHeadroom = 2032.0;
constexpr double kStairGuardHeight = 914.4;  // 36" guard around a floor opening

struct Segment {
    Vec2 a, b;
};

// The hole a stair needs in the floor above it: every tread that would
// otherwise have less than full headroom, as convex pieces (one per flight
// and the landing), with the open edges that need a guard rail.
struct StairOpening {
    Id stair = 0;
    Id level = 0;                 // the floor the hole is cut in
    std::vector<Polygon> pieces;  // empty when nothing needs cutting
    std::vector<Segment> edges;   // the whole outline of the hole
    std::vector<Segment> guards;  // outline less the top step and any walls
    double guardLength() const;
};

// Empty pieces for a stair on the top floor.
StairOpening stairOpening(const Project &project, const Stair &stair);

// The stair holes cut in `level`'s floor (from stairs on the floor below).
std::vector<StairOpening> floorOpenings(const Project &project, Id level);

} // namespace hewn
