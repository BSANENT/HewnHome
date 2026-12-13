#pragma once
// Schematic plumbing and heating/cooling layouts worked out from the plan:
// drains, vents and hot and cold water to each fixture, and ducts, registers
// and returns for each room. For layout, permits and estimating; the plumber
// and HVAC contractor size and route the final work.
#include "model.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace hewn {

struct MaterialLine;

enum class RunKind { Drain, Vent, Hot, Cold, Trunk, Branch };

struct Run {
    RunKind kind;
    std::vector<Vec2> points;
    QString size;  // "3\"", "1/2\" PEX", "8x16", "6\" flex"
    double length() const;
};

enum class MarkKind { Stack, Cleanout, WaterHeater, Equipment, Supply, Return, Exhaust, Riser, RoomLoad };  // RoomLoad: a room's supply air, as a label

struct Mark {
    MarkKind kind;
    Vec2 at;
    QString text;
};

struct MepPlan {
    std::vector<Run> runs;
    std::vector<Mark> marks;
    QStringList notes;
    bool empty() const { return runs.empty() && marks.empty(); }
};

// Drainage fixture units for a plumbing fixture (0 for anything without a drain).
int drainageUnits(FixtureKind kind);
bool needsHotWater(FixtureKind kind);
bool needsColdWater(FixtureKind kind);

MepPlan plumbingPlan(const Project &project, Id level);
MepPlan hvacPlan(const Project &project, Id level);

// Heating and cooling size for the whole house: from the room-by-room loads
// (manualj.h), or from floor area when there are no rooms to work them out.
struct HvacSizing {
    double heatedSqft = 0.0;
    int heatingBtu = 0;        // equipment output; by area: 30 BTU/h a sq ft
    double coolingTons = 0.0;  // the next half ton over the load; by area: one ton per 550 sq ft
    double heatingLoad = 0, coolingLoad = 0;  // BTU/h, from the loads
    bool fromLoads = false;
};
HvacSizing hvacSizing(const Project &project);

// "Plumbing" and "Heating and cooling" sections of the materials list.
void addMepMaterials(const Project &project, std::vector<MaterialLine> &lines);

} // namespace hewn
