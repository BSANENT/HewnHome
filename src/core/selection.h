#pragma once
// Whole-selection edits: copy and paste, duplicate, mirror, rotate and nudge.
#include "model.h"

#include <functional>
#include <vector>

namespace hewn {

struct Selection {
    std::vector<Wall> walls;
    std::vector<Opening> openings;  // only those hosted by walls in `walls`
    std::vector<Room> rooms;
    std::vector<Fixture> fixtures;  // picked directly, or standing in a picked room
    std::vector<Annotation> annotations;  // notes and dimensions, picked directly
    std::vector<Deck> decks;

    bool empty() const { return walls.empty() && rooms.empty() && fixtures.empty() && annotations.empty() && decks.empty(); }
};

// What a set of selected ids means for editing. A selected room brings the
// walls that run along its edges, and walls bring their doors and windows.
Selection gather(const Project &project, const std::vector<Id> &ids);

struct Bounds {
    Vec2 min, max;
    Vec2 center() const { return (min + max) * 0.5; }
    double width() const { return max.x - min.x; }
    double height() const { return max.y - min.y; }
};
Bounds bounds(const Selection &selection);

using PointMap = std::function<Vec2(Vec2)>;

// Moves the selected items (already in the project) through `map`. Set
// `mirrors` for reflections so doors keep swinging into the same room.
void transformInPlace(Project &project, const Selection &selection, const PointMap &map, bool mirrors = false);

// Adds a copy of `selection` passed through `map`, with fresh ids.
// Returns the ids of the new walls, openings and rooms.
std::vector<Id> insertCopy(Project &project, const Selection &selection, const PointMap &map);

// Common maps.
PointMap translateBy(Vec2 delta);
PointMap mirrorLeftRight(double centerX);
PointMap mirrorTopBottom(double centerY);
PointMap rotateQuarter(Vec2 center, bool clockwise);

// Lining things up. Each picked id is one piece (a room brings its walls and
// what stands in it); pieces line up by their outlines.
enum class AlignEdge { Left, CentreX, Right, Top, CentreY, Bottom };
// Lines up the pieces on the edge of the outermost one (or the middle of them
// all). Returns how many moved.
int alignPieces(Project &project, const std::vector<Id> &ids, AlignEdge edge);
// Spaces the pieces so the gaps between them are equal, keeping the first and
// last where they are. Needs three or more. Returns how many moved.
int distributePieces(Project &project, const std::vector<Id> &ids, bool acrossX);
// Like distributePieces with a set gap between each piece, from the first one.
int spacePieces(Project &project, const std::vector<Id> &ids, bool acrossX, double gap);

// A copy of a wall, parallel to it, `clear` from its face to the copy's face,
// to its left (`left`) or right. Returns the new wall's id, or 0.
Id offsetWall(Project &project, Id wallId, double clear, bool left);

// Match properties: copies what makes `source` the kind of thing it is onto
// `target`, which stays where it is. Wall to wall: type, thickness, height and
// the face held in place (the thickness changes about that face). Door to door
// or window to window: style, width, height, sill, header, grilles, supplier
// and model. False if the two can't be matched (a wall and a window).
bool matchProperties(Project &project, Id source, Id target);
// True if `id` is something matchProperties can copy from.
bool canMatchFrom(const Project &project, Id id);

} // namespace hewn
