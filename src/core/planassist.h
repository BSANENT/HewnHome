#pragma once
// Help creating the plan itself: wall heights by room, bearing walls, bump-outs,
// plumbing walls that thicken themselves, window styles for a whole side, header
// sizes with a bracing check, door swing and stacking checks, stair checks,
// kitchen and bath layouts, clearance zones, one-click annotation and the
// checks to run before printing. Plain model code, no UI.
#include "drafting.h"
#include "model.h"

#include <QString>
#include <QStringList>
#include <optional>
#include <vector>

namespace hewn {

// ------------------------------------------------------------ wall height by room

// The usual wall height on a storey (its floor-to-floor less the floor structure).
double usualWallHeight(const Project &project, Id level);

// Sets a room's wall height (0: back to the storey's usual) and raises or lowers
// the walls around it. A wall shared with another room takes the taller of the
// two, and a wall that only partly bounds the room is split where the room ends,
// so the top plates step. Returns how many walls changed.
int setRoomPlateHeight(Project &project, Id roomId, double height);

// Splits a wall at `along` from its start; openings past the split move to the
// new wall. Returns the new wall's id (the far part), or nothing if `along` is at an end.
std::optional<Id> splitWallAt(Project &project, Id wallId, double along);

// ------------------------------------------------------------ bearing walls

// Walls on a storey that carry the floor or roof above: exterior walls the
// joists, rafters or trusses bear on, interior walls near the middle of a long
// joist or rafter span, and walls under bearing walls on the storey above.
std::vector<Id> bearingWalls(const Project &project, Id level);
bool isBearing(const Project &project, const Wall &wall);

// ------------------------------------------------------------ bump-outs

// Pushes the stretch of a wall centred `centre` along it, `width` wide, out by
// `depth` (into the room, a box-in, when negative): the wall is split and three
// new walls make the bump. Rooms along the wall take the new shape, and doors
// and windows on the stretch move out with it. Returns the bump's front wall.
std::optional<Id> bumpOut(Project &project, Id wallId, double centre, double width, double depth);

// ------------------------------------------------------------ plumbing walls

// Interior 2x4 walls with a toilet, tub, shower, sink or washer backing onto
// them, which want 2x6 framing for the drain and vent.
std::vector<Id> thinPlumbingWalls(const Project &project, Id level);
// Makes them 2x6 (6 1/2" finished), keeping their centre lines. Returns how many.
int thickenPlumbingWalls(Project &project, Id level);
// The same for just these walls.
int thickenWalls(Project &project, Id level, const std::vector<Id> &walls);
constexpr double kPlumbingWallThickness = 165.1;  // 6 1/2"

// ------------------------------------------------------------ windows by side

// The four sides of the house by which way they face.
enum class HouseSide { Front, Back, Left, Right };
QString houseSideName(HouseSide side);
// Which way a side faces out (unit vector, model y up). The front faces the
// street on a placed lot, else the side with the most exterior doors, else down the plan.
Vec2 houseSideFacing(const Project &project, HouseSide side);
// Windows in exterior walls facing that way (within 45°), on every storey.
std::vector<Id> windowsOnSide(const Project &project, HouseSide side);
// Gives every window on a side the style, grilles and (when `resize`) the
// width and height of `like`, keeping each window's head height and centre.
// Returns how many changed.
int applyWindowsToSide(Project &project, HouseSide side, const Opening &like, bool resize);

// ------------------------------------------------------------ headers and bracing

struct HeaderTag {
    Id opening = 0;
    QString text;     // "(2) 2x10"
    Vec2 at;          // where the tag goes, outside the wall
    bool bearing = false;
    bool bracing = false;  // next to a stretch of wall with no braced panel: needs a portal frame
};
std::vector<HeaderTag> headerTags(const Project &project, Id level);

// A simplified IRC R602.10 check, wall line by wall line: a full-height braced
// panel at least 48" long within 10' of each end, and no more than 20' between panels.
struct BracingProblem {
    std::vector<Id> walls;
    Vec2 at;
    QString text;
    std::vector<Id> openings;  // doors and windows in the stretch with no panel
};
std::vector<BracingProblem> bracingCheck(const Project &project, Id level);

// ------------------------------------------------------------ door swings, stacking, stairs

// The area a hinged door's leaf sweeps (as a fan of points from the hinge).
Polygon doorSwing(const Wall &wall, const Opening &door);
std::vector<PlanIssue> doorSwingConflicts(const Project &project, Id level);
// Upper-floor bearing walls and wide-header ends with nothing under them.
std::vector<PlanIssue> stackCheck(const Project &project, Id level);
// Stairs on the top floor, and walls on the floor above that cross a stair opening.
std::vector<PlanIssue> stairChecks(const Project &project);

// ------------------------------------------------------------ kitchen and bath layouts

enum class KitchenShape { OneWall, Galley, LShape, UShape };
QString kitchenShapeName(KitchenShape s);
struct LayoutResult {
    std::vector<Id> ids;  // fixtures placed
    QStringList notes;    // clearances and anything that didn't fit
    bool ok = false;
};
// Lays out cabinets and appliances along a rectangular room's walls: a sink
// under a window when there is one, the dishwasher beside it, the range on
// another stretch, the refrigerator at an end, wall cabinets over the bases and
// a hood over the range, plus an island when the room is deep enough for 42"
// aisles. Kitchen fixtures already in the room are replaced.
LayoutResult generateKitchen(Project &project, Id roomId, KitchenShape shape, bool island);

// The bath layout that suits a room's size: a half bath, a 5x8 tub bath, a
// larger bath with a shower and double vanity, and so on.
QString bathLayoutName(const Project &project, Id roomId);
// Places the tub or shower, toilet and vanity for that layout, keeping clear of
// doors, with code clearances in front of each. Bath fixtures already in the room are replaced.
LayoutResult generateBath(Project &project, Id roomId);

// ------------------------------------------------------------ clearance zones

struct ClearanceZone {
    Id fixture = 0;
    Polygon zone;
    QString label;     // "21\" in front", "42\" aisle"
    bool blocked = false;
};
// The floor space each fixture needs in front of it (IRC P2705 and R307 for
// baths; NKBA 42" work aisles in kitchens), and whether a wall or another
// fixture is in it.
std::vector<ClearanceZone> clearanceZones(const Project &project, Id level);

// ------------------------------------------------------------ one-click annotate

struct AnnotateReport {
    int labels = 0, named = 0, roomDims = 0, exteriorDims = 0;
    QString summary() const;
};
// Room names and sizes, door and window tags, and the outside dimension strings,
// all at once: room labels on, unnamed rooms named by type, a width and depth
// dimension in each square room (replacing ones placed before), the doors and
// windows layer on, and the outside strings placed as movable dimensions.
AnnotateReport annotatePlan(Project &project, Id level);

// ------------------------------------------------------------ the whole checker

// Net clear opening of a window for egress, by style (an estimate), and whether
// it qualifies (IRC R310: 5.7 sq ft, 24" high, 20" wide, sill 44" or lower).
double egressOpening(const Opening &window);
bool meetsEgress(const Opening &window);

// Checks to run before printing: bedrooms without an egress window or a smoke
// alarm, rooms with no name, dimensions deleted from exterior walls, hidden
// tags and labels, no outside door.
std::vector<PlanIssue> printChecks(const Project &project);

// Everything: the drafting checks plus plumbing walls, door swings, bracing,
// stacking, stairs, clearances and the print checks.
std::vector<PlanIssue> checkPlan(const Project &project);
bool fixPlanIssue(Project &project, const PlanIssue &issue);

} // namespace hewn
