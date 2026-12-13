#pragma once
// Standard sizes for doors and windows, shared by house plans and pole barns,
// and reading a size as people type it: 3050, 3068, 9x7, 16' x 8', 36x80.
#include "units.h"

#include <QString>
#include <optional>
#include <utility>
#include <vector>

namespace hewn {

struct Opening;  // a house door or window (model.h)

// The families a size list is offered for.
enum class SizeFamily {
    HouseDoor,        // hinged, pocket and bifold
    HouseDoubleDoor,  // French and double doors
    PatioDoor,        // sliding patio doors
    GarageDoor,       // house garage doors
    HouseWindow,
    BarnOverhead,     // pole barn overhead doors
    BarnSliding,      // pole barn sliding doors
    BarnWalkDoor,
    BarnWindow,
};

struct StandardSize {
    double width = 0, height = 0;  // millimetres (rough opening for barn doors, unit size for house doors and windows)
    QString label;                 // what the list shows: "3050  (3' 0" x 5' 0")" or "9' x 7'"
};

std::vector<StandardSize> standardSizes(SizeFamily family);

// The trade's short name for a size: 3050 (3' 0" wide, 5' 0" tall) when both
// are under 10' with whole inches under 10, else 9' x 7' or 3' 6" x 6' 10".
QString sizeName(double width, double height, bool code = true);
// Whether sizes in this family are usually called by their code (3050) or in feet (9' x 7').
bool usesSizeCode(SizeFamily family);

// Reads a typed size. Takes
//   3050, 3068, 2868  - the trade code: feet and inches of the width, then the height
//   9x7, 16 x 8       - small bare numbers are feet
//   36x80, 72 x 48    - bare numbers over 20 are inches
//   9' x 7', 3' 6" x 6' 8", 900mm x 2100mm, 0.9m x 2.1m
// Returns {width, height} in millimetres.
std::optional<std::pair<double, double>> parseOpeningSize(const QString &text, units::System system = units::System::Imperial);

// The size list for a house door or window, by its style.
SizeFamily sizeFamily(const Opening &o);
// A new size for a house door or window: its centre stays put, and a window keeps its head height.
void setOpeningSize(Opening &o, double width, double height);

} // namespace hewn
