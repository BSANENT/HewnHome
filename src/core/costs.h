#pragma once
// A cost estimate built on the materials list: typical US unit prices for
// each item (scaled by a region's cost factor), any prices typed in for the
// job, labour as a share of the materials for each trade, then sales tax,
// overhead and profit, and a contingency. A budget figure, not a bid.
#include "materials.h"

#include <QString>
#include <vector>

namespace hewn {

struct CostRegion {
    QString name;
    double factor;
};
// Regions with their approximate cost factor against the US average.
const std::vector<CostRegion> &costRegions();

// Typical US-average material price for one unit of the line (its `unit`),
// or 0 when the item is not in the price book.
double typicalUnitPrice(const MaterialLine &line);

// Labour for a trade as a multiple of its material cost (drywall and paint
// are mostly labour; windows are mostly material).
double laborFactor(const QString &category);

struct CostLine {
    MaterialLine line;
    double unitPrice = 0.0;  // after the region factor, or the typed-in price
    bool custom = false;     // the price was typed in for this job
    double material = 0.0;
    double labor = 0.0;
};

struct CostCategory {
    QString name;
    double material = 0.0;
    double labor = 0.0;
};

struct CostEstimate {
    std::vector<CostLine> lines;
    std::vector<CostCategory> categories;
    double material = 0.0, labor = 0.0, allowances = 0.0, tax = 0.0, overheadProfit = 0.0, contingency = 0.0, total = 0.0;
    double floorArea = 0.0;  // finished rooms, mm²
    int unpriced = 0;        // lines with no price
    double perSquareFoot() const;
};

CostEstimate estimateCost(const Project &project, const std::vector<MaterialLine> &lines);
CostEstimate estimateCost(const Project &project);

// "$1,234" (whole dollars) or "$12.50" with cents.
QString formatMoney(double dollars, bool cents = false);

// The estimate as CSV: each item with its unit price and cost, then the totals.
QString costCsv(const CostEstimate &estimate);

} // namespace hewn
