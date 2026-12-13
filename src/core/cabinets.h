#pragma once
// The cabinet library: which fixtures are cabinets, their shape (including
// L-shaped and angled corner cabinets) and the doors, drawers and built-in
// appliances on their fronts. The 3D view, elevations and plan all draw from this.
//
// Shapes are worked out in the cabinet's own frame: x runs from the left to
// the right as you stand in front of it, y from the back (0) to the front.
#include "model.h"

#include <QString>
#include <vector>

namespace hewn {

struct Mesh;

bool isCabinet(FixtureKind k);    // a box with doors or drawers
bool hasCountertop(FixtureKind k);
bool isCornerCabinet(FixtureKind k);  // can have its corner on the left or the right
QString cabinetStyleName(CabinetStyle s);

enum class FrontPart { Door, Drawer, FalseFront, Blind, Oven, Microwave, Panel };

// One door, drawer front or appliance on a cabinet face, measured along the
// face from its left end (x) and up from the bottom of the cabinet (z).
struct CabinetFront {
    double x0, x1, z0, z1;
    FrontPart part = FrontPart::Door;
    int hinge = 0;  // doors: -1 hinged on the left, +1 on the right
};

// A side of the cabinet that has fronts on it: a to b runs left to right as
// you stand in front of it, `normal` points out of it.
struct CabinetFace {
    Vec2 a, b, normal;
    std::vector<CabinetFront> fronts;
    double length() const { return (b - a).length(); }
};

struct CabinetShape {
    std::vector<Polygon> body;     // convex pieces of the box behind the fronts
    std::vector<Polygon> toeKick;  // under the body, set back from the fronts
    std::vector<Polygon> counter;  // convex pieces of the countertop
    Polygon outline;               // the whole footprint
    double toe = 0;                // toe kick height (0 for wall cabinets)
    double bodyTop = 0;            // top of the box, under the counter
    double frontThickness = 0;
    bool appliance = false;        // a hood or microwave, not a wood box
    std::vector<CabinetFace> faces;
};

CabinetShape cabinetShape(const Fixture &f);

// From the cabinet's frame to the plan.
Vec2 cabinetToPlan(const Fixture &f, Vec2 local);
Vec2 cabinetDirToPlan(const Fixture &f, Vec2 dir);

// What is beside each end of a cabinet (its left and right as you face it).
struct CabinetSides {
    bool wall[2] = {false, false};     // against a wall: scribe molding
    bool exposed[2] = {false, false};  // open: an end panel, crown returns
    bool panel[2] = {false, false};    // gets a finished end panel
};
CabinetSides cabinetSides(const Project &p, const Fixture &f);
QString counterName(CounterKind k);
// The usual order code: B24, SB36, W3030, LS36, P2484, BBC42L, ... Empty for non-cabinets.
QString cabinetCode(const Fixture &f);
QString endPanelsName(EndPanels e);
QString backsplashName(Backsplash b);
QString counterEdgeName(CounterEdge e);  // "Eased", "Half bullnose"
// Can have a seating overhang: islands and base cabinets used as a peninsula.
bool takesSeatingOverhang(FixtureKind k);
// Stools that fit along a seating overhang (24" each), or 0.
int seatingStools(const Fixture &f);

// The countertops as a fabricator quotes them: touching tops of the same
// material in one piece, with their area, the finished edge (not against a
// wall or another top), backsplash and cutouts.
struct CountertopPiece {
    CounterKind material = CounterKind::Quartz;
    CounterEdge edge = CounterEdge::Eased;
    bool vanity = false;
    double area = 0;          // mm²
    double finishedEdge = 0;  // mm
    double splashLength = 0;  // 4" splash of the top's material, mm
    int sinkCutouts = 0, cooktopCutouts = 0;
    int seats = 0;
    QString room;
    std::vector<Id> cabinets;
};
std::vector<CountertopPiece> countertopTakeoff(const Project &p);
bool isWallHung(FixtureKind k);     // wall cabinets, fillers, hoods and microwaves
bool takesCrown(FixtureKind k);     // wall and tall cabinets and their fillers
unsigned counterColor(CounterKind k);  // a typical colour for the material
// Height of the full backsplash: up to the wall cabinets, or 18" over the counter.
double backsplashTop(const Project &p, const Fixture &f);

// The countertop and backsplash over a dishwasher, matching the cabinet beside it.
void addDishwasherTop(const Project &p, const Fixture &f, double floorZ, Mesh &mesh);

// Box, fronts, hardware, countertop and trim of a cabinet, hood or microwave in 3D.
void addCabinetToMesh(const Project &p, const Fixture &f, double floorZ, Mesh &mesh);

} // namespace hewn
