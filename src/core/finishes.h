#pragma once
// Exterior finishes: names, the colour choices offered, and the numbers the
// materials list and drawings use (lap exposure, coverage, patterns).
#include "model.h"
#include "units.h"

#include <QString>
#include <optional>
#include <vector>

namespace hewn {

QString sidingName(SidingKind kind);    // "Fiber cement lap siding"
QString roofingName(RoofingKind kind);  // "Architectural asphalt shingles"
QString sidingKey(SidingKind kind);     // file keys: "fiber-cement-lap"
QString roofingKey(RoofingKind kind);
SidingKind sidingFromKey(const QString &key);
RoofingKind roofingFromKey(const QString &key);

struct ColorChoice {
    QString name;
    unsigned rgb;
};
const std::vector<ColorChoice> &sidingColors();
const std::vector<ColorChoice> &roofColors();
const std::vector<ColorChoice> &trimColors();

QString floorFinishName(FloorFinish f);  // "Luxury vinyl plank"
QString floorFinishKey(FloorFinish f);
FloorFinish floorFinishFromKey(const QString &key);
unsigned floorFinishColor(FloorFinish f);  // for the 3D view
const std::vector<ColorChoice> &wallPaintColors();
QString wallPaintName(unsigned rgb);  // the preset's name, or "colour #rrggbb"
// A deck of paint colours for the Colours panel, in families ("Whites and creams",
// "Greys and greiges", "Blues", ...). Names are plain descriptions, not brand names.
struct ColorFamily {
    QString name;
    std::vector<ColorChoice> colors;
};
const std::vector<ColorFamily> &paintFamilies();
// The name of a colour from any of the lists above (siding, roof, trim, wall paint,
// the paint deck), or empty if it is none of them.
QString knownColorName(unsigned rgb);
QString wallFinishName(WallFinish f);  // "Shiplap"
QString wallFinishKey(WallFinish f);
WallFinish wallFinishFromKey(const QString &key);
unsigned wallFinishColor(const WallSide &side);  // the boards' or tile's colour
// The paint on a wall side: its own, or the room's it faces.
unsigned wallSidePaint(const WallSide &side, unsigned roomPaint);
// Which side of the wall faces direction `normal`: 0 left, 1 right.
int wallSideFacing(const Wall &wall, Vec2 normal);
// "Shiplap to 4' 0\", Agreeable Gray above" or empty for plain room paint.
QString wallSideNote(const WallSide &side, units::System system);

// What a room called `name` usually has underfoot: tile in kitchens, baths
// and laundries, carpet in bedrooms. Empty if the name says nothing.
std::optional<FloorFinish> usualFloorFor(const QString &name);

QString roomTypeName(RoomType type);
const char *roomTypeKey(RoomType type);
RoomType roomTypeFromKey(const QString &key);
// What a room's name says it is ("Primary bath" is a bathroom); Other if nothing.
RoomType roomTypeFromName(const QString &name);
// The room's type, or the one its name says when it has none.
RoomType roomTypeOf(const Room &room);
// The usual floor for a type of room.
FloorFinish usualFloorForType(RoomType type);

// "Siding: board and batten, Navy · Roofing: ... · Trim: White", for drawing notes.
QString exteriorFinishSummary(const ExteriorFinish &finish);
// Callouts for elevations: "Fiber cement lap siding, Warm grey", "Architectural asphalt shingles, Weathered wood",
// "Trim and casings, White".
QString sidingCallout(const ExteriorFinish &finish);
QString roofingCallout(const ExteriorFinish &finish);
QString trimCallout(const ExteriorFinish &finish);

// How the finish reads in a drawing: courses (horizontal lines) or boards
// (vertical lines) at this spacing in mm, or 0 for none.
struct FinishPattern {
    double courses = 0;
    double boards = 0;
    bool staggered = false;  // brick and shingles: joints offset each course
};
FinishPattern sidingPattern(SidingKind kind);
FinishPattern roofingPattern(RoofingKind kind);

// Area of the outside faces of exterior walls, less doors and windows (mm²),
// with the outside corners and the edges of openings for trim.
struct ExteriorTakeoff {
    double wallArea = 0;       // net, for siding
    double openingPerimeter = 0;  // casing around doors and windows
    int outsideCorners = 0;
    double cornerHeight = 0;   // sum of the heights at those corners
    double eaveLength = 0;     // fascia and soffit
    double soffitArea = 0;
    double basePerimeter = 0;  // exterior walls of the lowest floor, for starter strips
};
ExteriorTakeoff exteriorTakeoff(const Project &project);

} // namespace hewn
