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

// Page 0: the building section and the first wall section side by side on one
// sheet. Later pages: the rest of the wall sections (wallsections.h), three to a sheet.
bool paintSectionsSheet(QPainter &painter, const QRectF &printable, const hewn::Project &project, const QString &title,
                        const QString &sheet, int page = 0);

// One sheet of construction details (details.h): up to six in a grid, each
// numbered from `firstNumber`, with the details note above the title block.
void paintDetailsSheet(QPainter &painter, const QRectF &printable, const hewn::Project &project, const QStringList &ids,
                       int firstNumber, const QString &title, const QString &sheet);

// A detail drawn to fit `size` (logical pixels), on white, for previews.
class QPixmap;
QPixmap detailPreview(const hewn::Project &project, const QString &id, QSize size, qreal dpr);
// Any section drawing fitted to `size` the same way.
QPixmap sectionPreview(const hewn::SectionDrawing &d, QSize size, qreal dpr);

// Shows both drawings in tabs, with PDF export.
class SectionsDialog : public QDialog {
    Q_OBJECT
public:
    SectionsDialog(const hewn::Project &project, const QString &planName, QWidget *parent = nullptr);
};
