#pragma once
// The plan set's sheets: the usual set for a house, their names and sheet
// numbers (G cover, A architectural, S structural, P plumbing, M mechanical),
// and the standard general notes.
#include "model.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace hewn {

QString paperName(PaperSize paper);       // "24 x 36 (Arch D)"
QString paperKey(PaperSize paper);
PaperSize paperFromKey(const QString &key);
QString sheetKindKey(SheetKind kind);
SheetKind sheetKindFromKey(const QString &key);

// Every sheet that makes sense for this house, in the usual order.
std::vector<PlanSheet> defaultPlanSheets(const Project &project);
// The sheets the plan set uses: the saved list (without floors that are gone), or the usual set.
std::vector<PlanSheet> planSheets(const Project &project);
// "First floor plan", or the sheet's own title.
QString sheetName(const Project &project, const PlanSheet &sheet);
// Whether the sheet has anything to draw.
bool sheetHasContent(const Project &project, const PlanSheet &sheet);

struct NumberedSheet {
    PlanSheet sheet;
    QString number;  // "A-2"
    QString name;
    int pages = 1;   // kitchen and bath elevations can run to several sheets
};
// The included sheets with content, numbered.
std::vector<NumberedSheet> numberedSheets(const Project &project);

QStringList standardGeneralNotes();
QStringList generalNotes(const Project &project);  // the typed notes, one a line, or the standard ones

} // namespace hewn
