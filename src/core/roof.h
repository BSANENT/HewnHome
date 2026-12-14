#pragma once
// The automatic roof, built from the exterior walls of the top floor.
//
// How it works: the outline of the exterior walls is pushed out by the overhang
// to get the eave line. A rectangular outline (in any rotation) is split into
// rectangles. For a hip roof every largest rectangle gets a hip roof and the
// house roof is the highest of them at each point, which is how intersecting
// hips are framed. For a gable roof the outline is split into wings; the
// biggest wing gets gable ends and each smaller wing runs its ridge into it.
// Outlines with angled walls get a hip roof over their convex outline.
#include "model.h"
#include "mesh.h"

#include <vector>

namespace hewn {

// z = a*x + b*y + c, in model millimetres.
struct RoofPlane {
    double a = 0, b = 0, c = 0;
    double at(Vec2 p) const { return a * p.x + b * p.y + c; }
};

struct RoofFace {
    std::vector<Vec3> outline;  // convex, counter-clockwise seen from above
    RoofPlane plane;
};

struct RoofModel {
    Id level = 0;
    Polygon wallOutline;  // centre line of the exterior walls, counter-clockwise
    Polygon eaves;        // the eave line (outline plus overhang)
    std::vector<RoofFace> faces;
    // Wall filled in between the top of an exterior wall and the roof above it:
    // gable ends, the high side of a shed roof, and walls shorter than the others.
    std::vector<std::array<Vec3, 3>> gableEnds;
    struct GableWall {
        Id wall = 0;
        double length = 0;  // along the wall, where the roof is above its top
        double area = 0;    // of the filled-in wall face
        double rise = 0;    // tallest point above the wall top
    };
    std::vector<GableWall> gableWalls;
    std::vector<Polygon> customOutlines;  // hand-drawn planes, for the plan and fascia
    std::vector<std::pair<Vec2, Vec2>> lines;    // ridges, hips and valleys, for the plan
    std::vector<double> lineLengths;  // true (sloped) length of each line
    double eaveHeight = 0;  // height of the eave line
    double wallTop = 0;     // top of the exterior walls
    double memberDepth = 0;  // rafter or truss top chord depth (mm), sized for the span
    double heel = 0;        // roof surface above the wall top at the wall's outside face (rafters or trusses bear on the plate)
    double ridgeHeight = 0; // highest point
    double overhang = 0;    // from the outside face of the walls to the eave line
    RoofStyle style = RoofStyle::Hip;
    EaveReturn eaveReturn = EaveReturn::Flush;
    // A higher roof's rake overhang over a lower roof that runs on under it:
    // the roof edge (two points) and the wall face under it (two points), at
    // the higher roof's surface. For its fascia and soffit.
    std::vector<std::array<Vec3, 4>> stepRakes;
    // Eave edges of a lower roof carried on under a higher overhang: top of the fascia.
    std::vector<std::array<Vec3, 2>> stepEaves;
    // Dormers standing on the roof (see Dormer in model.h).
    struct DormerModel {
        Id id = 0;
        DormerKind kind = DormerKind::Gable;
        Vec2 front;          // middle of the front wall's outside face
        Vec2 up, across;     // up the main roof's slope; along the front wall (to the left looking up)
        double width = 0;    // outside of the cheek walls
        double zBase = 0;    // main roof surface at the front wall
        double zPlate = 0;   // top of the front and cheek walls' top plates
        double heel = 0;     // its roof above the plate at the wall face
        double slope = 0;    // its roof's rise per run
        double mainSlope = 0;
        RoofPlane mainPlane; // the roof it stands on
        double cheek = 0;    // how far back the cheek walls run (where their plate meets the main roof)
        double back = 0;     // how far back its roof runs before dying into the main roof
        Polygon eaves;       // its eave line, counter-clockwise (the back part is under the main roof)
        bool window = false;
        double windowWidth = 0, sill = 0, head = 0;
        std::vector<std::array<Vec3, 3>> walls;  // front and cheek walls, sided
        std::vector<Triangle> parts;             // window glass and trim
    };
    std::vector<DormerModel> dormers;
    // Chimneys: a masonry box from the floor up past the roof, and the cricket behind it.
    struct ChimneyModel {
        Id id = 0;
        Polygon outline;      // plan, counter-clockwise
        double zBottom = 0, zTop = 0;
        bool cricket = false;
    };
    std::vector<ChimneyModel> chimneys;
    // Gutters along the level eaves and their downspouts (RoofSettings::gutters).
    struct GutterRun {
        Vec2 a, b;           // along the eave line (the face of the fascia)
        Vec2 out;            // outward, away from the house
        double z = 0;        // top of the gutter's back
        double width = 0, depth = 0;
        QString size;        // "5\" K-style"
        double area = 0;     // roof it drains, in plan, mm²
        double length() const { return distance(a, b); }
    };
    std::vector<GutterRun> gutters;
    struct Downspout {
        Vec2 at;             // the pipe, against the wall
        Vec2 outlet;         // in the gutter
        Vec2 out;
        double zTop = 0, zBottom = 0;
        QString size;        // "2x3" or "3x4"
        double width = 0, depth = 0;  // across and out from the wall
        int run = 0;         // which gutter
    };
    std::vector<Downspout> downspouts;
    bool simplified = false;  // angled walls: the roof follows the convex outline
    bool valid() const { return !faces.empty(); }
    double surfaceArea() const;  // area of the roof surface itself, along the slope
};

// The storey that carries the roof: the top one with exterior walls.
Id roofLevel(const Project &p);

// The outside of the house on a storey: the outer loop of its exterior walls'
// centre lines, counter-clockwise. Empty if the walls do not close.
Polygon exteriorOutline(const Project &p, Id level);

RoofModel buildRoof(const Project &p);

// Adds the roof surfaces, fascia and gable walls to a 3D mesh.
void addRoofToMesh(const RoofModel &roof, Mesh &mesh);

// Rafters or trusses in plan: one line per member down each roof face, on a
// grid shared by the faces either side of a ridge so the members line up.
// Rafters are 16" apart, trusses 24". `length` is the sloped length.
struct RoofMember {
    Vec2 a, b;           // a at the high end
    double length = 0;
    double za = 0, zb = 0;  // the roof surface of its own face over a and b
    // The member's own roof surface over a point on (or near) it: not the
    // highest roof there, which over a step is the higher roof's overhang.
    double zAt(Vec2 p) const;
};
std::vector<RoofMember> roofMembers(const RoofModel &roof, RoofFraming framing);
double roofMemberSpacing(RoofFraming framing);

// The overhang of each gable rake: along the gable wall's outside face
// (lowA up to highB) and along the rake edge (lowOut up to highOut). It is
// framed with lookouts out to a barge rafter.
struct RoofRake {
    Vec2 lowOut, highOut;  // rake edge
    Vec2 lowIn, highIn;    // over the outside of the gable wall
};
std::vector<RoofRake> roofRakes(const RoofModel &roof);
// A higher roof's rake overhang over a lower roof beside it (see stepRakes),
// as rakes: one per run that only rises or only falls, joined from the
// sampled pieces. It is framed with lookouts like a rake, and no trusses
// stand in it: the higher roof's end truss is flush with the wall face and
// the lower roof's first truss is right beside it.
std::vector<RoofRake> roofStepRakes(const RoofModel &roof);

// The framing of a bird box or hip return at the foot of one rake, as
// boards: each from a to b along the centre of its top edge, `halfWidth`
// either side and `depth` down. `part` names it for the materials list.
struct EaveReturnFrame {
    struct Piece {
        Vec3 a, b;
        double halfWidth = 0, depth = 0;
        QString part;  // "Sub-fascia", "Soffit nailer", "Blocking", "Ledger", "Hip rafter", "Jack rafter", "Ridge"
        double length() const;
    };
    std::vector<Piece> pieces;
};
std::vector<EaveReturnFrame> eaveReturnFraming(const RoofModel &roof, EaveReturn kind);

// Gutters and downspouts for a built roof (gutters.cpp): fills roof.gutters
// and roof.downspouts when the project asks for gutters.
void buildGutters(const Project &p, RoofModel &roof);
void addGuttersToMesh(const RoofModel &roof, Mesh &mesh);
QStringList gutterNotes(const Project &p, const RoofModel &roof);
// Where each downspout lets out at grade (the end of its splash block), for
// site grading and swales to carry the water away. Empty without gutters.
struct DownspoutOutlet {
    Vec2 at;    // plan, where the water lands
    Vec2 out;   // the way it flows, away from the house
    double z = 0;  // grade there
};
std::vector<DownspoutOutlet> downspoutOutlets(const Project &p);

// Height of the roof surface over a plan point; false if no face covers it.
bool roofHeightAt(const RoofModel &roof, Vec2 p, double &z);

// What each of roof.lines is.
enum class RoofLineKind { Ridge, Hip, Valley };
std::vector<RoofLineKind> roofLineKinds(const RoofModel &roof);

// The ridges and hips a shingle roof is capped along: every roof line that
// is a peak across it (both faces fall away from it), so not valleys, nor
// the break of a gambrel or mansard. `a` and `b` are on the roof surface;
// `left` and `right` are the faces either side (left looking from a to b).
struct RidgeCapRun {
    Vec3 a, b;
    RoofLineKind kind = RoofLineKind::Ridge;  // Ridge or Hip
    RoofPlane left, right;
    double length() const;  // along the slope
};
std::vector<RidgeCapRun> ridgeCapRuns(const RoofModel &roof);
// Hip and ridge cap shingles over those runs: 12" pieces folded over the
// peak and lapped at their exposure (Surface::Roof, finish kRidgeCapFinish).
constexpr int kRidgeCapFinish = 1;
void addRidgeCapToMesh(const RoofModel &roof, Mesh &mesh, unsigned color = 0);
// Lineal feet of ridge cap one bundle covers (about 25' for the common
// pre-cut hip and ridge shingles; it varies by product).
constexpr double kRidgeCapFeetPerBundle = 25.0;

// The rafter size for a horizontal run, from a simple span table
// (2x6 to 12', 2x8 to 16', 2x10 to 19', else 2x12).
QString rafterSize(double run);
// Sized from the span tables for the project's lumber, snow load and roofing
// (see spans.h); 2x12 when nothing sawn reaches, which the span check flags.
QString rafterSize(const Project &p, double run);

QString roofStyleName(RoofStyle s);
// Styles with vertical wall at ends or sides (gable trusses or a framed gable wall).
bool roofStyleHasGables(RoofStyle s);

} // namespace hewn
