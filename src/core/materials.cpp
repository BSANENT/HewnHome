#include "materials.h"
#include "builtins.h"
#include "landscape.h"
#include "trussorder.h"
#include "bonusroom.h"

#include "cabinets.h"
#include "ceiling.h"
#include "porch.h"
#include "catalog.h"

#include <set>
#include "remodel.h"

#include "decks.h"
#include "finishes.h"
#include "fixtures.h"
#include "roof.h"
#include "framing.h"
#include "foundation.h"
#include "site.h"
#include "mep.h"
#include "stairs.h"

#include <QLocale>
#include <algorithm>
#include <cmath>
#include <array>
#include <map>
#include <numeric>

namespace hewn {

namespace {

constexpr double kWaste = 1.10;
constexpr double kSqFt = 304.8 * 304.8;  // mm² per square foot
constexpr double kFt = 304.8;
constexpr double kSheet = 32.0;  // sq ft in a 4x8 sheet

double sqft(double mm2) { return mm2 / kSqFt; }
double ft(double mm) { return mm / kFt; }
double up(double x) { return std::ceil(x - 1e-9); }

QString inches(double mm) { return units::formatLength(mm, units::System::Imperial, 8); }

// Door and window sizes are ordered in inches: 32" x 80".
QString bareInches(double mm)
{
    const double eighths = std::round(mm / 25.4 * 8);
    const int whole = int(eighths) / 8, frac = int(eighths) % 8;
    if (!frac)
        return QStringLiteral("%1\"").arg(whole);
    const int g = std::gcd(frac, 8);
    return QStringLiteral("%1 %2/%3\"").arg(whole).arg(frac / g).arg(8 / g);
}

// Precut stud lengths for the usual wall heights (three 1 1/2" plates).
QString studLabel(const QString &size, double wallHeight)
{
    const double h = wallHeight / 25.4;
    if (std::abs(h - 96) < 1)
        return QStringLiteral("%1 studs, 92 5/8\" precut (8' walls)").arg(size);
    if (std::abs(h - 108) < 1)
        return QStringLiteral("%1 studs, 104 5/8\" precut (9' walls)").arg(size);
    if (std::abs(h - 120) < 1)
        return QStringLiteral("%1 studs, 116 5/8\" precut (10' walls)").arg(size);
    const int feet = int(std::ceil(h / 12.0 / 2.0) * 2);  // lumber comes in even lengths
    return QStringLiteral("%1 x %2' studs, cut to %3").arg(size).arg(feet).arg(inches(wallHeight - 3 * 38.1));
}

int joinedEnds(const Project &p, const Wall &w)
{
    int n = 0;
    for (Vec2 end : {w.start, w.end})
        for (const Wall &o : p.walls())
            if (o.id != w.id && o.level == w.level &&
                distance(closestPointOnSegment(end, o.start, o.end), end) < 1.0) {
                ++n;
                break;
            }
    return n;
}

} // namespace

QString formatQuantity(double q)
{
    QLocale en(QLocale::English, QLocale::UnitedStates);
    if (std::abs(q - std::round(q)) < 1e-6)
        return en.toString(qlonglong(std::llround(q)));
    return en.toString(q, 'f', 1);
}

std::vector<MaterialLine> materialsList(const Project &p)
{
    std::vector<MaterialLine> out;
    auto add = [&](const QString &cat, const QString &item, double q, const QString &unit, const QString &note = {}) {
        if (q > 0)
            out.push_back({cat, item, q, unit, note});
    };
    const bool remodel = p.isRemodel();
    auto isNew = [](Phase ph) { return ph == Phase::New; };
    if (!remodel || !p.remodel.keepFoundation)
        addFoundationMaterials(p, out);
    if (remodel)
        addDemolitionMaterials(p, out);
    if (p.site.placed)
        addSiteMaterials(p, out);  // the driveway's length depends on the real lot
    addFlatworkMaterials(p, out);
    addPorchMaterials(p, out);
    addBuiltInMaterials(p, out);
    addLandscapeMaterials(p, out);

    // ---- Walls
    std::map<QString, double> studs;  // label -> count
    double plateLf[2] = {0, 0};       // exterior, interior (feet)
    std::map<QString, double> headerLf;  // header choice -> lin ft, with bearing on the jacks
    double extArea = 0, extOpenings = 0;  // one face of the exterior walls, mm²
    double drywallWalls = 0;
    double extInsulated = 0;
    const double spacing = units::inches(16);

    for (const Wall &w : p.walls()) {
        const double len = w.length();
        if (len < 1)
            continue;
        const bool ext = w.kind == WallKind::Exterior;
        if (w.phase == Phase::Demolish)
            continue;  // counted under Demolition
        if (w.phase == Phase::Existing) {
            // Only new doors and windows cut into it: jacks and a header each.
            for (const Opening &o : p.openingsOnWall(w.id))
                if (isNew(o.phase)) {
                    headerLf[headerFor(p, o)] += ft(o.width + units::inches(4));
                    studs[studLabel(w.thickness >= units::inches(6) ? QStringLiteral("2x6") : QStringLiteral("2x4"), w.height)] += 4;
                }
            continue;
        }
        const QString size = w.thickness >= units::inches(6) ? QStringLiteral("2x6") : QStringLiteral("2x4");
        const auto openings = p.openingsOnWall(w.id);
        double holes = 0;
        int count = int(std::floor(len / spacing)) + 1 + 2 * joinedEnds(p, w);
        for (const Opening &o : openings) {
            holes += o.width * o.height;
            count += 2;  // jack studs; the king studs replace studs at 16"
            headerLf[headerFor(p, o)] += ft(o.width + units::inches(4));
        }
        studs[studLabel(size, w.height)] += count;
        plateLf[ext ? 0 : 1] += 3 * ft(len);  // one bottom plate, two top plates
        const double face = len * w.height;
        if (ext) {
            extArea += face;
            extOpenings += holes;
            extInsulated += face - holes;
            drywallWalls += face - holes;
        } else {
            drywallWalls += 2 * (face - holes);
        }
    }
    const QString framing = QStringLiteral("Framing");
    for (const auto &[label, n] : studs)
        add(framing, label, up(n * kWaste), QStringLiteral("pcs"), QStringLiteral("16\" on centre, with corners, jacks and 10% extra"));
    const QString extSize = p.defaults.exteriorWallThickness >= units::inches(6) ? QStringLiteral("2x6") : QStringLiteral("2x4");
    add(framing, QStringLiteral("%1 x 16' plates, exterior walls").arg(extSize), up(plateLf[0] * kWaste / 16), QStringLiteral("pcs"),
        QStringLiteral("%1 lin ft: one bottom plate and a double top plate").arg(formatQuantity(std::round(plateLf[0]))));
    add(framing, QStringLiteral("2x4 x 16' plates, interior walls"), up(plateLf[1] * kWaste / 16), QStringLiteral("pcs"),
        QStringLiteral("%1 lin ft: one bottom plate and a double top plate").arg(formatQuantity(std::round(plateLf[1]))));
    // Headers: built-up lumber by stock size, engineered and steel beams by the foot.
    std::map<QString, std::pair<double, QStringList>> headerStock;  // stock -> lin ft of pieces, which headers
    for (const auto &[name, lf] : headerLf) {
        const HeaderOption *o = headerOption(name);
        if (!o)
            continue;
        if (*o->stock) {
            auto &[pieces, uses] = headerStock[QString::fromLatin1(o->stock)];
            pieces += lf * o->plies;
            uses << name;
        } else {
            add(framing, QString::fromLatin1(o->material), up(lf * o->plies * 1.05), QStringLiteral("lin ft"),
                QStringLiteral("Headers: %1, %2 lin ft").arg(name, formatQuantity(std::round(lf * 10) / 10)));
        }
    }
    for (const auto &[stock, entry] : headerStock)
        add(framing, QStringLiteral("%1 x 12' header stock").arg(stock), up(entry.first * kWaste / 12), QStringLiteral("pcs"),
            QStringLiteral("Headers: %1").arg(entry.second.join(QStringLiteral(", "))));

    const QString shell = QStringLiteral("Sheathing and insulation");
    const double sheathing = sqft(extArea - extOpenings);
    add(shell, QStringLiteral("7/16\" OSB wall sheathing, 4x8"), up(sheathing * kWaste / kSheet), QStringLiteral("sheets"),
        QStringLiteral("%1 sq ft of exterior wall").arg(formatQuantity(std::round(sheathing))));
    add(shell, QStringLiteral("House wrap, 9' x 100' roll"), up(sheathing * kWaste / 900), QStringLiteral("rolls"));
    add(shell, extSize == QLatin1String("2x6") ? QStringLiteral("R-21 wall insulation batts") : QStringLiteral("R-13 wall insulation batts"),
        up(sqft(extInsulated) * kWaste), QStringLiteral("sq ft"));

    // ---- Rooms: ceilings, floors, trim
    double ceiling = 0, topCeiling = 0, vaultEnds = 0;  // vaultEnds: wall above the wall top under vaults
    const Id top = roofLevel(p);
    const QString floors = QStringLiteral("Flooring");
    std::map<int, double> floorArea;  // sq ft by kind of floor
    std::map<unsigned, double> paintArea;  // sq ft of wall by paint colour
    for (const Room &r : p.rooms()) {
        if (!isNew(r.phase))
            continue;  // an existing room keeps its floor, ceiling and paint
        const double a = r.area();
        const CeilingShape cs = roomCeiling(p, r);
        ceiling += cs.area > 0 ? cs.area : a;
        vaultEnds += cs.endArea;
        if (cs.endArea > 0)
            paintArea[r.wallColor] += sqft(cs.endArea);
        if (r.level == top)
            topCeiling += a;  // insulation sits on the attic floor
        {
            double perimeter = 0;
            for (size_t i = 0; i < r.boundary.size(); ++i)
                perimeter += distance(r.boundary[i], r.boundary[(i + 1) % r.boundary.size()]);
            const Level *lvl = p.level(r.level);
            const double h = lvl && lvl->height > 0 ? std::min(lvl->height, p.defaults.wallHeight) : p.defaults.wallHeight;
            paintArea[r.wallColor] += sqft(perimeter * h) * 0.85;  // less doors and windows, roughly
        }
        const Level *l = p.level(r.level);
        const QString where = p.levels().size() > 1 && l ? QStringLiteral(" (%1)").arg(l->name) : QString();
        const double waste = r.floor == FloorFinish::Tile ? 1.15 : kWaste;  // tile wastes more in cuts
        const double need = sqft(a) * waste;
        QString note;
        switch (r.floor) {
        case FloorFinish::VinylPlank: note = QStringLiteral("%1 boxes of about 20 sq ft").arg(int(up(need / 20))); break;
        case FloorFinish::Laminate: note = QStringLiteral("%1 boxes of about 20 sq ft").arg(int(up(need / 20))); break;
        case FloorFinish::Hardwood: note = QStringLiteral("%1 boxes of about 20 sq ft; let it acclimate a few days").arg(int(up(need / 20))); break;
        case FloorFinish::Carpet: note = QStringLiteral("%1 sq yd").arg(formatQuantity(up(need / 9))); break;
        case FloorFinish::Tile: note = QStringLiteral("Plus 15% for cuts"); break;
        case FloorFinish::Concrete: note = QStringLiteral("Clean and seal"); break;
        }
        add(floors, QStringLiteral("%1, %2%3").arg(floorFinishName(r.floor), r.name.isEmpty() ? QStringLiteral("room") : r.name, where),
            up(need), QStringLiteral("sq ft"), note);
        floorArea[int(r.floor)] += sqft(a);
    }
    // What goes under and with each kind of floor.
    const double tile = floorArea[int(FloorFinish::Tile)], carpet = floorArea[int(FloorFinish::Carpet)];
    const double floating = floorArea[int(FloorFinish::Laminate)] + floorArea[int(FloorFinish::Hardwood)];
    add(floors, QStringLiteral("1/2\" cement board, 3x5"), up(tile * kWaste / 15), QStringLiteral("sheets"), QStringLiteral("Under the tile"));
    add(floors, QStringLiteral("Thinset mortar, 50 lb"), up(tile / 50), QStringLiteral("bags"));
    add(floors, QStringLiteral("Grout, 25 lb"), up(tile / 100), QStringLiteral("bags"));
    add(floors, QStringLiteral("Carpet pad"), up(carpet * kWaste / 9), QStringLiteral("sq yd"));
    add(floors, QStringLiteral("Underlayment, 100 sq ft roll"), up(floating * kWaste / 100), QStringLiteral("rolls"),
        QStringLiteral("Under laminate and hardwood"));
    add(floors, QStringLiteral("Concrete sealer"), up(floorArea[int(FloorFinish::Concrete)] / 250), QStringLiteral("gal"));

    double baseboard = 0;
    for (const Room &r : p.rooms())
        for (size_t i = 0; isNew(r.phase) && i < r.boundary.size(); ++i)
            baseboard += distance(r.boundary[i], r.boundary[(i + 1) % r.boundary.size()]);
    for (const Opening &o : p.openings())
        if (o.kind == OpeningKind::Door && openingBottom(o) <= 0 && isNew(o.phase)) {
            const Wall *w = p.wall(o.wallId);
            baseboard -= o.width * (w && w->kind == WallKind::Interior ? 2 : 1);
        }
    const QString trim = QStringLiteral("Trim");
    add(trim, QStringLiteral("Baseboard, 16' lengths"), up(ft(std::max(0.0, baseboard)) * kWaste / 16), QStringLiteral("pcs"),
        QStringLiteral("%1 lin ft around the rooms, less doorways").arg(formatQuantity(std::round(ft(std::max(0.0, baseboard))))));

    int doorCasings = 0, windowCasings = 0;
    for (const Opening &o : p.openings()) {
        const Wall *w = p.wall(o.wallId);
        if (!isNew(o.phase) || (w && w->phase == Phase::Demolish))
            continue;
        if (o.kind == OpeningKind::Door && o.doorStyle == DoorStyle::Niche)
            continue;  // drywall returns, no casing
        if (o.kind == OpeningKind::Door)
            doorCasings += w && w->kind == WallKind::Interior ? 2 : 1;
        else
            ++windowCasings;
    }
    add(trim, QStringLiteral("Door casing sets"), doorCasings, QStringLiteral("sets"), QStringLiteral("One per side of each door"));
    add(trim, QStringLiteral("Window casing sets"), windowCasings, QStringLiteral("sets"));

    const QString drywall = QStringLiteral("Drywall and paint");
    drywallWalls += vaultEnds;
    const double board = sqft(drywallWalls + ceiling);
    add(drywall, QStringLiteral("1/2\" drywall, 4x8"), up(board * kWaste / kSheet), QStringLiteral("sheets"),
        QStringLiteral("%1 sq ft of walls and %2 sq ft of ceilings")
            .arg(formatQuantity(std::round(sqft(drywallWalls))), formatQuantity(std::round(sqft(ceiling)))));
    add(drywall, QStringLiteral("Joint compound, 4.5 gal box"), up(board / 450), QStringLiteral("boxes"));
    add(drywall, QStringLiteral("Drywall tape, 500' roll"), up(board * 0.37 / 500), QStringLiteral("rolls"));
    add(drywall, QStringLiteral("Primer"), up(board / 300), QStringLiteral("gal"), QStringLiteral("One coat"));
    add(drywall, QStringLiteral("Ceiling paint, flat white"), up(sqft(ceiling) * 2 / 350), QStringLiteral("gal"), QStringLiteral("Two coats"));
    // Wall sides with their own paint, boards or tile: move their area from the room's paint.
    std::map<int, double> wallFinishArea;  // sq ft by WallFinish
    double capRail = 0, battens = 0;        // lin ft
    for (const Wall &w : p.walls()) {
        if (!isNew(w.phase) || (w.sides[0].isDefault() && w.sides[1].isDefault()))
            continue;
        const double len = w.length();
        if (len < 1)
            continue;
        const Vec2 dir = (w.end - w.start) * (1.0 / len);
        double holes = 0;
        for (const Opening &o : p.openingsOnWall(w.id))
            holes += o.width * o.height;
        for (int k = 0; k < 2; ++k) {
            const WallSide &sd = w.sides[k];
            if (sd.isDefault())
                continue;
            const Vec2 n = dir.perpendicular() * (k == 0 ? 1.0 : -1.0);
            const Vec2 at = (w.start + w.end) * 0.5 + n * (w.thickness / 2 + 100);
            const Room *room = nullptr;
            for (const Room &r : p.rooms())
                if (r.level == w.level && isNew(r.phase) && containsPoint(r.boundary, at)) {
                    room = &r;
                    break;
                }
            if (!room)
                continue;  // the outside face
            const double h = w.height > 0 ? w.height : p.defaults.wallHeight;
            const double face = std::max(0.0, sqft(len * h - holes));
            double finished = 0;
            if (sd.finish != WallFinish::Paint) {
                const double fh = sd.finishHeight > 0 ? std::min(sd.finishHeight, h) : h;
                finished = face * fh / h;
                wallFinishArea[int(sd.finish)] += finished;
                if (sd.finishHeight > 0 && sd.finish != WallFinish::Tile)
                    capRail += ft(len);
                if (sd.finish == WallFinish::BoardAndBatten)
                    battens += (std::floor(len / units::inches(16)) + 1) * ft(fh);
            }
            const double painted = face - finished;
            paintArea[room->wallColor] -= face * 0.85;  // what the room's count gave it
            if (painted > 0)
                paintArea[wallSidePaint(sd, room->wallColor)] += painted;
        }
    }
    for (auto it = paintArea.begin(); it != paintArea.end();)
        it = it->second < 1 ? paintArea.erase(it) : std::next(it);
    const QString wallFinishes = QStringLiteral("Wall finishes");
    if (const double a = wallFinishArea[int(WallFinish::Shiplap)]; a > 0)
        add(wallFinishes, QStringLiteral("Shiplap, 1x6 primed pine"), up(a * kWaste / 0.42), QStringLiteral("lin ft"),
            QStringLiteral("%1 sq ft of wall at 5\" exposure").arg(formatQuantity(std::round(a))));
    if (const double a = wallFinishArea[int(WallFinish::Beadboard)]; a > 0)
        add(wallFinishes, QStringLiteral("Beadboard panel, 4x8"), up(a * kWaste / 32), QStringLiteral("sheets"),
            QStringLiteral("%1 sq ft of wall").arg(formatQuantity(std::round(a))));
    if (const double a = wallFinishArea[int(WallFinish::BoardAndBatten)]; a > 0) {
        add(wallFinishes, QStringLiteral("1/4\" smooth panel, 4x8"), up(a * kWaste / 32), QStringLiteral("sheets"),
            QStringLiteral("Behind the battens, or skip it over smooth drywall"));
        add(wallFinishes, QStringLiteral("1x3 primed battens"), up(battens * kWaste), QStringLiteral("lin ft"), QStringLiteral("16\" apart"));
    }
    if (const double a = wallFinishArea[int(WallFinish::Tile)]; a > 0) {
        add(wallFinishes, QStringLiteral("Wall tile"), up(a * 1.12), QStringLiteral("sq ft"), QStringLiteral("Plus 12% for cuts"));
        add(wallFinishes, QStringLiteral("Wall tile mortar, 50 lb"), up(a / 60), QStringLiteral("bags"));
        add(wallFinishes, QStringLiteral("Grout, 25 lb"), up(a / 120), QStringLiteral("bags"));
    }
    if (capRail > 0)
        add(wallFinishes, QStringLiteral("Wainscot cap rail"), up(capRail * kWaste), QStringLiteral("lin ft"));
    if (wallFinishArea[int(WallFinish::Shiplap)] + wallFinishArea[int(WallFinish::Beadboard)] + wallFinishArea[int(WallFinish::BoardAndBatten)] > 0)
        add(wallFinishes, QStringLiteral("Trim paint, semi-gloss"),
            up((wallFinishArea[int(WallFinish::Shiplap)] + wallFinishArea[int(WallFinish::Beadboard)] + wallFinishArea[int(WallFinish::BoardAndBatten)]) * 2 / 350),
            QStringLiteral("gal"), QStringLiteral("Two coats on the boards"));
    for (const auto &[rgb, sqftWall] : paintArea)
        add(drywall, QStringLiteral("Wall paint, %1").arg(wallPaintName(rgb)), up(sqftWall * 2 / 350), QStringLiteral("gal"),
            QStringLiteral("Two coats over %1 sq ft").arg(formatQuantity(std::round(sqftWall))));

    // ---- Doors and windows, grouped by style and size
    std::map<QString, int> openingCounts, doorless;
    for (const Opening &o : p.openings()) {
        const Wall *host = p.wall(o.wallId);
        if (!isNew(o.phase) || (host && host->phase == Phase::Demolish))
            continue;
        const QString size = QStringLiteral("%1 x %2").arg(bareInches(o.width), bareInches(o.height));
        if (o.kind == OpeningKind::Door && isDoorless(o.doorStyle)) {
            ++doorless[QStringLiteral("%1, %2").arg(o.doorStyle == DoorStyle::Niche ? QStringLiteral("Wall niche") : doorStyleName(o.doorStyle), size)];
            continue;
        }
        const QString name = o.kind == OpeningKind::Door ? QStringLiteral("%1 door, %2").arg(doorStyleName(o.doorStyle), size)
                                                         : QStringLiteral("%1 window, %2").arg(windowStyleName(o.windowStyle), size);
        ++openingCounts[name];
    }
    for (const auto &[name, n] : openingCounts)
        add(QStringLiteral("Doors and windows"), name, n, QStringLiteral("pcs"));
    // Openings with no door: jambs (and a stool for a pass-through), or a niche's framing and drywall returns.
    for (const auto &[name, n] : doorless)
        add(trim, name, n, QStringLiteral("pcs"),
            name.startsWith(QLatin1String("Wall niche")) ? QStringLiteral("Blocking, drywall returns and corner bead")
            : name.startsWith(QLatin1String("Pass-through")) ? QStringLiteral("Jamb kit and a stool; casing counted above")
                                                             : QStringLiteral("Jamb kit; casing counted above"));

    // ---- Cabinets, appliances and fixtures, grouped by kind and width
    std::map<std::pair<int, QString>, int> fixtureCounts;
    for (const Fixture &f : p.fixtures()) {
        if (isElectrical(f.kind) || isFurniture(f.kind) || !isNew(f.phase) || isClosetFitting(f.kind) || isFireplace(f.kind) || isBuiltIn(f.kind))
            continue;  // closets, fireplaces and built-ins: see addBuiltInMaterials
        const FixtureSpec &spec = fixtureSpec(f.kind);
        const QString name = f.kind == FixtureKind::Toilet || f.kind == FixtureKind::WallHungToilet || f.kind == FixtureKind::Bidet || f.kind == FixtureKind::PaperHolder ? spec.name
                                                             : QStringLiteral("%1, %2 wide").arg(spec.name, bareInches(f.width));
        ++fixtureCounts[{int(f.kind), name}];
    }
    for (const auto &[key, n] : fixtureCounts)
        add(QStringLiteral("Cabinets and fixtures"), key.second, n, QStringLiteral("pcs"));
    // Countertops by material, vanity tops, backsplash and cabinet trim.
    {
        const QString cab = QStringLiteral("Cabinets and fixtures");
        std::map<int, double> counterLf, vanityLf;
        std::map<int, int> materialUse;
        double splashLf = 0, tileSqFt = 0, crownLf = 0, railLf = 0, scribeLf = 0, toeLf = 0;
        int panels[3] = {0, 0, 0};  // base, wall, tall
        for (const Fixture &f : p.fixtures()) {
            if (!isNew(f.phase))
                continue;
            if (f.kind == FixtureKind::Dishwasher)
                counterLf[-1] += ft(f.width);
            if (!isCabinet(f.kind))
                continue;
            const CabinetShape shape = cabinetShape(f);
            const CabinetSides sides = cabinetSides(p, f);
            const bool vanity = f.kind == FixtureKind::Vanity || f.kind == FixtureKind::DoubleVanity || f.kind == FixtureKind::VanityDrawers;
            if (hasCountertop(f.kind)) {
                const double run = f.kind == FixtureKind::LazySusanBase ? f.width + f.depth - units::inches(25) : f.width;
                (vanity ? vanityLf : counterLf)[int(f.counter)] += ft(run);
                ++materialUse[int(f.counter)];
                if (f.kind != FixtureKind::Island) {
                    if (f.backsplash == Backsplash::Short)
                        splashLf += ft(run);
                    else if (f.backsplash == Backsplash::FullHeight)
                        tileSqFt += ft(run) * ft(backsplashTop(p, f) - f.elevation - f.height);
                }
            }
            for (int side = 0; side < 2; ++side) {
                if (sides.panel[side])
                    ++panels[isWallHung(f.kind) ? 1 : shape.counter.empty() && f.height > units::inches(60) ? 2 : 0];
                if (sides.wall[side] && !shape.faces.empty())
                    scribeLf += ft(shape.bodyTop - shape.toe);
            }
            const double exposedDepth = (sides.exposed[0] ? f.depth : 0) + (sides.exposed[1] ? f.depth : 0);
            if (f.crown && takesCrown(f.kind))
                crownLf += ft(f.width + exposedDepth);
            if (f.lightRail && isWallHung(f.kind))
                railLf += ft(f.width + exposedDepth);
            if (shape.toe > 0)
                toeLf += ft(f.width + (sides.panel[0] || !sides.exposed[0] ? 0 : f.depth) + (sides.panel[1] || !sides.exposed[1] ? 0 : f.depth));
        }
        // The dishwasher is under whichever top is used most.
        if (counterLf.count(-1)) {
            int most = int(CounterKind::Quartz), uses = -1;
            for (const auto &[k, n] : materialUse)
                if (n > uses)
                    most = k, uses = n;
            counterLf[most] += counterLf[-1];
            counterLf.erase(-1);
        }
        for (const auto &[k, lf] : counterLf)
            add(cab, QStringLiteral("Countertop, %1").arg(counterName(CounterKind(k)).toLower()), std::round(lf * 10) / 10, QStringLiteral("lin ft"),
                QStringLiteral("Over base cabinets, the dishwasher and the island"));
        for (const auto &[k, lf] : vanityLf)
            add(cab, QStringLiteral("Vanity top, %1").arg(counterName(CounterKind(k)).toLower()), std::round(lf * 10) / 10, QStringLiteral("lin ft"));
        add(cab, QStringLiteral("4\" backsplash"), std::round(splashLf * 10) / 10, QStringLiteral("lin ft"), QStringLiteral("Of the countertop material"));
        // What the fabricator quotes: area by material and edge, finished edge and cutouts.
        {
            std::map<std::pair<int, int>, std::array<double, 3>> fab;  // (material, edge) -> sq ft, edge lf, sinks
            for (const CountertopPiece &c : countertopTakeoff(p)) {
                auto &v = fab[{int(c.material), int(c.edge)}];
                v[0] += c.area / (304.8 * 304.8);
                v[1] += ft(c.finishedEdge);
                v[2] += c.sinkCutouts;
            }
            for (const auto &[key, v] : fab)
                add(cab, QStringLiteral("Countertop fabrication, %1").arg(counterName(CounterKind(key.first)).toLower()), std::ceil(v[0]), QStringLiteral("sq ft"),
                    QStringLiteral("%1 edge, %2 lin ft finished; %3 sink cutouts").arg(counterEdgeName(CounterEdge(key.second)).toLower()).arg(std::round(v[1])).arg(v[2]));
        }
        add(cab, QStringLiteral("Backsplash tile"), std::ceil(tileSqFt * 1.1), QStringLiteral("sq ft"), QStringLiteral("Up to the wall cabinets, 10% waste"));
        static const char *panelNames[] = {"Finished end panel, base", "Finished end panel, wall", "Finished end panel, tall"};
        for (int i = 0; i < 3; ++i)
            add(cab, QString::fromLatin1(panelNames[i]), panels[i], QStringLiteral("pcs"));
        auto sticks = [](double lf) { return std::ceil(lf * 1.1 / 8); };  // 8' lengths, 10% waste
        add(cab, QStringLiteral("Crown molding, 8'"), sticks(crownLf), QStringLiteral("pcs"), QStringLiteral("Over the wall and tall cabinets"));
        add(cab, QStringLiteral("Light rail molding, 8'"), sticks(railLf), QStringLiteral("pcs"), QStringLiteral("Under the wall cabinets"));
        add(cab, QStringLiteral("Scribe molding, 8'"), sticks(scribeLf), QStringLiteral("pcs"), QStringLiteral("Where cabinets meet a wall"));
        add(cab, QStringLiteral("Toe kick skin, 8'"), sticks(toeLf), QStringLiteral("pcs"));
    }

    // ---- Decks and porches
    const QString deckCat = QStringLiteral("Decks and porches");
    auto stock = [](double mm) {  // the shortest common length that covers mm, in feet
        for (int f : {8, 10, 12, 14, 16, 20})
            if (ft(mm) <= f + 1e-6)
                return f;
        return 20;
    };
    double deckArea = 0, boardsLf = 0, ledgerLf = 0, rimLf = 0, beamLf = 0, railLf = 0;
    int hangers = 0, footings = 0, balusters = 0, railPosts = 0;
    std::map<int, int> joistStock, postStock;
    for (const Deck &d : p.decks()) {
        if (d.flatwork())
            continue;  // see addFlatworkMaterials
        const DeckFraming f = deckFraming(p, d);
        const double a = sqft(d.area());
        deckArea += a;
        boardsLf += a * 12.0 / 5.75;  // 5 1/2" boards with a 1/4" gap
        joistStock[stock(f.width)] += f.joists;
        ledgerLf += ft(f.ledger);
        rimLf += ft(f.rim);
        beamLf += 2 * f.beamRows * ft(f.length);  // doubled
        if (f.ledger > 0)
            hangers += f.joists;
        postStock[std::max(8, stock(f.postLength))] += f.posts;
        footings += f.posts;
        railLf += ft(f.railing);
        balusters += int(std::ceil(f.railing / units::inches(5.5)));
        for (size_t i = 0; i < d.boundary.size(); ++i)
            if (d.railing && !deckEdgeAgainstHouse(p, d, i))
                railPosts += int(std::ceil(distance(d.boundary[i], d.boundary[(i + 1) % d.boundary.size()]) / units::feet(6)));
    }
    if (deckArea > 0) {
        add(deckCat, QStringLiteral("5/4x6 x 16' deck boards"), up(boardsLf * kWaste / 16), QStringLiteral("pcs"),
            QStringLiteral("%1 sq ft of deck, with 10% extra").arg(formatQuantity(std::round(deckArea))));
        for (const auto &[len, n] : joistStock)
            add(deckCat, QStringLiteral("2x8 x %1' joists, treated").arg(len), n, QStringLiteral("pcs"), QStringLiteral("16\" on centre"));
        add(deckCat, QStringLiteral("2x8 x 16' rim and ledger, treated"), up((ledgerLf + rimLf) * kWaste / 16), QStringLiteral("pcs"));
        add(deckCat, QStringLiteral("2x10 x 16' beam stock, treated"), up(beamLf / 16), QStringLiteral("pcs"), QStringLiteral("Doubled beams"));
        for (const auto &[len, n] : postStock)
            add(deckCat, QStringLiteral("6x6 x %1' posts, treated").arg(len), n, QStringLiteral("pcs"));
        add(deckCat, QStringLiteral("Concrete footings, 12\" round"), footings, QStringLiteral("pcs"), QStringLiteral("About three 80 lb bags each"));
        add(deckCat, QStringLiteral("2x8 joist hangers"), hangers, QStringLiteral("pcs"));
        add(deckCat, QStringLiteral("1/2\" ledger lag screws or LedgerLOKs"), up(ledgerLf * 12 / 16) * 2, QStringLiteral("pcs"),
            QStringLiteral("Two every 16\", with flashing over the ledger"));
        add(deckCat, QStringLiteral("Deck screws, 5 lb box"), up(deckArea / 100), QStringLiteral("boxes"));
        if (railLf > 0) {
            add(deckCat, QStringLiteral("4x4 x 4' railing posts, treated"), railPosts + 1, QStringLiteral("pcs"));
            add(deckCat, QStringLiteral("2x4 x 12' rails"), up(railLf * 2 * kWaste / 12), QStringLiteral("pcs"), QStringLiteral("Top and bottom rails"));
            add(deckCat, QStringLiteral("2x6 x 12' rail cap"), up(railLf * kWaste / 12), QStringLiteral("pcs"));
            add(deckCat, QStringLiteral("2x2 x 36\" balusters"), balusters, QStringLiteral("pcs"), QStringLiteral("Under 4\" apart"));
        }
    }

    // ---- Electrical: devices, and the boxes they mount in
    const QString elecCat = QStringLiteral("Electrical");
    std::map<std::pair<int, QString>, int> deviceCounts;
    int wallBoxes = 0, ceilingBoxes = 0, fanBoxes = 0;
    for (const Fixture &f : p.fixtures()) {
        if (!isElectrical(f.kind) || !isNew(f.phase))
            continue;
        const FixtureSpec &spec = fixtureSpec(f.kind);
        const QString name = f.kind == FixtureKind::CeilingFan ? QStringLiteral("%1, %2").arg(spec.name, bareInches(f.width))
                                                               : spec.name;
        ++deviceCounts[{int(f.kind), name}];
        switch (f.kind) {
        case FixtureKind::Outlet:
        case FixtureKind::GfciOutlet:
        case FixtureKind::Switch:
        case FixtureKind::ThreeWaySwitch:
        case FixtureKind::WallLight: ++wallBoxes; break;
        case FixtureKind::CeilingLight:
        case FixtureKind::SmokeAlarm: ++ceilingBoxes; break;
        case FixtureKind::CeilingFan: ++fanBoxes; break;
        default: break;  // recessed lights and bath fans bring their own housing
        }
    }
    for (const auto &[key, n] : deviceCounts)
        add(elecCat, key.second, n, QStringLiteral("pcs"));
    if (wallBoxes)
        add(elecCat, QStringLiteral("Single-gang wall box"), wallBoxes, QStringLiteral("pcs"),
            QStringLiteral("One per outlet, switch and wall light; gang switches together as needed"));
    if (ceilingBoxes)
        add(elecCat, QStringLiteral("Round ceiling box"), ceilingBoxes, QStringLiteral("pcs"));
    if (fanBoxes)
        add(elecCat, QStringLiteral("Fan-rated ceiling box"), fanBoxes, QStringLiteral("pcs"));
    if (wallBoxes)
        add(elecCat, QStringLiteral("Cover plate"), wallBoxes, QStringLiteral("pcs"));

    if (remodel) {
        // Pipes and ducts for the new fixtures and rooms only.
        Project mepWork = asBuilt(p);
        for (const Fixture &f : p.fixtures())
            if (f.phase == Phase::Existing)
                mepWork.removeFixture(f.id);
        for (const Room &r : p.rooms())
            if (r.phase == Phase::Existing)
                mepWork.removeRoom(r.id);
        addMepMaterials(mepWork, out);
    } else {
        addMepMaterials(p, out);
    }

    // ---- Stairs
    const QString stairCat = QStringLiteral("Stairs");
    for (const Stair &s : p.stairs()) {
        const StairLayout l = layoutStair(p, s);
        const Level *lvl = p.level(s.level);
        const QString from = lvl ? lvl->name : QString();
        const int stringers = int(std::ceil(s.width / units::inches(16))) + 1;
        const double run = l.tread * (l.risers - 1);
        const double stringerLen = std::hypot(run, l.rise) + units::feet(1);
        add(stairCat, QStringLiteral("2x12 x %1' stringers (%2)").arg(int(std::ceil(ft(stringerLen) / 2) * 2)).arg(from), stringers,
            QStringLiteral("pcs"),
            QStringLiteral("%1 risers of %2, %3 treads of %4").arg(l.risers).arg(inches(l.riser)).arg(l.risers - 1).arg(inches(l.tread)));
        add(stairCat, QStringLiteral("Treads, %1 wide (%2)").arg(inches(s.width), from), l.risers - 1, QStringLiteral("pcs"));
        add(stairCat, QStringLiteral("Riser boards, %1 wide (%2)").arg(inches(s.width), from), l.risers, QStringLiteral("pcs"));
        const StairOpening hole = stairOpening(p, s);
        if (!hole.pieces.empty()) {
            const Level *upper = p.level(hole.level);
            const QString at = upper ? upper->name : QString();
            double holeArea = 0.0;
            for (const Polygon &piece : hole.pieces)
                holeArea += area(piece);
            add(stairCat, QStringLiteral("Doubled header and trimmer joists (%1 stair opening)").arg(at), 4,
                QStringLiteral("pcs"), QStringLiteral("frames a %1 sq ft opening").arg(formatQuantity(std::round(sqft(holeArea)))));
            if (hole.guardLength() > 0) {
                const double guardFt = ft(hole.guardLength());
                add(stairCat, QStringLiteral("Guard rail, 36\" high (%1 stair opening)").arg(at), up(guardFt), QStringLiteral("ft"),
                    QStringLiteral("balusters under 4\" apart"));
                add(stairCat, QStringLiteral("Balusters (%1 stair opening)").arg(at), up(guardFt * 12.0 / 5.5), QStringLiteral("pcs"));
            }
        }
    }

    // ---- Siding and trim
    {
        const QString cat = QStringLiteral("Siding and trim");
        ExteriorTakeoff t = exteriorTakeoff(p);
        if (remodel && p.remodel.keepSiding) {
            // Side only the new exterior walls; scale the takeoff by their share of the wall area.
            double all = 0, fresh = 0;
            for (const Wall &w : p.walls())
                if (w.kind == WallKind::Exterior && w.phase != Phase::Demolish) {
                    all += w.length() * w.height;
                    if (isNew(w.phase))
                        fresh += w.length() * w.height;
                }
            const double share = all > 0 ? fresh / all : 0.0;
            t.wallArea *= share;
            t.openingPerimeter *= share;
            t.outsideCorners = int(std::round(t.outsideCorners * share));
            t.cornerHeight *= share;
            t.basePerimeter *= share;
        }
        if (remodel && p.remodel.keepRoof) {
            t.eaveLength = 0;  // fascia, soffit and gutters stay with the roof
            t.soffitArea = 0;
        }
        const double wall = sqft(t.wallArea);
        const QString colour = QStringLiteral("%1 sq ft of exterior wall").arg(formatQuantity(std::round(wall)));
        const CatalogProduct *product = sidingProduct(p.exterior);
        if (wall > 0 && product && product->coverage > 0) {
            // The chosen product, counted by its own coverage, then the usual extras for its kind below.
            QString colourNote = productColorName(product, p.exterior.sidingColor);
            colourNote = colourNote.isEmpty() ? QString() : colourNote + QStringLiteral(". ");
            add(cat, product->displayName(), up(wall * kWaste / product->coverage), product->unit,
                colourNote + colour + QStringLiteral(", ") + product->note);
            if (product->siding == SidingKind::BoardAndBatten && product->boardSpacing >= units::inches(12))
                add(cat, QStringLiteral("Battens, 1x3 or 5/4 x 2 1/2, 12'"),
                    up(wall * kWaste / (ft(product->boardSpacing) * 12)), QStringLiteral("pcs"), QStringLiteral("One at each panel groove line"));
            add(cat, QStringLiteral("Siding nails, 2 1/4\" stainless or as the maker calls for, 5 lb"), up(wall / 500), QStringLiteral("boxes"));
        } else if (wall > 0) {
            switch (p.exterior.siding) {
            case SidingKind::FiberCementLap:
                add(cat, QStringLiteral("Fiber cement lap siding, 8 1/4\" x 12' planks"), up(wall * kWaste / 7.0), QStringLiteral("pcs"),
                    colour + QStringLiteral(", 7\" exposure covers 7 sq ft a plank"));
                add(cat, QStringLiteral("Siding nails, 2 1/4\" stainless, 5 lb"), up(wall / 500), QStringLiteral("boxes"));
                break;
            case SidingKind::VinylLap:
                add(cat, QStringLiteral("Vinyl siding, double 4\", squares"), up(wall * kWaste / 100), QStringLiteral("squares"), colour);
                add(cat, QStringLiteral("Vinyl starter strip, 12'"), up(ft(t.basePerimeter) * kWaste / 12), QStringLiteral("pcs"));
                add(cat, QStringLiteral("J-channel, 12'"), up(ft(t.openingPerimeter) * kWaste / 12), QStringLiteral("pcs"),
                    QStringLiteral("Around doors and windows"));
                add(cat, QStringLiteral("Outside corner posts, 10'"), t.outsideCorners * int(std::ceil(ft(t.cornerHeight / std::max(1, t.outsideCorners)) / 10)), QStringLiteral("pcs"));
                break;
            case SidingKind::BoardAndBatten:
                add(cat, QStringLiteral("1x10 boards, 10'"), up(wall * kWaste / (9.25 / 12 * 10)), QStringLiteral("pcs"), colour);
                add(cat, QStringLiteral("1x3 battens, 10'"), up(wall * kWaste / (9.25 / 12 * 10)), QStringLiteral("pcs"));
                break;
            case SidingKind::CedarShingle:
                add(cat, QStringLiteral("Cedar shingles, bundles"), up(wall * kWaste / 25), QStringLiteral("bundles"),
                    colour + QStringLiteral(", 25 sq ft a bundle at 7 1/2\" exposure"));
                break;
            case SidingKind::Stucco:
                add(cat, QStringLiteral("Stucco, three-coat, sq yd"), up(wall * kWaste / 9), QStringLiteral("sq yd"), colour);
                add(cat, QStringLiteral("Metal lath, 27\" x 8' sheets"), up(wall * kWaste / 18), QStringLiteral("sheets"));
                add(cat, QStringLiteral("Weep screed, 10'"), up(ft(t.basePerimeter) * kWaste / 10), QStringLiteral("pcs"), QStringLiteral("Along the bottom of the walls"));
                break;
            case SidingKind::Brick:
                add(cat, QStringLiteral("Modular brick"), up(wall * 6.75 * kWaste), QStringLiteral("pcs"), colour + QStringLiteral(", 6.75 bricks a sq ft"));
                add(cat, QStringLiteral("Mortar, 80 lb bags"), up(wall / 30), QStringLiteral("bags"));
                add(cat, QStringLiteral("Brick ties"), up(wall / 2.67), QStringLiteral("pcs"), QStringLiteral("One every 2.67 sq ft"));
                add(cat, QStringLiteral("Steel lintels over openings, lin ft"), up(ft(t.openingPerimeter) / 4), QStringLiteral("lin ft"));
                break;
            }
            if (p.exterior.siding != SidingKind::VinylLap && p.exterior.siding != SidingKind::Brick) {
                add(cat, QStringLiteral("1x4 casing trim, 12'"), up(ft(t.openingPerimeter) * kWaste / 12), QStringLiteral("pcs"),
                    QStringLiteral("Around doors and windows"));
                add(cat, QStringLiteral("1x4 corner boards, 10'"), up(2 * ft(t.cornerHeight) / 10), QStringLiteral("pcs"),
                    QStringLiteral("%1 outside corners, two boards each").arg(t.outsideCorners));
            }
            if (p.exterior.siding != SidingKind::VinylLap && p.exterior.siding != SidingKind::Brick) {
                add(cat, QStringLiteral("Exterior paint, siding and trim"), up(wall * 2 / 300), QStringLiteral("gal"),
                    QStringLiteral("Two coats at 300 sq ft a gallon"));
            }
        }
        if (t.eaveLength > 0) {
            add(cat, QStringLiteral("1x6 fascia board, 16'"), up(ft(t.eaveLength) * kWaste / 16), QStringLiteral("pcs"));
            add(cat, QStringLiteral("Vented soffit panels"), up(sqft(t.soffitArea) * kWaste), QStringLiteral("sq ft"));
            if (!p.roof.gutters || !p.roof.enabled)  // sized with the roof below when it has them
                add(cat, QStringLiteral("Gutters, lin ft"), up(ft(t.eaveLength)), QStringLiteral("lin ft"),
                    QStringLiteral("Plus a downspout every 35 feet: %1").arg(std::max(2, int(std::ceil(ft(t.eaveLength) / 35)))));
        }
    }

    // ---- Roof
    const RoofModel roof = remodel && p.remodel.keepRoof ? RoofModel{} : buildRoof(p);
    if (roof.valid() && !roof.gutters.empty()) {
        // Gutters as sized: by size, with their downspouts and fittings.
        const QString cat = QStringLiteral("Gutters and downspouts");
        std::map<QString, double> bySize;
        for (const RoofModel::GutterRun &g : roof.gutters)
            bySize[g.size] += ft(g.length());
        for (const auto &[size, lf] : bySize)
            add(cat, QStringLiteral("Gutters, %1 seamless aluminum").arg(size), up(lf * 1.05), QStringLiteral("lin ft"),
                QStringLiteral("Hidden hangers every 24\"; pitch 1/16\" per foot to the downspouts"));
        std::map<QString, std::pair<int, int>> spouts;  // size -> (downspouts, 10' lengths)
        for (const RoofModel::Downspout &d : roof.downspouts) {
            auto &[n, lengths] = spouts[d.size];
            ++n;
            lengths += int(std::ceil((d.zTop - d.zBottom) / units::feet(10)));
        }
        for (const auto &[size, nl] : spouts) {
            add(cat, QStringLiteral("Downspouts, %1, 10' lengths").arg(size), nl.second, QStringLiteral("pcs"),
                QStringLiteral("%1 downspouts").arg(nl.first));
            add(cat, QStringLiteral("Gutter elbows, %1").arg(size), 3 * nl.first, QStringLiteral("pcs"),
                QStringLiteral("Two at the offset to the wall, one kick-out at the foot"));
        }
        add(cat, QStringLiteral("Gutter outlets"), double(roof.downspouts.size()), QStringLiteral("pcs"));
        add(cat, QStringLiteral("Gutter end caps"), 2.0 * roof.gutters.size(), QStringLiteral("pcs"));
        add(cat, QStringLiteral("Splash blocks"), double(roof.downspouts.size()), QStringLiteral("pcs"),
            QStringLiteral("Or tie into a drain line away from the foundation"));
    }
    if (roof.valid()) {
        const QString cat = QStringLiteral("Roofing");
        const double roofArea = sqft(roof.surfaceArea());
        const double squares = roofArea / 100 * kWaste;
        double creases = 0;
        for (double l : roof.lineLengths)
            creases += ft(l);
        double eaves = 0;
        for (size_t i = 0; i < roof.eaves.size(); ++i)
            eaves += ft(distance(roof.eaves[i], roof.eaves[(i + 1) % roof.eaves.size()]));
        // ---- Roof framing: trusses from the truss maker, or rafters cut on site.
        {
            const QString rf = QStringLiteral("Roof framing");
            const std::vector<RoofMember> members = roofMembers(roof, p.roof.framing);
            const std::vector<RoofLineKind> kinds = roofLineKinds(roof);
            double ridgeLf = 0, hipLf = 0, valleyLf = 0;
            for (size_t i = 0; i < kinds.size() && i < roof.lineLengths.size(); ++i)
                (kinds[i] == RoofLineKind::Ridge ? ridgeLf : kinds[i] == RoofLineKind::Hip ? hipLf : valleyLf) += ft(roof.lineLengths[i]);
            auto stock = [](double feet) {
                for (int s : {8, 10, 12, 14, 16, 18, 20})
                    if (feet <= s)
                        return s;
                return 2 * int(std::ceil(feet / 2));
            };
            const OverheadFraming over = overheadFraming(p, roof.level);
            const double spanFt = std::max(1.0, std::round(ft(over.span)));
            double gableLf = 0, gableArea = 0, gableRise = 0;
            for (const RoofModel::GableWall &g : roof.gableWalls) {
                gableLf += ft(g.length);
                gableArea += sqft(g.area);
                gableRise = std::max(gableRise, ft(g.rise));
            }
            // Gable overhangs: barge rafters on lookouts every 24".
            {
                const std::vector<RoofRake> rakes = roofRakes(roof);
                double bargeLf = 0;
                int lookouts = 0;
                for (const RoofRake &r : rakes) {
                    const double len = distance(r.lowOut, r.highOut);
                    bargeLf += ft(len);
                    lookouts += std::max(0, int(std::ceil((len - units::inches(18)) / units::inches(24))));
                }
                if (!rakes.empty()) {
                    const double reach = ft(roof.overhang + roofMemberSpacing(p.roof.framing));
                    add(rf, QStringLiteral("2x6 x 16' barge rafters"), up(bargeLf * kWaste / 16), QStringLiteral("pcs"),
                        QStringLiteral("Along each rake, %1 lin ft").arg(formatQuantity(std::round(bargeLf))));
                    add(rf, QStringLiteral("2x4 x %1' gable lookouts").arg(stock(reach)), up(lookouts / std::max(1.0, std::floor(stock(reach) / std::max(0.5, reach)))),
                        QStringLiteral("pcs"),
                        p.roof.framing == RoofFraming::Trusses
                            ? QStringLiteral("%1 lookouts at 24\" o.c., flat in the roof plane over the dropped gable truss").arg(lookouts)
                            : QStringLiteral("%1 blocks at 24\" o.c. between the gable rafter and the barge").arg(lookouts));
                }
            }
            // Bird box or hip return at the foot of each rake.
            if (p.roof.eaveReturn != EaveReturn::Flush) {
                const std::vector<EaveReturnFrame> frames = eaveReturnFraming(roof, p.roof.eaveReturn);
                std::map<QString, double> byPart;
                for (const EaveReturnFrame &f : frames)
                    for (const EaveReturnFrame::Piece &pc : f.pieces)
                        byPart[pc.part] += ft(pc.length());
                const QString what = p.roof.eaveReturn == EaveReturn::BirdBox ? QStringLiteral("bird boxes") : QStringLiteral("hip returns");
                for (const auto &[part, lf] : byPart) {
                    const bool wide = part == QLatin1String("Sub-fascia");
                    add(rf, QStringLiteral("%1 x 8' %2 (%3)").arg(wide ? QStringLiteral("2x6") : QStringLiteral("2x4"), part.toLower(), what),
                        up(lf * 1.25 / 8), QStringLiteral("pcs"),
                        QStringLiteral("%1 lin ft over %2 %3").arg(formatQuantity(std::round(lf))).arg(frames.size()).arg(what));
                }
            }
            int ties = 0;
            if (p.roof.framing == RoofFraming::Trusses) {
                // One truss per line of members across the house.
                std::set<std::pair<long, long>> lines;
                for (const RoofMember &m : members) {
                    Vec2 d = (m.a - m.b).normalized();
                    if (d.x < -1e-6 || (std::abs(d.x) <= 1e-6 && d.y < 0))
                        d = d * -1.0;
                    const Vec2 across = d.perpendicular();
                    lines.insert({std::lround(std::atan2(d.y, d.x) * 100), std::lround(dot(m.a, across) / 50.0)});
                }
                int trusses = int(lines.size());
                ties = 2 * trusses;
                // The truss order, when it can be made, lists the trusses by mark.
                const TrussOrder order = trussOrder(p);
                // A bonus room: room-in-attic trusses over its length, ordered as their own set.
                if (bonusRoomLevel(p)) {
                    const BonusRoomLayout b = bonusRoomLayout(p);
                    if (b.valid) {
                        const int attic = std::max(1, int(std::floor(b.length() / roofMemberSpacing(RoofFraming::Trusses))) + 1);
                        trusses = std::max(0, trusses - attic);
                        if (!order.valid)
                        add(rf, QStringLiteral("Room-in-attic trusses, %1' span, %2 in 12, %3 room").arg(spanFt).arg(p.roof.pitch)
                                    .arg(units::formatLength(b.width, units::System::Imperial)),
                            attic, QStringLiteral("pcs"),
                            QStringLiteral("24\" o.c.; 2x12 bottom chord floor, %1 knee walls, %2 ceiling; by the truss maker")
                                .arg(units::formatLength(b.kneeHeight, units::System::Imperial),
                                     units::formatLength(b.ceiling, units::System::Imperial)));
                        add(rf, QStringLiteral("3/4\" T&G floor sheathing, 4x8 (bonus room)"), std::ceil(b.area / (units::feet(4) * units::feet(8)) * 1.1),
                            QStringLiteral("sheets"), QStringLiteral("Glued and screwed to the truss bottom chords"));
                    }
                }
                if (order.valid) {
                    for (const TrussRow &r : order.rows) {
                        QString pitch = QStringLiteral("%1 in 12").arg(r.pitchLeft);
                        if (r.pitchRight > 0 && r.pitchRight != r.pitchLeft)
                            pitch += QStringLiteral(" / %1 in 12").arg(r.pitchRight);
                        add(rf, QStringLiteral("Truss %1: %2, %3 span, %4%5").arg(r.mark, trussTypeName(r.type).toLower(),
                                                                               units::formatLength(r.span, units::System::Imperial), pitch,
                                                                               r.plies > 1 ? QStringLiteral(", %1-ply").arg(r.plies) : QString()),
                            r.quantity, QStringLiteral("pcs"), r.notes.isEmpty() ? QStringLiteral("By the truss maker; see the truss order") : r.notes);
                    }
                } else {
                add(rf, QStringLiteral("Roof trusses, %1' span, %2 in 12").arg(spanFt).arg(p.roof.pitch), trusses, QStringLiteral("pcs"),
                    hipLf > 0 ? QStringLiteral("24\" o.c., including the hip set (girder, step-down and jack trusses); by the truss maker")
                              : QStringLiteral("24\" o.c.; by the truss maker"));
                }
                if (!order.valid && !roof.gableWalls.empty())
                    add(rf, QStringLiteral("Gable-end trusses, %1' span, %2 in 12").arg(spanFt).arg(p.roof.pitch),
                        double(roof.gableWalls.size()), QStringLiteral("pcs"),
                        QStringLiteral("Set flush with the outside of the wall below; studs at 16\" for sheathing and siding"));
                const bool valleySets = std::any_of(order.rows.begin(), order.rows.end(), [](const TrussRow &r) { return r.type == TrussRow::Type::Valley; });
                if (valleyLf > 0 && !valleySets)
                    add(rf, QStringLiteral("2x6 x 16' valley framing"), up(valleyLf * 2 * kWaste / 16), QStringLiteral("pcs"),
                        QStringLiteral("Overframing where wings meet, %1 lin ft of valley").arg(formatQuantity(std::round(valleyLf))));
                add(rf, QStringLiteral("2x4 x 16' truss bracing"), up(ridgeLf * 3 * kWaste / 16) + 2, QStringLiteral("pcs"),
                    QStringLiteral("Lateral and diagonal bracing per the truss maker's drawings"));
            } else {
                double maxRun = 0;
                std::map<int, int> byLength;
                for (const RoofMember &m : members) {
                    maxRun = std::max(maxRun, distance(m.a, m.b));
                    ++byLength[stock(ft(m.length) + 0.5)];
                }
                const QString size = rafterSize(maxRun - roof.overhang);  // the overhang is past the bearing
                static const QStringList sizes{QStringLiteral("2x6"), QStringLiteral("2x8"), QStringLiteral("2x10"), QStringLiteral("2x12"), QStringLiteral("2x12")};
                const QString upSize = sizes[std::min<int>(sizes.size() - 1, sizes.indexOf(size) + 1)];
                for (const auto &[len, n] : byLength)
                    add(rf, QStringLiteral("%1 x %2' rafters").arg(size).arg(len), up(n * 1.05), QStringLiteral("pcs"),
                        QStringLiteral("16\" o.c., %1 in 12, birdsmouth on the top plate").arg(p.roof.pitch));
                if (ridgeLf > 0)
                    add(rf, QStringLiteral("%1 x 16' ridge board").arg(upSize), up(ridgeLf * kWaste / 16), QStringLiteral("pcs"),
                        QStringLiteral("%1 lin ft of ridge, one size deeper than the rafters").arg(formatQuantity(std::round(ridgeLf))));
                if (hipLf + valleyLf > 0)
                    add(rf, QStringLiteral("%1 x 16' hip and valley rafters").arg(upSize), up((hipLf + valleyLf) * kWaste / 16), QStringLiteral("pcs"),
                        QStringLiteral("%1 lin ft of hips and valleys").arg(formatQuantity(std::round(hipLf + valleyLf))));
                if (ridgeLf > 0)
                    add(rf, QStringLiteral("2x4 x 12' collar ties"), up(ridgeLf / 4), QStringLiteral("pcs"),
                        QStringLiteral("Every other rafter pair, upper third of the attic"));
                add(rf, QStringLiteral("2x6 x %1' ceiling joists").arg(stock(spanFt / 2 + 1)), up(members.size() * kWaste),
                    QStringLiteral("pcs"), QStringLiteral("16\" o.c. beside each rafter, lapped over a bearing wall"));
                if (!roof.gableWalls.empty()) {
                    add(rf, QStringLiteral("2x6 x %1' gable wall studs").arg(stock(gableRise + 0.5)), up(gableLf / (16.0 / 12) * 0.6 * kWaste),
                        QStringLiteral("pcs"), QStringLiteral("Framed gable walls, %1 sq ft, flush with the wall below").arg(formatQuantity(std::round(gableArea))));
                    add(rf, QStringLiteral("2x6 x 16' gable wall plates"), up(gableLf * 2.2 * kWaste / 16), QStringLiteral("pcs"),
                        QStringLiteral("Bottom plate and a raked top plate"));
                }
                ties = int(members.size());
            }
            if (ties > 0)
                add(rf, QStringLiteral("Hurricane ties"), ties, QStringLiteral("pcs"), QStringLiteral("One at each bearing point on the exterior walls"));
            if (gableArea > 0)
                add(QStringLiteral("Sheathing and insulation"), QStringLiteral("7/16\" OSB gable sheathing, 4x8"), up(gableArea * kWaste / kSheet),
                    QStringLiteral("sheets"), QStringLiteral("%1 sq ft of gable wall").arg(formatQuantity(std::round(gableArea))));
        }
        add(cat, QStringLiteral("7/16\" OSB roof sheathing, 4x8"), up(roofArea * kWaste / kSheet), QStringLiteral("sheets"),
            QStringLiteral("%1 sq ft of roof at %2 in 12").arg(formatQuantity(std::round(roofArea))).arg(p.roof.pitch));
        const QString sq = formatQuantity(std::round(squares * 10) / 10);
        const CatalogProduct *roofing = roofProduct(p.exterior);
        switch (p.exterior.roofing) {
        case RoofingKind::AsphaltShingle:
            if (roofing) {
                const QString colourName = productColorName(roofing, p.exterior.roofColor);
                add(cat, roofing->displayName(), up(squares * 3), roofing->unit,
                    (colourName.isEmpty() ? QString() : colourName + QStringLiteral(". ")) +
                        QStringLiteral("%1 squares with 10% extra, 3 bundles a square").arg(sq));
            } else {
                add(cat, QStringLiteral("Architectural shingles, bundles"), up(squares * 3), QStringLiteral("bundles"),
                    QStringLiteral("%1 squares with 10% extra, 3 bundles a square").arg(sq));
            }
            add(cat, QStringLiteral("Starter strip shingles"), up(eaves * kWaste), QStringLiteral("lin ft"));
            break;
        case RoofingKind::StandingSeamMetal:
            add(cat, QStringLiteral("Standing seam metal panels, 16\" wide"), up(roofArea * kWaste), QStringLiteral("sq ft"),
                QStringLiteral("%1 squares with 10% extra; panels are cut to length from the eave to the ridge").arg(sq));
            add(cat, QStringLiteral("Metal ridge and hip cap"), up(creases * kWaste), QStringLiteral("lin ft"));
            add(cat, QStringLiteral("Panel clips and pancake screws, per square"), up(squares), QStringLiteral("squares"));
            break;
        case RoofingKind::ConcreteTile:
            add(cat, QStringLiteral("Concrete roof tiles"), up(squares * 90), QStringLiteral("pcs"),
                QStringLiteral("%1 squares with 10% extra, about 90 tiles a square").arg(sq));
            add(cat, QStringLiteral("Ridge and hip tiles"), up(creases * kWaste * 12 / 16), QStringLiteral("pcs"));
            add(cat, QStringLiteral("1x4 tile battens, 8'"), up(roofArea / 1.08 / 8 * kWaste), QStringLiteral("pcs"),
                QStringLiteral("At 13\" spacing. Check the rafters are sized for tile weight"));
            break;
        }
        add(cat, QStringLiteral("Synthetic underlayment, 10-square roll"), up(squares / 10), QStringLiteral("rolls"));
        add(cat, QStringLiteral("Drip edge, 10' lengths"), up(eaves * kWaste / 10), QStringLiteral("pcs"),
            QStringLiteral("%1 lin ft of roof edge").arg(formatQuantity(std::round(eaves))));
        add(cat, QStringLiteral("Ridge and hip cap shingles"), up(creases * kWaste), QStringLiteral("lin ft"),
            QStringLiteral("Also the length to flash at valleys"));
        add(cat, QStringLiteral("R-49 attic insulation"), up(sqft(topCeiling) * kWaste), QStringLiteral("sq ft"),
            QStringLiteral("Over the top floor's ceilings"));
    }
    return out;
}

QString materialsCsv(const std::vector<MaterialLine> &lines)
{
    auto cell = [](QString s) {
        if (s.contains(QLatin1Char(',')) || s.contains(QLatin1Char('"')) || s.contains(QLatin1Char('\n')))
            s = QLatin1Char('"') + s.replace(QLatin1String("\""), QLatin1String("\"\"")) + QLatin1Char('"');
        return s;
    };
    QString csv = QStringLiteral("Category,Item,Quantity,Unit,Notes\n");
    for (const MaterialLine &l : lines)
        csv += QStringList{cell(l.category), cell(l.item), QString::number(l.quantity, 'g', 10), cell(l.unit), cell(l.note)}.join(
                   QLatin1Char(',')) +
               QLatin1Char('\n');
    return csv;
}

} // namespace hewn
