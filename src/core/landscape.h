#pragma once
// Planting and exterior lighting: trees, shrubs and landscape lights on the
// site plan, lights on the outside walls by the doors, and the plant and
// lighting schedules.
#include "model.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace hewn {

QString landscapeKindName(LandscapeKind k);  // "Shade tree"
bool isLandscapeLight(LandscapeKind k);
bool isTree(LandscapeKind k);

// The plants offered for a kind: common name with the botanical name in brackets,
// mature spread, and the size to buy. The first is the kind's usual.
struct PlantChoice {
    QString name;      // "Serviceberry (Amelanchier x grandiflora)"
    double spread = 0; // mature, mm
    QString size;      // "2\" cal.", "5 gal", "1 gal"
};
const std::vector<PlantChoice> &plantChoices(LandscapeKind k);
const PlantChoice *plantChoice(LandscapeKind k, const QString &name);

QString landscapeName(const LandscapeItem &it);   // its name, or the kind's usual
double landscapeSpread(const LandscapeItem &it);  // drawn size: mature spread, or the light's symbol
QString landscapeKey(const LandscapeItem &it);    // the tag on the plan: "SB" for serviceberry

LandscapeItem *landscapeItem(Project &p, Id id);
const LandscapeItem *landscapeItem(const Project &p, Id id);
Id addLandscapeItem(Project &p, LandscapeKind kind, Vec2 at, const QString &name = {});
bool removeLandscapeItem(Project &p, Id id);
// The item under a point: inside a plant's canopy (smallest first) or near a light.
Id hitLandscape(const Project &p, Vec2 at, double tolerance);

// Planting along the front of the house: shrubs 3' off the walls that face the
// street (not in front of doors or paving), an ornamental tree off each front
// corner and a shade tree in the larger side of the front yard. Replaces earlier
// automatic planting. Returns how many were placed.
int autoPlanting(Project &p);
// Exterior lights: a wall light each side of the entry door and beside every other
// outside door, each side of the garage doors, path lights along walks and a post
// light where the walk meets the street. Wall lights go on the ground floor as fixtures.
struct ExteriorLighting {
    int wallLights = 0, pathLights = 0, postLights = 0;
};
ExteriorLighting autoExteriorLighting(Project &p);

// Plant schedule rows grouped by plant, and landscape lights by kind.
struct PlantRow {
    QString key, name, size;
    LandscapeKind kind = LandscapeKind::Shrub;
    double spread = 0;
    int count = 0;
};
std::vector<PlantRow> plantSchedule(const Project &p);
QStringList landscapeNotes(const Project &p);

// The "Landscaping" section of the materials list: plants, lights, transformer, cable and mulch.
struct MaterialLine;
struct Mesh;
// Simple 3D trees, shrubs and light posts on the ground.
void addLandscapeMesh(const Project &p, Mesh &mesh);
void addLandscapeMaterials(const Project &p, std::vector<MaterialLine> &lines);

} // namespace hewn
