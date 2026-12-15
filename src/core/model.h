#pragma once
// The HewnHome document model. Plain data, no UI. Every object has a stable id
// so commands (undo/redo), files and views can refer to it.
#include "contractdata.h"
#include "geometry.h"
#include "units.h"

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <map>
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

// A storey of the house. Walls, rooms, doors and windows each belong to one.
struct Level {
    Id id = 0;
    QString name;
    double elevation = 0.0;  // finished floor height above the first floor
    double height = 0.0;     // floor to floor: wall height plus the floor structure above
    bool attic = false;      // a bonus room in the roof trusses (see bonusroom.h)
    bool placedExteriorDims = false;  // its outside dimensions are placed lines (Annotation::autoExterior), not drawn automatically
    bool split = false;      // a split level: one wing of the house, a half flight up or down (see terrain.h)
};

// Smart defaults a first-time user never has to touch.
// How cabinet doors and drawer fronts look.
enum class CabinetStyle { Shaker, Slab, RaisedPanel, Glass };
constexpr CabinetStyle kLastCabinetStyle = CabinetStyle::Glass;
// Finished end panels on a cabinet's sides. Auto: on any side not against a wall or another cabinet.
enum class EndPanels { Auto, None, Left, Right, Both };
constexpr EndPanels kLastEndPanels = EndPanels::Both;
enum class CounterKind { Quartz, Granite, Laminate, ButcherBlock, SolidSurface };
constexpr CounterKind kLastCounterKind = CounterKind::SolidSurface;
enum class Backsplash { None, Short, FullHeight };  // Short: a 4" splash; FullHeight: tile up to the wall cabinets
constexpr Backsplash kLastBacksplash = Backsplash::FullHeight;
enum class CounterEdge { Eased, Bevel, HalfBullnose, FullBullnose, Ogee, Mitered };
constexpr CounterEdge kLastCounterEdge = CounterEdge::Mitered;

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
    double floorStructure = units::inches(12);  // joists and subfloor between storeys
    double stairWidth = units::inches(36);      // IRC minimum clear width
    double maxRiser = units::inches(7.75);      // IRC R311.7.5.1
    double treadDepth = units::inches(10.5);    // comfortable; the IRC minimum is 10"
    CabinetStyle cabinetDoors = CabinetStyle::Shaker;  // for new cabinets
};

enum class WallKind { Exterior, Interior };
enum class RoofRole { Auto, Gable, Hip, HighShed, LowShed };
constexpr RoofRole kLastRoofRole = RoofRole::LowShed;

// Remodel work: what is already there and stays, what comes out, and what is
// built new. Everything is new unless the drawing says otherwise.
enum class Phase { New, Existing, Demolish };
QString phaseName(Phase ph);

// What covers one side of an interior wall face: paint, or boards or tile over
// the whole height or as a wainscot with paint above.
enum class WallFinish { Paint, Shiplap, Beadboard, BoardAndBatten, Tile };
struct WallSide {
    unsigned color = 0;              // paint, 0xRRGGBB; 0: the room's paint
    WallFinish finish = WallFinish::Paint;
    double finishHeight = 0;         // boards or tile up to here, paint above; 0: full height
    unsigned finishColor = 0;        // the boards' or tile's colour; 0: the usual (white)
    bool isDefault() const { return color == 0 && finish == WallFinish::Paint; }
};

// Which line of a wall stays put when its thickness changes: its centre line,
// or the face to the left or right going from start to end.
enum class WallFace { Centre, Left, Right };

struct Wall {
    Id id = 0;
    Vec2 start;
    Vec2 end;
    double thickness = 0.0;
    double height = 0.0;
    WallKind kind = WallKind::Exterior;
    Id layer = 0;
    Id level = 0;
    Phase phase = Phase::New;
    // Inside finishes: [0] the face to the left going from start to end, [1] the right.
    WallSide sides[2];
    // Exterior walls: what the roof does here. Gable: the ridge runs into it and the
    // wall goes up to the roof. Hip: the roof slopes up from it. High or low shed:
    // the roof is one slope, high over this wall or with its eave here.
    RoofRole roofRole = RoofRole::Auto;
    // Exterior walls: the pitch (rise per 12) of the roof plane rising from this
    // wall, for a roof with mixed pitches; 0: the roof's pitch.
    double roofPitch = 0;
    bool kneeWall = false;  // a bonus room's knee wall, rebuilt with the room
    bool hideDimension = false;  // its automatic length dimension was deleted from the plan
    // A room divider ("invisible wall"): a line that splits an open space, like a
    // kitchen open to the living room, into two rooms for names, areas and finishes.
    // It is drawn dashed on the plan and is not built: no framing, materials, 3D,
    // elevations, sections, roof or dimensions. Project::walls() leaves dividers
    // out; Project::allWalls() has them.
    bool divider = false;
    WallFace hold = WallFace::Centre;  // stays put when the thickness or type changes
    // Curved walls (curvedwalls.h) are built of short straight walls, "facets",
    // whose ends lie on one arc, so the roof, framing, 3D and materials see
    // ordinary walls. Each facet carries its curve's id and the arc's centre and
    // radius (centre line); the plan draws and dimensions the curve as one, and
    // edits rebuild all of its facets together. 0: a straight wall.
    Id curve = 0;
    Vec2 curveCentre;
    double curveRadius = 0;
    int curveSegments = 0;  // a bay: this many equal flat sections; 0: smooth

    double length() const { return distance(start, end); }
    // The four corners of the wall's footprint (centre-line +/- half thickness).
    Polygon outline() const;
};

enum class OpeningKind { Door, Window };
// The last three are openings with no door in them: a cased opening (trimmed, full
// height), a pass-through (counter height up to head height) and a niche (a
// recess into one face of the wall, not through it). New styles go at the end:
// files store the number.
enum class DoorStyle { Hinged, Double, Sliding, Pocket, Bifold, Garage, Cased, PassThrough, Niche,
                       Barn, DoubleBarn, Dutch, EntrySidelights, MultiSlide, FoldingPatio, DoublePocket };
constexpr DoorStyle kLastDoorStyle = DoorStyle::DoublePocket;
inline bool isDoorless(DoorStyle s) { return s == DoorStyle::Cased || s == DoorStyle::PassThrough || s == DoorStyle::Niche; }
// Doors with a leaf that swings on hinges: they get a swing arc, handing and a knob.
inline bool isSwingDoor(DoorStyle s)
{
    return s == DoorStyle::Hinged || s == DoorStyle::Double || s == DoorStyle::Dutch || s == DoorStyle::EntrySidelights;
}
// Doors that slide on a track on the face of the wall (barn doors).
inline bool isBarnDoor(DoorStyle s) { return s == DoorStyle::Barn || s == DoorStyle::DoubleBarn; }
// Doors that are mostly glass in their own frames: patio sliders and folding glass walls.
inline bool isPatioDoor(DoorStyle s) { return s == DoorStyle::Sliding || s == DoorStyle::MultiSlide || s == DoorStyle::FoldingPatio; }
// The order styles are offered in pickers: alike styles together, doorless openings last.
const std::vector<DoorStyle> &doorStyleOrder();

// New styles go at the end: files store the number.
enum class WindowStyle { Fixed, Sliding, Casement, DoubleHung, Awning, Hopper, SingleHung, ArchTop, Round };
constexpr WindowStyle kLastWindowStyle = WindowStyle::Round;
const std::vector<WindowStyle> &windowStyleOrder();

// How a door leaf looks (hinged, pocket, barn, bifold and Dutch doors).
enum class DoorDesign { Panel, Flush, SixPanel, Shaker, Craftsman, HalfGlass, FullGlass, Louvered, BarnZ, BarnX };
constexpr DoorDesign kLastDoorDesign = DoorDesign::BarnX;
QString doorDesignName(DoorDesign d);
// How an overhead garage door looks.
enum class GarageDesign { RaisedPanel, Flush, CarriageHouse, WindowsTop, FullView };
constexpr GarageDesign kLastGarageDesign = GarageDesign::FullView;
QString garageDesignName(GarageDesign d);
// The pattern of grilles when a window or glass door has grids.
enum class GridPattern { Colonial, Prairie, TopOnly, Craftsman, Diamond };
constexpr GridPattern kLastGridPattern = GridPattern::Diamond;
QString gridPatternName(GridPattern g);
// Outside trim around a door or window.
enum class CasingStyle { Standard, Narrow, Wide, Craftsman, None };
constexpr CasingStyle kLastCasingStyle = CasingStyle::None;
QString casingStyleName(CasingStyle c);
// Width of the side casings, and of the head casing (which can be taller).
double casingWidth(CasingStyle c);
double casingHeadHeight(CasingStyle c);
// Shutters beside a window, on the outside.
enum class ShutterStyle { None, Louvered, Panel, BoardAndBatten };
constexpr ShutterStyle kLastShutterStyle = ShutterStyle::BoardAndBatten;
QString shutterStyleName(ShutterStyle s);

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
    Phase phase = Phase::New;

    DoorStyle doorStyle = DoorStyle::Hinged;
    WindowStyle windowStyle = WindowStyle::Sliding;
    bool swingFlipped = false;  // hinged doors: swing to the other side of the wall
    bool hingeAtEnd = false;    // hinged doors: hinge on the other jamb
    QString header;             // header over the opening (see headerOptions); empty: sized from the span table
    bool grids = false;         // windows and glass doors: grilles (muntins) dividing the glass
    GridPattern gridPattern = GridPattern::Colonial;
    DoorDesign doorDesign = DoorDesign::Panel;
    GarageDesign garageDesign = GarageDesign::RaisedPanel;
    CasingStyle casing = CasingStyle::Standard;
    ShutterStyle shutters = ShutterStyle::None;  // windows only
    QString supplier;           // who it's ordered from; empty: the project's window or door supplier
    QString model;              // the supplier's product or series name
};

// Where an opening starts above the floor: doors at the floor, windows,
// pass-throughs and niches at their sill.
inline double openingBottom(const Opening &o)
{
    return o.kind == OpeningKind::Door && o.doorStyle != DoorStyle::PassThrough && o.doorStyle != DoorStyle::Niche ? 0.0 : o.sill;
}
// Switches a door's style. The width follows if it was the old style's usual one;
// pass-throughs (36" up to 80") and niches (14 1/2" x 24" at 48") take their
// usual sill and height, and doors coming back from them start at the floor again.
void setDoorStyle(Opening &o, DoorStyle style, const Defaults &defaults);
// A niche's depth into the wall from its open face: a stud bay, less 1/2" for the back.
double nicheDepth(const Wall &w);
// An entry door with sidelights: the width of each glass sidelight (the door
// leaf is the rest, in the middle). 0 for other styles.
double sidelightWidth(const Opening &o);
// The swinging or sliding leaf's span along the wall, from the opening's centre:
// the whole width for most doors, less the sidelights for an entry.
inline double doorLeafWidth(const Opening &o) { return o.width - 2 * sidelightWidth(o); }
// Whether a door has glass you can see through: patio doors, and leaves with a glass design.
bool doorHasGlass(const Opening &o);

enum class FloorFinish { VinylPlank, Hardwood, Laminate, Carpet, Tile, Concrete };

// What a room is used for. Unset rooms go by their name ("Garage", "Bath 2").
enum class RoomType { Unset, Living, Kitchen, Dining, Bedroom, Bathroom, Laundry, Closet, Hallway, Entry, Office, Utility, Garage, Porch, Other };
constexpr RoomType kLastRoomType = RoomType::Other;

// The floor under a room on the first floor: Auto puts garages and porches on
// a concrete slab stepped down from the house, everything else on the house floor.
enum class RoomFloor { Auto, House, Slab };

// A room's ceiling: flat at the wall top (or a set height), vaulted up from two sides to a
// ridge along the room's length, a tray: a raised flat centre with a step around it, or
// coffered: a grid of beams dropped below a flat ceiling. New kinds go at the end.
enum class CeilingKind { Flat, Vaulted, Tray, Coffered };
// Exposed beams under a ceiling: none, across the room's length (across a vault's
// ridge, like rafters, with a ridge beam), or along it (a ridge beam and purlins).
enum class CeilingBeams { None, Across, Along };

struct Room {
    Id id = 0;
    QString name;
    Polygon boundary;
    Id layer = 0;
    Id level = 0;
    FloorFinish floor = FloorFinish::VinylPlank;
    unsigned wallColor = 0xefebe3;  // wall paint, 0xRRGGBB
    unsigned floorColor = 0;        // a picked floor colour, or 0 for the finish's own
    CeilingKind ceiling = CeilingKind::Flat;
    double ceilingHeight = 0;       // flat ceilings and the low edge of others; 0: the wall top
    double vaultPitch = 0;          // rise per 12 for a vault; 0: the roof's pitch
    double vaultTop = 0;            // vaults: flat at this height above the floor; 0: up to under the roof
    Vec2 vaultAlong{0, 0};          // vaults: the way the ridge runs; zero: along the longest side
    double trayDepth = units::inches(12);
    double trayInset = units::inches(18);
    CeilingBeams beams = CeilingBeams::None;
    double beamSpacing = units::inches(48);  // centre to centre, for beams and coffers
    double beamDepth = units::inches(6);     // below the ceiling, for beams and coffers
    double beamWidth = units::inches(6);
    Phase phase = Phase::New;  // Existing keeps the floor and paint as they are
    RoomType type = RoomType::Unset;
    RoomFloor floorKind = RoomFloor::Auto;
    double stepDown = -1;  // slab floors: how far below the house floor; negative for the usual
    bool showLabel = true;  // the room's name and area on the plan
    double plateHeight = 0;  // its walls' height (a tall great room); 0: the storey's usual (see planassist.h)

    double area() const { return hewn::area(boundary); }
};

// New shapes go at the end: files store the number.
enum class StairShape { Straight, LTurnLeft, LTurnRight, UTurnLeft, UTurnRight, WinderLeft, WinderRight, StraightLanding };
constexpr StairShape kLastStairShape = StairShape::StraightLanding;

// A flight of stairs from its floor up to the floor above. Riser and tread
// sizes are worked out from the floor-to-floor height (see stairs.h).
struct Stair {
    Id id = 0;
    Id level = 0;
    Vec2 start;           // centre of the bottom step's front edge
    Vec2 direction{1, 0};  // unit vector pointing up the stairs
    double width = 0.0;
    StairShape shape = StairShape::Straight;
    Id layer = 0;
};

// Cabinets, appliances, plumbing fixtures and electrical devices. See
// fixtures.h for sizes and names. New kinds go at the end: files store the number.
enum class FixtureKind {
    BaseCabinet, SinkBase, WallCabinet, TallCabinet, Island,
    Refrigerator, Range, Dishwasher,
    Toilet, Vanity, DoubleVanity, Bathtub, Shower,
    Washer, Dryer, WaterHeater,
    Outlet, GfciOutlet, Switch, ThreeWaySwitch,
    CeilingLight, RecessedLight, WallLight, CeilingFan, SmokeAlarm, ExhaustFan,
    QueenBed, KingBed, TwinBed, Sofa, Loveseat, Armchair, DiningTable, CoffeeTable, Desk, Dresser, Nightstand,
    TvConsole, Bookshelf,
    // The cabinet library (see cabinets.h), and the appliances that go with it.
    DrawerBase, BlindCornerBase, LazySusanBase, WallBlindCorner, WallCorner, WallOverFridge,
    OvenCabinet, LinenCabinet, VanityDrawers, RangeHood, Microwave,
    BaseFiller, WallFiller, TallFiller,
    // More of the bath.
    FreestandingTub, TubShower, WalkInShower, NeoAngleShower, PedestalSink, WallSink, WallHungToilet, Bidet,
    MedicineCabinet, TowelBar, GrabBar, PaperHolder,
    // Closets (see builtins.h): a shelf with a hanging rod under it, two rods for
    // shirts and pants with a shelf on top, and a tower of shelves.
    ClosetShelfRod, ClosetDoubleRod, ClosetShelves,
    // Fireplaces and built-ins. A chase fireplace sits in a framed box outside an
    // exterior wall that runs up past the roof; its front is flush with the wall.
    Fireplace, FireplaceChase, BuiltInBookcase, BuiltInBench,
};
constexpr FixtureKind kLastFixtureKind = FixtureKind::BuiltInBench;

// What a plumbing fixture is plumbed as: a wall-hung toilet as a toilet, a
// pedestal sink as a vanity, and so on. Other kinds are returned as they are.
FixtureKind plumbingRole(FixtureKind k);

// Outlets, switches, lights and alarms: drawn as symbols, not built in 3D.
inline bool isElectrical(FixtureKind k) { return int(k) >= int(FixtureKind::Outlet) && int(k) <= int(FixtureKind::ExhaustFan); }
// Furniture is drawn and shown in 3D but is not building material.
inline bool isFurniture(FixtureKind k) { return int(k) >= int(FixtureKind::QueenBed) && int(k) <= int(FixtureKind::Bookshelf); }
// Fixtures on the plumbing trade's layer (vanities and sink bases stay with the cabinets).
inline bool isPlumbingFixture(FixtureKind k)
{
    switch (k) {
    case FixtureKind::Toilet: case FixtureKind::WallHungToilet: case FixtureKind::Bidet: case FixtureKind::Bathtub:
    case FixtureKind::Shower: case FixtureKind::TubShower: case FixtureKind::FreestandingTub: case FixtureKind::WalkInShower:
    case FixtureKind::NeoAngleShower: case FixtureKind::PedestalSink: case FixtureKind::WallSink: case FixtureKind::Washer:
    case FixtureKind::WaterHeater:
        return true;
    default:
        return false;
    }
}



// A box-shaped item standing on the floor (or hung on the wall, for wall
// cabinets). `facing` points out of its front, into the room.
struct Fixture {
    Id id = 0;
    Id level = 0;
    FixtureKind kind = FixtureKind::BaseCabinet;
    Vec2 position;       // centre of the footprint
    Vec2 facing{0, -1};  // unit vector out of the front
    double width = 0.0;  // side to side
    double depth = 0.0;  // front to back
    double height = 0.0;
    double elevation = 0.0;  // bottom above the floor
    Id layer = 0;
    Phase phase = Phase::New;
    CabinetStyle cabinetStyle = CabinetStyle::Shaker;  // cabinet doors and drawer fronts
    bool mirrored = false;  // corner cabinets: the corner (or blind side) on the right instead of the left
    // Cabinet trim and tops.
    EndPanels endPanels = EndPanels::Auto;
    bool crown = false;      // crown molding along the top (wall and tall cabinets)
    bool lightRail = false;  // light rail molding under the front (wall cabinets)
    CounterKind counter = CounterKind::Quartz;
    Backsplash backsplash = Backsplash::Short;
    CounterEdge counterEdge = CounterEdge::Eased;
    double seatingOverhang = 0;  // islands and peninsulas: the counter past the back, for stools
    // Lights and fans: the switch that turns them on (0: the nearest in the room).
    // A 3-way switch: its partner at the room's other door.
    Id switchedBy = 0;

    Polygon outline() const;  // back-left, back-right, front-right, front-left
};

// A deck or porch outside the house: a framed platform with a board surface.
// Its surface sits just below the floor of its storey; `height` is how far
// that is above the ground, which sizes posts and says whether it needs a railing.
// What an outdoor area is: a raised wood deck or porch, or flatwork at grade.
// An outbuilding (shed, detached garage, shop) is a footprint on the lot with a simple 3D box.
enum class OutdoorKind { Deck, ConcretePatio, PaverPatio, Walkway, Driveway, Outbuilding };
constexpr OutdoorKind kLastOutdoorKind = OutdoorKind::Outbuilding;

// Porch columns under a covered porch's roof.
enum class ColumnStyle { Post, Square, Tapered, Round, StoneBase };
constexpr ColumnStyle kLastColumnStyle = ColumnStyle::StoneBase;

// The deck builder's choices (see deckplan.h). Auto sizes come from the IRC deck tables.
enum class DeckLumber { Auto, TwoBy6, TwoBy8, TwoBy10, TwoBy12 };
constexpr DeckLumber kLastDeckLumber = DeckLumber::TwoBy12;
enum class DeckBeam { Auto, Two2x8, Two2x10, Two2x12, Three2x8, Three2x10, Three2x12 };
constexpr DeckBeam kLastDeckBeam = DeckBeam::Three2x12;
enum class DeckPost { SixBySix, FourByFour };
enum class DeckBoards { Wood, Composite };
enum class DeckRail { Wood, Aluminum, Cable };
constexpr DeckRail kLastDeckRail = DeckRail::Cable;
// A stair down from a deck: on boundary edge `edge`, centred `offset` from the edge's start.
struct DeckStair {
    int edge = 0;
    double offset = 0;
    double width = 1066.8;  // 42"
    bool operator==(const DeckStair &) const = default;
};

struct Deck {
    Id id = 0;
    Id level = 0;
    QString name;
    Polygon boundary;
    double height = units::inches(24);  // surface above the ground
    bool railing = true;                // on every edge that is not against the house
    Id layer = 0;
    OutdoorKind kind = OutdoorKind::Deck;
    double thickness = units::inches(4);  // concrete flatwork
    // A covered porch: a shed roof off the house on columns along the open side.
    bool covered = false;
    ColumnStyle columns = ColumnStyle::Square;
    double columnSize = 0;   // across the column (or its base); 0: the style's usual
    double roofPitch = 0;    // rise per 12; 0: the house roof's, but no steeper than 4/12
    // Deck builder: framing sizes, boards, railing and stairs (see deckplan.h).
    DeckLumber joists = DeckLumber::Auto;
    double joistSpacing = units::inches(16);
    DeckBeam beam = DeckBeam::Auto;
    DeckPost post = DeckPost::SixBySix;
    DeckBoards boards = DeckBoards::Wood;
    DeckRail rail = DeckRail::Wood;
    bool freestanding = false;   // no ledger: a beam on posts along the house too
    std::vector<DeckStair> stairs;

    bool flatwork() const { return kind != OutdoorKind::Deck; }

    double area() const { return hewn::area(boundary); }
};

// Things written on the plan: a note (text at a point) or a dimension line
// the user drew themselves between two points.
// Point: a reference point to measure to (a mark on a wall, a fixture's centre line,
// any spot), which moves with the wall or fixture it sits on.
enum class AnnotationKind { Note, Dimension, Point, Revision };  // Revision: a cloud from start to end (corners), text its number

struct Annotation {
    Id id = 0;
    Id level = 0;
    AnnotationKind kind = AnnotationKind::Note;
    Vec2 start;           // a note's anchor; a dimension's first point
    Vec2 end;             // a dimension's second point
    double offset = 0.0;  // a dimension's distance from the measured line, to its left
    QString text;         // a note's words; a dimension's label (empty shows the length); a point's name
    Id layer = 0;
    // Points: what they sit on (a wall or fixture, 0 for none), and where on it: along a
    // wall's centre line from its start and across to its left, or in a fixture's own
    // frame (across its width, then toward its front). `height` above the floor puts the
    // point on the story pole; negative leaves it off.
    Id host = 0;
    double along = 0.0, across = 0.0;
    double height = -1.0;
    // Dimensions: the reference points their ends are tied to (0 for none).
    // Notes with a leader: `end` is the arrow's tip, tied to a point by
    // `endPoint` or riding on a wall or fixture by `host`, `along`, `across`.
    Id startPoint = 0, endPoint = 0;
    bool leader = false;
    bool autoExterior = false;
    QString detail;  // a note drawn as a detail bubble pointing to this construction detail ("FD-01")  // a dimension placed by "Place exterior dimensions"; placing again replaces it
};

// What the outside of the house is covered with, and its colours (0xRRGGBB).
enum class SidingKind { FiberCementLap, VinylLap, BoardAndBatten, CedarShingle, Stucco, Brick };
enum class RoofingKind { AsphaltShingle, StandingSeamMetal, ConcreteTile };

// A whole outside look, to compare with a client (see presentation.h).
struct FinishOption {
    QString name;
    SidingKind siding = SidingKind::FiberCementLap;
    unsigned sidingColor = 0xd9d4c7;
    RoofingKind roofing = RoofingKind::AsphaltShingle;
    unsigned roofColor = 0x4a4440;
    unsigned trimColor = 0xf7f4ee;
    bool operator==(const FinishOption &) const = default;
};

struct ExteriorFinish {
    SidingKind siding = SidingKind::FiberCementLap;
    unsigned sidingColor = 0xd9d4c7;  // warm light grey
    RoofingKind roofing = RoofingKind::AsphaltShingle;
    unsigned roofColor = 0x4a4440;    // weathered wood shingles
    unsigned trimColor = 0xf7f4ee;    // white trim, fascia and casings
    // Colours picked for other parts ("cabinet", "counter", "deck", ...), by surfaceKey().
    std::map<QString, unsigned> partColors;
    // Catalog products chosen for the siding and roofing ("hardie-plank-select-cedarmill"), or empty.
    QString sidingProduct, roofProduct;
    // Looks saved to show a client side by side.
    std::vector<FinishOption> options;
};

// Hip: slopes on every side. Gable: triangle walls at the ends. Shed: one slope.
// Flat: low-slope, level with a parapet band. Gambrel: barn, two slopes each side.
// Mansard: steep sides with a shallow top on every side. Dutch hip: hip with a small gable at the top.
enum class RoofStyle { Hip, Gable, Shed, Flat, Gambrel, Mansard, DutchHip };
constexpr RoofStyle kLastRoofStyle = RoofStyle::DutchHip;
enum class RoofFraming { Trusses, Rafters };

// A roof plane drawn by hand: its outline in plan (at the eave), the edge it
// slopes up from, and the pitch. It joins the automatic roof: where both are
// over the same spot, the higher one shows.
struct CustomRoofPlane {
    Id id = 0;
    Id level = 0;          // the storey whose wall tops it sits on
    Polygon outline;       // counter-clockwise
    int baseEdge = 0;      // outline[baseEdge] -> outline[baseEdge + 1] is the low (eave) edge
    double pitch = 6.0;    // rise per 12 run
    double baseHeight = 0; // eave height above that storey's floor; 0: the wall top
};

// A dormer standing on the roof: its front wall faces down the slope under
// `at`, and its roof runs back until it dies into the main roof. Gable: a
// ridge running back with a gable over the window. Hip: the same with a hip at
// the front. Shed: one shallow slope back to the main roof.
enum class DormerKind { Gable, Hip, Shed };
constexpr DormerKind kLastDormerKind = DormerKind::Shed;
struct Dormer {
    Id id = 0;
    DormerKind kind = DormerKind::Gable;
    Vec2 at;                                  // plan point: the middle of the front wall's outside face
    double width = units::feet(6);            // outside of the cheek walls
    double wallHeight = units::inches(54);    // front wall, from the main roof up to the top plate
    double pitch = 0;                         // its roof's rise per 12; 0: the house's (sheds: 3 in 12)
    bool window = true;                       // a window in the front wall
    double windowWidth = units::inches(36);
    double windowHeight = units::inches(36);
    bool operator==(const Dormer &) const = default;
};

// A masonry chimney through the roof. Wider than 30" across the slope, it gets
// a cricket (saddle) on its uphill side to shed water round it.
struct Chimney {
    Id id = 0;
    Vec2 at;                              // plan centre
    double width = units::inches(32);     // across the roof's slope
    double depth = units::inches(24);     // along it
    bool operator==(const Chimney &) const = default;
};

// A beam in the floor (or ceiling) over a storey: it carries the joists
// where they would otherwise span too far, and stands on walls or posts on
// that storey. Posts take its load down through the floors below to a footing
// (see beams.h). Dropped: the joists sit on top of it and it shows below the
// ceiling. Flush: its top is level with the joists', which hang on it in hangers.
enum class BeamPostKind { Post6x6, BuiltUp2x6, SteelColumn };
constexpr BeamPostKind kLastBeamPostKind = BeamPostKind::SteelColumn;
struct FloorBeam {
    Id id = 0;
    Id level = 0;                 // the storey it is over: its posts stand on this floor
    Vec2 a, b;                    // ends, on the plan
    QString size;                 // a BeamSize key (foundation.h); empty: sized from its load
    bool flush = false;
    std::vector<double> posts;    // posts along it, as distances from end a (ends over no wall get one too)
    BeamPostKind postKind = BeamPostKind::Post6x6;
    bool operator==(const FloorBeam &) const = default;
};

// The automatic roof. It is built from the exterior walls of the top floor,
// so it follows the plan as walls change. Pitch is rise in inches per 12" run.
// Where a gable's rake overhang meets the level eave: the eave soffit runs out
// flush under the rake, a boxed return (bird box) closes the end, or a small
// hipped roof caps the eave as it turns the corner.
enum class EaveReturn { Flush, BirdBox, Hip };

struct RoofSettings {
    bool enabled = false;
    RoofStyle style = RoofStyle::Hip;
    double pitch = 6.0;
    double overhang = units::inches(12);
    RoofFraming framing = RoofFraming::Trusses;
    bool turnRidge = false;  // gable roofs: run the main ridge the other way (gables on the long walls)
    EaveReturn eaveReturn = EaveReturn::Flush;
    // A bonus room framed into the trusses (room-in-attic trusses) along the main ridge.
    struct BonusRoom {
        bool enabled = false;
        double width = units::feet(12);       // clear floor width, knee wall to knee wall
        double ceiling = units::inches(90);   // flat ceiling height above the bonus room floor
        double start = 0;                     // along the ridge from the first gable's inside face
        double length = 0;                    // 0: all the way to the other gable
        bool operator==(const BonusRoom &) const = default;
    } bonus;
    // Seamless K-style gutters along the level eaves, sized for the roof area
    // they drain, with downspouts at the corners and one for every 40' of gutter.
    bool gutters = false;
    double rainfall = 6.0;  // design rainfall, inches an hour (the 5-minute, 10-year storm where it is known)
};

// Slab is a monolithic slab with a thickened edge; StemWallSlab is a slab on
// grade poured inside a separate footing and stem wall.
enum class FoundationKind { Slab, Crawlspace, StemWallSlab, Basement };
// Floor joists over a crawlspace or basement: sawn lumber or engineered I-joists.
enum class FloorJoist { TwoBy8, TwoBy10, TwoBy12, IJoist9_5, IJoist11_875, IJoist14 };
constexpr FloorJoist kLastFloorJoist = FloorJoist::IJoist14;
constexpr FoundationKind kLastFoundationKind = FoundationKind::Basement;

// Under a framed floor: a post or pier on its footing pad, and a girder (beam)
// that carries the joists. Placed by hand once the supports are edited (see
// FoundationSettings::customSupports); until then they are worked out.
enum class SupportKind { CmuPier, ConcretePier, WoodPost, SteelColumn };
constexpr SupportKind kLastSupportKind = SupportKind::SteelColumn;
struct FoundationPost {
    Id id = 0;
    Vec2 at;
    SupportKind kind = SupportKind::CmuPier;
    double padSize = units::inches(24);   // square footing pad
    double padDepth = units::inches(10);
    bool operator==(const FoundationPost &) const = default;
};
struct FoundationBeam {
    Id id = 0;
    Vec2 a, b;
    QString size = QStringLiteral("3-2x10");  // see beamSizes() in foundation.h
    bool flush = false;  // top level with the joists' (joists hang in hangers); else the joists sit on it
    bool operator==(const FoundationBeam &) const = default;
};
// Which way the floor joists run.
enum class JoistRun { Auto, NorthSouth, EastWest };
// A basement that opens to the yard on one side, where the lot falls away (see terrain.h).
enum class Walkout { None, Front, Back, Left, Right };
constexpr Walkout kLastWalkout = Walkout::Right;

// What the house sits on. The foundation plan is drawn from the lowest
// floor's exterior walls (see foundation.h).
struct FoundationSettings {
    FoundationKind kind = FoundationKind::Slab;
    double footingWidth = units::inches(24);
    double footingDepth = units::inches(8);  // thickness of the footing
    // Footings go at least this far below grade: a monolithic slab's thickened edge goes
    // down to it; a foundation wall shallower than it is flagged.
    double frostDepth = units::inches(30);
    double stemHeight = units::inches(6);    // crawlspace and basement: top of the wall above grade
    double wallHeight = units::inches(48);   // crawlspace and stem-wall slab: top of footing to top of wall
    double slabThickness = units::inches(4);
    double wallThickness = units::inches(8);  // stem or basement wall
    double basementWallHeight = units::inches(96);  // basement: top of footing to top of wall
    double slabAboveGrade = units::inches(6);  // slab kinds: top of slab above grade
    // The framed floor over a crawlspace or basement.
    FloorJoist joist = FloorJoist::TwoBy10;
    double joistSpacing = units::inches(16);
    double subfloorThickness = units::inches(0.75);
    JoistRun joistRun = JoistRun::Auto;
    bool customSupports = false;             // the posts and beams below are placed by hand
    std::vector<FoundationPost> posts;
    std::vector<FoundationBeam> beams;
    QString autoBeamSize = QStringLiteral("3-2x10");  // the girders worked out automatically
    // Basement only: the side that opens to the yard, and how far its slab sits above the
    // ground there. The ground falls across the house to it and the walls step down with it.
    Walkout walkout = Walkout::None;
    double walkoutSlabAboveGrade = units::inches(8);
    bool operator==(const FoundationSettings &) const = default;
};

// The lot the house sits on, for the site plan (see site.h). The street
// runs along the lot's front (bottom) edge. Until `placed`, the lot is
// centred on the house.
// One lot line from a survey or legal description: a bearing and a distance.
struct LotCourse {
    double bearing = 0;   // azimuth, degrees clockwise from north
    double distance = 0;  // mm
    bool operator==(const LotCourse &) const = default;
};
// A surveyed ground shot: where it is on the plan, its elevation, and the
// surveyor's code ("TOPO", "IP", "EP").
struct SurveyPoint {
    Vec2 at;
    double z = 0;  // mm, the survey's datum
    QString code;
    bool operator==(const SurveyPoint &) const = default;
};
// A strip along a lot line that can't be built on: utilities, drainage, access.
struct Easement {
    int line = 0;         // which lot line, counting from the front
    double width = 0;     // mm
    QString label;        // "10' utility easement"
    bool operator==(const Easement &) const = default;
};

// Planting and landscape lights on the site plan (see landscape.h).
enum class LandscapeKind { ShadeTree, OrnamentalTree, Evergreen, Shrub, Perennial, Groundcover, PathLight, Uplight, PostLight };
constexpr LandscapeKind kLastLandscapeKind = LandscapeKind::PostLight;
struct LandscapeItem {
    Id id = 0;
    LandscapeKind kind = LandscapeKind::Shrub;
    Vec2 at;
    double spread = 0;  // mature spread across (plants); 0: the kind's usual
    QString name;       // "Serviceberry (Amelanchier x grandiflora)"; empty: the kind's usual
    bool autoPlaced = false;  // placed by automatic planting or lighting, which replace their own
    bool operator==(const LandscapeItem &) const = default;
};

struct SiteSettings {
    bool placed = false;
    double lotWidth = units::feet(70);
    double lotDepth = units::feet(120);
    Vec2 lotCorner;  // the lot's front-left corner
    double frontSetback = units::feet(25);
    double sideSetback = units::feet(5);
    double rearSetback = units::feet(20);
    double northAngle = 0.0;  // degrees clockwise from straight up the page
    bool driveway = true;     // from a garage door facing the street
    QString street;
    // A surveyed lot: lot lines in order from the point of beginning (lotCorner), the front-left
    // corner. Empty: a rectangle lotWidth by lotDepth. The first line runs along the street.
    std::vector<LotCourse> courses;
    std::vector<Easement> easements;
    // Grades: an elevation at each lot corner (feet or metres as entered, in mm), for contours.
    std::vector<double> cornerElevations;
    double contourInterval = units::feet(1);
    double floorElevation = 0;  // finished floor elevation; 0: not given
    // Survey shots (imported, or looked up by address): when there are three or
    // more, the ground and its contours come from them instead of the corners.
    std::vector<SurveyPoint> surveyPoints;
    QString surveySource;       // "survey.csv", "USGS 3DEP"
    Vec2 benchmarkAt;           // a known elevation on the site
    double benchmarkElevation = 0;
    bool benchmarkSet = false;
    bool showWater = false, showSewer = false, showGas = false, showElectric = false;  // service lines from the street
    // Grading: drainage arrows away from the house and the driveway's slope on the site plan,
    // and swales (drawn paths, highest end first) that carry water around the house.
    bool showDrainage = false;
    std::vector<Polygon> swales;
    double maxDrivewaySlope = 12.0;  // percent
    std::vector<LandscapeItem> landscape;
    bool operator==(const SiteSettings &) const = default;
};

// The plan set: paper, title block and which sheets go in it, in order.
enum class PaperSize { Tabloid, ArchC, ArchD, Letter, A3, A1 };
enum class SheetKind { Cover, Site, Floor, Elevations, Sections, Interiors, Schedules, Foundation, Framing, Plumbing, Hvac, Picture3D, Materials, Details, WallFraming, DeckFraming, Ceiling, PlumbingRiser };
constexpr SheetKind kLastSheetKind = SheetKind::PlumbingRiser;  // Ceiling: a floor's reflected ceiling plan
struct PlanSheet {
    SheetKind kind = SheetKind::Floor;
    Id level = 0;       // floor, framing, plumbing and heating sheets: which floor
    bool include = true;
    int scale = -1;     // plan sheets: an index into the standard scales, or -1 for the largest that fits
    QString title;      // empty: the usual name
    QString layerSet;   // plan sheets: the layer set it shows (layersets.h); empty: the layers showing on screen
    bool operator==(const PlanSheet &) const = default;
};
struct PlanSetSettings {
    PaperSize paper = PaperSize::Tabloid;
    QString company, designer, contact;   // who drew it: name, phone or licence
    QString projectName, client, address; // the job
    QString revision, date;               // date empty: the day it is printed
    QString generalNotes;                 // empty: the standard notes
    std::vector<PlanSheet> sheets;        // empty: the usual set for this house
    QString status;                       // a stamp on every sheet: "PRELIMINARY - NOT FOR CONSTRUCTION", "ISSUED FOR PERMIT"; empty: none
    bool keyPlan = true;                  // a small key plan in the title block showing what the sheet covers
    bool stampBox = true;                 // a box in the title block for an engineer's or architect's stamp
    // The 3D camera for the cover picture: target x, y, z (metres), yaw, pitch (degrees), distance (metres); empty: the front corner.
    std::vector<double> coverCamera;
    bool operator==(const PlanSetSettings &) const = default;
};

// About the job: who it is for, where, who drew and builds it, the code and
// design loads it is drawn to, permits, and its revisions. Shown on the cover
// sheet and in the title block. The designer's own details (company, contact)
// are in PlanSetSettings.
struct Revision {
    QString number, date, description;
    bool operator==(const Revision &) const = default;
};
struct ProjectInfo {
    QString owner, projectName, address, cityStateZip, parcel, legalDescription;
    QString jurisdiction, codeEdition = QStringLiteral("2021 IRC"), occupancy = QStringLiteral("R-3"),
                          constructionType = QStringLiteral("V-B"), climateZone;
    QString snowLoad, windSpeed, seismicCategory, frostDepth;  // empty frost depth: from the foundation
    QString fireDistrict, waterSewer, stormWaterPermit, buildingPermit, siteDisturbance;
    QString designer, designConsultant, builder, engineering;
    QString lumber;  // framing lumber species and grade for the span checks ("Douglas fir-larch #2"); empty: Douglas fir-larch
    QString windowSupplier, doorSupplier;  // the usual suppliers for the order list
    QString disclaimer;  // shown on the cover under the notes
    std::vector<Revision> revisions;
    bool operator==(const ProjectInfo &) const = default;
};

// Layout: sheets of paper with views of the drawings placed on them, at a
// chosen scale and cropped by their frame, plus a border and title block from
// a template that can be saved and reused. Sizes on the sheet are in inches
// from its top-left corner. See layout.h.
enum class LayoutViewKind { Plan, Site, Foundation, Framing, Plumbing, Hvac, Elevation, Section, WallSection, Detail,
                            Picture3D, Schedules, Notes, SheetList, Text, Image, ProjectInfo, Electrical,
                            // The plan set's own pieces: one kitchen or bath wall, one wall's framing, a page
                            // of the materials list, the job's name across the top of a cover, its project data.
                            Interior, WallFraming, Materials, JobTitle, ProjectData,
                            // A plumbing riser diagram: arg "dwv" or "water".
                            PlumbingRiser,
                            // A table of a floor's rooms with their sizes and areas (client sheets).
                            RoomSizes };
constexpr LayoutViewKind kLastLayoutViewKind = LayoutViewKind::RoomSizes;
struct LayoutView {
    LayoutViewKind kind = LayoutViewKind::Plan;
    Id level = 0;        // plans: which floor (0: the first)
    QString arg;         // elevation: S N E W; detail: its id; text: the words; image: PNG, base64;
                         // interior and wall framing: which one, counted from 0
    double x = 1, y = 1, w = 10, h = 8;  // the frame on the sheet, inches
    int scale = -1;      // an index into the standard scales; -1: the largest that fits; -2: stretch to fit
    double panX = 0, panY = 0;  // the drawing moved within its frame, paper inches (cropping)
    QString title;       // empty: the usual name
    bool showTitle = true;
    QString customScale; // a scale typed in, like 3/32" = 1'-0", 1" = 40' or 1:75; overrides `scale`
    int page = -1;       // schedules and the materials list: the page shown when it runs long (from 0); -1: shrink to fit
    QString layerSet;    // plans: the layer set it shows (layersets.h); empty: the layers showing on screen
    bool clientColour = false;  // plans: soft room colours, furniture and shadows, for the owner rather than the builder
    bool operator==(const LayoutView &) const = default;
};
struct LayoutSheet {
    QString number, title;  // "A1", "Floor plan"
    std::vector<LayoutView> views;
    // Which automatic sheet this is ("plan:12#1"), so laying the set out again
    // can find it and keep your changes to it; empty for sheets you added.
    QString autoKey;
    bool operator==(const LayoutSheet &) const = default;
};
// The sheets as they were last laid out automatically, and the drawing area
// they were laid out in: what "Lay out again" compares your sheets with to
// see what you changed (layoutmerge.h).
struct LayoutBase {
    std::vector<LayoutSheet> sheets;
    double x = 0, y = 0, w = 0, h = 0;
    bool operator==(const LayoutBase &) const = default;
};
// Where the title block goes: a strip down the right, along the bottom, or a
// header across the top (job name, sheet title, logo) with the sheet number
// in the bottom corner.
// PlanSet: the plan set's strip across the bottom (drawn by, project, sheet
// and scale, date and revision, sheet number).
enum class TitleBlockStyle { Right, Bottom, Header, PlanSet };
enum class BorderStyle { None, Single, Double, Crossed };  // crossed: double lines that run past the corners
struct LayoutTemplate {
    QString name = QStringLiteral("Standard");
    BorderStyle border = BorderStyle::Single;
    double margin = 0.5;              // inches, all round
    TitleBlockStyle style = TitleBlockStyle::Right;
    double titleBlockSize = 2.75;     // its width (right) or height (bottom, header), inches
    QString firmName, firmLine2;      // shown at the top of the title block
    bool showSheetList = false;       // a sheet index in the title block
    QByteArray logo;                  // PNG; shown in the title block
    bool watermark = false;           // the logo, faint, repeated across the sheet
    double watermarkOpacity = 0.06;
    QString titleFont, bodyFont;      // font families; empty: the usual sans-serif
    double textScale = 1.0;           // all title block text bigger or smaller
    QString lineColor = QStringLiteral("#000000");   // border and title block lines
    QString accentColor = QStringLiteral("#000000"); // the job name and sheet number
    double lineWeight = 1.0;          // border and title block lines, times the usual
    int numberDigits = 1;             // sheet numbers: A1 (1) or A01 (2)
    QString dimensionColor;           // dimensions in the drawings on the sheets; empty: the usual dark grey
    bool titleBubbles = true;         // view titles with a numbered bubble and a heavy rule; false: plain underlined
    // How the drawings on the sheets are drafted (see sheetstyle.h in the app).
    bool drafterWeights = true;       // heavy cut walls, medium doors and fixtures, fine dimensions and hatching
    bool wallPoche = true;            // walls filled by type: solid, hatched new work and outlined existing work on remodels
    int dimensionMark = 0;            // dimension ends: 0 slash ticks, 1 arrows, 2 dots
    bool dimensionTextAbove = true;   // dimension numbers sit above the line, not across it
    bool fixedTextHeights = true;     // text the same size on paper at any scale: 3/32" notes, 1/8" labels, 1/4" titles
    bool materialCallouts = true;     // elevations name their materials with arrows
    bool pdfLayers = true;            // PDFs carry layers (dimensions, electrical, furniture...) a viewer can turn off
    bool operator==(const LayoutTemplate &) const = default;
};
struct LayoutSettings {
    QString paper = QStringLiteral("archD");  // see layoutPapers()
    bool landscape = true;
    LayoutTemplate tmpl;
    std::vector<LayoutSheet> sheets;          // empty: not laid out yet
    QString name;                             // the set's name ("Permit set"); empty: "Plan set"
    LayoutBase autoBase;                      // the sheets as last laid out automatically
    bool operator==(const LayoutSettings &) const = default;
};

// How a cost estimate is priced: a region's cost factor, markups, and any
// unit prices typed in for this job (by material item name). See costs.h.
struct CostSettings {
    QString region = QStringLiteral("US average");
    double regionFactor = 1.0;
    bool includeLabor = true;
    double overheadProfit = 15.0;  // percent of materials and labour
    double contingency = 10.0;     // percent, for surprises
    double salesTax = 0.0;         // percent of materials
    std::map<QString, double> prices;
    // Build phase for an item, where it was moved from the phase it would
    // otherwise go in (by material item name; see phases.h).
    std::map<QString, int> phases;
    QString priceSource;  // the last supplier price sheet imported: "Smith Lumber.xlsx, Dec 13, 2026"
    bool operator==(const CostSettings &) const = default;
};

// A photo, scan or PDF page of a sketch shown under one floor's plan, so
// walls can be drawn over it. The bytes are kept as imported (PNG or
// JPEG). It is never printed. See trace.h for scaling it.
struct TraceImage {
    Id level = 0;
    QByteArray image;
    Vec2 origin;              // model position of the image's top-left corner
    double mmPerPixel = 10.0; // model millimetres per image pixel
    double opacity = 0.5;
    bool visible = true;
    bool operator==(const TraceImage &) const = default;
};

// For remodels: which parts of the existing house stay as they are. They only
// matter once something in the drawing is marked existing.
struct RemodelSettings {
    bool keepFoundation = true;
    bool keepRoof = true;
    bool keepSiding = true;  // side only the new exterior walls
};

// Automatic dimension strings around the outside of each floor plan: openings,
// walls and jogs, and the overall size, each a string of its own.
// What automatic dimensions measure to: the face of the studs (a framer's
// dimensions) or the finished face of the wall. Never the centre line.
enum class DimensionFace { Framing, Finish };

struct PlanDimensionSettings {
    bool on = true;        // off: one dimension per exterior wall, as before
    bool openings = true;  // centres of windows and doors
    bool walls = true;     // corners, jogs and interior walls meeting the exterior
    bool overall = true;
    DimensionFace face = DimensionFace::Framing;
    bool operator==(const PlanDimensionSettings &) const = default;
};

// The story pole: a stack of heights beside elevations and sections, each kind on or off.
struct StoryPoleSettings {
    bool show = true;
    bool footing = true;     // top of footing
    bool grade = true;
    bool foundation = true;  // top of the stem or basement wall
    bool subfloor = true;    // top of the sill plate under framed floors
    bool floors = true;      // finished floor of each storey
    bool heads = true;       // window and door heads
    bool plates = true;      // top plate of each storey
    bool ceilings = true;    // ceilings below the plate and vault high points
    bool ridge = true;
    bool points = true;      // reference points given a height
    bool operator==(const StoryPoleSettings &) const = default;
};

// A saved spot (View > Saved spots): a named place to come back to. It keeps
// the plan's floor, Show view, zoom and centre, the 3D camera, or both.
struct SavedSpot {
    QString name;
    bool plan = false;             // has a plan part
    Id level = 0;                  // plan: the floor
    QString show;                  // plan: the Show view ("floor", "electrical", ...)
    Vec2 centre;                   // plan: the middle of the window, model millimetres
    double zoom = 0;               // plan: pixels per millimetre
    std::vector<double> camera;    // 3D: target x y z (metres), yaw, pitch, distance; empty for none
};

class Project {
public:
    Project();

    Defaults defaults;
    units::System unitSystem = units::System::Imperial;
    RoofSettings roof;
    ExteriorFinish exterior;
    CostSettings costs;
    FoundationSettings foundation;
    SiteSettings site;
    RemodelSettings remodel;
    std::vector<TraceImage> traces;
    std::vector<CustomRoofPlane> roofPlanes;  // at most one per floor
    std::vector<Dormer> dormers;               // on the automatic roof
    std::vector<Chimney> chimneys;             // through the automatic roof
    std::vector<FloorBeam> floorBeams;         // beams in the floors and ceilings (beams.h)
    PlanSetSettings planSet;
    ProjectInfo info;
    ContractData contract;  // energy, bid, contract plan and job folder (contractdata.h)
    LayoutSettings layout;
    // Other sets of sheets kept alongside `layout` (a client presentation beside
    // the permit set); the Plan set tab swaps one in to work on it.
    std::vector<LayoutSettings> otherLayouts;
    StoryPoleSettings storyPole;
    PlanDimensionSettings planDims;
    std::vector<SavedSpot> savedSpots;  // View > Saved spots, in the order saved
    // Saved layer sets: a name and the layers it hides (layers added later show).
    std::map<QString, std::vector<Id>> layerSets;
    // The layer set each plan view switches to ("framing" -> "*trade:framing",
    // see layersets.h). A view not listed uses its usual set; "" keeps your own layers.
    std::map<QString, QString> viewLayerSets;
    // The building section's cut line when moved by hand (otherwise worked out from the house).
    bool sectionCutSet = false;
    Vec2 sectionCutA, sectionCutB;
    // Construction details on the plan set's details sheets (details.h), in order,
    // and the note those sheets carry (empty: the standard one).
    QStringList details;
    QString detailNote;

    const std::vector<Layer> &layers() const { return m_layers; }
    // The walls that are built. Room dividers (Wall::divider) are left out, so
    // everything that frames, prices, draws in 3D or dimensions walls skips them.
    const std::vector<Wall> &walls() const { return m_builtWalls; }
    // Every wall including room dividers: for the plan, selecting and editing,
    // snapping, splitting rooms and saving.
    const std::vector<Wall> &allWalls() const { return m_walls; }
    const std::vector<Opening> &openings() const { return m_openings; }
    const std::vector<Room> &rooms() const { return m_rooms; }
    const std::vector<Level> &levels() const { return m_levels; }  // sorted bottom to top
    const std::vector<Stair> &stairs() const { return m_stairs; }
    Stair makeStair(Vec2 start, Vec2 direction);
    void addStair(const Stair &s);
    bool removeStair(Id id);
    bool replaceStair(const Stair &s);
    const Stair *stair(Id id) const;

    const std::vector<Fixture> &fixtures() const { return m_fixtures; }
    Fixture makeFixture(FixtureKind kind, Vec2 position, Vec2 facing);
    void addFixture(const Fixture &f);
    bool removeFixture(Id id);
    bool replaceFixture(const Fixture &f);
    const Fixture *fixture(Id id) const;

    const std::vector<Deck> &decks() const { return m_decks; }
    Deck makeDeck(const Polygon &boundary, OutdoorKind kind = OutdoorKind::Deck);
    void addDeck(const Deck &d);
    bool removeDeck(Id id);
    bool replaceDeck(const Deck &d);
    const Deck *deck(Id id) const;
    void setDecks(std::vector<Deck> decks)
    {
        m_decks = std::move(decks);
        for (const Deck &d : m_decks)
            reserveId(d.id);
    }

    const std::vector<Annotation> &annotations() const { return m_annotations; }
    Annotation makeNote(Vec2 at, const QString &text);
    Annotation makePoint(Vec2 at, const QString &name = {});
    Annotation makeDimension(Vec2 start, Vec2 end, double offset);
    void addAnnotation(const Annotation &a);
    bool removeAnnotation(Id id);
    bool replaceAnnotation(const Annotation &a);
    const Annotation *annotation(Id id) const;
    void setAnnotations(std::vector<Annotation> annotations)
    {
        m_annotations = std::move(annotations);
        for (const Annotation &a : m_annotations)
            reserveId(a.id);
    }

    // The floor being drawn on. New walls and rooms go here, and the plan shows it.
    Id activeLevel() const { return m_activeLevel; }
    void setActiveLevel(Id id);
    const Level *level(Id id) const;
    const Level *levelBelow(Id id) const;
    bool onActiveLevel(const Wall &w) const { return w.level == m_activeLevel; }
    bool onActiveLevel(const Room &r) const { return r.level == m_activeLevel; }
    bool onActiveLevel(const Opening &o) const;

    // Adds a storey directly above the top one, or below the bottom one
    // (a basement). Returns its id. The caller decides whether to make it active.
    Id addLevelAbove();
    Id addLevelBelow();
    // Adds a storey as given (its id is set) or changes one; levels stay sorted.
    Id addLevel(Level l);
    bool replaceLevel(const Level &l);
    // Removes a storey and everything on it. The last storey cannot be removed.
    bool removeLevel(Id id);
    bool renameLevel(Id id, const QString &name);

    Id nextId() { return m_nextId++; }
    // The id nextId() will hand out, without using it.
    Id peekNextId() const { return m_nextId; }
    // Makes sure nextId() never hands out `id` (or anything below it) again.
    // Every add* call does this, so an object put back by undo or redo can't
    // share its id with one made later.
    void reserveId(Id id)
    {
        if (id >= m_nextId)
            m_nextId = id + 1;
    }

    // Built-in layers created with every new project.
    Id wallLayer() const { return m_layers.at(0).id; }
    Id openingLayer() const { return m_layers.at(1).id; }
    Id roomLayer() const { return m_layers.at(2).id; }
    Id dimensionLayer() const { return m_layers.at(3).id; }
    Id stairLayer() const { return m_layers.at(4).id; }
    Id roofLayer() const { return m_layers.at(5).id; }
    Id fixtureLayer() const { return m_layers.at(6).id; }
    Id noteLayer() const { return m_layers.at(7).id; }
    Id electricalLayer() const { return m_layers.at(8).id; }
    Id furnitureLayer() const { return m_layers.at(10).id; }
    Id deckLayer() const { return m_layers.at(9).id; }
    Id plumbingLayer() const { return m_layers.at(11).id; }   // toilets, tubs, showers, sinks, washer, water heater
    Id sectionMarkLayer() const { return m_layers.at(12).id; }
    Id roofNoteLayer() const { return m_layers.at(13).id; }   // the roof's style and pitch notes on the plan
    Id dividerLayer() const { return m_layers.at(14).id; }    // room dividers (invisible walls)
    // The layer a new fixture of this kind goes on.
    Id layerForFixture(FixtureKind k) const
    {
        return isElectrical(k) ? electricalLayer() : isFurniture(k) ? furnitureLayer() : isPlumbingFixture(k) ? plumbingLayer() : fixtureLayer();
    }

    // Factories that apply the defaults. They do not add the object.
    Wall makeWall(Vec2 start, Vec2 end, WallKind kind = WallKind::Exterior);
    // A room divider: an invisible wall on the Room dividers layer.
    Wall makeDivider(Vec2 start, Vec2 end);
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
    // A locked layer shows but its things can't be picked or changed on the plan.
    bool setLayerLocked(Id id, bool locked);
    bool isLayerLocked(Id id) const;

    // Openings hosted by a wall, used when a wall is deleted and restored.
    std::vector<Opening> openingsOnWall(Id wallId) const;

    double totalRoomArea() const;
    double roomAreaOnLevel(Id level) const;

    void clear();

    // Remodels. isRemodel: anything is marked existing or to be demolished.
    bool isRemodel() const;
    bool hasDemolition() const;

    // Restores state when loading a file.
    void setContents(std::vector<Layer> layers, std::vector<Wall> walls, std::vector<Opening> openings,
                     std::vector<Room> rooms, Id nextId, std::vector<Level> levels = {}, Id activeLevel = 0,
                     std::vector<Stair> stairs = {}, std::vector<Fixture> fixtures = {});

private:
    void createDefaultLayers();
    void createDefaultLevel();
    void renumberLevels();
    void rebuildBuiltWalls();

    std::vector<Layer> m_layers;
    std::vector<Wall> m_walls;       // every wall, room dividers too
    std::vector<Wall> m_builtWalls;  // m_walls without the dividers, in the same order
    std::vector<Opening> m_openings;
    std::vector<Room> m_rooms;
    std::vector<Level> m_levels;
    std::vector<Stair> m_stairs;
    std::vector<Fixture> m_fixtures;
    std::vector<Annotation> m_annotations;
    std::vector<Deck> m_decks;
    Id m_activeLevel = 0;
    Id m_nextId = 1;
};

// The length of a room's outline that has a wall along it: its perimeter less
// the stretches that run along a room divider (no baseboard or paint there).
double walledPerimeter(const Project &p, const Room &r);

// The house once demolition is done: demolished walls (with their doors and
// windows), openings and fixtures removed. Used for 3D, elevations, sections,
// the roof and everything else that shows what will stand.
Project asBuilt(const Project &p);

} // namespace hewn
