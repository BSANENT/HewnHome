#include "model.h"
#include "finishes.h"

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

QString phaseName(Phase ph)
{
    switch (ph) {
    case Phase::New: return QStringLiteral("New");
    case Phase::Existing: return QStringLiteral("Existing");
    case Phase::Demolish: return QStringLiteral("Demolish");
    }
    return {};
}

QString doorStyleName(DoorStyle s)
{
    switch (s) {
    case DoorStyle::Hinged: return QStringLiteral("Hinged");
    case DoorStyle::Double: return QStringLiteral("Double (French)");
    case DoorStyle::Sliding: return QStringLiteral("Sliding patio");
    case DoorStyle::Pocket: return QStringLiteral("Pocket");
    case DoorStyle::Bifold: return QStringLiteral("Bifold closet");
    case DoorStyle::Garage: return QStringLiteral("Overhead garage");
    case DoorStyle::Cased: return QStringLiteral("Cased opening");
    case DoorStyle::PassThrough: return QStringLiteral("Pass-through");
    case DoorStyle::Niche: return QStringLiteral("Niche");
    case DoorStyle::Barn: return QStringLiteral("Barn (sliding on the wall)");
    case DoorStyle::DoubleBarn: return QStringLiteral("Double barn");
    case DoorStyle::Dutch: return QStringLiteral("Dutch (split)");
    case DoorStyle::EntrySidelights: return QStringLiteral("Entry with sidelights");
    case DoorStyle::MultiSlide: return QStringLiteral("Multi-slide patio");
    case DoorStyle::FoldingPatio: return QStringLiteral("Folding glass wall");
    case DoorStyle::DoublePocket: return QStringLiteral("Double pocket");
    }
    return {};
}

const std::vector<DoorStyle> &doorStyleOrder()
{
    static const std::vector<DoorStyle> order{
        DoorStyle::Hinged,     DoorStyle::Double,       DoorStyle::EntrySidelights, DoorStyle::Dutch,
        DoorStyle::Sliding,    DoorStyle::MultiSlide,   DoorStyle::FoldingPatio,    DoorStyle::Pocket,
        DoorStyle::DoublePocket, DoorStyle::Barn,       DoorStyle::DoubleBarn,      DoorStyle::Bifold,
        DoorStyle::Garage,     DoorStyle::Cased,        DoorStyle::PassThrough,     DoorStyle::Niche};
    return order;
}

const std::vector<WindowStyle> &windowStyleOrder()
{
    static const std::vector<WindowStyle> order{WindowStyle::Fixed,  WindowStyle::Sliding,    WindowStyle::Casement,
                                                WindowStyle::DoubleHung, WindowStyle::SingleHung, WindowStyle::Awning,
                                                WindowStyle::Hopper, WindowStyle::ArchTop,    WindowStyle::Round};
    return order;
}

QString doorDesignName(DoorDesign d)
{
    switch (d) {
    case DoorDesign::Panel: return QStringLiteral("Three panel");
    case DoorDesign::Flush: return QStringLiteral("Flush (slab)");
    case DoorDesign::SixPanel: return QStringLiteral("Six panel colonial");
    case DoorDesign::Shaker: return QStringLiteral("Shaker (two panel)");
    case DoorDesign::Craftsman: return QStringLiteral("Craftsman (lites over panels)");
    case DoorDesign::HalfGlass: return QStringLiteral("Half glass");
    case DoorDesign::FullGlass: return QStringLiteral("Full glass (French)");
    case DoorDesign::Louvered: return QStringLiteral("Louvered");
    case DoorDesign::BarnZ: return QStringLiteral("Plank with Z brace");
    case DoorDesign::BarnX: return QStringLiteral("Plank with X brace");
    }
    return {};
}

QString garageDesignName(GarageDesign d)
{
    switch (d) {
    case GarageDesign::RaisedPanel: return QStringLiteral("Raised panel");
    case GarageDesign::Flush: return QStringLiteral("Flush (modern)");
    case GarageDesign::CarriageHouse: return QStringLiteral("Carriage house");
    case GarageDesign::WindowsTop: return QStringLiteral("Panel with windows on top");
    case GarageDesign::FullView: return QStringLiteral("Full view glass");
    }
    return {};
}

QString gridPatternName(GridPattern g)
{
    switch (g) {
    case GridPattern::Colonial: return QStringLiteral("Colonial (even lites)");
    case GridPattern::Prairie: return QStringLiteral("Prairie (border lites)");
    case GridPattern::TopOnly: return QStringLiteral("Top sash only");
    case GridPattern::Craftsman: return QStringLiteral("Craftsman (bars at the top)");
    case GridPattern::Diamond: return QStringLiteral("Diamond");
    }
    return {};
}

QString casingStyleName(CasingStyle c)
{
    switch (c) {
    case CasingStyle::Standard: return QStringLiteral("Standard 3 1/2\"");
    case CasingStyle::Narrow: return QStringLiteral("Brick mould 2\"");
    case CasingStyle::Wide: return QStringLiteral("Wide 5 1/2\"");
    case CasingStyle::Craftsman: return QStringLiteral("Craftsman (wide head and cap)");
    case CasingStyle::None: return QStringLiteral("None");
    }
    return {};
}

double casingWidth(CasingStyle c)
{
    switch (c) {
    case CasingStyle::Standard: return units::inches(3.5);
    case CasingStyle::Narrow: return units::inches(2);
    case CasingStyle::Wide: return units::inches(5.5);
    case CasingStyle::Craftsman: return units::inches(4.5);
    case CasingStyle::None: return 0;
    }
    return units::inches(3.5);
}

double casingHeadHeight(CasingStyle c)
{
    return c == CasingStyle::Craftsman ? units::inches(7.25) : casingWidth(c);
}

QString shutterStyleName(ShutterStyle s)
{
    switch (s) {
    case ShutterStyle::None: return QStringLiteral("None");
    case ShutterStyle::Louvered: return QStringLiteral("Louvered");
    case ShutterStyle::Panel: return QStringLiteral("Raised panel");
    case ShutterStyle::BoardAndBatten: return QStringLiteral("Board and batten");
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
    case WindowStyle::Awning: return QStringLiteral("Awning (hinged at top)");
    case WindowStyle::Hopper: return QStringLiteral("Hopper (hinged at bottom)");
    case WindowStyle::SingleHung: return QStringLiteral("Single hung");
    case WindowStyle::ArchTop: return QStringLiteral("Arch top");
    case WindowStyle::Round: return QStringLiteral("Round (bull's-eye)");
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
    case DoorStyle::Garage: return units::feet(16);
    case DoorStyle::Cased: return units::inches(48);
    case DoorStyle::PassThrough: return units::inches(36);
    case DoorStyle::Niche: return units::inches(14.5);
    case DoorStyle::Barn: return units::inches(36);
    case DoorStyle::DoubleBarn: return units::inches(60);
    case DoorStyle::Dutch: return units::inches(36);
    case DoorStyle::EntrySidelights: return units::inches(64);
    case DoorStyle::MultiSlide: return units::inches(144);
    case DoorStyle::FoldingPatio: return units::inches(144);
    case DoorStyle::DoublePocket: return units::inches(60);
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
    case WindowStyle::Awning: return units::inches(36);
    case WindowStyle::Hopper: return units::inches(32);
    case WindowStyle::SingleHung: return units::inches(32);
    case WindowStyle::ArchTop: return units::inches(36);
    case WindowStyle::Round: return units::inches(24);
    }
    return units::inches(36);
}

Polygon Wall::outline() const
{
    const Vec2 n = (end - start).normalized().perpendicular() * (thickness / 2.0);
    return {start + n, end + n, end - n, start - n};
}

Project::Project()
{
    createDefaultLayers();
    createDefaultLevel();
}

void Project::createDefaultLevel()
{
    m_levels = {Level{nextId(), QStringLiteral("First floor"), 0.0, defaults.wallHeight + defaults.floorStructure}};
    m_activeLevel = m_levels.front().id;
}

namespace {
QString ordinalFloorName(int n)
{
    static const char *words[] = {"First", "Second", "Third", "Fourth", "Fifth", "Sixth"};
    return n >= 1 && n <= 6 ? QStringLiteral("%1 floor").arg(QString::fromLatin1(words[n - 1]))
                            : QStringLiteral("Floor %1").arg(n);
}
} // namespace

void Project::renumberLevels()
{
    std::sort(m_levels.begin(), m_levels.end(), [](const Level &a, const Level &b) { return a.elevation < b.elevation; });
}

void Project::setActiveLevel(Id id)
{
    if (level(id))
        m_activeLevel = id;
}

const Level *Project::level(Id id) const
{
    auto it = findById(m_levels, id);
    return it == m_levels.end() ? nullptr : &*it;
}

const Level *Project::levelBelow(Id id) const
{
    for (size_t i = 1; i < m_levels.size(); ++i)
        if (m_levels[i].id == id)
            return &m_levels[i - 1];
    return nullptr;
}

bool Project::onActiveLevel(const Opening &o) const
{
    const Wall *w = wall(o.wallId);
    return w && w->level == m_activeLevel;
}

Id Project::addLevelAbove()
{
    const Level &top = m_levels.back();
    int aboveGround = 0;
    for (const Level &l : m_levels)
        aboveGround += l.elevation >= 0 ? 1 : 0;
    Level l{nextId(), ordinalFloorName(aboveGround + 1), top.elevation + top.height,
            defaults.wallHeight + defaults.floorStructure};
    m_levels.push_back(l);
    renumberLevels();
    return l.id;
}

Id Project::addLevel(Level l)
{
    l.id = nextId();
    m_levels.push_back(l);
    renumberLevels();
    return l.id;
}

bool Project::replaceLevel(const Level &l)
{
    auto it = findById(m_levels, l.id);
    if (it == m_levels.end())
        return false;
    *it = l;
    renumberLevels();
    return true;
}

Id Project::addLevelBelow()
{
    const Level &bottom = m_levels.front();
    const double height = units::feet(8) + defaults.floorStructure;  // basements usually have 8' walls
    const bool first = bottom.elevation >= 0;
    Level l{nextId(), first ? QStringLiteral("Basement") : QStringLiteral("Lower basement"), bottom.elevation - height,
            height};
    m_levels.push_back(l);
    renumberLevels();
    return l.id;
}

bool Project::removeLevel(Id id)
{
    if (m_levels.size() <= 1 || !level(id))
        return false;
    std::vector<Id> walls;
    for (const Wall &w : m_walls)
        if (w.level == id)
            walls.push_back(w.id);
    for (Id w : walls)
        removeWall(w);
    std::erase_if(m_rooms, [id](const Room &r) { return r.level == id; });
    std::erase_if(m_stairs, [id](const Stair &s) { return s.level == id; });
    std::erase_if(m_fixtures, [id](const Fixture &f) { return f.level == id; });
    std::erase_if(m_annotations, [id](const Annotation &a) { return a.level == id; });
    std::erase_if(m_decks, [id](const Deck &d) { return d.level == id; });
    std::erase_if(floorBeams, [id](const FloorBeam &b) { return b.level == id; });
    std::erase_if(m_levels, [id](const Level &l) { return l.id == id; });
    if (m_activeLevel == id)
        m_activeLevel = m_levels.front().id;
    return true;
}

bool Project::renameLevel(Id id, const QString &name)
{
    auto it = findById(m_levels, id);
    if (it == m_levels.end() || name.trimmed().isEmpty())
        return false;
    it->name = name.trimmed();
    return true;
}

Stair Project::makeStair(Vec2 start, Vec2 direction)
{
    Stair s;
    s.id = nextId();
    s.level = m_activeLevel;
    s.start = start;
    s.direction = direction.length() > 0 ? direction.normalized() : Vec2{1, 0};
    s.width = defaults.stairWidth;
    s.layer = stairLayer();
    return s;
}

void Project::addStair(const Stair &s) { reserveId(s.id); m_stairs.push_back(s); }

Polygon Fixture::outline() const
{
    const Vec2 f = facing.normalized();
    const Vec2 side{f.y, -f.x};  // to the right when facing the front
    const Vec2 back = position - f * (depth / 2), front = position + f * (depth / 2);
    return {back - side * (width / 2), back + side * (width / 2), front + side * (width / 2), front - side * (width / 2)};
}

Deck Project::makeDeck(const Polygon &boundary, OutdoorKind kind)
{
    Deck d;
    d.id = nextId();
    d.level = m_activeLevel;
    d.kind = kind;
    static const char *names[] = {"Deck", "Patio", "Paver patio", "Sidewalk", "Driveway", "Shed"};
    const QString base = QString::fromLatin1(names[int(kind)]);
    const auto same = std::count_if(m_decks.begin(), m_decks.end(), [&](const Deck &o) { return o.name.startsWith(base); });
    d.name = same == 0 ? base : QStringLiteral("%1 %2").arg(base).arg(same + 1);
    if (kind == OutdoorKind::Driveway)
        d.thickness = units::inches(5);
    if (kind == OutdoorKind::Outbuilding)
        d.thickness = units::feet(8);  // wall height
    if (d.flatwork()) {
        d.height = 0;
        d.railing = false;
        d.level = levels().empty() ? m_activeLevel : levels().front().id;
    }
    d.boundary = boundary;
    const Level *lvl = level(m_activeLevel);
    // Upper floors get a balcony at their own height; the ground floor a typical low deck.
    if (lvl && lvl->elevation > units::feet(4) && !d.flatwork())
        d.height = lvl->elevation;
    // A railing only where it is needed: 30" or more above the ground.
    d.railing = !d.flatwork() && d.height >= units::inches(30);
    d.layer = deckLayer();
    return d;
}

void Project::addDeck(const Deck &d) { reserveId(d.id); m_decks.push_back(d); }

bool Project::removeDeck(Id id)
{
    auto it = findById(m_decks, id);
    if (it == m_decks.end())
        return false;
    m_decks.erase(it);
    return true;
}

bool Project::replaceDeck(const Deck &d)
{
    auto it = findById(m_decks, d.id);
    if (it == m_decks.end())
        return false;
    *it = d;
    return true;
}

const Deck *Project::deck(Id id) const
{
    auto it = findById(m_decks, id);
    return it == m_decks.end() ? nullptr : &*it;
}

Annotation Project::makeNote(Vec2 at, const QString &text)
{
    Annotation a;
    a.id = nextId();
    a.level = m_activeLevel;
    a.kind = AnnotationKind::Note;
    a.start = a.end = at;
    a.text = text;
    a.layer = noteLayer();
    return a;
}

Annotation Project::makePoint(Vec2 at, const QString &name)
{
    Annotation a;
    a.id = nextId();
    a.level = m_activeLevel;
    a.kind = AnnotationKind::Point;
    a.start = a.end = at;
    a.text = name;
    a.layer = dimensionLayer();
    return a;
}

Annotation Project::makeDimension(Vec2 start, Vec2 end, double offset)
{
    Annotation a;
    a.id = nextId();
    a.level = m_activeLevel;
    a.kind = AnnotationKind::Dimension;
    a.start = start;
    a.end = end;
    a.offset = offset;
    a.layer = dimensionLayer();
    return a;
}

void Project::addAnnotation(const Annotation &a) { reserveId(a.id); m_annotations.push_back(a); }

bool Project::removeAnnotation(Id id)
{
    auto it = findById(m_annotations, id);
    if (it == m_annotations.end())
        return false;
    m_annotations.erase(it);
    return true;
}

bool Project::replaceAnnotation(const Annotation &a)
{
    auto it = findById(m_annotations, a.id);
    if (it == m_annotations.end())
        return false;
    *it = a;
    return true;
}

const Annotation *Project::annotation(Id id) const
{
    auto it = findById(m_annotations, id);
    return it == m_annotations.end() ? nullptr : &*it;
}

void Project::addFixture(const Fixture &f) { reserveId(f.id); m_fixtures.push_back(f); }

bool Project::removeFixture(Id id)
{
    auto it = findById(m_fixtures, id);
    if (it == m_fixtures.end())
        return false;
    m_fixtures.erase(it);
    return true;
}

bool Project::replaceFixture(const Fixture &f)
{
    auto it = findById(m_fixtures, f.id);
    if (it == m_fixtures.end())
        return false;
    *it = f;
    return true;
}

const Fixture *Project::fixture(Id id) const
{
    auto it = findById(m_fixtures, id);
    return it == m_fixtures.end() ? nullptr : &*it;
}

bool Project::removeStair(Id id)
{
    auto it = findById(m_stairs, id);
    if (it == m_stairs.end())
        return false;
    m_stairs.erase(it);
    return true;
}

bool Project::replaceStair(const Stair &s)
{
    auto it = findById(m_stairs, s.id);
    if (it == m_stairs.end())
        return false;
    *it = s;
    return true;
}

const Stair *Project::stair(Id id) const
{
    auto it = findById(m_stairs, id);
    return it == m_stairs.end() ? nullptr : &*it;
}

double Project::roomAreaOnLevel(Id levelId) const
{
    double sum = 0.0;
    for (const Room &r : m_rooms)
        if (r.level == levelId)
            sum += r.area();
    return sum;
}

void Project::createDefaultLayers()
{
    m_layers.clear();
    for (const char *name : {"Walls", "Doors and windows", "Rooms", "Dimensions", "Stairs", "Roof", "Cabinets and fixtures", "Notes", "Electrical", "Decks and porches", "Furniture", "Plumbing", "Section marks", "Roof notes", "Room dividers"})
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
    w.level = m_activeLevel;
    return w;
}

Wall Project::makeDivider(Vec2 start, Vec2 end)
{
    Wall w = makeWall(start, end, WallKind::Interior);
    w.divider = true;
    w.thickness = 0;
    w.layer = dividerLayer();
    return w;
}

Room Project::makeRoom(const Polygon &boundary, const QString &name)
{
    Room r;
    r.id = nextId();
    r.boundary = boundary;
    r.name = name.isEmpty() ? QStringLiteral("Room %1").arg(m_rooms.size() + 1) : name;
    if (!name.isEmpty())
        if (const RoomType type = roomTypeFromName(name); type != RoomType::Other && type != RoomType::Unset)
            r.floor = usualFloorForType(type);  // garages get concrete, baths tile
    r.layer = roomLayer();
    r.level = m_activeLevel;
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

void Project::addWall(const Wall &w)
{
    reserveId(w.id);
    m_walls.push_back(w);
    if (!w.divider)
        m_builtWalls.push_back(w);
}

void Project::rebuildBuiltWalls()
{
    m_builtWalls.clear();
    for (const Wall &w : m_walls)
        if (!w.divider)
            m_builtWalls.push_back(w);
}
void Project::addOpening(const Opening &o) { reserveId(o.id); m_openings.push_back(o); }
void Project::addRoom(const Room &r) { reserveId(r.id); m_rooms.push_back(r); }
void Project::addLayer(const Layer &l) { reserveId(l.id); m_layers.push_back(l); }

bool Project::removeWall(Id id)
{
    auto it = findById(m_walls, id);
    if (it == m_walls.end())
        return false;
    m_walls.erase(it);
    if (auto b = findById(m_builtWalls, id); b != m_builtWalls.end())
        m_builtWalls.erase(b);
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
    const bool wasDivider = it->divider;
    *it = w;
    if (wasDivider != w.divider) {
        rebuildBuiltWalls();
    } else if (!w.divider) {
        // Changed in place, so pointers into walls() stay good, as they do for allWalls().
        if (auto b = findById(m_builtWalls, w.id); b != m_builtWalls.end())
            *b = w;
    }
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

bool Project::setLayerLocked(Id id, bool locked)
{
    auto it = findById(m_layers, id);
    if (it == m_layers.end())
        return false;
    it->locked = locked;
    return true;
}

bool Project::isLayerLocked(Id id) const
{
    const Layer *l = layer(id);
    return l && l->locked;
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

bool Project::hasDemolition() const
{
    for (const Wall &w : m_walls)
        if (w.phase == Phase::Demolish)
            return true;
    for (const Opening &o : m_openings)
        if (o.phase == Phase::Demolish)
            return true;
    for (const Fixture &f : m_fixtures)
        if (f.phase == Phase::Demolish)
            return true;
    return false;
}

bool Project::isRemodel() const
{
    if (hasDemolition())
        return true;
    for (const Wall &w : m_walls)
        if (w.phase != Phase::New)
            return true;
    for (const Opening &o : m_openings)
        if (o.phase != Phase::New)
            return true;
    for (const Fixture &f : m_fixtures)
        if (f.phase != Phase::New)
            return true;
    for (const Room &r : m_rooms)
        if (r.phase != Phase::New)
            return true;
    return false;
}

double walledPerimeter(const Project &p, const Room &r)
{
    const double tol = units::inches(4);  // a divider ends on a wall's centre line or face
    double total = 0;
    const size_t n = r.boundary.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = r.boundary[i], b = r.boundary[(i + 1) % n];
        const double len = distance(a, b);
        total += len;
        if (len < 1.0)
            continue;
        const Vec2 u = (b - a) * (1.0 / len), nrm = u.perpendicular();
        // The parts of this side covered by dividers, merged so overlaps count once.
        std::vector<std::pair<double, double>> covered;
        for (const Wall &w : p.allWalls()) {
            if (!w.divider || w.level != r.level || std::abs(dot(w.start - a, nrm)) > tol || std::abs(dot(w.end - a, nrm)) > tol)
                continue;
            double s0 = dot(w.start - a, u), s1 = dot(w.end - a, u);
            if (s0 > s1)
                std::swap(s0, s1);
            s0 = std::max(s0, 0.0), s1 = std::min(s1, len);
            if (s1 > s0)
                covered.push_back({s0, s1});
        }
        std::sort(covered.begin(), covered.end());
        double reach = 0;
        for (const auto &[s0, s1] : covered) {
            if (s1 > reach)
                total -= s1 - std::max(s0, reach);
            reach = std::max(reach, s1);
        }
    }
    return total;
}

Project asBuilt(const Project &p)
{
    Project out = p;
    if (!p.hasDemolition())
        return out;
    for (const Wall &w : p.walls())
        if (w.phase == Phase::Demolish)
            out.removeWall(w.id);
    for (const Opening &o : p.openings())
        if (o.phase == Phase::Demolish)
            out.removeOpening(o.id);
    for (const Fixture &f : p.fixtures())
        if (f.phase == Phase::Demolish)
            out.removeFixture(f.id);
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
    m_builtWalls.clear();
    m_openings.clear();
    m_rooms.clear();
    m_stairs.clear();
    m_fixtures.clear();
    m_annotations.clear();
    m_decks.clear();
    m_nextId = 1;
    defaults = Defaults{};
    roof = RoofSettings{};
    exterior = ExteriorFinish{};
    costs = CostSettings{};
    contract = ContractData{};
    foundation = FoundationSettings{};
    site = SiteSettings{};
    traces.clear();
    createDefaultLayers();
    createDefaultLevel();
}

void Project::setContents(std::vector<Layer> layers, std::vector<Wall> walls, std::vector<Opening> openings,
                          std::vector<Room> rooms, Id nextId, std::vector<Level> levels, Id activeLevel,
                          std::vector<Stair> stairs, std::vector<Fixture> fixtures)
{
    m_fixtures = std::move(fixtures);
    m_stairs = std::move(stairs);
    m_layers = std::move(layers);
    m_walls = std::move(walls);
    m_openings = std::move(openings);
    std::erase_if(m_openings, [this](const Opening &o) {
        const Wall *w = wall(o.wallId);
        return w && w->divider;
    });
    m_rooms = std::move(rooms);
    m_nextId = nextId;
    if (m_layers.size() < 4)
        createDefaultLayers();
    if (m_layers.size() == 4)
        m_layers.push_back(Layer{this->nextId(), QStringLiteral("Stairs")});  // files from before stairs
    if (m_layers.size() == 5)
        m_layers.push_back(Layer{this->nextId(), QStringLiteral("Roof")});  // files from before roofs
    if (m_layers.size() == 6)
        m_layers.push_back(Layer{this->nextId(), QStringLiteral("Cabinets and fixtures")});
    if (m_layers.size() == 7)
        m_layers.push_back(Layer{this->nextId(), QStringLiteral("Notes")});
    if (m_layers.size() == 8)
        m_layers.push_back(Layer{this->nextId(), QStringLiteral("Electrical")});
    if (m_layers.size() == 9)
        m_layers.push_back(Layer{this->nextId(), QStringLiteral("Decks and porches")});
    if (m_layers.size() == 10)
        m_layers.push_back(Layer{this->nextId(), QStringLiteral("Furniture")});
    if (m_layers.size() == 11) {
        // Files from before trade layers: plumbing fixtures move to their own layer.
        m_layers.push_back(Layer{this->nextId(), QStringLiteral("Plumbing")});
        for (Fixture &f : m_fixtures)
            if (isPlumbingFixture(f.kind) && f.layer == fixtureLayer())
                f.layer = plumbingLayer();
    }
    if (m_layers.size() == 12)
        m_layers.push_back(Layer{this->nextId(), QStringLiteral("Section marks")});
    if (m_layers.size() == 13)
        m_layers.push_back(Layer{this->nextId(), QStringLiteral("Roof notes")});
    if (m_layers.size() == 14)
        m_layers.push_back(Layer{this->nextId(), QStringLiteral("Room dividers")});
    for (Wall &w : m_walls)
        if (w.divider)
            w.layer = dividerLayer();
    m_levels = std::move(levels);
    if (m_levels.empty()) {
        // Files from before storeys existed: everything is on the first floor.
        createDefaultLevel();
        for (Wall &w : m_walls)
            w.level = m_activeLevel;
        for (Room &r : m_rooms)
            r.level = m_activeLevel;
    } else {
        renumberLevels();
        m_activeLevel = level(activeLevel) ? activeLevel : m_levels.front().id;
    }
    rebuildBuiltWalls();
}

void setDoorStyle(Opening &o, DoorStyle style, const Defaults &d)
{
    if (std::abs(o.width - typicalWidth(o.doorStyle)) < 1.0)
        o.width = typicalWidth(style);
    const bool wasRaised = o.doorStyle == DoorStyle::PassThrough || o.doorStyle == DoorStyle::Niche;
    o.doorStyle = style;
    switch (style) {
    case DoorStyle::PassThrough:
        o.sill = units::inches(36);
        o.height = units::inches(44);
        break;
    case DoorStyle::Niche:
        o.sill = units::inches(48);
        o.height = units::inches(24);
        break;
    default:
        o.sill = 0;
        if (wasRaised)
            o.height = d.doorHeight;
        if (style == DoorStyle::Garage)
            o.height = std::max(o.height, units::feet(7));
        break;
    }
    // Barn doors look like barn doors: planks with a brace, unless a look was picked.
    if (isBarnDoor(style) && o.doorDesign == DoorDesign::Panel)
        o.doorDesign = DoorDesign::BarnZ;
    else if (!isBarnDoor(style) && (o.doorDesign == DoorDesign::BarnZ || o.doorDesign == DoorDesign::BarnX))
        o.doorDesign = DoorDesign::Panel;
}

double sidelightWidth(const Opening &o)
{
    if (o.kind != OpeningKind::Door || o.doorStyle != DoorStyle::EntrySidelights)
        return 0;
    return std::clamp((o.width - units::inches(36)) / 2, units::inches(8), units::inches(18));
}

bool doorHasGlass(const Opening &o)
{
    if (o.kind != OpeningKind::Door)
        return false;
    if (isPatioDoor(o.doorStyle))
        return true;
    if (o.doorStyle == DoorStyle::Garage)
        return o.garageDesign == GarageDesign::FullView || o.garageDesign == GarageDesign::WindowsTop ||
               o.garageDesign == GarageDesign::CarriageHouse;
    if (isDoorless(o.doorStyle))
        return false;
    return o.doorDesign == DoorDesign::HalfGlass || o.doorDesign == DoorDesign::FullGlass || o.doorDesign == DoorDesign::Craftsman ||
           o.doorStyle == DoorStyle::EntrySidelights;
}

double nicheDepth(const Wall &w)
{
    return std::clamp(w.thickness - units::inches(1.5), units::inches(1), units::inches(3.5));
}

} // namespace hewn
