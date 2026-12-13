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

struct LayoutPaintContext {
    const hewn::Project *project = nullptr;
    PlanScene *scene = nullptr;          // a scene of the layout's own, rebuilt per plan view
    QString title;                       // the job's name
    std::vector<QImage> pictures;        // 3D views for 3D frames
};

// Paints sheet `index` with the sheet's top-left at `origin`, `ptPerInch` (72
// on paper). Returns each view's frame in the painter's coordinates.
std::vector<QRectF> paintLayoutSheet(QPainter &painter, QPointF origin, double ptPerInch, const LayoutPaintContext &ctx, int index);

// The scale a view is drawn at, and its label ("1/4\" = 1'-0\"", "Fit").
struct LayoutViewScale {
    double ptPerMm = 0;
    QString label;
};

bool exportLayoutPdf(const LayoutPaintContext &ctx, const QString &path, QString *error);
