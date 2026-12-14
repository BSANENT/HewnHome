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
    // Where the plates run, along the wall from its start: past the corner to
    // the outside face of a wall it runs through, short of the face of a wall
    // it butts into.
    double from = 0.0, to = 0.0;
    std::vector<double> cornerBackers;  // nailing for the inside corner where another wall butts in at the end
    std::vector<double> tBackers;       // a pair either side of each wall that butts into this one mid-length
};

// Header for an opening of this rough width: sized from a simple span table for
// bearing exterior walls (two-ply dimensional lumber, LVL past 8'); interior walls
// are taken as non-bearing and get a flat 2x4.
QString headerSize(double roughWidth, bool exterior);

WallFraming wallFraming(const Project &project, const Wall &wall);
// The stud depth a wall is framed with: 5 1/2" for walls 6" thick or more, else 3 1/2".
double studDepthFor(const Wall &wall);

// Every piece of one wall's framing, laid out as the wall elevation and the
// 3D framing view show it. Along the wall from its start, up from its bottom.
struct FramePiece {
    enum class Kind { BottomPlate, TopPlate, Stud, King, Jack, Header, Cripple, Sill, CornerBacker, TBacker, FireBlock };
    Kind kind = Kind::Stud;
    double from = 0, to = 0;  // along the wall
    double z0 = 0, z1 = 0;    // up from the bottom of the bottom plate
    bool vertical() const { return kind != Kind::BottomPlate && kind != Kind::TopPlate && kind != Kind::Header && kind != Kind::Sill && kind != Kind::FireBlock; }
};
QString framePieceName(FramePiece::Kind kind);
// `openings` as the wall has them (sorted or not); `height` to the top of the top plates.
std::vector<FramePiece> wallFramePieces(const Project &project, const Wall &wall, const std::vector<Opening> &openings, double height);
std::vector<FramePiece> wallFramePieces(const Project &project, const Wall &wall);
// Fire blocking rows: walls taller than 10' get a row of blocks so no stud bay is open more than 10' (IRC R602.8).
std::vector<double> fireBlockHeights(double height);

// One wall's framing as an elevation drawing: looking at the outside face of
// an exterior wall, at the plus side of an interior one. x runs left to right
// from the end of the bottom plate, z up from its bottom.
struct WallFramingElevation {
    Id wall = 0, level = 0;
    QString mark;    // "W3", numbered through the house
    QString title;   // "Main floor exterior wall, faces north"
    QString stud;    // "2x6"
    double length = 0, height = 0;
    std::vector<FramePiece> pieces;  // from/to as x
    struct Rough {
        double x0, x1, z0, z1;  // the rough opening
        bool door;
    };
    std::vector<Rough> openings;
    struct Label {
        double x0, x1, z;  // over a header: its size
        QString text;
    };
    std::vector<Label> labels;
    struct Cut {
        QString part, stock;
        double length = 0;
        int count = 0;
        bool total = false;  // length is the total of `count` pieces cut to fit (fire blocks)
    };
    std::vector<Cut> cutList;  // by part, stock and length
};
std::vector<WallFramingElevation> wallFramingElevations(const Project &project);
WallFramingElevation wallFramingElevation(const Project &project, const Wall &wall);

// What spans over a floor: floor joists under the storey above, or the roof's
// trusses over the top floor. `direction` is the way the members run.
struct OverheadFraming {
    QString text;           // "2x10 floor joists @ 16\" o.c." or "Roof trusses @ 24\" o.c."
    Vec2 direction{0, 1};
    double span = 0.0;
    bool valid = false;
};
OverheadFraming overheadFraming(const Project &project, Id level);
// The same without sizing the members: just the way they run and the width they cross.
OverheadFraming overheadLayout(const Project &project, Id level);

QStringList framingNotes(const Project &project, Id level);

} // namespace hewn
