#pragma once
// Exports the floor plans as a DXF file for AutoCAD and other CAD programs:
// every floor side by side, each kind of thing on its own standard layer.
#include <QString>

class PlanScene;
namespace hewn { class Project; }

bool exportPlanDxf(PlanScene *scene, hewn::Project &project, const QString &path, QString *error);
