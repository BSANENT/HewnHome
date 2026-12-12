#include "model.h"

#include <algorithm>

namespace hewn {

namespace {
template <typename T>
auto findById(std::vector<T> &v, Id id)
{
    return std::find_if(v.begin(), v.end(), [id](const T &x) { return x.id == id; });
}
template <typename T>
auto findById(const std::vector<T> &v, Id id)
{
    return std::find_if(v.begin(), v.end(), [id](const T &x) { return x.id == id; });
}
} // namespace

QString doorStyleName(DoorStyle s)
{
    switch (s) {
    case DoorStyle::Hinged: return QStringLiteral("Hinged");
    case DoorStyle::Double: return QStringLiteral("Double (French)");
    case DoorStyle::Sliding: return QStringLiteral("Sliding patio");
    case DoorStyle::Pocket: return QStringLiteral("Pocket");
    case DoorStyle::Bifold: return QStringLiteral("Bifold closet");
    }
    return {};
}

QString windowStyleName(WindowStyle s)
{
    switch (s) {
    case WindowStyle::Fixed: return QStringLiteral("Fixed (picture)");
    case WindowStyle::Sliding: return QStringLiteral("Sliding");
    case WindowStyle::Casement: return QStringLiteral("Casement (crank-out)");
    case WindowStyle::DoubleHung: return QStringLiteral("Double hung");
    }
    return {};
}

double typicalWidth(DoorStyle s)
{
    switch (s) {
    case DoorStyle::Hinged: return units::inches(32);
    case DoorStyle::Double: return units::inches(60);
    case DoorStyle::Sliding: return units::inches(72);
    case DoorStyle::Pocket: return units::inches(30);
    case DoorStyle::Bifold: return units::inches(48);
    }
    return units::inches(32);
}

double typicalWidth(WindowStyle s)
{
    switch (s) {
    case WindowStyle::Fixed: return units::inches(48);
    case WindowStyle::Sliding: return units::inches(36);
    case WindowStyle::Casement: return units::inches(24);
    case WindowStyle::DoubleHung: return units::inches(32);
    }
    return units::inches(36);
}

Polygon Wall::outline() const
{
    const Vec2 n = (end - start).normalized().perpendicular() * (thickness / 2.0);
    return {start + n, end + n, end - n, start - n};
}

Project::Project() { createDefaultLayers(); }

void Project::createDefaultLayers()
{
    m_layers.clear();
    for (const char *name : {"Walls", "Doors and windows", "Rooms", "Dimensions"})
        m_layers.push_back(Layer{nextId(), QString::fromLatin1(name)});
}

Wall Project::makeWall(Vec2 start, Vec2 end, WallKind kind)
{
    Wall w;
    w.id = nextId();
    w.start = start;
    w.end = end;
    w.kind = kind;
    w.thickness = kind == WallKind::Exterior ? defaults.exteriorWallThickness : defaults.interiorWallThickness;
    w.height = defaults.wallHeight;
    w.layer = wallLayer();
    return w;
}

Room Project::makeRoom(const Polygon &boundary, const QString &name)
{
    Room r;
    r.id = nextId();
    r.boundary = boundary;
    r.name = name.isEmpty() ? QStringLiteral("Room %1").arg(m_rooms.size() + 1) : name;
    r.layer = roomLayer();
    return r;
}

Opening Project::makeOpening(Id wallId, OpeningKind kind, double offset)
{
    Opening o;
    o.id = nextId();
    o.wallId = wallId;
    o.kind = kind;
    o.offset = offset;
    if (kind == OpeningKind::Door) {
        o.width = defaults.doorWidth;
        o.height = defaults.doorHeight;
    } else {
        o.width = defaults.windowWidth;
        o.height = defaults.windowHeight;
        o.sill = defaults.windowSill;
    }
    o.layer = openingLayer();
    return o;
}

void Project::addWall(const Wall &w) { m_walls.push_back(w); }
void Project::addOpening(const Opening &o) { m_openings.push_back(o); }
void Project::addRoom(const Room &r) { m_rooms.push_back(r); }
void Project::addLayer(const Layer &l) { m_layers.push_back(l); }

bool Project::removeWall(Id id)
{
    auto it = findById(m_walls, id);
    if (it == m_walls.end())
        return false;
    m_walls.erase(it);
    std::erase_if(m_openings, [id](const Opening &o) { return o.wallId == id; });
    return true;
}

bool Project::removeOpening(Id id)
{
    auto it = findById(m_openings, id);
    if (it == m_openings.end())
        return false;
    m_openings.erase(it);
    return true;
}

bool Project::removeRoom(Id id)
{
    auto it = findById(m_rooms, id);
    if (it == m_rooms.end())
        return false;
    m_rooms.erase(it);
    return true;
}

bool Project::replaceWall(const Wall &w)
{
    auto it = findById(m_walls, w.id);
    if (it == m_walls.end())
        return false;
    *it = w;
    return true;
}

bool Project::replaceRoom(const Room &r)
{
    auto it = findById(m_rooms, r.id);
    if (it == m_rooms.end())
        return false;
    *it = r;
    return true;
}

bool Project::replaceOpening(const Opening &o)
{
    auto it = findById(m_openings, o.id);
    if (it == m_openings.end())
        return false;
    *it = o;
    return true;
}

const Opening *Project::opening(Id id) const
{
    auto it = findById(m_openings, id);
    return it == m_openings.end() ? nullptr : &*it;
}

bool Project::setLayerVisible(Id id, bool visible)
{
    auto it = findById(m_layers, id);
    if (it == m_layers.end())
        return false;
    it->visible = visible;
    return true;
}

const Wall *Project::wall(Id id) const
{
    auto it = findById(m_walls, id);
    return it == m_walls.end() ? nullptr : &*it;
}

const Room *Project::room(Id id) const
{
    auto it = findById(m_rooms, id);
    return it == m_rooms.end() ? nullptr : &*it;
}

const Layer *Project::layer(Id id) const
{
    auto it = findById(m_layers, id);
    return it == m_layers.end() ? nullptr : &*it;
}

bool Project::isLayerVisible(Id id) const
{
    const Layer *l = layer(id);
    return !l || l->visible;
}

std::vector<Opening> Project::openingsOnWall(Id wallId) const
{
    std::vector<Opening> out;
    std::copy_if(m_openings.begin(), m_openings.end(), std::back_inserter(out),
                 [wallId](const Opening &o) { return o.wallId == wallId; });
    return out;
}

double Project::totalRoomArea() const
{
    double sum = 0.0;
    for (const auto &r : m_rooms)
        sum += r.area();
    return sum;
}

void Project::clear()
{
    m_walls.clear();
    m_openings.clear();
    m_rooms.clear();
    m_nextId = 1;
    defaults = Defaults{};
    createDefaultLayers();
}

void Project::setContents(std::vector<Layer> layers, std::vector<Wall> walls, std::vector<Opening> openings,
                          std::vector<Room> rooms, Id nextId)
{
    m_layers = std::move(layers);
    m_walls = std::move(walls);
    m_openings = std::move(openings);
    m_rooms = std::move(rooms);
    m_nextId = nextId;
    if (m_layers.size() < 4)
        createDefaultLayers();
}

} // namespace hewn
