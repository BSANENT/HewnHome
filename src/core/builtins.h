#pragma once
// Closets, fireplaces and built-ins: closet shelving fitted to a room, a whole
// closet (walls, door and shelving) from a rectangle, and the hearth and chase
// that go with a fireplace.
#include "model.h"

#include <QString>
#include <vector>

namespace hewn {

inline bool isClosetFitting(FixtureKind k)
{
    return k == FixtureKind::ClosetShelfRod || k == FixtureKind::ClosetDoubleRod || k == FixtureKind::ClosetShelves;
}
inline bool isFireplace(FixtureKind k) { return k == FixtureKind::Fireplace || k == FixtureKind::FireplaceChase; }
inline bool isBuiltIn(FixtureKind k) { return k == FixtureKind::BuiltInBookcase || k == FixtureKind::BuiltInBench; }

// Closet heights (above the floor) by the usual rules of thumb.
namespace closet {
constexpr double kShelfDepth = 12 * 25.4;      // the shelf over the rod
constexpr double kHangDepth = 24 * 25.4;       // clothes on hangers
constexpr double kRodFromWall = 12 * 25.4;     // the rod's centre
constexpr double kSingleRod = 66 * 25.4;       // one rod for long coats and dresses
constexpr double kLowRod = 40 * 25.4;          // double hanging: pants and skirts
constexpr double kHighRod = 80 * 25.4;         //                 shirts and jackets
constexpr double kTowerShelfStep = 12 * 25.4;  // shelves in a tower
}

// The heights of a closet fitting's shelves and rods above its bottom.
struct ClosetParts {
    std::vector<double> shelves;  // top of each shelf
    std::vector<double> rods;     // centre of each rod
    double shelfDepth = closet::kShelfDepth;
};
ClosetParts closetParts(const Fixture &f);

enum class ClosetStyle { Auto, ReachIn, WalkIn };
QString closetStyleName(ClosetStyle s);

// Which a room of this outline would be: a reach-in when it is less than 4' 6"
// deep inside (clothes on one wall, reached from the door), otherwise a walk-in.
ClosetStyle closetStyleFor(const Project &project, const Room &room);

// Shelving fitted to a room, to its inside faces: a reach-in gets one shelf
// and rod across its back wall; a walk-in gets shelving on every wall without
// a door in it, with a double-hang run on one side, and leaves a clear aisle
// (sides closer than 6' apart keep shelving on only one of them). Not added.
std::vector<Fixture> fitClosetShelving(Project &project, const Room &room, ClosetStyle style = ClosetStyle::Auto);

// Replaces the closet fittings in a room with ones fitted to it. Returns how many went in.
int refitClosetShelving(Project &project, Id room, ClosetStyle style = ClosetStyle::Auto);

// The Closet tool: a closet on the active floor from a rectangle through the
// walls' centre lines. Builds the interior walls that are missing, names the
// room ("Closet" or "Walk-in closet") with the Closet type, puts in a bifold
// door (reach-in) or a 30" door (walk-in) on the side facing the room next to
// it, and fits the shelving. Returns the room's id, or 0 if the rectangle is
// too small (under 2' either way).
Id addCloset(Project &project, const Polygon &rect, ClosetStyle style = ClosetStyle::Auto);

// Fireplaces. The hearth extension in front of the opening (IRC R1001.10:
// 16" deep and 8" past each side, 20" and 12" for openings of 6 sq ft or
// more), and the firebox opening across the fixture's front.
struct FireplaceParts {
    Polygon hearth;        // plan outline
    double openingWidth = 0, openingBottom = 0, openingTop = 0;  // across the front, centred
    double mantel = 0;     // top of the mantel shelf
    Polygon chase;         // chase fireplaces: the chase outside the wall, in plan; empty otherwise
    double chaseTop = 0;   // above the fixture's floor: 2' over the roof it passes through
    double wallThickness = 0;  // the wall behind it
};
// Just the opening, mantel and hearth, which need nothing but the fixture.
FireplaceParts fireplaceShape(const Fixture &f);
// `chaseHeight` false skips working out how tall the chase is (the roof is not built).
FireplaceParts fireplaceParts(const Project &project, const Fixture &f, bool chaseHeight = true);

struct MaterialLine;
// Closet shelving, rods and brackets, built-ins, and fireplaces with their hearth,
// surround, mantel and chase, for the materials list (new work only).
void addBuiltInMaterials(const Project &project, std::vector<MaterialLine> &lines);

} // namespace hewn
