#pragma once
// Plumbing riser diagrams generated from the fixtures: the drain, waste and
// vent (DWV) system and the hot and cold water supply, drawn as isometrics
// (30°) of the plumbing plans' routes with each storey at its height: fixture
// drains with their trap arm sizes and drainage fixture units, the building
// drain, stacks, vents through the roof and cleanouts; and the water service,
// water heater, risers and a sized branch to every fixture with its water
// supply fixture units. For permits and the plumber's layout; the plumber
// sizes and routes the final work.
#include "mep.h"
#include "mesh.h"  // Vec3
#include "model.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace hewn {

struct IsoSegment {
    Vec3 a, b;           // model mm; z up from the first floor
    RunKind kind = RunKind::Drain;
    QString size;
};
struct IsoText {
    Vec3 at;
    QString text;
    bool fixture = false;  // a fixture's tag ("WC 3\""), drawn with a leader
};
struct IsoDiagram {
    QString title;
    std::vector<IsoSegment> segments;
    std::vector<IsoText> texts;
    std::vector<Vec3> cleanouts;
    QStringList notes;
    bool empty() const { return segments.empty(); }
};

// Water supply fixture units (IRC Table P2903.6, hot and cold together).
double waterSupplyUnits(FixtureKind kind);
// The short tag a fixture goes by on a riser diagram: WC, LAV, KS, TUB, SHWR, CW, DW.
QString fixtureTag(FixtureKind kind);

IsoDiagram dwvDiagram(const Project &project);
IsoDiagram waterDiagram(const Project &project);

// The isometric projection: plan x and y at 30°, z straight up. Paper y up.
Vec2 isoProject(Vec3 p);

} // namespace hewn
