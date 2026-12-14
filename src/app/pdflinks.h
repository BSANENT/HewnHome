#pragma once
// Links on a plan set PDF while it is painted: a callout or section bubble
// that names a sheet records where it was drawn, and the PDF export turns
// those into jumps to that sheet (see core/pdfnav.h). Does nothing on screen.
#include <QRectF>
#include <QString>
#include <vector>

class QPainter;

namespace pdflinks {

struct Link {
    int page = 0;
    QRectF rect;    // device points from the page's top-left
    QString sheet;  // a sheet number, or "view:<kind key>" for the first sheet showing that kind of view
};

// Starts collecting for a PDF; `page` is set as each page is painted.
void start();
void setPage(int page);
bool active();
// `rect` in the painter's own coordinates, drawn now on the current page.
void add(const QPainter &painter, const QRectF &rect, const QString &sheet);
// Stops collecting and hands over what was found.
std::vector<Link> finish();

// A sheet number in a callout's words ("... (see 3/A-9)" gives "A-9"), or empty.
QString sheetInCallout(const QString &text);

} // namespace pdflinks
