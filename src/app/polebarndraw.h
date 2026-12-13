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

// What can be picked, selected and dragged on the drawings.
enum class Part {
    None,
    Opening,    // index: barn.openings
    AddOn,      // index: barn.addOns
    Partition,  // index: barn.partitions (inside walls)
    Wall,       // index: int(Wall); plan: drag it in or out to change the width or length
    Roof,       // index: int(Wall) of the edge; plan: drag the eave or gable edge to change the overhang
    Post,       // index: layout().posts; plan: drag a sidewall post to change the bay spacing
    Truss,      // index: layout().trusses; roof framing: drag to change the truss spacing
    Purlin,     // index: the row up the slope; roof framing: drag to change the purlin spacing
    Girt,       // index: the row up the wall, wall framing: drag to change the girt spacing
    Eave,       // index: int(Wall); elevations: drag the eave up or down
    Ridge,      // index: int(Wall); elevations: drag the peak to change the pitch
    Wainscot,   // index: int(Wall); elevations: drag the top of the wainscot
};
struct Selection {
    Part part = Part::None;
    int index = -1;
    bool operator==(const Selection &o) const { return part == o.part && index == o.index; }
    bool operator!=(const Selection &o) const { return !(*this == o); }
};

// Paints `d` into `area`. `ptPerMm` 0 fits the drawing to the area; otherwise
// the given scale is used (centred). `selected` is outlined, with its grips.
Mapping paintDrawing(QPainter &p, const QRectF &area, Drawing d, const hewn::barn::PoleBarn &barn, const Style &style,
                     double ptPerMm = 0, Selection selected = {});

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

enum class Grip { None, Body, Left, Right, Outer, EndA, EndB };
struct OpeningHit {
    int index = -1;
    Grip grip = Grip::None;
};
// The door or window under a point; `tol` in model millimetres.
OpeningHit openingAt(Drawing d, const hewn::barn::PoleBarn &barn, QPointF model, double tol);
bool isEditable(Drawing d);  // plan, elevation and framing views take clicks

// Anything under a point: doors and windows first, then inside walls, posts,
// walls, lean-tos and porches, and the roof edge (plan); the eave, peak,
// wainscot and walls (elevations); trusses and purlins (roof framing); girts
// (wall framing). `tol` in model millimetres.
struct PartHit {
    Part part = Part::None;
    int index = -1;
    Grip grip = Grip::None;
    double along = 0, height = 0;  // where on the wall (elevations), for Girt the row's height
};
PartHit partAt(Drawing d, const hewn::barn::PoleBarn &barn, QPointF model, double tol);

// Elevations and wall framing: where wall `w`'s left corner at slab level is
// drawn, in model millimetres (along runs +x, height +y). Plan: (0, 0).
QPointF wallOrigin(Drawing d, const hewn::barn::PoleBarn &barn, hewn::barn::Wall w);
// The drawing's size in model millimetres (with room for its dimensions and labels).
QSizeF drawingExtent(Drawing d, const hewn::barn::PoleBarn &barn);

// The general notes and design loads, as lines of text.
QStringList generalNotes(const hewn::barn::PoleBarn &barn);

} // namespace barnview
