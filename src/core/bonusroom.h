#pragma once
// A bonus room framed into the roof trusses (room-in-attic trusses): a floor on
// deep bottom chords, knee walls, a sloped ceiling up the top chords and a flat
// ceiling on the collar ties, along the main ridge of a gable roof.
//
// The room is a real storey ("Bonus room", marked attic) with its knee walls and
// a room whose vaulted ceiling follows the roof, so furniture, stairs, outlets,
// the plan, the 3D view and the materials list all work in it as on any floor.
#include "model.h"

#include <QString>
#include <QStringList>

namespace hewn {

constexpr double kAtticChordDepth = 285.75;  // 2x12 bottom chord, 11 1/4": the bonus room's floor joists
constexpr double kKneeWallThickness = 114.3; // 2x4 knee wall with drywall, 4 1/2"

struct BonusRoomLayout {
    bool valid = false;
    QString problem;            // why it can't be built, in plain words
    Vec2 along{1, 0}, across{0, 1};  // along the ridge, and across it
    double centre = 0;          // the ridge's line: dot(point, across)
    double from = 0, to = 0;    // the room's ends along the ridge: dot(point, along)
    double width = 0;           // clear, knee wall to knee wall
    double floorZ = 0;          // top of the bonus room's subfloor, absolute
    double kneeHeight = 0;      // floor to the sloped ceiling at the knee walls
    double ceiling = 0;         // floor to the flat ceiling
    double pitch = 0;           // rise per 12
    double flatWidth = 0;       // width of the flat part of the ceiling
    double area = 0;            // floor area, mm²
    double area5 = 0;           // floor area with 5' or more of headroom (counts as floor area under the IRC)
    double area7 = 0;           // floor area with 7' or more
    Polygon floor;              // the room's outline, counter-clockwise
    double length() const { return to - from; }
};

// Where the bonus room goes and what it gives, from the roof and RoofSettings::bonus.
BonusRoomLayout bonusRoomLayout(const Project &project);

// Builds, updates or (when turned off) removes the bonus room storey, its knee
// walls and its room. Returns false, with the reason, when the roof can't take one.
bool applyBonusRoom(Project &project, QString *problem = nullptr);

// The storey that is the bonus room, or 0.
Id bonusRoomLevel(const Project &project);

// Plain-words notes: headroom, the code's 7' over half the room, the stair it needs.
QStringList bonusRoomNotes(const Project &project, const BonusRoomLayout &layout);

} // namespace hewn
