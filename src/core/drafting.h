#pragma once
// Drafting helpers that make drawing a plan quicker and catch mistakes early:
// typed sizes measured to the outside of the walls, closing and squaring a run
// of walls, cleaning up wall joins, resizing and splitting rooms, doors between
// rooms, live distances and guides while placing things, evenly spaced windows,
// and the plan checker. Plain model code, no UI, so all of it is tested.
#include "model.h"

#include <QString>
#include <optional>
#include <utility>
#include <vector>

namespace hewn {

// ------------------------------------------------------------ small helpers

// The part of segment a-b lying along a wall's centre line (within `tol`), as
// distances along the wall from its start.
std::optional<std::pair<double, double>> stretchAlongWall(const Wall &w, Vec2 a, Vec2 b, double tol);
// The side of a wall facing away from the rooms on it (unit normal); for a wall
// with rooms on both sides or none, the left of start->end.
Vec2 wallOutside(const Project &project, const Wall &wall);

// ------------------------------------------------------------ outside faces

// `poly` moved in (positive) or out (negative) by `inward` on every side, with
// mitred corners. Works for either winding.
Polygon insetPolygon(const Polygon &poly, double inward);

// True when any side of `poly` runs along an existing wall on `level`.
bool touchesWalls(const Project &project, Id level, const Polygon &poly, double tolerance = 1.0);

// The Room tool takes a drawn or typed size as the outside of the walls it
// builds, the way a builder reads "a 36 x 36 box". A room drawn on its own is
// moved in so its walls' outside faces (the outside of the studs, with framing
// dimensions; the finish otherwise) land on the outline drawn. A room drawn against
// walls that are already there keeps the outline (it shares their centre lines).
Polygon roomOutlineForOutsideFaces(const Project &project, const Polygon &drawn);

// The Wall tool: once a run of exterior walls closes back on its start, slides
// each wall in so the outside faces (as the plan measures them) sit on the lines that
// were drawn or typed. Only for a closed loop of exterior walls that touches no
// other wall. Rooms on the old centre lines follow. Returns true if it moved them.
bool insetClosedRun(Project &project, const std::vector<Id> &run);

// ------------------------------------------------------------ closing and squaring

// The wall that would close a run of walls: from the last wall's end back to
// where the run started. With a slightly skewed run it closes square.
struct ClosingSuggestion {
    Vec2 from, to;        // the closing wall
    std::optional<Vec2> squaredCorner;  // the last wall's end moved here to keep it square
};
std::optional<ClosingSuggestion> suggestClosingWall(const Project &project, const std::vector<Id> &run);

// Walls a few degrees off square with the house (probably a slip of the mouse),
// with how far off they are.
struct OffSquareWall {
    Id wall = 0;
    double degrees = 0;  // off the nearest multiple of 90° (or 45° for walls drawn at an angle)
};
std::vector<OffSquareWall> offSquareWalls(const Project &project, Id level, double maxSkewDegrees = 4.0);

// Turns a wall about its start (or end, keeping the longer neighbour still) to
// the nearest square direction; joined walls and room corners follow.
bool squareWall(Project &project, Id wallId);

// ------------------------------------------------------------ wall join cleanup

struct JoinReport {
    int gapsClosed = 0;      // two wall ends a little apart joined into one corner
    int teesJoined = 0;      // a wall end stopping short of (or poking through) a wall, joined to its centre line
    int overlapsMerged = 0;  // walls on the same line overlapping, merged into one
    int tinyRemoved = 0;     // walls shorter than the gap, removed
    int total() const { return gapsClosed + teesJoined + overlapsMerged + tinyRemoved; }
    QString summary() const;
};

// Fixes T and L joins, overlaps and small gaps on a storey: wall ends within
// `gap` of each other meet at one corner, a wall end within `gap` of another
// wall's centre line is joined to it, collinear overlapping walls of the same
// kind become one (doors and windows move over) and very short walls go.
JoinReport cleanupWallJoins(Project &project, Id level, double gap = 76.2 /* 3" */);

// What cleanupWallJoins would fix, without changing anything.
JoinReport findJoinProblems(const Project &project, Id level, double gap = 76.2);

// ------------------------------------------------------------ rooms

// Which side of a room's outline is within `tolerance` of `p`; -1 if none.
int roomEdgeAt(const Room &room, Vec2 p, double tolerance);

// Moves one side of a room out (positive) or in. Walls along that side move
// with it, and so do the corners of rooms and walls sharing them, so shared
// walls follow and the room next door changes size too.
void pushRoomEdge(Project &project, Id roomId, int edge, double distance);

// Drops an interior wall across a room, parallel to side `edge` and `distance`
// in from it (centre line), and splits the room in two. Returns the new wall's id.
std::optional<Id> splitRoomAt(Project &project, Id roomId, int edge, double distance);

// Where distances typed for Split room are measured from on side `edge`: the
// outside face of an exterior wall along it (like the plan's dimension
// strings), otherwise the side itself. Returns how far that is outside the side.
double sideMeasureOffset(const Project &project, Id roomId, int edge);

// The stretch of wall two rooms share, if any (the longest).
struct SharedWall {
    Id wall = 0;
    double from = 0, to = 0;  // along the wall from its start
};
std::optional<SharedWall> sharedWall(const Project &project, Id roomA, Id roomB);

// Puts a door in the wall two rooms share, in the middle of the shared
// stretch, sized for the rooms (a 36" entry, 30" bath, 24" closet, 32"
// otherwise; a garage door to the house is a 36" hinged door). Returns its id.
std::optional<Id> addDoorBetween(Project &project, Id roomA, Id roomB);

// Rooms on a storey a door (or an opening with no door, a pass-through) joins.
struct RoomLink {
    Id a = 0, b = 0;
    Id door = 0;
};
std::vector<RoomLink> roomLinks(const Project &project, Id level);

// Rooms that sit side by side with no door or opening between them.
std::vector<std::pair<Id, Id>> unconnectedNeighbours(const Project &project, Id level);

// A door between two rooms that usually shouldn't open to each other.
struct AdjacencyHint {
    Id roomA = 0, roomB = 0, door = 0;
    QString text;
};
std::vector<AdjacencyHint> adjacencyHints(const Project &project, Id level);

// ------------------------------------------------------------ placing things

// From an object's outline, the nearest wall face in each of the four
// directions (right, up, left, down on the plan). Used for the live readouts.
struct Readout {
    Vec2 from, to;
    double length() const { return distance(from, to); }
};
std::vector<Readout> distanceReadouts(const Project &project, Id level, const Polygon &outline,
                                      const std::vector<Id> &ignore = {}, double reach = 12000.0);

// Smart guide for a door or window on `wall`: when its centre at `offset` is
// within `tolerance` of lining up (across the plan) with another door or
// window's centre on the storey, the offset that lines it up and the guide line.
struct OpeningGuide {
    double offset = 0;
    Vec2 from, to;   // the guide, from the other opening's centre to this one's
    Id other = 0;
};
std::optional<OpeningGuide> openingGuide(const Project &project, const Wall &wall, const Opening &opening,
                                         double offset, double tolerance);

// The head height most windows on a storey share (sill + height), or nothing.
std::optional<double> commonWindowHead(const Project &project, Id level, Id ignore = 0);

// Puts `count` doors or windows evenly along a wall's clear stretch (equal
// gaps between them and at the ends), copying `like` for style and size.
// Removes the wall's openings of that kind first when `replace`. Returns the ids.
std::vector<Id> spaceOpeningsEvenly(Project &project, Id wallId, int count, const Opening &like, bool replace);

// ------------------------------------------------------------ plan checker

enum class IssueFix {
    None,
    CleanupJoins,     // run cleanupWallJoins on the storey
    SquareWall,       // squareWall(ids[0])
    BuildRoomWalls,   // walls along a room's sides that have none
    LowerOpening,     // shorten the opening so its header fits under the plate
    SpaceOpenings,    // pull apart overlapping doors and windows on one wall
    MoveFixture,      // slide a fixture out of a wall or another fixture
    AddDoor,          // a door between two rooms that have none
    RemoveDuplicate,  // an exact copy sitting on top of another
    Custom,           // fixes added by other modules (see PlanIssue::customFix)
};

struct PlanIssue {
    QString category;     // "Walls", "Rooms", "Doors and windows", "Cabinets and fixtures"
    QString text;
    Vec2 at;              // where to look
    Id level = 0;
    std::vector<Id> ids;  // what it is about (selected when clicked)
    IssueFix fix = IssueFix::None;
    QString fixLabel;     // "Join the walls"
    bool warning = false; // a suggestion, not an error
    int customFix = 0;    // IssueFix::Custom: which one (see plancheck)
};

// Problems on one storey (or every storey with level 0): gaps between walls,
// overlapping walls, walls a little off square, rooms not closed by walls,
// doors and windows whose headers won't fit, overlapping openings, cabinets
// and fixtures overlapping each other or a wall, duplicates, rooms with no way in.
std::vector<PlanIssue> checkDrafting(const Project &project, Id level = 0);

// Applies an issue's fix. Returns false if it has none or it no longer applies.
bool fixDraftingIssue(Project &project, const PlanIssue &issue);

// ------------------------------------------------------------ totals

// Finished floor area of a storey's rooms (and the whole house), for the status bar.
struct PlanTotals {
    double floorArea = 0, houseArea = 0;
    int rooms = 0;
};
PlanTotals planTotals(const Project &project);

} // namespace hewn
