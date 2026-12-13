#pragma once
// Drawings of a pole barn, painted with QPainter: the same code draws the
// screen views and the PDF sheets.
#include "polebarn.h"

#include <QColor>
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

// Paints `d` into `area`. `ptPerMm` 0 fits the drawing to the area; otherwise
// the given scale is used (centred). Returns the scale used.
double paintDrawing(QPainter &p, const QRectF &area, Drawing d, const hewn::barn::PoleBarn &barn, const Style &style,
                    double ptPerMm = 0);
// The drawing's size in model millimetres (with room for its dimensions and labels).
QSizeF drawingExtent(Drawing d, const hewn::barn::PoleBarn &barn);

// The general notes and design loads, as lines of text.
QStringList generalNotes(const hewn::barn::PoleBarn &barn);

} // namespace barnview
