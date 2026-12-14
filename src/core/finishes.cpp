#include "finishes.h"

#include <QHash>
#include <QObject>
#include "catalog.h"

#include "roof.h"

#include <cmath>
#include <map>

namespace hewn {

RoomType roomTypeFromNameUncached(const QString &name);

QString sidingName(SidingKind k)
{
    switch (k) {
    case SidingKind::FiberCementLap: return QStringLiteral("Lap siding, fiber cement or engineered wood");
    case SidingKind::VinylLap: return QStringLiteral("Vinyl lap siding");
    case SidingKind::BoardAndBatten: return QStringLiteral("Board and batten");
    case SidingKind::CedarShingle: return QStringLiteral("Cedar shingles");
    case SidingKind::Stucco: return QStringLiteral("Stucco");
    case SidingKind::Brick: return QStringLiteral("Brick veneer");
    }
    return {};
}

QString roofingName(RoofingKind k)
{
    switch (k) {
    case RoofingKind::AsphaltShingle: return QStringLiteral("Architectural asphalt shingles");
    case RoofingKind::StandingSeamMetal: return QStringLiteral("Standing seam metal roofing");
    case RoofingKind::ConcreteTile: return QStringLiteral("Concrete roof tile");
    }
    return {};
}

namespace {
const std::map<SidingKind, QString> kSidingKeys = {
    {SidingKind::FiberCementLap, QStringLiteral("fiber-cement-lap")}, {SidingKind::VinylLap, QStringLiteral("vinyl-lap")},
    {SidingKind::BoardAndBatten, QStringLiteral("board-and-batten")}, {SidingKind::CedarShingle, QStringLiteral("cedar-shingle")},
    {SidingKind::Stucco, QStringLiteral("stucco")},                   {SidingKind::Brick, QStringLiteral("brick")},
};
const std::map<RoofingKind, QString> kRoofingKeys = {
    {RoofingKind::AsphaltShingle, QStringLiteral("asphalt-shingle")},
    {RoofingKind::StandingSeamMetal, QStringLiteral("standing-seam-metal")},
    {RoofingKind::ConcreteTile, QStringLiteral("concrete-tile")},
};
} // namespace

QString sidingKey(SidingKind k) { return kSidingKeys.at(k); }
QString roofingKey(RoofingKind k) { return kRoofingKeys.at(k); }

SidingKind sidingFromKey(const QString &key)
{
    for (const auto &[k, v] : kSidingKeys)
        if (v == key)
            return k;
    return SidingKind::FiberCementLap;
}

RoofingKind roofingFromKey(const QString &key)
{
    for (const auto &[k, v] : kRoofingKeys)
        if (v == key)
            return k;
    return RoofingKind::AsphaltShingle;
}

const std::vector<ColorChoice> &sidingColors()
{
    static const std::vector<ColorChoice> c = {
        {QStringLiteral("Warm grey"), 0xd9d4c7},  {QStringLiteral("Bright white"), 0xf4f2ec},
        {QStringLiteral("Sage"), 0x9fae95},       {QStringLiteral("Slate blue"), 0x6f8396},
        {QStringLiteral("Navy"), 0x2f3e55},       {QStringLiteral("Charcoal"), 0x45474a},
        {QStringLiteral("Barn red"), 0x8c3b2e},   {QStringLiteral("Tan"), 0xc8b08c},
        {QStringLiteral("Hewn brown"), 0x8a5a2b}, {QStringLiteral("Red brick"), 0xa0533d},
    };
    return c;
}

const std::vector<ColorChoice> &roofColors()
{
    static const std::vector<ColorChoice> c = {
        {QStringLiteral("Weathered wood"), 0x4a4440}, {QStringLiteral("Charcoal"), 0x3a3b3d},
        {QStringLiteral("Black"), 0x1f1f20},          {QStringLiteral("Driftwood"), 0x7d7266},
        {QStringLiteral("Galvalume"), 0xa9adb0},      {QStringLiteral("Forest green"), 0x34503c},
        {QStringLiteral("Terra cotta"), 0xa65a3a},
    };
    return c;
}

const std::vector<ColorChoice> &trimColors()
{
    static const std::vector<ColorChoice> c = {
        {QStringLiteral("White"), 0xf7f4ee},     {QStringLiteral("Cream"), 0xece2cc},
        {QStringLiteral("Black"), 0x232323},     {QStringLiteral("Hewn gold"), 0xe6c08f},
        {QStringLiteral("Dark bronze"), 0x4b3a2c}, {QStringLiteral("Match siding"), 0},
    };
    return c;
}

namespace {
QString colourName(const std::vector<ColorChoice> &choices, unsigned rgb)
{
    for (const ColorChoice &c : choices)
        if (c.rgb == rgb)
            return c.name;
    return QStringLiteral("colour #%1").arg(rgb, 6, 16, QLatin1Char('0'));
}
} // namespace

QString exteriorFinishSummary(const ExteriorFinish &f)
{
    const QString trim = f.trimColor ? colourName(trimColors(), f.trimColor) : QStringLiteral("to match siding");
    const CatalogProduct *sp = sidingProduct(f), *rp = roofProduct(f);
    const QString sidingColour = sp && !productColorName(sp, f.sidingColor).isEmpty() ? productColorName(sp, f.sidingColor)
                                                                                      : colourName(sidingColors(), f.sidingColor);
    const QString roofColour = rp && !productColorName(rp, f.roofColor).isEmpty() ? productColorName(rp, f.roofColor)
                                                                                  : colourName(roofColors(), f.roofColor);
    return QStringLiteral("Siding: %1, %2  \u00b7  Roofing: %3, %4  \u00b7  Trim: %5")
        .arg(sp ? sp->displayName() : sidingName(f.siding).toLower(), sidingColour,
             rp ? rp->displayName() : roofingName(f.roofing).toLower(), roofColour, trim);
}

QString sidingCallout(const ExteriorFinish &f)
{
    const CatalogProduct *sp = sidingProduct(f);
    const QString colour = sp && !productColorName(sp, f.sidingColor).isEmpty() ? productColorName(sp, f.sidingColor)
                                                                               : colourName(sidingColors(), f.sidingColor);
    return QStringLiteral("%1, %2").arg(sp ? sp->displayName() : sidingName(f.siding), colour);
}

QString roofingCallout(const ExteriorFinish &f)
{
    const CatalogProduct *rp = roofProduct(f);
    const QString colour = rp && !productColorName(rp, f.roofColor).isEmpty() ? productColorName(rp, f.roofColor)
                                                                             : colourName(roofColors(), f.roofColor);
    return QStringLiteral("%1, %2").arg(rp ? rp->displayName() : roofingName(f.roofing), colour);
}

QString trimCallout(const ExteriorFinish &f)
{
    return QObject::tr("Trim and casings, %1").arg(f.trimColor ? colourName(trimColors(), f.trimColor) : QObject::tr("to match siding"));
}

QString floorFinishName(FloorFinish f)
{
    switch (f) {
    case FloorFinish::VinylPlank: return QStringLiteral("Luxury vinyl plank");
    case FloorFinish::Hardwood: return QStringLiteral("Hardwood");
    case FloorFinish::Laminate: return QStringLiteral("Laminate");
    case FloorFinish::Carpet: return QStringLiteral("Carpet");
    case FloorFinish::Tile: return QStringLiteral("Tile");
    case FloorFinish::Concrete: return QStringLiteral("Sealed concrete");
    }
    return {};
}

namespace {
const std::map<FloorFinish, QString> kFloorKeys = {
    {FloorFinish::VinylPlank, QStringLiteral("vinyl-plank")}, {FloorFinish::Hardwood, QStringLiteral("hardwood")},
    {FloorFinish::Laminate, QStringLiteral("laminate")},      {FloorFinish::Carpet, QStringLiteral("carpet")},
    {FloorFinish::Tile, QStringLiteral("tile")},              {FloorFinish::Concrete, QStringLiteral("concrete")},
};
} // namespace

QString floorFinishKey(FloorFinish f) { return kFloorKeys.at(f); }

FloorFinish floorFinishFromKey(const QString &key)
{
    for (const auto &[k, v] : kFloorKeys)
        if (v == key)
            return k;
    return FloorFinish::VinylPlank;
}

unsigned floorFinishColor(FloorFinish f)
{
    switch (f) {
    case FloorFinish::VinylPlank: return 0xb59a7a;
    case FloorFinish::Hardwood: return 0x9c6b3f;
    case FloorFinish::Laminate: return 0xa8875f;
    case FloorFinish::Carpet: return 0xbdb5a8;
    case FloorFinish::Tile: return 0xd8d3ca;
    case FloorFinish::Concrete: return 0xa3a19c;
    }
    return 0xb59a7a;
}

const std::vector<ColorChoice> &wallPaintColors()
{
    static const std::vector<ColorChoice> c = {
        {QStringLiteral("Warm white"), 0xefebe3}, {QStringLiteral("Bright white"), 0xf8f8f6},
        {QStringLiteral("Greige"), 0xd6cfc2},     {QStringLiteral("Light grey"), 0xd5d6d4},
        {QStringLiteral("Soft sage"), 0xc9d1bd},  {QStringLiteral("Pale blue"), 0xc8d6df},
        {QStringLiteral("Warm sand"), 0xe3d3b8},  {QStringLiteral("Charcoal"), 0x4a4b4d},
        {QStringLiteral("Navy"), 0x2f3e55},
    };
    return c;
}

const std::vector<ColorFamily> &paintFamilies()
{
    static const std::vector<ColorFamily> f = {
        {QStringLiteral("Whites and creams"),
         {{QStringLiteral("Pure white"), 0xf6f5f1}, {QStringLiteral("Soft white"), 0xf1eee6},
          {QStringLiteral("Alabaster"), 0xede8dc}, {QStringLiteral("Linen"), 0xe9e2d3},
          {QStringLiteral("Ivory"), 0xf0e8d2}, {QStringLiteral("Buttercream"), 0xeedfb8},
          {QStringLiteral("Parchment"), 0xe4d8be}, {QStringLiteral("Oat"), 0xdccfb5}}},
        {QStringLiteral("Greys and greiges"),
         {{QStringLiteral("Silver mist"), 0xd9dad6}, {QStringLiteral("Warm greige"), 0xd1cbbf},
          {QStringLiteral("Pewter"), 0xb3b1aa}, {QStringLiteral("Mild grey"), 0xbcb7ac},
          {QStringLiteral("Dove"), 0xc7c3bb}, {QStringLiteral("Stone"), 0x9e998f},
          {QStringLiteral("Iron"), 0x4d4b48}, {QStringLiteral("Graphite"), 0x3b3c3e}}},
        {QStringLiteral("Blues"),
         {{QStringLiteral("Sky"), 0xc9dbe6}, {QStringLiteral("Sea glass"), 0xb9d0cc},
          {QStringLiteral("Harbor"), 0x8da7b8}, {QStringLiteral("Denim"), 0x5e7a96},
          {QStringLiteral("Lake"), 0x46677f}, {QStringLiteral("Deep navy"), 0x283447},
          {QStringLiteral("Midnight"), 0x1f2733}, {QStringLiteral("Teal"), 0x3e6b6b}}},
        {QStringLiteral("Greens"),
         {{QStringLiteral("Celery"), 0xd8dcc0}, {QStringLiteral("Sage leaf"), 0xb2bba0},
          {QStringLiteral("Olive"), 0x8b8a5f}, {QStringLiteral("Eucalyptus"), 0x8fa294},
          {QStringLiteral("Fern"), 0x5f7458}, {QStringLiteral("Hunter"), 0x34503c},
          {QStringLiteral("Evergreen"), 0x2d3b33}, {QStringLiteral("Moss"), 0x6b6a45}}},
        {QStringLiteral("Earth tones and reds"),
         {{QStringLiteral("Sand dune"), 0xd8c3a0}, {QStringLiteral("Khaki"), 0xb9a582},
          {QStringLiteral("Clay"), 0xb07a5a}, {QStringLiteral("Terracotta"), 0xa65a3a},
          {QStringLiteral("Rust"), 0x8e4a2e}, {QStringLiteral("Barn red"), 0x8c3b2e},
          {QStringLiteral("Brick"), 0x7a3b2e}, {QStringLiteral("Saddle brown"), 0x6b4a32}}},
        {QStringLiteral("Accents and darks"),
         {{QStringLiteral("Mustard"), 0xc9a13f}, {QStringLiteral("Goldenrod"), 0xd9b256},
          {QStringLiteral("Blush"), 0xe3c4b8}, {QStringLiteral("Plum"), 0x5e3d4f},
          {QStringLiteral("Dark bronze"), 0x4b3a2c}, {QStringLiteral("Espresso"), 0x3a2c24},
          {QStringLiteral("Soft black"), 0x2a2a2a}, {QStringLiteral("Black"), 0x1c1c1c}}},
    };
    return f;
}

QString knownColorName(unsigned rgb)
{
    for (const auto *list : {&wallPaintColors(), &sidingColors(), &trimColors(), &roofColors()})
        for (const ColorChoice &c : *list)
            if (c.rgb == rgb && rgb)
                return c.name;
    for (const ColorFamily &family : paintFamilies())
        for (const ColorChoice &c : family.colors)
            if (c.rgb == rgb)
                return c.name;
    return {};
}

QString wallPaintName(unsigned rgb)
{
    for (const ColorChoice &c : wallPaintColors())
        if (c.rgb == rgb)
            return c.name;
    for (const ColorFamily &family : paintFamilies())
        for (const ColorChoice &c : family.colors)
            if (c.rgb == rgb)
                return c.name;
    return QStringLiteral("colour #%1").arg(rgb, 6, 16, QLatin1Char('0'));
}

std::optional<FloorFinish> usualFloorFor(const QString &name)
{
    const QString n = name.toLower();
    for (const char *wet : {"kitchen", "bath", "laundry", "mud", "powder", "utility", "entry", "foyer"})
        if (n.contains(QLatin1String(wet)))
            return FloorFinish::Tile;
    for (const char *soft : {"bed", "nursery", "den", "office", "family", "bonus"})
        if (n.contains(QLatin1String(soft)))
            return FloorFinish::Carpet;
    if (n.contains(QLatin1String("garage")) || n.contains(QLatin1String("shop")))
        return FloorFinish::Concrete;
    if (n.contains(QLatin1String("living")) || n.contains(QLatin1String("dining")) || n.contains(QLatin1String("hall")))
        return FloorFinish::VinylPlank;
    return std::nullopt;
}

QString roomTypeName(RoomType t)
{
    switch (t) {
    case RoomType::Unset: return QStringLiteral("From the name");
    case RoomType::Living: return QStringLiteral("Living or family room");
    case RoomType::Kitchen: return QStringLiteral("Kitchen");
    case RoomType::Dining: return QStringLiteral("Dining");
    case RoomType::Bedroom: return QStringLiteral("Bedroom");
    case RoomType::Bathroom: return QStringLiteral("Bathroom");
    case RoomType::Laundry: return QStringLiteral("Laundry or mudroom");
    case RoomType::Closet: return QStringLiteral("Closet or pantry");
    case RoomType::Hallway: return QStringLiteral("Hallway");
    case RoomType::Entry: return QStringLiteral("Entry or foyer");
    case RoomType::Office: return QStringLiteral("Office or den");
    case RoomType::Utility: return QStringLiteral("Utility or mechanical");
    case RoomType::Garage: return QStringLiteral("Garage");
    case RoomType::Porch: return QStringLiteral("Porch or sunroom");
    case RoomType::Other: return QStringLiteral("Other");
    }
    return {};
}

const char *roomTypeKey(RoomType t)
{
    switch (t) {
    case RoomType::Unset: return "";
    case RoomType::Living: return "living";
    case RoomType::Kitchen: return "kitchen";
    case RoomType::Dining: return "dining";
    case RoomType::Bedroom: return "bedroom";
    case RoomType::Bathroom: return "bathroom";
    case RoomType::Laundry: return "laundry";
    case RoomType::Closet: return "closet";
    case RoomType::Hallway: return "hallway";
    case RoomType::Entry: return "entry";
    case RoomType::Office: return "office";
    case RoomType::Utility: return "utility";
    case RoomType::Garage: return "garage";
    case RoomType::Porch: return "porch";
    case RoomType::Other: return "other";
    }
    return "";
}

RoomType roomTypeFromKey(const QString &key)
{
    for (int i = 1; i <= int(kLastRoomType); ++i)
        if (key == QLatin1String(roomTypeKey(RoomType(i))))
            return RoomType(i);
    return RoomType::Unset;
}

RoomType roomTypeFromName(const QString &name)
{
    // Asked for every room many times over a redraw: remember the answers.
    thread_local QHash<QString, RoomType> known;
    if (auto it = known.constFind(name); it != known.constEnd())
        return *it;
    if (known.size() > 2000)
        known.clear();
    const RoomType t = roomTypeFromNameUncached(name);
    known.insert(name, t);
    return t;
}

RoomType roomTypeFromNameUncached(const QString &name)
{
    const QString n = name.toLower();
    static const std::pair<const char *, RoomType> words[] = {
        {"garage", RoomType::Garage}, {"carport", RoomType::Garage}, {"shop", RoomType::Garage},
        {"porch", RoomType::Porch}, {"sunroom", RoomType::Porch}, {"patio", RoomType::Porch},
        {"kitchen", RoomType::Kitchen}, {"pantry", RoomType::Closet}, {"closet", RoomType::Closet}, {"wic", RoomType::Closet},
        {"bath", RoomType::Bathroom}, {"powder", RoomType::Bathroom}, {"toilet", RoomType::Bathroom},
        {"laundry", RoomType::Laundry}, {"mud", RoomType::Laundry}, {"bed", RoomType::Bedroom}, {"nursery", RoomType::Bedroom},
        {"suite", RoomType::Bedroom}, {"dining", RoomType::Dining}, {"nook", RoomType::Dining},
        {"living", RoomType::Living}, {"family", RoomType::Living}, {"great", RoomType::Living}, {"bonus", RoomType::Living},
        {"office", RoomType::Office}, {"den", RoomType::Office}, {"study", RoomType::Office},
        {"hall", RoomType::Hallway}, {"entry", RoomType::Entry}, {"foyer", RoomType::Entry},
        {"utility", RoomType::Utility}, {"mechanical", RoomType::Utility}, {"storage", RoomType::Utility},
    };
    for (const auto &[w, t] : words)
        if (n.contains(QLatin1String(w)))
            return t;
    return RoomType::Other;
}

RoomType roomTypeOf(const Room &room)
{
    return room.type == RoomType::Unset ? roomTypeFromName(room.name) : room.type;
}

FloorFinish usualFloorForType(RoomType t)
{
    switch (t) {
    case RoomType::Kitchen:
    case RoomType::Bathroom:
    case RoomType::Laundry:
    case RoomType::Entry:
    case RoomType::Utility: return FloorFinish::Tile;
    case RoomType::Bedroom:
    case RoomType::Office: return FloorFinish::Carpet;
    case RoomType::Garage:
    case RoomType::Porch: return FloorFinish::Concrete;
    default: return FloorFinish::VinylPlank;
    }
}

FinishPattern sidingPattern(SidingKind k)
{
    switch (k) {
    case SidingKind::FiberCementLap: return {units::inches(7), 0, false};
    case SidingKind::VinylLap: return {units::inches(4), 0, false};
    case SidingKind::BoardAndBatten: return {0, units::inches(16), false};
    case SidingKind::CedarShingle: return {units::inches(5), units::inches(8), true};
    case SidingKind::Stucco: return {};
    case SidingKind::Brick: return {units::inches(2.67), units::inches(8), true};
    }
    return {};
}

FinishPattern roofingPattern(RoofingKind k)
{
    switch (k) {
    case RoofingKind::AsphaltShingle: return {units::inches(5.625), units::inches(13.25), true};
    case RoofingKind::StandingSeamMetal: return {0, units::inches(16), false};
    case RoofingKind::ConcreteTile: return {units::inches(13), units::inches(12), false};
    }
    return {};
}

ExteriorTakeoff exteriorTakeoff(const Project &p)
{
    if (p.hasDemolition())
        return exteriorTakeoff(asBuilt(p));
    ExteriorTakeoff t;
    for (const Wall &w : p.walls()) {
        if (w.kind != WallKind::Exterior || w.length() < 1)
            continue;
        // The outside face is longer than the centre line by half a thickness at each joined end.
        double face = w.length() * w.height;
        for (const Opening &o : p.openingsOnWall(w.id)) {
            face -= o.width * o.height;
            t.openingPerimeter += 2 * (o.width + o.height);
        }
        t.wallArea += face;
        if (!p.levels().empty() && w.level == p.levels().front().id)
            t.basePerimeter += w.length();
    }
    // Outside corners: wall ends where two exterior walls meet at an angle that turns outward.
    // Counted from the outline of each floor: convex corners of the outer loop.
    for (const Level &l : p.levels()) {
        const Polygon outline = exteriorOutline(p, l.id);
        if (outline.size() < 3)
            continue;
        const double orient = signedArea(outline) > 0 ? 1.0 : -1.0;
        double height = 0;
        for (const Wall &w : p.walls())
            if (w.level == l.id && w.kind == WallKind::Exterior)
                height = std::max(height, w.height);
        for (size_t i = 0; i < outline.size(); ++i) {
            const Vec2 a = outline[(i + outline.size() - 1) % outline.size()], b = outline[i], c = outline[(i + 1) % outline.size()];
            const double turn = (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
            if (turn * orient > 1e-6) {
                ++t.outsideCorners;
                t.cornerHeight += height;
            }
        }
    }
    const RoofModel roof = buildRoof(p);
    if (roof.valid()) {
        for (size_t i = 0; i < roof.eaves.size(); ++i)
            t.eaveLength += distance(roof.eaves[i], roof.eaves[(i + 1) % roof.eaves.size()]);
        t.soffitArea = std::max(0.0, area(roof.eaves) - area(roof.wallOutline));
    }
    return t;
}

QString wallFinishName(WallFinish f)
{
    switch (f) {
    case WallFinish::Paint: return QStringLiteral("Paint");
    case WallFinish::Shiplap: return QStringLiteral("Shiplap");
    case WallFinish::Beadboard: return QStringLiteral("Beadboard");
    case WallFinish::BoardAndBatten: return QStringLiteral("Board and batten");
    case WallFinish::Tile: return QStringLiteral("Tile");
    }
    return {};
}

QString wallFinishKey(WallFinish f)
{
    switch (f) {
    case WallFinish::Paint: return QStringLiteral("paint");
    case WallFinish::Shiplap: return QStringLiteral("shiplap");
    case WallFinish::Beadboard: return QStringLiteral("beadboard");
    case WallFinish::BoardAndBatten: return QStringLiteral("board-and-batten");
    case WallFinish::Tile: return QStringLiteral("tile");
    }
    return {};
}

WallFinish wallFinishFromKey(const QString &key)
{
    for (WallFinish f : {WallFinish::Shiplap, WallFinish::Beadboard, WallFinish::BoardAndBatten, WallFinish::Tile})
        if (wallFinishKey(f) == key)
            return f;
    return WallFinish::Paint;
}

unsigned wallFinishColor(const WallSide &side)
{
    if (side.finishColor)
        return side.finishColor;
    return side.finish == WallFinish::Tile ? 0xeceae4 : 0xf6f4ee;
}

unsigned wallSidePaint(const WallSide &side, unsigned roomPaint) { return side.color ? side.color : roomPaint; }

int wallSideFacing(const Wall &wall, Vec2 normal)
{
    const Vec2 left = (wall.end - wall.start).normalized().perpendicular();
    return dot(normal, left) >= 0 ? 0 : 1;
}

QString wallSideNote(const WallSide &side, units::System system)
{
    QStringList parts;
    if (side.finish != WallFinish::Paint)
        parts << (side.finishHeight > 0 ? QStringLiteral("%1 to %2").arg(wallFinishName(side.finish), units::formatLength(side.finishHeight, system))
                                        : QStringLiteral("%1, full height").arg(wallFinishName(side.finish)));
    if (side.color && (side.finish == WallFinish::Paint || side.finishHeight > 0))
        parts << (side.finish == WallFinish::Paint ? wallPaintName(side.color) : QStringLiteral("%1 above").arg(wallPaintName(side.color)));
    return parts.join(QStringLiteral(", "));
}

} // namespace hewn
