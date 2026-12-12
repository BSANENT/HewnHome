#pragma once
// Drawing the building section and the typical wall section (section.h)
// on paper or screen, with hatching by material, callouts and heights.
#include "section.h"

#include <QDialog>
#include <QPointF>
#include <QSizeF>

class QPainter;
class QRectF;

struct SectionLayout {
    double k = 1;           // points per model millimetre
    double fontPt = 7;
    double leftCol = 0;     // width of the callouts on the left
    double rightCol = 0;    // width of the callouts on the right
    double marksCol = 0;    // width of the height marks
    bool marksLeft = false; // marks go left of the drawing when no callouts are there
    QSizeF size() const;    // drawing plus columns
    QSizeF drawing;         // the drawing alone
};

// Measures a drawing at scale k with callout columns sized for `fontPt`.
SectionLayout layoutSection(const hewn::SectionDrawing &d, double k, double fontPt);

// Paints with the layout's top-left at `topLeft`.
void paintSection(QPainter &painter, QPointF topLeft, const hewn::SectionDrawing &d, const SectionLayout &layout);

// The building section and the wall section side by side on one sheet.
bool paintSectionsSheet(QPainter &painter, const QRectF &printable, const hewn::Project &project, const QString &title,
                        const QString &sheet);

// Shows both drawings in tabs, with PDF export.
class SectionsDialog : public QDialog {
    Q_OBJECT
public:
    SectionsDialog(const hewn::Project &project, const QString &planName, QWidget *parent = nullptr);
};
