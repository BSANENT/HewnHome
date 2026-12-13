#pragma once
// Change orders: what changed between two versions of a plan, in plain words,
// and what it costs. Both versions are priced the same way as the estimate
// (costs.h); each material and allowance line that changed is listed with
// its quantity before and after, and the difference gets tax and the
// overhead and profit (no contingency: the change is known).
#include "costs.h"

#include <QDate>
#include <QString>
#include <QStringList>
#include <vector>

namespace hewn {

struct ChangeOrderLine {
    QString category, item, unit;
    double before = 0, after = 0;  // quantities
    double material = 0, labor = 0;  // the difference, dollars
};

struct ChangeOrder {
    QStringList changes;  // "Added a 36" x 48" sliding window in the Kitchen", ...
    std::vector<ChangeOrderLine> lines;
    double material = 0, labor = 0, allowances = 0, tax = 0, overheadProfit = 0, total = 0;
    bool empty() const { return changes.isEmpty() && lines.empty(); }
};

ChangeOrder compareProjects(const Project &before, const Project &after);

// The contract plan kept with the project (ContractData::baseline).
// Saving one stores the project as it is now, without its own baseline.
void setContractBaseline(Project &project, const QString &label, QDate date, double amount);
// False when there is none or it can't be read.
bool contractBaseline(const Project &project, Project &out);

QString changeOrderHtml(const Project &project, const ChangeOrder &order, int number, const QString &description, QDate date);
QString changeOrderCsv(const ChangeOrder &order);

} // namespace hewn
