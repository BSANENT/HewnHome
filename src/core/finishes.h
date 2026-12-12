#pragma once
// Exterior finishes: names, the colour choices offered, and the numbers the
// materials list and drawings use (lap exposure, coverage, patterns).
#include "model.h"

#include <QString>
#include <vector>

namespace hewn {

QString sidingName(SidingKind kind);    // "Fiber cement lap siding"
QString roofingName(RoofingKind kind);  // "Architectural asphalt shingles"
QString sidingKey(SidingKind kind);     // file keys: "fiber-cement-lap"
QString roofingKey(RoofingKind kind);
SidingKind sidingFromKey(const QString &key);
RoofingKind roofingFromKey(const QString &key);

struct ColorChoice {
    QString name;
    unsigned rgb;
};
const std::vector<ColorChoice> &sidingColors();
const std::vector<ColorChoice> &roofColors();
const std::vector<ColorChoice> &trimColors();

// "Siding: board and batten, Navy · Roofing: ... · Trim: White", for drawing notes.
QString exteriorFinishSummary(const ExteriorFinish &finish);

// How the finish reads in a drawing: courses (horizontal lines) or boards
// (vertical lines) at this spacing in mm, or 0 for none.
struct FinishPattern {
    double courses = 0;
    double boards = 0;
    bool staggered = false;  // brick and shingles: joints offset each course
};
FinishPattern sidingPattern(SidingKind kind);
FinishPattern roofingPattern(RoofingKind kind);

// Area of the outside faces of outside walls, less doors and windows (mm²),
// with the outside corners and the edges of openings for trim.
struct ExteriorTakeoff {
    double wallArea = 0;       // net, for siding
    double openingPerimeter = 0;  // casing around doors and windows
    int outsideCorners = 0;
    double cornerHeight = 0;   // sum of the heights at those corners
    double eaveLength = 0;     // fascia and soffit
    double soffitArea = 0;
    double basePerimeter = 0;  // outside walls of the lowest floor, for starter strips
};
ExteriorTakeoff exteriorTakeoff(const Project &project);

} // namespace hewn
