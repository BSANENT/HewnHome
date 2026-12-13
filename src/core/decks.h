#pragma once
// Deck and porch geometry shared by the plan, 3D view and materials list:
// which edges are against the house, which way the boards run, and the
// framing layout behind the materials takeoff.
#include "mesh.h"
#include "model.h"

#include <QString>
#include <vector>

namespace hewn {

// Whether edge i (boundary[i] to boundary[i+1]) runs along an outside face of
// a wall on the deck's floor. Those edges get a ledger instead of a railing.
bool deckEdgeAgainstHouse(const Project &project, const Deck &deck, size_t edge);

// The unit direction the deck boards run: along the house where the deck
// touches it, otherwise along the deck's longest edge.
Vec2 deckBoardDirection(const Project &project, const Deck &deck);

// Railings at least this far above the ground are required by the IRC (R312).
constexpr double kGuardHeight = 762.0;  // 30"

struct DeckFraming {
    double length = 0;        // along the boards
    double width = 0;         // across the boards (the joist span)
    int joists = 0;           // at 16" on centre
    double ledger = 0;        // length against the house
    double rim = 0;           // band joist around the other edges
    double railing = 0;       // edges that need a railing
    int beamRows = 0;         // doubled beams parallel to the boards
    int posts = 0;
    double postLength = 0;
};
DeckFraming deckFraming(const Project &project, const Deck &deck);

QString outdoorKindName(OutdoorKind kind);

// The top of flatwork: an inch above the ground outside the house.
double flatworkTop(const Project &project);

// Adds the "Flatwork" section of the materials list: concrete patios, walks
// and driveways, and paver patios.
struct MaterialLine;
void addFlatworkMaterials(const Project &project, std::vector<MaterialLine> &lines);

// Adds the deck to a 3D mesh: board surface with a rim, posts and railings.
// `framing`: the structure only (ledger, rim, joists, beams, posts, footings).
void addDeckToMesh(const Project &project, const Deck &deck, Mesh &mesh, bool framing = false);

} // namespace hewn
