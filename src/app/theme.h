#pragma once
// Every color HewnHome draws with, in one place, so the app can match the
// Hewn product family. The window chrome follows the dark Hewn look; the
// plan itself stays on light "paper" so it reads like a printed drawing.
#include <QColor>

class QApplication;

struct Theme {
    // Window chrome
    QColor window, panel, field, raised, border, text, mutedText;
    QColor accent, accentText;  // buttons that are on, selections, focus
    // Plan canvas (paper)
    QColor paper, gridMinor, gridMajor, ink, faintInk;
    QColor wallFill, roomFill, fixtureFill, stairFill;
    QColor selection, selectionFill;  // selected items and tool previews
    QColor dimension, roofLines;
    // 3D view
    QColor sky;
};

const Theme &theme();

// Sets the Fusion style, palette and style sheet for the whole app.
void applyTheme(QApplication &app);
