#pragma once
// Drawing kitchen, bath and laundry elevations (interior.h): one wall at a
// time with dimensions, and sheets of six for the plan set.
#include "interior.h"

#include <QDialog>
#include <QRectF>
#include <vector>

class QPainter;

// Size a drawing takes at k points per mm, including its dimensions and caption.
QSizeF interiorElevationSize(const hewn::InteriorElevation &e, double k);

// Paints the elevation with its block's top-left at `topLeft`.
void paintInteriorElevation(QPainter &painter, QPointF topLeft, const hewn::InteriorElevation &e, double k, int number,
                            const QString &scaleLabel, hewn::units::System system);

constexpr int kInteriorPerSheet = 6;

// One sheet of up to six elevations, numbered from `firstNumber`.
void paintInteriorSheet(QPainter &painter, const QRectF &printable, const hewn::Project &project,
                        const std::vector<hewn::InteriorElevation> &elevations, int firstNumber, const QString &title,
                        const QString &sheet);

// Lists the walls and shows the one picked, with PDF export.
class InteriorElevationsDialog : public QDialog {
    Q_OBJECT
public:
    InteriorElevationsDialog(const hewn::Project &project, const QString &planName, QWidget *parent = nullptr);
};
