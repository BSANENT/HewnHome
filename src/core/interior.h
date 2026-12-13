#pragma once
// Interior elevations: every wall of every room (porches and small closets
// aside), drawn flat as seen from inside the room, with its doors, windows and
// trim, the cabinets, appliances and fixtures against it, the outlets and
// switches on it, and the ceiling's line (sloped under a vault). x runs left to right across the wall face, y up
// from the floor, in model millimetres.
#include "model.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace hewn {

enum class ElevPart { Wall, Cabinet, Counter, Backsplash, Appliance, Fixture, Glass, Opening, Tile, Mirror, Hood, Device };

struct ElevShape {
    ElevPart part = ElevPart::Cabinet;
    Polygon shape;
};

struct ElevText {
    Vec2 at;  // middle
    QString text;
    double height = 0;  // text height, model mm
};

struct ElevCircle {
    Vec2 centre;
    double radius = 0;
};

struct InteriorElevation {
    Id room = 0;
    QString title;          // "Kitchen, north wall"
    double length = 0;      // the wall face inside the room
    double height = 0;      // floor to ceiling (at the wall's ends, under a vault)
    double top = 0;         // the highest the wall goes: the ceiling, or a vault's peak
    std::vector<ElevShape> shapes;
    std::vector<std::pair<Vec2, Vec2>> lines;  // doors, drawers, handles
    std::vector<ElevCircle> circles;           // burners, knobs, washer doors
    std::vector<ElevText> texts;
    std::vector<double> breaks;   // where widths are dimensioned along the floor
    std::vector<double> heights;  // heights dimensioned at the side (counter, upper cabinets)
    QStringList notes;            // finishes for this wall
};

// Every room's walls, room by room. Empty if no room closes.
std::vector<InteriorElevation> interiorElevations(const Project &p);

} // namespace hewn
