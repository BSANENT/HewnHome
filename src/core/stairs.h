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

} // namespace hewn
