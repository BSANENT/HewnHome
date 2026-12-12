#pragma once
#include <QString>

class PlanScene;
namespace hewn { class Project; }

// Writes the plan as a one-sheet PDF on 11x17 paper at a standard
// architectural scale (the largest one that fits), with a title block.
bool exportPlanPdf(PlanScene *scene, const hewn::Project &project, const QString &title, const QString &path,
                   QString *error);
