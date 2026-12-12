#pragma once
// Interior elevations: each kitchen, bath and laundry wall that has
// cabinets, appliances or plumbing fixtures against it, drawn flat as seen
// from inside the room. x runs left to right across the wall face, y up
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
    double height = 0;      // floor to ceiling
    std::vector<ElevShape> shapes;
    std::vector<std::pair<Vec2, Vec2>> lines;  // doors, drawers, handles
    std::vector<ElevCircle> circles;           // burners, knobs, washer doors
    std::vector<ElevText> texts;
    std::vector<double> breaks;   // where widths are dimensioned along the floor
    std::vector<double> heights;  // heights dimensioned at the side (counter, upper cabinets)
    QStringList notes;            // finishes for this wall
};

// Every wall worth an elevation, room by room. Empty if no room has cabinets
// or fixtures against its walls.
std::vector<InteriorElevation> interiorElevations(const Project &p);

} // namespace hewn
