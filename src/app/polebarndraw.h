#pragma once
// Drawings of a pole barn, painted with QPainter: the same code draws the
// screen views and the PDF sheets.
#include "polebarn.h"

#include <QColor>
#include <QPointF>
#include <QSizeF>
#include <QStringList>
#include <QString>

class QPainter;
class QRectF;

namespace barnview {

enum class Drawing { Plan, Elevations, WallFraming, RoofFraming, Section };
QString drawingTitle(Drawing d);

struct Style {
    QColor paper, ink, faint, dim, accent;
    bool colorFills = true;  // steel colours on the elevations
    static Style screen();
    static Style print();
};

// How a painted drawing maps model millimetres to the painter's points.
struct Mapping {
    double s = 1, ox = 0, oy = 0;
    QPointF toModel(QPointF pt) const { return {(pt.x() - ox) / s, (oy - pt.y()) / s}; }
};

// Paints `d` into `area`. `ptPerMm` 0 fits the drawing to the area; otherwise
// the given scale is used (centred). `selected` outlines that opening.
Mapping paintDrawing(QPainter &p, const QRectF &area, Drawing d, const hewn::barn::PoleBarn &barn, const Style &style,
                     double ptPerMm = 0, int selected = -1);

// ---- Picking, in the drawing's model coordinates (Mapping::toModel)

// Which wall a point is on or nearest: plan views pick the nearest wall line,
// elevation views the wall drawn there. `along` is from the wall's left corner
// seen from outside, `height` above the slab (elevations only).
struct WallSpot {
    bool valid = false;
    hewn::barn::Wall wall = hewn::barn::Wall::Front;
    double along = 0, height = 0;
    double distance = 0;  // plan: from the wall line
};
WallSpot wallSpotAt(Drawing d, const hewn::barn::PoleBarn &barn, QPointF model);

enum class Grip { None, Body, Left, Right };
struct OpeningHit {
    int index = -1;
    Grip grip = Grip::None;
};
// The door or window under a point; `tol` in model millimetres.
OpeningHit openingAt(Drawing d, const hewn::barn::PoleBarn &barn, QPointF model, double tol);
bool isEditable(Drawing d);  // plan and elevation views take clicks
// The drawing's size in model millimetres (with room for its dimensions and labels).
QSizeF drawingExtent(Drawing d, const hewn::barn::PoleBarn &barn);

// The general notes and design loads, as lines of text.
QStringList generalNotes(const hewn::barn::PoleBarn &barn);

} // namespace barnview
