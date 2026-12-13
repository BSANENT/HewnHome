#pragma once
// Wall sections worked out from the model: one for each different exterior
// wall assembly in the house, footing to roof. A wall's assembly is the stack
// of exterior walls standing on each other from the foundation up (their stud
// size and height on each floor), what the bottom one stands on (the house's
// foundation, or a garage or porch slab stepped down from it), and what the
// top one carries (an eave, or a gable end). Walls with the same assembly
// share one section.
//
// Each section's callouts name the library detail (details.h) that shows that
// part closer up, and those details join the plan set by themselves.
#include "section.h"

#include <QString>
#include <QStringList>
#include <map>
#include <vector>

namespace hewn {

struct DetailRef;

enum class WallTop { Eave, Gable };

struct WallSectionStory {
    Id level = 0;
    double floor = 0;      // bottom of the wall (the floor it stands on) above the first floor
    double height = 0;     // floor to top of the top plate
    double studDepth = 0;  // 2x4: 3 1/2", 2x6: 5 1/2"
};

struct WallSectionSpec {
    std::vector<WallSectionStory> stories;  // bottom up
    bool slab = false;      // the bottom wall stands on a garage or porch slab below the house floor
    double stepDown = 0;    // how far that slab is below the first floor
    WallTop top = WallTop::Eave;
    double gableRise = 0;   // gable ends: how high the gable stands over the wall
};

struct WallSectionType {
    QString key;            // stable name of the assembly, for sheets that keep a view of it
    QString title;          // "Two-story 2x6 wall at the eave"
    WallSectionSpec spec;
    std::vector<Id> walls;  // every exterior wall it describes, on every floor
    // Where it is marked on the plan: the middle of one wall of the bottom
    // floor, looking along `look` (into the house, across the wall).
    Id markLevel = 0;
    Vec2 markAt, look;
    double markWallThickness = 0;
};

// Every different exterior wall assembly in the house, the most common first.
std::vector<WallSectionType> wallSectionTypes(const Project &project);

// One assembly drawn as a wall section, footing to roof, with breaks in the
// tall parts. The wall's outside face is at x = 0, outside to the left; y = 0
// is the first floor.
SectionDrawing wallSectionDrawing(const Project &project, const WallSectionType &type);
SectionDrawing wallSectionDrawing(const Project &project, const QString &key);  // empty if no wall has that assembly

// The library details the wall sections refer to, in the order they first come up. Only drawn ones.
QStringList wallSectionDetails(const Project &project);

// Adds "see 3/S-4" to each callout that names a library detail on the plan set
// (or "see detail FD-10" when it is not on a sheet).
void addDetailReferences(SectionDrawing &d, const std::map<QString, DetailRef> &refs);

// How many wall sections share the sections sheet with the building section;
// the rest go on further sheets, this many to a sheet.
constexpr int kWallSectionsOnFirstSheet = 1;
constexpr int kWallSectionsPerSheet = 3;
// Pages the sections take: 1, plus one for each further 3 wall sections.
int sectionsPages(const Project &project);
// Which page of the sections a wall section is on (0: with the building section).
int wallSectionPage(int index);
// Its letter: the building section is A, the wall sections B, C, D...
QString wallSectionLetter(int index);
// The sheet each wall section is drawn on ("A-3"), by key: on the plan set's
// sections sheets, or wherever a laid-out sheet has a view of it.
std::map<QString, QString> wallSectionSheets(const Project &project);

} // namespace hewn
