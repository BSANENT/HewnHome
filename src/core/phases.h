#pragma once
// The materials takeoff and cost estimate sorted by build phase, the way a
// builder orders and a lender pays draws: foundation, framing, dry-in (roof,
// windows and exterior doors, wrap, and the rough-in pipe, wire boxes and
// duct that go in before the walls close) and finish. Each item goes in a
// phase by its trade and what it is; any item can be moved to another phase
// for this job (CostSettings::phases).
#include "costs.h"

#include <QString>
#include <vector>

namespace hewn {

enum class BuildPhase { Foundation = 0, Framing = 1, DryIn = 2, Finish = 3 };
constexpr int kBuildPhaseCount = 4;

QString buildPhaseName(BuildPhase phase);
// What the phase covers, one line.
QString buildPhaseDescription(BuildPhase phase);

// The phase an item goes in on its own, before any move for this job.
BuildPhase defaultBuildPhase(const MaterialLine &line);
// The phase it goes in for this job.
BuildPhase buildPhase(const MaterialLine &line, const CostSettings &settings);

struct PhaseGroup {
    BuildPhase phase = BuildPhase::Foundation;
    std::vector<CostLine> lines;
    double material = 0, labor = 0, allowances = 0;
    // The phase's share of tax, overhead and profit and contingency, so the draws add up to the estimate's total.
    double markups = 0;
    double total = 0;
    double share = 0;  // of the whole estimate, 0..1
};

struct PhasedTakeoff {
    std::vector<PhaseGroup> phases;  // always all four, in build order
    double total = 0;
};

PhasedTakeoff phasedTakeoff(const CostEstimate &estimate, const CostSettings &settings);
PhasedTakeoff phasedTakeoff(const Project &project);

// Phase by phase, each item with quantity (and prices, when `prices`), then the draw schedule.
QString phasedTakeoffCsv(const PhasedTakeoff &takeoff, bool prices = true);
QString phasedTakeoffHtml(const PhasedTakeoff &takeoff, const QString &title, bool prices = true);

} // namespace hewn
