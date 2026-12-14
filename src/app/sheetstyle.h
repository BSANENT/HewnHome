#pragma once
// How drawings are drafted when they are put on a sheet: drafter's line
// weights, walls filled by type, dimension ends and text, and text heights
// fixed on paper whatever the scale. Set while a layout sheet is painted
// (SheetStyleScope); the plan, elevations and the title block read it.
#include <QFont>
#include <QString>

namespace hewn { struct LayoutTemplate; }

struct SheetStyle {
    bool on = false;              // a sheet is being drawn: what follows applies
    bool weights = false;         // heavy cut walls, medium doors and fixtures, fine dimensions and hatching
    bool poche = false;           // walls filled by type
    int mark = 0;                 // dimension ends: 0 slash ticks, 1 arrows, 2 dots
    bool textAbove = false;       // dimension numbers above the line
    bool fixedText = false;       // text heights fixed on paper
    bool clientColour = false;    // soft room colours, furniture and shadows
    bool callouts = false;        // elevations name their materials with arrows
    double ptPerMm = 0;           // paper points per model millimetre of the drawing being drawn; 0: not known yet
    QString font;                 // the drafting font's family

    // Line weights on paper, in points (0.35 mm is about 1 point).
    static constexpr double kHeavy = 1.7;    // walls cut by the plan
    static constexpr double kMedium = 0.85;  // doors, windows, stairs, decks
    static constexpr double kLight = 0.6;    // fixtures, cabinets, roof lines, symbols
    static constexpr double kFine = 0.35;    // dimensions, furniture, floor below
    static constexpr double kHatch = 0.25;   // hatching and floor patterns
    // Text heights on paper, in points: 3/32" notes and dimensions, 1/8" labels, and
    // drawing titles whose capitals stand about 1/8" (a 1/4" line with the rule).
    static constexpr double kNotePt = 6.75;
    static constexpr double kLabelPt = 9.0;
    static constexpr double kTitlePt = 14.0;

    // The drafting font at `points`, bold or not.
    QFont draftingFont(double points, bool bold = false) const;
};

// The style in force (off when no sheet is being drawn).
const SheetStyle &sheetStyle();
// The style a template asks for.
SheetStyle sheetStyleFor(const hewn::LayoutTemplate &t);
// The clean sans-serif used on sheets: the template's own font, or the first of
// Helvetica Neue, Helvetica, Arial, Liberation Sans that is installed.
QString draftingFontFamily(const QString &preferred = {});

// Puts a style in force while it lives.
class SheetStyleScope {
public:
    explicit SheetStyleScope(const SheetStyle &style);
    ~SheetStyleScope();
    SheetStyleScope(const SheetStyleScope &) = delete;
    SheetStyleScope &operator=(const SheetStyleScope &) = delete;
    // Changes the scale of the drawing now being drawn.
    static void setPtPerMm(double ptPerMm);

private:
    SheetStyle m_was;
};
