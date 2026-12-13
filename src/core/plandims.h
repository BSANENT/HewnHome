#pragma once
// Automatic dimension strings around a floor plan, the way a framer reads them:
// nearest the house the centres of windows and doors, then the corners, jogs and
// interior walls, then the overall size, on each side of the house.
#include "model.h"

#include <vector>

namespace hewn {

struct DimensionString {
    std::vector<Vec2> points;  // on the house's outside face, in order along `dir`
    Vec2 dir;                  // along the string; its left (dir.perpendicular()) points away from the house
    double offset = 0;         // from the points out to the string's line
    int tier = 0;              // 0 openings, 1 walls, 2 overall
};

// Strings for one storey. Empty when its exterior walls don't close, or the
// house isn't square-cornered (then each wall is dimensioned on its own).
std::vector<DimensionString> planDimensionStrings(const Project &project, Id level);

} // namespace hewn
