#pragma once
#include <QImage>
#include <functional>
#include <QPageSize>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <vector>

#include "units.h"

class PlanScene;
class QPainter;
class QRectF;
namespace hewn { class Project; struct PlanSetSettings; }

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
// What the plan set's title block shows besides its settings.
struct TitleBlockExtras {
    const hewn::Project *project = nullptr;                   // its revisions, for the revision table
    std::function<void(QPainter &, const QRectF &)> keyPlan;  // draws the key plan into a box; empty: none
    int sheet = 0, sheets = 0;                                // "3 of 24"; 0: not shown
};
// The plan set's title block in `block`: the firm, the project (large), a revision
// table, the key plan, a box for an engineer's or architect's stamp, the sheet's
// title, scale and date, and the sheet number (large); with the plan set's status
// ("ISSUED FOR PERMIT") in a band just above it. Laid out for 72 points high, scaled to fit.
void paintPlanSetTitleBlock(QPainter &painter, const QRectF &block, const hewn::PlanSetSettings &ps, const QString &jobTitle,
                            const QString &number, const QString &sheetTitle, const QString &scaleCaption, const QString &scale,
                            const TitleBlockExtras &extras = {});
// The usual choices for the plan set's status stamp.
QStringList planSetStatuses();
// The cover sheet's project data (areas, bedrooms, foundation, roof, lot) as HTML.
QString coverProjectDataHtml(const hewn::Project &p);
// The plan set cover's data block: the job, the code and design loads, and an area
// table, in small type set as a drafted cover sheet has them.
QString coverDataBlockHtml(const hewn::Project &p);
// General notes in `columns` numbered columns, as HTML.
QString notesInColumnsHtml(const QString &heading, const QStringList &notes, int columns, double fontPt);
// How many pages `html` takes at `pageSize` points, laid out as the plan set does.
int htmlPageCount(const QString &html, QSizeF pageSize);
// Paints page `page` (from 0) of `html` laid out at `pageSize` points, with `frame`'s top-left
// at that page's top-left; `scale` is painter units per point.
void paintHtmlPage(QPainter &painter, const QRectF &frame, const QString &html, QSizeF pageSize, int page, double scale);

// A full plan set in one PDF: a plan sheet for every floor, the elevations
// and the materials list. Changes the active floor while it works and puts
// it back afterwards.
// The sheets come from the project's plan set settings (paper, title block,
// which sheets and at what scale); `pictures` are 3D views for the cover and the 3D sheet.
bool exportPlanSet(PlanScene *scene, hewn::Project &project, const QString &title, const QString &path, QString *error,
                   const std::vector<QImage> &pictures = {});
