#pragma once
// A materials takeoff worked out from the plan: framing, sheathing, drywall,
// insulation, flooring, trim, paint, doors and windows, stairs and roofing.
// Quantities use common rules of thumb (studs 16" on centre, 4x8 sheets,
// 10% waste) and are a starting point for an order, not a final count.
#include "model.h"

#include <QString>
#include <vector>

namespace hewn {

struct MaterialLine {
    QString category;
    QString item;
    double quantity = 0;
    QString unit;  // "pcs", "sheets", "sq ft", "lin ft", "gal", ...
    QString note;
};

std::vector<MaterialLine> materialsList(const Project &project);

// Comma-separated values with a header row, ready for a spreadsheet.
QString materialsCsv(const std::vector<MaterialLine> &lines);

// "12", "1,250" or "3.5": whole numbers unless the unit is fractional.
QString formatQuantity(double q);

} // namespace hewn
