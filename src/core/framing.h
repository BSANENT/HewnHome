#pragma once
// Wall framing worked out from the plan, for the framing plan: studs at 16"
// on centre, king and jack studs and a header at each door and window, and
// the joists or trusses over each floor.
#include "model.h"

#include <QString>
#include <vector>

namespace hewn {

constexpr double kStudSpacing = 406.4;  // 16" on centre
constexpr double kStudThickness = 38.1; // 1 1/2"

struct HeaderSpec {
    Id opening = 0;
    double from = 0.0, to = 0.0;  // along the wall from its start, including the bearing on the jacks
    QString size;                 // "(2) 2x10", "1 3/4\" x 11 7/8\" LVL, 2 ply" or "2x4 flat"
    double depth = 0.0;           // height of the header
};

// Headers to choose from for a door or window: built-up lumber, engineered
// lumber (LVL, PSL, glulam) or steel. `name` is what the plan and Details show.
struct HeaderOption {
    const char *name;
    const char *stock;    // dimensional lumber ("2x10"), or empty for an engineered or steel beam
    int plies;            // pieces side by side
    double depthIn;       // depth in inches
    double widthIn;       // thickness through the wall, in inches
    const char *material; // the materials list item for engineered and steel, priced by the foot
};
const std::vector<HeaderOption> &headerOptions();
const HeaderOption *headerOption(const QString &name);
// The header an opening gets: its own choice, or the span table's for its rough opening.
QString headerFor(const Project &project, const Opening &opening);

struct WallFraming {
    Id wall = 0;
    QString stud;                // "2x6" or "2x4"
    double studDepth = 0.0;      // 5 1/2" or 3 1/2"
    std::vector<double> studs;   // centres along the wall of full-height common studs
    std::vector<double> kings;   // king studs beside openings
    std::vector<double> jacks;   // jack (trimmer) studs under headers
    std::vector<HeaderSpec> headers;
};

// Header for an opening of this rough width: sized from a simple span table for
// bearing exterior walls (two-ply dimensional lumber, LVL past 8'); interior walls
// are taken as non-bearing and get a flat 2x4.
QString headerSize(double roughWidth, bool exterior);

WallFraming wallFraming(const Project &project, const Wall &wall);

// What spans over a floor: floor joists under the storey above, or the roof's
// trusses over the top floor. `direction` is the way the members run.
struct OverheadFraming {
    QString text;           // "2x10 floor joists @ 16\" o.c." or "Roof trusses @ 24\" o.c."
    Vec2 direction{0, 1};
    double span = 0.0;
    bool valid = false;
};
OverheadFraming overheadFraming(const Project &project, Id level);

QStringList framingNotes(const Project &project, Id level);

} // namespace hewn
