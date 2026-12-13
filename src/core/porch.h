#pragma once
// Covered porches: a shed roof that leans on the house and rests on a beam and
// columns along the open side, over a deck or a concrete porch slab.
#include "mesh.h"
#include "model.h"

#include <QString>
#include <vector>

namespace hewn {

QString columnStyleName(ColumnStyle style);  // "Tapered craftsman column"
QString columnStyleKey(ColumnStyle style);
ColumnStyle columnStyleFromKey(const QString &key);
double usualColumnSize(ColumnStyle style);   // 6" posts, 8" boxed and round, 10" tapered, 16" stone bases

struct PorchCover {
    bool valid = false;
    double floor = 0;          // porch floor height
    double ledger = 0;         // top of the roof where it meets the house
    double beamTop = 0, beamBottom = 0;
    double pitch = 0;          // rise per 12
    double size = 0;           // column size
    std::vector<Vec2> columns; // centres
    Vec2 beamA, beamB;         // along the open side
    Polygon roof;              // roof outline in plan, eaves included
    double roofArea = 0;       // sloped area, mm²
    double rafterRun = 0;      // house to the outer eave
    int rafters = 0;           // at 16" on centre
};

// The porch roof and its columns, or invalid when the deck isn't covered.
PorchCover porchCover(const Project &project, const Deck &deck);

// Columns and beam into the 3D mesh, and with `roof` the porch roof and its ceiling.
void addPorchCoverToMesh(const Project &project, const Deck &deck, Mesh &mesh, bool roof = true);

struct MaterialLine;
void addPorchMaterials(const Project &project, std::vector<MaterialLine> &lines);

} // namespace hewn
