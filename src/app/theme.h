#pragma once
// Every color HewnHome draws with, in one place. They come from the Hewn
// color codes (the Hewnpay app, v1.67), so HewnHome matches the family. The window chrome follows the dark Hewn look; the
// plan itself stays on light "paper" so it reads like a printed drawing.
#include <QColor>

class QApplication;

struct Theme {
    // Window chrome
    QColor window, panel, field, raised, hover, border, borderStrong, text, mutedText;
    QColor accent, accentHover, accentText;  // buttons that are on, selections, focus
    // Plan canvas (paper)
    QColor paper, gridMinor, gridMajor, ink, faintInk;
    QColor wallFill, existingWallFill, roomFill, fixtureFill, stairFill, deckFill;
    QColor selection, selectionFill;  // selected items and tool previews
    QColor dimension, roofLines;
    // 3D view
    QColor sky;
};

const Theme &theme();

// Sets the Fusion style, palette and style sheet for the whole app.
void applyTheme(QApplication &app);
