#pragma once
// Direct-manipulation edits: dragging wall corners, pushing walls and sliding
// doors and windows. Rooms whose corners sit on a moved point move with it,
// so walls and rooms stay in step.
#include "model.h"

#include <optional>
#include <vector>

namespace hewn {

// One end of one wall.
struct WallEnd {
    Id wall = 0;
    bool atStart = true;
};

enum class HitKind { None, Corner, Opening, Annotation, Fixture, Stair, Wall, DeckEdge, Deck,
                     FoundationPost, FoundationBeam, FoundationBeamEnd,  // these three: see foundation.h
                     Landscape,    // a tree, shrub or landscape light on the site plan
                     FloorBeam, FloorBeamEnd };  // a beam over the floor (beams.h); edge: 0 end a, 1 end b

struct Hit {
    HitKind kind = HitKind::None;
    Id id = 0;              // opening or wall id
    Vec2 point;             // the corner position for HitKind::Corner
    int edge = -1;          // DeckEdge: which side of the deck or slab (from boundary[edge]);
                            // Opening: 0 or 1 when on the jamb at the wall's start or end side, else -1
};

// Slides one side of a deck, patio, walk or driveway out (positive) or in
// along its outward normal; the sides next to it stretch.
void pushDeckEdge(Project &project, Id deck, int edge, double distance);

// Resizes a rectangular deck or slab to `width` along its first side and
// `depth` along its second, keeping its first corner. False if not a rectangle.
bool resizeDeckRect(Project &project, Id deck, double width, double depth);

// What is under `p`. Corners win over doors and windows, then notes and
// dimensions, then cabinets, stairs and walls.
Hit hitTest(const Project &project, Vec2 p, double tolerance);

// Every wall end at `p` on the active floor (walls that meet at a corner).
std::vector<WallEnd> wallEndsAt(const Project &project, Vec2 p, double tolerance = 1.0);

// Moves a corner: every wall end and room corner at `from` goes to `to`.
void moveCorner(Project &project, Vec2 from, Vec2 to);

// Moves a wall sideways by `distance` (along its normal). Walls joined to its
// ends stretch to follow, and so do room corners.
void pushWall(Project &project, Id wallId, double distance);

// Changes a wall's length by moving its end. A wall joined square to that end
// slides along with it, so rectangles stay rectangles; otherwise the joined
// walls stretch.
void setWallLength(Project &project, Id wallId, double length);

// The same from either end: the end at the start (atStart) or the end moves
// along the wall's own line so the wall is `length` long; the other end stays.
// Used by the end handles of a selected wall.
void stretchWallEnd(Project &project, Id wallId, bool atStart, double length);

// The offset along the host wall that puts an opening's centre nearest `p`,
// rounded to the inch and kept fully inside the wall.
double slideOffset(const Wall &wall, const Opening &opening, Vec2 p);

// Keeps openings inside their walls after the walls change length.
void clampOpenings(Project &project);

// The stretches of the line a-b on the active floor that no wall runs along
// yet. Used so a new room only builds the walls that are missing.
std::vector<std::pair<Vec2, Vec2>> uncoveredStretches(const Project &project, Vec2 a, Vec2 b);

// Splits each room on the active floor that the line a-b cuts clean across
// (both ends on its outline, running through its inside) into two rooms. The
// bigger part keeps the room's name. Points within `tolerance` of the outline
// count as on it. Returns how many rooms were split.
int splitRoomsAlong(Project &project, Vec2 a, Vec2 b, double tolerance = 1.0);

// Closing a chain of walls back to its start: if the closing wall (from the
// previous wall's end to `close`) is within `maxSkewDegrees` of square to the
// previous wall, returns where the previous wall should end instead so the
// closing wall is exactly square to it (the previous wall is stretched or
// shortened along its own line). Nothing when it is already square, or when
// the skew is too large to be a slip (an angled wall drawn on purpose).
std::optional<Vec2> squaredClosingCorner(Vec2 prevStart, Vec2 prevEnd, Vec2 close, double maxSkewDegrees = 10.0);

// The smallest area closed in by walls (centre lines) on a storey around
// `at`, counter-clockwise; nothing if the walls there don't close.
std::optional<Polygon> enclosedArea(const Project &project, Id level, Vec2 at);

// The distance from a wall to the next parallel wall, measured along a wall
// that runs into it: the room or building size that moving the wall changes.
struct WallSpan {
    Id across = 0;     // the wall the span runs along
    Id other = 0;      // the parallel wall it reaches
    Vec2 from, to;     // centre line to centre line, along `across`
    double centre = 0; // centre to centre
    double clear = 0;  // face to face, inside
    double overall = 0;// outside face to outside face
    bool exterior = false;  // both walls are exterior walls
};
std::vector<WallSpan> wallSpans(const Project &project, Id wallId);

// Centre points along a wall, as offsets from its start: the middle of each
// clear stretch between the walls that meet or cross it, and the wall's own
// middle. Doors, windows and cabinets snap to these.
std::vector<double> wallCentres(const Project &project, const Wall &wall);
// The middle of the clear stretch, between walls meeting this one, that holds `offset`.
double centreBetweenWalls(const Project &project, const Wall &wall, double offset);
// The wall a fixture backs onto, if any (its back within an inch of a wall face).
const Wall *wallBehind(const Project &project, const Fixture &f);
// Slides a door, window or wall-hugging fixture along its wall to the middle
// of the stretch it is in. Returns false if it is not on a wall.
bool centreBetweenWalls(Project &project, Id id);

// Moves a wall sideways so its span grows by `delta` (negative shrinks it).
void growWallSpan(Project &project, Id wallId, const WallSpan &span, double delta);

// Moves walls by `shift`. A corner they share with walls left behind moves too,
// so those walls stretch to follow, as do room corners. The exception is a
// sideways nudge of a wall where another wall carries straight on from its
// end: that wall stays put and the two ends part by a small jog (a 2x4 made
// flush with the inside face of the 2x6 it continues), as long as they still overlap.
void moveWalls(Project &project, const std::vector<Id> &wallIds, Vec2 shift);
// moveWalls for one wall, `distance` along its normal (to its left).
void shiftWall(Project &project, Id wallId, double distance);

// Changes a wall's thickness keeping its held face (Wall::hold) where it is.
void setWallThickness(Project &project, Id wallId, double thickness);

// True if the walls all run the same way (either direction).
bool wallsParallel(const Project &project, const std::vector<Id> &wallIds);

// Where a wall's faces or centre line would line up with those of another
// parallel wall nearby: sideways distances (along the wall's normal, to its
// left) that would move it there, nearest first to `near`. Walls in `ignore` are skipped.
struct FaceLineUp {
    double distance = 0;
    Id other = 0;
    bool centres = false;  // centre lines in line, not faces flush
};
std::vector<FaceLineUp> faceLineUps(const Project &project, Id wallId, const std::vector<Id> &ignore, double near = 0);

// Lining up the faces of two parallel walls: the thinner one moves (or the
// interior one, or the shorter one) so one of its faces is flush with the same
// side of the other. `left` is the side to the left of `target` going from its start to end.
struct FaceAlignment {
    Id moving = 0;
    Id target = 0;
    double leftShift = 0;   // moves `moving` this far along target's left normal: flush on its left
    double rightShift = 0;  // flush on its right
    double centreShift = 0; // centre lines in line
};
std::optional<FaceAlignment> faceAlignment(const Project &project, Id a, Id b);

// The sideways move that centres a group of parallel walls between the
// nearest parallel walls on either side, the same clear space on each side,
// along the group's first wall's left normal. Nothing if there is no wall on one side.
std::optional<double> centreWallsShift(const Project &project, const std::vector<Id> &wallIds);

} // namespace hewn
