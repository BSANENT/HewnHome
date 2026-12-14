#pragma once
// Copy a floor up: start the next storey from a floor that is already drawn,
// with its outline, and as much of the rest as wanted.
#include "model.h"

namespace hewn {

struct CopyFloorOptions {
    bool exteriorWalls = true;  // always copied when anything is: the new floor's shape
    bool windows = true;        // windows in the exterior walls, stacked over the ones below
    bool interiorWalls = false; // interior walls, with their doors when `doors`
    bool doors = false;         // doors in copied interior walls (never exterior doors or garage doors)
    bool rooms = false;         // rooms with their names and types (not garages or porches)
    bool outlineRoom = true;    // when rooms aren't copied: one room over the whole outline, to split with walls
    bool fixtures = false;      // cabinets and plumbing fixtures inside the copied rooms (stacked baths)
};

// What a copy would bring: counts for the dialog.
struct CopyFloorSummary {
    int exteriorWalls = 0, interiorWalls = 0, windows = 0, doors = 0, rooms = 0, fixtures = 0;
};
CopyFloorSummary copyFloorSummary(const Project &project, Id from, const CopyFloorOptions &options);

// Adds a floor above the top one and copies `from` onto it. Returns the new
// floor's id (0 if `from` isn't a floor). Walls get the usual wall height;
// garages and porches below are left out of copied rooms, but their walls come
// up so the upper floor can sit over them. The caller decides whether to make
// it the active floor.
Id copyFloorUp(Project &project, Id from, const CopyFloorOptions &options);

} // namespace hewn
