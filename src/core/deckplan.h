#pragma once
// The deck builder: a deck's whole structure worked out from its outline, its
// height and a few choices, sized from the IRC deck tables (2021 IRC R507,
// southern pine, 40 psf live and 10 psf dead load, 1500 psf soil):
// ledger, rim and joists, beams on posts and footings, blocking, stairs with
// their stringers and landing, and the guards. The plan sheet, 3D view and
// materials list all draw from it.
#include "model.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace hewn {

struct DeckLine {
    Vec2 a, b;
};

struct DeckBeamRow {
    DeckLine line;   // along the boards, under the joists
    double s = 0;    // distance out from the house (or the deck's inside edge)
};

struct DeckStairPlan {
    Vec2 a, b;          // the top of the stair, along the deck edge
    Vec2 down;          // the way it runs down, out from the deck
    double width = 0;
    int risers = 0;
    double riser = 0, tread = 0, run = 0, rise = 0;
    int stringers = 0;
    double stringerLength = 0;
    bool handrail = false;  // 4 or more risers (R311.7.8)
    bool guards = false;    // the open sides are 30" or more up
    double bottom = 0;      // ground at the foot, z
    Polygon footprint;      // the stair in plan
    Polygon landing;        // the concrete pad at its foot
};

struct DeckPlan {
    bool valid = false;
    Vec2 along{1, 0};       // the boards' way (along the house)
    Vec2 out{0, -1};        // the joists' way, away from the house
    double top = 0;         // deck surface, z
    double joistTop = 0, joistBottom = 0, beamBottom = 0;
    double depth = 0;       // the deck's depth out from the house, along `out`
    double length = 0;      // along the boards

    QString joistSize;      // "2x8"
    double joistDepth = 0;
    double spacing = 0;     // on centre
    double span = 0;        // longest joist span between supports
    double allowedSpan = 0; // what the table allows at that size and spacing
    double cantilever = 0;  // past the outer beam
    double maxCantilever = 0;
    bool ledgered = false;  // hung from a ledger on the house
    bool flushBeam = false; // a low deck: beams flush with the joists, joists in hangers

    std::vector<DeckLine> joists, ledger, rim, blocking;
    std::vector<DeckBeamRow> beams;
    QString beamSize;       // "2-2x10" (two plies)
    QString beamName;       // "(2) 2x10"
    int beamPlies = 2;
    double beamDepth = 0;
    double beamSpan = 0, allowedBeamSpan = 0;  // longest between posts, and the table's

    std::vector<Vec2> posts;
    std::vector<double> postBottoms;  // the ground under each post, z
    QString postSize;                 // "6x6"
    double postWidth = 0;
    double tallestPost = 0;
    double footingDiameter = 0, footingDepth = 0;

    std::vector<DeckLine> guards;     // railing runs along the open edges, less the stairs
    std::vector<DeckStairPlan> stairs;
    double ledgerFastenerSpacing = 0;
    int ledgerFasteners = 0;
    double highest = 0;               // most the surface stands above the ground

    QStringList notes, problems;
};

DeckPlan deckPlan(const Project &project, const Deck &deck);
// A side of the deck is against the house: its surface is then set by the floor inside.
bool deckAgainstHouse(const Project &project, const Deck &deck);
// The decks with a structure to draw (not patios, walks or driveways), in order.
std::vector<Id> framedDecks(const Project &project);

QString deckLumberName(DeckLumber l);   // "Auto", "2x6", ...
QString deckBeamName(DeckBeam b);       // "Auto", "(2) 2x8", ...
QString deckRailName(DeckRail r);       // "Wood balusters", "Aluminum balusters", "Cable"
QString deckBoardsName(DeckBoards b);   // "5/4 treated wood", "Composite"

// A stair down from the middle of the longest open edge, or nothing if every edge is
// against the house. For the deck builder's "Add stair".
DeckStair suggestDeckStair(const Project &project, const Deck &deck);

// Adds a deck's boards, structure, guards and stairs to a 3D mesh; `framing`: the
// structure only (ledger, rim, joists, blocking, beams, posts, footings, stringers).
struct Mesh;
void addDeckPlanToMesh(const Project &project, const Deck &deck, const DeckPlan &plan, Mesh &mesh, bool framing);

// Adds the "Decks and porches" section of the materials list.
struct MaterialLine;
void addDeckMaterials(const Project &project, std::vector<MaterialLine> &lines);

} // namespace hewn
