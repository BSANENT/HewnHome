#pragma once
// The foundation under the lowest floor, worked out from its outside walls:
// the footing and stem wall (or the slab's thickened edge) around the
// outline, anchor bolts in the sill, and for a crawlspace the girders and
// piers that carry the floor joists.
#include "model.h"
#include "stairs.h"  // Segment

#include <QString>
#include <vector>

namespace hewn {

QString foundationKindName(FoundationKind kind);

// Offsets a simple polygon by `d` (positive grows a counter-clockwise polygon), mitring the corners.
Polygon offsetPolygon(const Polygon &poly, double d);

struct FoundationPlan {
    Id level = 0;              // the floor it carries
    Polygon outline;           // outside face of the walls (counter-clockwise)
    Polygon wallOuter, wallInner;        // stem wall, or the slab's thickened edge
    Polygon footingOuter, footingInner;  // footing under it
    std::vector<Segment> girders;        // crawlspace: beams on piers
    std::vector<Vec2> piers;             // crawlspace: pier centres
    std::vector<Vec2> anchorBolts;
    double joistSpan = 0.0;              // crawlspace: longest joist span between supports
    Vec2 joistDirection{0, 1};           // crawlspace: the way the joists run
    double perimeter = 0.0;              // of the outline
    double area = 0.0;                   // inside the outline
    double wallThickness = 0.0;          // stem wall or thickened edge width
    bool empty() const { return outline.size() < 3; }
};

// Empty when the lowest floor's outside walls do not close.
FoundationPlan foundationPlan(const Project &project);

// Plain-words notes for the plan sheet: concrete, rebar, bolts, vapour barrier.
QStringList foundationNotes(const Project &project, const FoundationPlan &plan);

// Adds the "Foundation" section of the materials list.
struct MaterialLine;
void addFoundationMaterials(const Project &project, std::vector<MaterialLine> &lines);

constexpr double kPierSpacing = 2438.4;     // 8' between piers along a girder
constexpr double kMaxJoistSpan = 4267.2;    // 14': 2x10 joists at 16" on centre
constexpr double kAnchorSpacing = 1828.8;   // 6' between anchor bolts

} // namespace hewn
