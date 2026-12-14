#pragma once
// Painting layout sheets (LayoutSettings in model.h): border, title block and
// each placed view at its scale, cropped to its frame. Used by the Layout tab
// on screen and for the PDF.
#include "pdfexport.h"
#include "model.h"

#include <QImage>
#include <QRectF>
#include <vector>

class PlanScene;
class QPainter;

// Every scale a view can take, largest first: 3" = 1'-0" down to 1" = 100'
// (1:5 to 1:1000 in metric).
std::vector<DrawingScale> layoutScales(hewn::units::System system);

// The largest scale a kitchen or bath wall, or a wall's framing, is drawn at
// when left to fit (1/2" = 1'-0", 1:20), as in the plan set.
double layoutInteriorLargestScale(hewn::units::System system);

// Reads a scale typed in: 1/4" = 1'-0", 3/32, 1 1/2" = 1', 1" = 40', 0.75 (inches to the foot)
// or 1:75. False if it is not one.
bool parseDrawingScale(const QString &text, DrawingScale *out);

struct LayoutPaintContext {
    const hewn::Project *project = nullptr;
    PlanScene *scene = nullptr;          // a scene of the layout's own, rebuilt per plan view
    QString title;                       // the job's name
    std::vector<QImage> pictures;        // 3D views for 3D frames
};

// Paints sheet `index` with the sheet's top-left at `origin`, `ptPerInch` (72
// on paper). Returns each view's frame in the painter's coordinates.
// `scales`, if given, gets each view's scale as drawn ("" for views not at a scale).
std::vector<QRectF> paintLayoutSheet(QPainter &painter, QPointF origin, double ptPerInch, const LayoutPaintContext &ctx, int index,
                                     std::vector<QString> *scales = nullptr);

// The scale a view is drawn at, and its label ("1/4\" = 1'-0\"", "Fit").
struct LayoutViewScale {
    double ptPerMm = 0;
    QString label;
};

// Writes the sheets (all, or those listed by index) to a PDF with a bookmark for each
// sheet, and a sheet index and callouts that jump to their sheets. With the template's
// PDF layers on, each plan's dimensions, electrical, furniture and so on can be turned
// off and on in the PDF viewer.
bool exportLayoutPdf(const LayoutPaintContext &ctx, const QString &path, QString *error, const std::vector<int> &sheets = {});
// Folds a PDF written one page a layer (pdflayers.h) into one page a sheet with optional content.
bool addPdfLayers(const QString &layeredPath, const QString &path, QString *error);
