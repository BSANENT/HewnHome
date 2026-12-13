#pragma once
// Wall framing elevations (framing.h): every stud, plate, header, cripple,
// backer and fire block of one wall, with its rough openings, dimensions and
// cut list; sheets of six for the plan set.
#include "framing.h"
#include "units.h"

#include <QDialog>
#include <QRectF>
#include <vector>

class QPainter;

// Size a drawing takes at k points per mm, including dimensions, caption and cut list.
QSizeF wallFramingSize(const hewn::WallFramingElevation &e, double k, hewn::units::System system);

void paintWallFraming(QPainter &painter, QPointF topLeft, const hewn::WallFramingElevation &e, double k, const QString &scaleLabel,
                      hewn::units::System system);

constexpr int kWallFramingPerSheet = 6;

// One sheet of up to six wall elevations.
void paintWallFramingSheet(QPainter &painter, const QRectF &printable, const hewn::Project &project,
                           const std::vector<hewn::WallFramingElevation> &walls, const QString &title, const QString &sheet);

// Lists the walls and shows the one picked, with its cut list and PDF export.
class WallFramingDialog : public QDialog {
    Q_OBJECT
public:
    WallFramingDialog(const hewn::Project &project, const QString &planName, hewn::Id wall = 0, QWidget *parent = nullptr);
};
