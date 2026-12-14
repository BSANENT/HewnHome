#pragma once
// Turning the plan into sheets, the parts with no screen: good PDF file
// names, which sheets to print ("A-1 to A-4, 7"), favourite sheets kept for
// the next job, the built-in title block templates, and the client
// presentation set.
#include "model.h"

#include <QJsonObject>
#include <QString>
#include <vector>

namespace hewn {

// ------------------------------------------------------------ PDF names

// The job's name for files and sheets: the project name, else "<owner's
// surname> Residence", else `fallback` (the file's name).
QString jobNameForFiles(const Project &p, const QString &fallback);
// The revision for a file name: "Rev 2", from the title block's revision or
// the last one in the project information; empty if there is none.
QString revisionLabel(const Project &p);
// "Smith Residence - Permit set - Rev 2.pdf"; `part` names a part of the set
// ("A-3" or "A-1 to A-4") when not every sheet is printed. Characters files
// can't have are taken out.
QString planSetPdfName(const Project &p, const QString &fallback, const QString &setName, const QString &part = {});
// The set's name for the file: its own, else "Plan set".
QString layoutSetName(const LayoutSettings &s);

// ------------------------------------------------------------ sheet ranges

// Which sheets (indexes, in order, no repeats) a typed list picks: sheet
// numbers or places in the set, single or as ranges, split by commas:
// "A-1, A-3 to A-5", "2-4", "S-1". False with `error` naming what wasn't found.
bool parseSheetRange(const LayoutSettings &s, const QString &text, std::vector<int> *sheets, QString *error = nullptr);
// The picked sheets in words for a file name: "A-3", "A-1 to A-4" or "5 sheets".
QString sheetRangeLabel(const LayoutSettings &s, const std::vector<int> &sheets);

// ------------------------------------------------------------ favourite sheets

// A sheet kept to reuse on the next job ("My cover sheet"), with the drawing
// area it was laid out in so it can be fitted to other paper.
struct FavouriteSheet {
    QString name;
    LayoutSheet sheet;
    double x = 0, y = 0, w = 0, h = 0;  // the drawing area it came from, inches
};
FavouriteSheet makeFavouriteSheet(const LayoutSettings &s, int sheet, const QString &name);
QJsonObject favouriteSheetToJson(const FavouriteSheet &f);
FavouriteSheet favouriteSheetFromJson(const QJsonObject &o);
// The favourite fitted to this layout's drawing area, ready to insert: plans
// on a floor this house doesn't have go to its first floor, and sheet numbers
// are left for the caller.
LayoutSheet placeFavouriteSheet(const FavouriteSheet &f, const LayoutSettings &s, const Project &p);

// ------------------------------------------------------------ template gallery

struct BuiltInTemplate {
    QString name, description;
    LayoutTemplate tmpl;
};
// Title block styles to start from: the plan set strip, classic strips down
// the right or across the bottom, a header, a double border, a bold one.
std::vector<BuiltInTemplate> builtInTemplates();
// `t` with the firm's own name, details, logo and fonts carried over from `from`.
LayoutTemplate withFirmDetails(LayoutTemplate t, const LayoutTemplate &from);

// ------------------------------------------------------------ client presentation

// The name of the client presentation set.
QString clientPresentationName();
// A colour presentation for the owners, kept beside the permit set: a cover
// with the house in 3D and its summary, each floor in colour with furniture
// and a table of room sizes, the 3D pictures, and the front and back.
LayoutSettings clientPresentationLayout(const Project &p, const LayoutSettings &like);
// Rooms on `level` (0: the first floor) with their sizes and areas, as an HTML table.
QString roomSizesHtml(const Project &p, Id level);

} // namespace hewn
