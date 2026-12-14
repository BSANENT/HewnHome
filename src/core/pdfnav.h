#pragma once
// A clickable plan set PDF: bookmarks for each sheet, and links that jump to a
// sheet. Added to a PDF already written (by QPdfWriter) as an incremental
// update at its end, so the pages themselves are left byte for byte.
//
// Links come two ways. Text drawn from HTML with <a href="hewn-sheet:A-3">
// (pdfSheetUri) is written by Qt as a web link; those become jumps to the
// page of sheet A-3. Other links are given as rectangles on a page.
#include <QRectF>
#include <QString>
#include <map>
#include <vector>

namespace hewn {

struct PdfBookmark {
    QString title;  // "A-3  Floor plan"
    int page = 0;   // from 0
};
struct PdfLink {
    int page = 0;   // the page it is on, from 0
    QRectF rect;    // in points from the page's top-left corner
    int target = 0; // the page it jumps to
};

// "hewn-sheet:A-3": the link written into a sheet index or callout for sheet A-3.
QString pdfSheetUri(const QString &sheetNumber);
// The sheet number in such a link, or empty.
QString sheetFromPdfUri(const QString &uri);

// Adds the bookmarks (shown open in the reader's sidebar), turns hewn-sheet
// links into jumps to `sheetPages[number]` (links to a sheet not in the PDF
// do nothing) and adds `links`. False with `error` if the file can't be read
// or isn't laid out as QPdfWriter writes it; the PDF is then left as it was.
bool addPdfNavigation(const QString &path, const std::vector<PdfBookmark> &bookmarks, const std::vector<PdfLink> &links,
                      const std::map<QString, int> &sheetPages, QString *error = nullptr);

// For tests: what a PDF's last update says (bookmark titles in order, and each
// page's jump targets as page indexes). False if it can't be read.
struct PdfNavigation {
    int pages = 0;
    std::vector<QString> bookmarks;
    std::vector<int> bookmarkPages;
    std::vector<std::vector<int>> jumps;  // per page: the pages its links go to
    std::vector<std::vector<QString>> uris;  // per page: web links left
};
bool readPdfNavigation(const QString &path, PdfNavigation *out);

} // namespace hewn
