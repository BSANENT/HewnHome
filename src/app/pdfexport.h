#pragma once
#include <QImage>
#include <QPageSize>
#include <QString>
#include <QStringList>
#include <vector>

#include "units.h"

class PlanScene;
class QPainter;
class QRectF;
namespace hewn { class Project; }

// A drawing scale: points on paper per model millimetre, and its label.
struct DrawingScale {
    double ptPerMm;
    QString label;
};
// Standard scales, largest first: architectural (1/4" = 1'-0") for imperial
// plans, ratio (1:50) for metric ones.
std::vector<DrawingScale> drawingScales(hewn::units::System system);
// 11x17 for imperial plans, A3 for metric.
QPageSize sheetSize(hewn::units::System system);

// Writes the plan as a one-sheet PDF on 11x17 paper at a standard
// architectural scale (the largest one that fits), with a title block.
bool exportPlanPdf(PlanScene *scene, const hewn::Project &project, const QString &title, const QString &path,
                   QString *error);

// Draws the active floor's plan sheet onto `painter` (in points, 11x17
// landscape, `printable` is the area inside the margins). Returns false if
// the plan is empty.
bool paintPlanSheet(QPainter &painter, const QRectF &printable, PlanScene *scene, const hewn::Project &project,
                    const QString &title, const QString &sheet, const QString &sheetName = {});

// Four-column title block across the bottom of a sheet. Returns its height.
double paintTitleBlock(QPainter &painter, const QRectF &printable, const QStringList &captions, const QStringList &values);
constexpr double kTitleBlockHeight = 72;

// A full plan set in one PDF: a plan sheet for every floor, the elevations
// and the materials list. Changes the active floor while it works and puts
// it back afterwards.
// The sheets come from the project's plan set settings (paper, title block,
// which sheets and at what scale); `pictures` are 3D views for the cover and the 3D sheet.
bool exportPlanSet(PlanScene *scene, hewn::Project &project, const QString &title, const QString &path, QString *error,
                   const std::vector<QImage> &pictures = {});
