#pragma once
#include <QIcon>
#include <QString>

// Line icons for the toolbar, drawn in code so they stay crisp at any size and
// follow the theme: the text colour, and the accent text colour when a tool is on.
// Names: select, wall, room, door, window, stairs, cabinets, roof, roofplane,
// foundation, outdoor, annotate, finishes, costs, view3d; and for the options bar
// "<kind>-<version>" names such as wall-ext, door-sliding, stair-l-r, pitch-6.
QIcon toolIcon(const QString &name);
