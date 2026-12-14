#pragma once
// Every color HewnHome draws with, in one place. They come from the Hewn
// color codes (the Hewnpay app, v1.67), so HewnHome matches the family. The window chrome follows the dark Hewn look.
// The plan can be dark (easier on the eyes) or light paper; printing and PDFs always use the light paper colours.
#include <QColor>

class QApplication;

struct Theme {
    // Window chrome
    QColor window, panel, field, raised, hover, border, borderStrong, text, mutedText;
    QColor accent, accentHover, accentText;  // buttons that are on, selections, focus
    QColor accentSoft;  // the quiet fill behind a tool or toggle that is on (gold over the panel)
    QColor inset;       // text fields and lists sit a shade darker than the panels around them
    // Plan canvas (paper)
    QColor paper, gridMinor, gridMajor, ink, faintInk;
    QColor wallFill, existingWallFill, roomFill, fixtureFill, stairFill, deckFill;
    QColor selection, selectionFill;  // selected items and tool previews
    QColor dimension, roofLines;
    QColor doorInk, windowInk, glassFill;  // doors and windows on the plan, so they stand out from the walls
    QColor shade;                 // a faint tint for things drawn under the plan (floor below, framing faces)
    QColor siteFill, footprintFill;
    bool darkPlan = false;
    // 3D view
    QColor sky;
};

const Theme &theme();

// The plan canvas colours. setDarkPlan changes them for the whole app; callers
// rebuild the plan afterwards. PrintColors switches to light paper while it lives.
void setDarkPlan(bool dark);
class PrintColors {
public:
    PrintColors();
    ~PrintColors();
    PrintColors(const PrintColors &) = delete;
    PrintColors &operator=(const PrintColors &) = delete;

private:
    bool m_wasDark;
};

// Draws dimensions in another colour while it lives (an invalid colour changes nothing).
class DimensionColor {
public:
    explicit DimensionColor(const QColor &color);
    ~DimensionColor();
    static bool active();  // one is in force: dimension numbers take its colour too
    static QColor usual();  // the theme's own dimension grey, for fixtures and stairs drawn in it
    DimensionColor(const DimensionColor &) = delete;
    DimensionColor &operator=(const DimensionColor &) = delete;

private:
    QColor m_was;
    bool m_set = false;
};

// Sets the Fusion style, palette and style sheet for the whole app.
void applyTheme(QApplication &app);
