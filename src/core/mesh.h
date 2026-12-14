#pragma once
// Builds a simple 3D model of the plan for the 3D view: walls with door and
// window openings cut out, window glass, and room floors. Renderer-agnostic:
// plain triangles in model millimetres, z up.
#include "model.h"

#include <array>
#include <vector>

namespace hewn {

struct Vec3 {
    double x = 0, y = 0, z = 0;
    Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
};
Vec3 cross(Vec3 a, Vec3 b);
Vec3 normalize(Vec3 v);

enum class Surface { Wall, Floor, Glass, Stair, Roof, Fascia, Cabinet, Counter, Appliance, Porcelain, Deck, Railing, Siding, Trim, Furniture, Fabric, Concrete, Lumber, Sheathing, Ceiling };

struct Triangle {
    std::array<Vec3, 3> p;
    Vec3 normal;
    Surface surface = Surface::Wall;
    unsigned color = 0;  // a chosen finish colour (0xRRGGBB), or 0 for the surface's own
    int finish = -1;     // Floor triangles: the room's FloorFinish, for its texture
};

// The ground when it isn't level (a walkout basement or split level): flat at z0
// uphill of s0, falling evenly to z1 at s1, and flat again past it; s is the
// distance along `down`.
struct GroundSlope {
    bool on = false;
    Vec2 down{0, -1};
    double s0 = 0, s1 = 0;
    double z0 = 0, z1 = 0;
    double at(Vec2 p) const
    {
        const double s = p.x * down.x + p.y * down.y;
        if (s <= s0 || s1 - s0 < 1)
            return z0;
        if (s >= s1)
            return z1;
        return z0 + (z1 - z0) * (s - s0) / (s1 - s0);
    }
    double lowest() const { return z1 < z0 ? z1 : z0; }
};

struct Mesh {
    std::vector<Triangle> triangles;
    Vec3 min, max;  // bounding box (zero when empty)
    double groundZ = 0;  // height of the ground outside, below the first floor (the uphill side on a slope)
    GroundSlope slope;   // on a slope: the ground falls away from groundZ
    double groundAt(Vec2 p) const { return slope.on ? slope.at(p) : groundZ; }
    double lowestGround() const { return slope.on ? slope.lowest() : groundZ; }
    bool empty() const { return triangles.empty(); }
};

// What the 3D view shows: the finished house, or its framing (studs, plates,
// headers, joists, rafters or trusses), with parts that can be left off.
struct MeshOptions {
    bool framing = false;
    bool roof = true;
    bool siding = true;     // off: the sheathing shows
    bool furniture = true;  // cabinets, fixtures and furniture
    bool subfloor = true;   // off: the floor joists show from above
    bool landscape = false; // trees, shrubs and landscape lights from the site plan (3D views turn it on)
    bool openDoors = false; // doors stand open (walking through the house): hinged swung back, pocket and garage doors away
};

// `upToLevel`: when set, storeys above it are left out (to look inside a lower floor).
// A surface's file key ("cabinet") and its name for people ("Cabinets").
QString surfaceKey(Surface s);
QString surfaceLabel(Surface s);
// The colour a surface is drawn in, before any per-triangle colour: the
// exterior finish for siding, roof and trim, a picked part colour, or its own.
unsigned surfaceColor(Surface s, const ExteriorFinish &finish);
// Whether a part's colour can be picked for the whole house (not per room).
bool isPartColorSurface(Surface s);

Mesh buildMesh(const Project &project, Id upToLevel = 0, const MeshOptions &options = {});

// A box centred on the plan line a-b, `halfWidth` either side, from z0 to z1.
void addBeam(Mesh &m, Vec2 a, Vec2 b, double halfWidth, double z0, double z1, Surface s);

// Ear-clipping triangulation of a simple polygon (either winding).
// Returns index triples into `poly`.
std::vector<std::array<int, 3>> triangulate(const Polygon &poly);

} // namespace hewn
