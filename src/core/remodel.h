#pragma once

#include "materials.h"
#include "model.h"

#include <QStringList>
#include <vector>

namespace hewn {

// What comes out of the house in a remodel, for the materials list and notes.
struct DemolitionTakeoff {
    double outsideWall = 0;  // mm of wall length
    double insideWall = 0;
    int doors = 0;           // doors and windows taken out of walls that stay
    int windows = 0;
    int fixtures = 0;        // cabinets, appliances and plumbing fixtures
    int devices = 0;         // outlets, switches and lights
    double debrisCubicYards = 0;
};
DemolitionTakeoff demolitionTakeoff(const Project &p);

// Adds a "Demolition" section: removal by the foot or piece, infill where
// openings close up, and a roll-off dumpster sized to the debris.
void addDemolitionMaterials(const Project &p, std::vector<MaterialLine> &lines);

// Legend and notes for a remodel plan sheet. Empty when nothing is existing.
QStringList remodelNotes(const Project &p);

} // namespace hewn
