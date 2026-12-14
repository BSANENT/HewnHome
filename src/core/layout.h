#pragma once
// Layout sheets (see LayoutSettings in model.h): paper sizes, view names,
// a starting set of sheets for a house, and templates as JSON.
#include "model.h"

#include <QJsonObject>
#include <QString>
#include <vector>

namespace hewn {

struct LayoutPaper {
    QString key, name;     // "archD", "ARCH D  24 x 36"
    double width, height;  // inches, portrait (short side first)
};
// ARCH A-E1, ANSI A-E, Letter and Legal.
const std::vector<LayoutPaper> &layoutPapers();
const LayoutPaper &layoutPaper(const QString &key);  // falls back to ARCH D
// The sheet's size in inches as laid out (landscape swaps).
std::pair<double, double> layoutSheetSize(const LayoutSettings &s);

QString layoutViewKindName(LayoutViewKind kind);   // "Floor plan", "Elevation", ...
QString layoutViewKindKey(LayoutViewKind kind);
LayoutViewKind layoutViewKindFromKey(const QString &key);
QString layoutViewTitle(const Project &p, const LayoutView &v);  // its title, or the usual one

// Whether two views show the same drawing (the same kind, floor and which one), wherever
// they sit and however they are scaled. Text and pictures are never the same drawing.
bool layoutSameDrawing(const Project &p, const LayoutView &a, const LayoutView &b);
// Where a drawing already is on the sheets: {sheet, view} pairs in sheet order.
std::vector<std::pair<int, int>> layoutFindDrawing(const Project &p, const LayoutView &v);
// The numbers of the sheets it is on, joined ("A-1, A-4"); empty when it is on none.
QString layoutDrawingSheets(const Project &p, const LayoutView &v);

// The drawing area inside the border, less the title block (inches).
struct LayoutRect { double x, y, w, h; };
LayoutRect layoutDrawingArea(const LayoutSettings &s);
LayoutRect layoutTitleBlockArea(const LayoutSettings &s);

// After the paper, orientation or title block changes: every view keeps its
// place in the drawing area, stretched to the new one.
void refitLayoutViews(LayoutSettings &s, const LayoutSettings &before);

// A first set of sheets for the house: plans for each floor, site and
// foundation, elevations, sections, details, schedules and notes, each view
// placed to fill its sheet.
std::vector<LayoutSheet> defaultLayoutSheets(const Project &p, const LayoutSettings &s);

QJsonObject layoutTemplateToJson(const LayoutTemplate &t, const QString &paper, bool landscape);
LayoutTemplate layoutTemplateFromJson(const QJsonObject &o, QString *paper = nullptr, bool *landscape = nullptr);
QJsonObject layoutSheetToJson(const LayoutSheet &sheet);
LayoutSheet layoutSheetFromJson(const QJsonObject &o);
QJsonObject layoutToJson(const LayoutSettings &s);
LayoutSettings layoutFromJson(const QJsonObject &o);

} // namespace hewn
