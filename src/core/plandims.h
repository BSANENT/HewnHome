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
// `always` builds them even when PlanDimensionSettings::on is off.
std::vector<DimensionString> planDimensionStrings(const Project &project, Id level, bool always = false);

// One dimension line around the outside of a storey.
struct ExteriorDimension {
    Vec2 start, end;
    double offset = 0;  // to the left of start->end
};

// The outside dimensions of a storey, as lines: the strings above pushed out
// past any deck on their side, or, when the house isn't square-cornered, one
// line per exterior wall on its outside.
std::vector<ExteriorDimension> exteriorDimensions(const Project &project, Id level, bool always = false);

// Places the storey's outside dimensions as ordinary dimension lines that can
// be moved, relabelled or deleted one by one, replacing any placed before, and
// stops drawing them automatically there. Returns how many it placed.
int placeExteriorDimensions(Project &project, Id level);

// Removes the placed ones and goes back to automatic outside dimensions.
void unplaceExteriorDimensions(Project &project, Id level);

} // namespace hewn
