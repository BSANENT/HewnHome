#pragma once
// Room ceilings in 3D: flat, vaulted (two slopes up to a ridge along the room)
// or tray (a raised centre with a step around it), for the 3D view, the
// drywall count and the plan's notes.
#include "model.h"
#include "mesh.h"

#include <array>
#include <vector>

namespace hewn {

struct CeilingShape {
    std::vector<std::array<Vec3, 3>> triangles;  // absolute heights, facing down
    double area = 0;          // drywall area, mm²
    // Vaulted ceilings: the wall above the wall top, up to the slope (gable ends), and its area.
    std::vector<std::array<Vec3, 3>> ends;
    double endArea = 0;
    double low = 0, high = 0; // heights above the room's floor
    Polygon trayOutline;      // tray ceilings: the raised part, for the plan
    Vec2 ridgeA, ridgeB;      // vaulted ceilings: the ridge, for the plan
};

QString ceilingKindName(CeilingKind kind);
// The room's ceiling. Empty for rooms whose outline doesn't close.
CeilingShape roomCeiling(const Project &project, const Room &room);
// "Vaulted ceiling, 9' to 13' 6\"" or empty for an ordinary flat ceiling.
QString ceilingNote(const Project &project, const Room &room);

} // namespace hewn
