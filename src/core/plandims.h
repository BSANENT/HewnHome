#pragma once
// Automatic dimension strings around a floor plan, the way a framer reads them:
// nearest the house the centres of windows and doors, then the corners, jogs and
// interior walls, then the overall size, on each side of the house.
#include "model.h"

#include <vector>

namespace hewn {

// How far the face that dimensions measure to sits from a wall's centre line:
// half the stud depth (framing), or half the wall (finish), per PlanDimensionSettings::face.
double dimensionFaceOffset(const Project &project, const Wall &wall);

// A wall's length measured along one of its faces, between the faces of the
// walls at its ends: `side` +1 is the face to the left going start to end, -1
// the right. At a corner that face runs to the other wall's matching face
// (outside to outside, inside to inside); where the wall butts into another
// along its length, to that wall's near face. A free end is the wall's end.
struct FaceSpan {
    Vec2 a, b;          // on the face, a at the start end
    double length = 0;
};
FaceSpan wallFaceSpan(const Project &project, const Wall &wall, double side);

// The faces that bound a door or window along its wall, as offsets from the
// wall's start: the nearest wall face before its rough opening and after it
// (the wall's end when nothing meets it there). From an exterior wall's end
// corner, the corner wall's outside face; otherwise the face toward the opening.
struct OpeningBounds {
    double before = 0, after = 0;      // faces, along the wall
    double roStart = 0, roEnd = 0;     // the rough opening, along the wall
};
OpeningBounds openingBounds(const Project &project, const Opening &opening);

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
