#pragma once
// The HewnHome document model. Plain data, no UI. Every object has a stable id
// so commands (undo/redo), files and views can refer to it.
#include "geometry.h"
#include "units.h"

#include <QString>
#include <cstdint>
#include <optional>
#include <vector>

namespace hewn {

using Id = std::uint64_t;

struct Layer {
    Id id = 0;
    QString name;
    bool visible = true;
    bool locked = false;
};

// Smart defaults a first-time user never has to touch.
struct Defaults {
    double exteriorWallThickness = units::inches(6.5);  // 2x6 framing + sheathing + drywall
    double interiorWallThickness = units::inches(4.5);  // 2x4 framing + drywall both sides
    double wallHeight = units::feet(9);                 // wall height to top plate
    double doorWidth = units::inches(32);
    double doorHeight = units::inches(80);
    double windowWidth = units::inches(36);
    double windowHeight = units::inches(48);
    double windowSill = units::inches(36);
    double gridSpacing = units::inches(6);
};

enum class WallKind { Exterior, Interior };

struct Wall {
    Id id = 0;
    Vec2 start;
    Vec2 end;
    double thickness = 0.0;
    double height = 0.0;
    WallKind kind = WallKind::Exterior;
    Id layer = 0;

    double length() const { return distance(start, end); }
    // The four corners of the wall's footprint (centre-line +/- half thickness).
    Polygon outline() const;
};

enum class OpeningKind { Door, Window };
enum class DoorStyle { Hinged, Double, Sliding, Pocket, Bifold };
enum class WindowStyle { Fixed, Sliding, Casement, DoubleHung };

QString doorStyleName(DoorStyle s);
QString windowStyleName(WindowStyle s);
// The usual width for a style, used when switching styles.
double typicalWidth(DoorStyle s);
double typicalWidth(WindowStyle s);

// A door or window lives inside a wall, at `offset` mm from the wall's start
// point to the opening's centre.
struct Opening {
    Id id = 0;
    Id wallId = 0;
    OpeningKind kind = OpeningKind::Door;
    double offset = 0.0;
    double width = 0.0;
    double height = 0.0;
    double sill = 0.0;  // 0 for doors
    Id layer = 0;

    DoorStyle doorStyle = DoorStyle::Hinged;
    WindowStyle windowStyle = WindowStyle::Sliding;
    bool swingFlipped = false;  // hinged doors: swing to the other side of the wall
    bool hingeAtEnd = false;    // hinged doors: hinge on the other jamb
};

struct Room {
    Id id = 0;
    QString name;
    Polygon boundary;
    Id layer = 0;

    double area() const { return hewn::area(boundary); }
};

class Project {
public:
    Project();

    Defaults defaults;
    units::System unitSystem = units::System::Imperial;

    const std::vector<Layer> &layers() const { return m_layers; }
    const std::vector<Wall> &walls() const { return m_walls; }
    const std::vector<Opening> &openings() const { return m_openings; }
    const std::vector<Room> &rooms() const { return m_rooms; }

    Id nextId() { return m_nextId++; }

    // Built-in layers created with every new project.
    Id wallLayer() const { return m_layers.at(0).id; }
    Id openingLayer() const { return m_layers.at(1).id; }
    Id roomLayer() const { return m_layers.at(2).id; }
    Id dimensionLayer() const { return m_layers.at(3).id; }

    // Factories that apply the defaults. They do not add the object.
    Wall makeWall(Vec2 start, Vec2 end, WallKind kind = WallKind::Exterior);
    Room makeRoom(const Polygon &boundary, const QString &name = {});
    Opening makeOpening(Id wallId, OpeningKind kind, double offset);

    // Low-level edits used by undo commands. Ids must be unique.
    void addWall(const Wall &w);
    void addOpening(const Opening &o);
    void addRoom(const Room &r);
    void addLayer(const Layer &l);
    bool removeWall(Id id);        // also removes openings hosted by the wall
    bool removeOpening(Id id);
    bool removeRoom(Id id);
    bool replaceWall(const Wall &w);
    bool replaceRoom(const Room &r);
    bool replaceOpening(const Opening &o);
    const Opening *opening(Id id) const;
    bool setLayerVisible(Id id, bool visible);

    const Wall *wall(Id id) const;
    const Room *room(Id id) const;
    const Layer *layer(Id id) const;
    bool isLayerVisible(Id id) const;

    // Openings hosted by a wall, used when a wall is deleted and restored.
    std::vector<Opening> openingsOnWall(Id wallId) const;

    double totalRoomArea() const;

    void clear();

    // Restores state when loading a file.
    void setContents(std::vector<Layer> layers, std::vector<Wall> walls, std::vector<Opening> openings,
                     std::vector<Room> rooms, Id nextId);

private:
    void createDefaultLayers();

    std::vector<Layer> m_layers;
    std::vector<Wall> m_walls;
    std::vector<Opening> m_openings;
    std::vector<Room> m_rooms;
    Id m_nextId = 1;
};

} // namespace hewn
