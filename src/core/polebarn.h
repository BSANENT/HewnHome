#pragma once
// Pole barns (post-frame buildings): their own kind of plan, kept apart from
// the house model. A PoleBarn is a handful of builder's choices (size, bays,
// posts, girts, trusses, purlins, steel and openings); everything else, from
// where each post goes to the materials list, is worked out from them.
//
// Lengths are millimetres like the rest of the model. Plan coordinates: x runs
// along the building's length (the eave sides), y across its width (the truss
// span). The Front sidewall is at y = 0, the Back at y = width, the Left
// endwall at x = 0 and the Right endwall at x = length. The building lines are
// the outside faces of the posts.
#include "geometry.h"
#include "units.h"

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <vector>

namespace hewn::barn {

enum class PostSize { Solid4x6, Solid6x6, Laminated3x2x6, Laminated3x2x8, Laminated4x2x8 };
constexpr PostSize kLastPostSize = PostSize::Laminated4x2x8;
QString postSizeName(PostSize s);
double postWidth(PostSize s);  // across the wall (the face the girts nail to)
double postDepth(PostSize s);  // into the building

// How the posts meet the ground.
enum class PostMount {
    Embedded,       // treated posts set in holes on a footing, with a concrete collar
    BracketOnPier,  // posts on wet-set brackets in poured concrete piers
};
enum class Footing { PrecastPad, PouredFooting };

// Where the trusses bear.
enum class TrussBearing {
    AtPosts,     // one truss at every sidewall post, bolted to its side
    OnCarriers,  // trusses at a closer spacing on a doubled truss carrier
};

enum class GirtSize { TwoByFour, TwoBySix };
enum class GirtMount { Flat, Bookshelf };  // flat on the outside of the posts, or on edge between them
enum class PurlinMount { OnEdge, Flat };    // on edge between or over the trusses, or flat on top
enum class PurlinSize { Auto, TwoByFour, TwoBySix, TwoByEight };

enum class Condensation { None, DripStop, Blanket };  // under the roof steel

enum class Wall { Front, Back, Left, Right };  // Front/Back: sidewalls (eaves); Left/Right: endwalls (gables)
QString wallName(Wall w);
bool isEndwall(Wall w);

enum class OpeningKind { Overhead, Sliding, WalkDoor, Window };
constexpr OpeningKind kLastOpeningKind = OpeningKind::Window;
QString openingKindName(OpeningKind k);

struct Opening {
    OpeningKind kind = OpeningKind::Overhead;
    Wall wall = Wall::Front;
    double offset = 0;  // from the left corner as you face the wall from outside to the left edge of the opening
    double width = 0;
    double height = 0;
    double sill = 0;    // windows: floor to the bottom of the window
};

struct Colors {
    unsigned roof = 0x7a1f1f;     // barn red
    unsigned walls = 0xe8e4d8;    // light stone
    unsigned trim = 0x2b2b2b;     // charcoal
    unsigned wainscot = 0x2b2b2b;
};

// Add-ons: a lean-to (a shed roof against one wall, open or enclosed), or a
// porch on a gable end that carries the main roof out over posts.
enum class AddOnKind { LeanTo, GablePorch };
QString addOnKindName(AddOnKind k);

struct AddOn {
    AddOnKind kind = AddOnKind::LeanTo;
    Wall wall = Wall::Front;
    double from = 0, to = 0;   // along the wall from its left corner seen from outside; to = 0: the whole wall
    double depth = units::feet(12);  // out from the wall
    double highHeight = 0;     // lean-to: slab to the underside of its rafters at the wall; 0: 6" under the main eave
    double pitch = 3;          // lean-to roof, in 12
    double overhang = units::inches(12);  // lean-to eave overhang
    bool enclosed = false;     // lean-to: steel walls on its open sides
    bool slab = true;
};

// An inside wall: a stud partition standing on the slab, for an office, a
// tack room or a shop corner. Plan line a-b is its centre line.
enum class PartitionFinish { None, Osb, Drywall, SteelLiner };  // on both faces
constexpr PartitionFinish kLastPartitionFinish = PartitionFinish::SteelLiner;
QString partitionFinishName(PartitionFinish f);

struct Partition {
    Vec2 a, b;
    double height = 0;          // slab to the top plate; 0: up to the bottom of the trusses (the eave)
    bool twoBySix = false;      // 2x6 studs instead of 2x4
    PartitionFinish finish = PartitionFinish::Osb;
    double doorWidth = 0;       // 0: no door
    double doorAt = 0;          // from end a to the door's near edge
};
double partitionThickness(const Partition &p);  // studs plus the finish on both faces

// Insulation and liner.
enum class WallInsulation { None, Batts, SprayFoam };
enum class CeilingInsulation { None, BlownOnLiner, BattsOnLiner };

struct PoleBarn {
    QString name = QStringLiteral("Pole barn");

    // Size
    double width = units::feet(30);       // truss span, outside of posts
    double length = units::feet(40);      // along the eaves, outside of posts
    double eaveHeight = units::feet(12);  // top of slab to the bottom of the truss heel
    double pitch = 4;                     // rise in 12
    double eaveOverhang = units::inches(12);
    double gableOverhang = units::inches(12);

    // Posts
    double baySpacing = units::feet(8);      // sidewall posts, on centre
    double endwallPostSpacing = units::feet(8);   // at most
    PostSize postSize = PostSize::Laminated3x2x6;
    PostMount mount = PostMount::Embedded;
    double holeDepth = units::feet(4);        // grade to the bottom of the hole
    double holeDiameter = units::inches(18);
    Footing footing = Footing::PouredFooting;
    double footingThickness = units::inches(8);
    double collarHeight = units::inches(12);  // concrete collar around the bottom of an embedded post
    double pierDiameter = units::inches(12);  // bracket on pier

    // Walls
    GirtSize girtSize = GirtSize::TwoByFour;
    GirtMount girtMount = GirtMount::Flat;
    double girtSpacing = units::inches(24);
    bool doubleSplash = false;     // two rows of treated skirt board
    double wainscotHeight = units::inches(36);  // 0: none
    bool kneeBraces = false;

    // Roof
    TrussBearing bearing = TrussBearing::OnCarriers;
    double trussSpacing = units::feet(4);  // on carriers
    PurlinMount purlinMount = PurlinMount::Flat;
    PurlinSize purlinSize = PurlinSize::Auto;
    double purlinSpacing = units::inches(24);
    Condensation condensation = Condensation::DripStop;

    // Insulation and liner
    WallInsulation wallInsulation = WallInsulation::None;
    CeilingInsulation ceilingInsulation = CeilingInsulation::None;
    bool wallLiner = false;        // steel liner panels inside the walls
    double linerHeight = 0;        // 0: full height

    // Floor
    bool slab = true;
    double slabThickness = units::inches(4);

    // Design loads, for the notes on the plans (post-frame usually needs an engineer's seal)
    QString groundSnow = QStringLiteral("30 psf");
    QString windSpeed = QStringLiteral("115 mph");
    QString exposure = QStringLiteral("C");
    QString soilBearing = QStringLiteral("2,000 psf");
    double frostDepth = units::inches(42);

    Colors colors;
    std::vector<Opening> openings;
    std::vector<AddOn> addOns;
    std::vector<Partition> partitions;
};

double partitionHeight(const PoleBarn &barn, const Partition &p);

// Steel colours most post-frame suppliers stock (names vary a little by mill).
struct SteelColor {
    QString name;
    unsigned rgb = 0;
};
std::vector<SteelColor> steelColors();
// The palette name of a colour, or empty if it is a custom one.
QString steelColorName(unsigned rgb);

// Moves one wall of the building in or out so the width (Front, Back) or the
// length (Left, Right) becomes `size`. The opposite wall stays where it is, and
// everything on the other walls (doors, windows, lean-tos, inside walls) keeps
// its place on the ground.
void resizeBarn(PoleBarn &barn, Wall moved, double size);

// The two usual roof systems.
// A: trusses 4' apart on doubled carriers, 2x4 purlins flat at 24" (8' bays).
// B: a truss at every post, 2x6 purlins on edge in hangers at 24".
void applyRoofSystemA(PoleBarn &b);
void applyRoofSystemB(PoleBarn &b);

// A sensible 30x40 shop: a 12' overhead and a walk door on the front endwall, a
// window on each side.
PoleBarn defaultBarn();

// ---- Derived layout

struct Post {
    Vec2 center;   // plan position
    Wall wall;     // the wall it stands in (corner posts: the sidewall)
    bool corner = false;
    bool jamb = false;  // added beside a door
    double height = 0;  // top of slab to its top
};

struct Girt {
    Wall wall;
    double height;   // bottom edge above the slab
    double from, to; // along the wall, from its left corner as seen from outside
};

struct Header {
    Wall wall;
    double from, to;  // along the wall
    double height;    // bottom
    QString size;
};

// Framing around a window or walk door, the way post-frame does it: a header
// over the opening and a sill under a window, each run from post to post in the
// girts' plane, and a jamb of the girt lumber up each side between them (where
// no post stands right beside the opening). Girts that would cross the header or
// sill come out for that bay, and the girts across the opening stop at the jambs.
enum class FrameRole { Header, Sill, Jamb };
QString frameRoleName(FrameRole r);

struct OpeningFrame {
    Wall wall;
    FrameRole role;
    double from, to;      // along the wall
    double bottom, top;   // above the slab
    int opening = -1;     // index into PoleBarn::openings
};

struct BarnLayout {
    std::vector<Post> posts;
    std::vector<Girt> girts;
    std::vector<Header> headers;
    std::vector<OpeningFrame> openingFrames;
    std::vector<double> trusses;   // x of each truss (along the length)
    int trussCount = 0;
    double trussSpacing = 0;       // actual
    double sidewallPostSpacing = 0;  // actual
    double rafterLength = 0;       // slope length, wall line to the ridge
    double roofSlopeLength = 0;    // slope length one side, overhang included
    double ridgeHeight = 0;        // top of slab to the top of the roof at the ridge
    double heelHeight = 0;
    int purlinRows = 0;            // each side
    QString purlinSize;
    QString carrierSize;           // empty: trusses at posts
    QStringList warnings;
};

BarnLayout layout(const PoleBarn &barn);

// ---- Lean-tos and porches, worked out

struct AddOnGeometry {
    AddOnKind kind = AddOnKind::LeanTo;
    Wall wall = Wall::Front;
    double from = 0, to = 0;   // along the wall
    double length = 0;         // to - from
    double depth = 0;
    Vec2 a, b;                 // plan: the wall line ends (from, to)
    Vec2 out;                  // plan: outward unit vector
    double high = 0, low = 0;  // lean-to: rafter underside at the wall and at the outer posts
    double pitch = 0;
    double overhang = 0;
    bool enclosed = false, slab = false;
    double slopeLength = 0;    // lean-to roof, wall to drip edge (overhang included)
    std::vector<Vec2> posts;   // plan centres
    double postHeight = 0;
    int rafters = 0;           // lean-to rafters, or porch trusses
    QString rafterSize;
    double rafterDepth = 0;    // lean-to rafter depth
    int purlinRows = 0;
    QStringList warnings;
};
std::vector<AddOnGeometry> addOnGeometry(const PoleBarn &barn);
// How far the main roof runs past each endwall: the gable overhang, plus a gable porch.
double roofRunLeft(const PoleBarn &barn);
double roofRunRight(const PoleBarn &barn);
// How far add-ons reach out past each wall (for drawing sizes).
double addOnReach(const PoleBarn &barn, Wall w);

// Wall helpers
double wallLength(const PoleBarn &barn, Wall w);
// The plan point `along` from the wall's left corner (seen from outside).
Vec2 wallPoint(const PoleBarn &barn, Wall w, double along);
// The height of the wall's top at `along`: the eave on sidewalls, the gable on endwalls.
double wallTop(const PoleBarn &barn, Wall w, double along);
double roofRise(const PoleBarn &barn);  // eave to ridge, at the wall lines
double purlinDepth(const PoleBarn &barn);

// ---- Materials

struct MaterialLine {
    QString section;
    QString item;
    double quantity = 0;
    QString unit;
    QString note;
};
std::vector<MaterialLine> materials(const PoleBarn &barn);

// ---- Files: .hewnbarn, readable JSON

QByteArray toJson(const PoleBarn &barn);
bool fromJson(const QByteArray &data, PoleBarn *barn, QString *error);

} // namespace hewn::barn
