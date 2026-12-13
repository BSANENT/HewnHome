#pragma once
// Stud packs: each wall's framing (framing.h) as a bundle to pull, cut and
// deliver to that wall, for a framing crew or a wall panel shop. Every pack
// lists its pieces by part, stock and cut length, says what to buy for it
// (precut studs, or boards with a cutting plan that nests the short pieces
// into the offcuts), and splits long walls into panels no longer than a set
// length, with the plates cut at the breaks. The whole job's stock order is
// the packs added up, by floor.
#include "framing.h"
#include "units.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace hewn {

// One cut piece in a pack: where it goes in the wall, seen as the framing elevation shows it.
struct PackPiece {
    FramePiece::Kind kind = FramePiece::Kind::Stud;
    QString part;    // "Stud", "Top plate (cap)", "Header ply", "Panel end stud", ...
    QString stock;   // "2x6", "2x10", "1 3/4\" x 11 7/8\" LVL"
    double length = 0;
    double x = 0, z = 0;  // left end or bottom end, from the left end of the bottom plate, up from its bottom
    bool vertical = true;
    int panel = 0;        // index into the pack's panels, or -1 for pieces nailed on in the field (the cap plate)
};

// Like pieces of like length together, and what they are cut from.
struct PackLine {
    QString part, stock;
    double length = 0;    // each piece, rounded to 1/8"
    int count = 0;
    QString source;       // "92 5/8\" precut", "Board", "LVL by the foot"
};

// One board bought for a pack and the pieces cut from it.
struct PackBoard {
    QString stock;          // "2x6"
    double length = 0;      // a standard length: 8' to 24' in 2' steps
    std::vector<double> cuts;  // longest first
    double waste() const;
};

// What the panel shop or crew builds as one piece: from x0 to x1 along the wall.
struct WallPanel {
    QString mark;  // "W3" for a wall in one piece, "W3-A", "W3-B" when it is split
    double x0 = 0, x1 = 0;
};

struct StudPack {
    QString mark;    // the wall's mark, as on the framing elevations
    QString title;   // "Main floor exterior wall, faces north"
    QString floor;
    QString stud;    // "2x6"
    Id wall = 0, level = 0;
    double length = 0, height = 0;
    std::vector<WallFramingElevation::Rough> openings;
    std::vector<WallPanel> panels;
    std::vector<PackPiece> pieces;
    std::vector<PackLine> lines;    // the cut list
    std::vector<PackBoard> boards;  // the cutting plan for everything not precut or engineered
    int pieceCount() const;
};

// The stock to order, added up over every pack.
struct StockOrderLine {
    QString stock;        // "2x6"
    QString what;         // "92 5/8\" precut stud", "16'", "LVL, lin ft"
    double length = 0;    // the board or precut length; engineered: 0
    double quantity = 0;  // pieces, or lin ft for engineered lumber
    QString unit;         // "pcs" or "lin ft"
    QStringList floors;   // "Main floor: 120", "Upper floor: 80"
};

struct StudPackReport {
    std::vector<StudPack> packs;
    std::vector<StockOrderLine> order;
    double maxPanelLength = 0;
    int pieces() const;
};

constexpr double kDefaultMaxPanel = units::feet(16);
// Panels and plates are kept between these.
constexpr double kMinPanel = units::feet(8), kMaxPanel = units::feet(24);

// Standard lumber lengths stocked (8' to 24' in 2' steps) and the precut stud lengths.
const std::vector<double> &standardLumberLengths();
const std::vector<double> &precutStudLengths();

StudPackReport studPacks(const Project &project, double maxPanelLength = kDefaultMaxPanel);

// The cut list, pack by pack, for a spreadsheet.
QString studPacksCsv(const StudPackReport &report, units::System system);
// Every piece of every panel with its position, for a panel shop's saw and layout table.
QString panelScheduleCsv(const StudPackReport &report, units::System system);
// The order, then a page per pack: tag, cut list, cutting plan, panels and rough openings.
QString studPacksHtml(const StudPackReport &report, const QString &title, units::System system);

} // namespace hewn
