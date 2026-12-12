#pragma once
#include <QString>
#include <QStringList>

class PlanScene;
class QPainter;
class QRectF;
namespace hewn { class Project; }

// Writes the plan as a one-sheet PDF on 11x17 paper at a standard
// architectural scale (the largest one that fits), with a title block.
bool exportPlanPdf(PlanScene *scene, const hewn::Project &project, const QString &title, const QString &path,
                   QString *error);

// Draws the active floor's plan sheet onto `painter` (in points, 11x17
// landscape, `printable` is the area inside the margins). Returns false if
// the plan is empty.
bool paintPlanSheet(QPainter &painter, const QRectF &printable, PlanScene *scene, const hewn::Project &project,
                    const QString &title, const QString &sheet);

// Four-column title block across the bottom of a sheet. Returns its height.
double paintTitleBlock(QPainter &painter, const QRectF &printable, const QStringList &captions, const QStringList &values);
constexpr double kTitleBlockHeight = 72;

// A full plan set in one PDF: a plan sheet for every floor, the elevations
// and the materials list. Changes the active floor while it works and puts
// it back afterwards.
bool exportPlanSet(PlanScene *scene, hewn::Project &project, const QString &title, const QString &path, QString *error);
