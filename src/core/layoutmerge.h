#pragma once
// "Lay out again" that keeps your own changes: the plan set is laid out fresh
// from the plan and its settings, then merged with the sheets as you have
// them, using the sheets as they were last laid out automatically
// (LayoutSettings::autoBase) to tell what you changed. What you moved,
// resized, rescaled, retitled, added or deleted stays that way; everything
// you left alone follows the plan.
#include "model.h"

#include <QStringList>

namespace hewn {

// Each automatic sheet's key ("plan:12#1"): the kinds of drawing on it, the
// floor for plans, and which of its run it is (the second details sheet).
QString layoutSheetKey(const LayoutSheet &sheet);
// Gives every sheet of a freshly laid out set its key and keeps the set as
// the automatic base to compare against next time.
void stampLayoutBase(LayoutSettings &s);

// What laying out again would do, in words, sheet by sheet ("A-2  Floor plan").
struct LayoutMergeReport {
    QStringList updated;      // follow the plan as it is now (you hadn't changed them)
    QStringList kept;         // you changed something on them: your changes stay, the rest is updated
    QStringList added;        // new sheets (a new floor, more details)
    QStringList ownSheets;    // sheets you added yourself: left as they are
    QStringList removed;      // no longer in the set (a floor taken out, or left out in the settings)
    QStringList stayDeleted;  // sheets you deleted: they stay deleted
    QStringList changes;      // what you changed on the kept sheets, one line each
    bool hasUserChanges() const { return !kept.isEmpty() || !ownSheets.isEmpty() || !stayDeleted.isEmpty(); }
};

// `current` as the user has it, `fresh` as the plan set lays it out now.
// The result has fresh's paper and the current template, and fresh as its new
// automatic base. Sheets current has no base for (laid out before this was
// kept) are matched to fresh ones by number and drawings.
LayoutSettings mergeLayout(const LayoutSettings &current, const LayoutSettings &fresh, LayoutMergeReport *report = nullptr);

} // namespace hewn
