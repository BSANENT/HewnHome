#include "framing.h"

#include "beams.h"

#include "roof.h"
#include "spans.h"

#include <QStringList>
#include <algorithm>
#include <cmath>

namespace hewn {

namespace {
double cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
} // namespace

QString headerSize(double roughWidth, bool exterior)
{
    if (!exterior)
        return QStringLiteral("2x4 flat");
    const double ft = roughWidth / 304.8;
    if (ft <= 3.0)
        return QStringLiteral("(2) 2x6");
    if (ft <= 4.0)
        return QStringLiteral("(2) 2x8");
    if (ft <= 6.0)
        return QStringLiteral("(2) 2x10");
    if (ft <= 8.0)
        return QStringLiteral("(2) 2x12");
    return QStringLiteral("1 3/4\" x 11 7/8\" LVL, 2 ply");
}

const std::vector<HeaderOption> &headerOptions()
{
    static const std::vector<HeaderOption> options = {
        {"2x4 flat", "2x4", 1, 1.5, 3.5, ""},
        {"(2) 2x6", "2x6", 2, 5.5, 3.0, ""},
        {"(2) 2x8", "2x8", 2, 7.25, 3.0, ""},
        {"(2) 2x10", "2x10", 2, 9.25, 3.0, ""},
        {"(2) 2x12", "2x12", 2, 11.25, 3.0, ""},
        {"(3) 2x10", "2x10", 3, 9.25, 4.5, ""},
        {"(3) 2x12", "2x12", 3, 11.25, 4.5, ""},
        {"1 3/4\" x 9 1/4\" LVL, 2 ply", "", 2, 9.25, 3.5, "LVL, 1 3/4\" x 9 1/4\""},
        {"1 3/4\" x 11 7/8\" LVL, 2 ply", "", 2, 11.875, 3.5, "LVL, 1 3/4\" x 11 7/8\""},
        {"1 3/4\" x 14\" LVL, 2 ply", "", 2, 14.0, 3.5, "LVL, 1 3/4\" x 14\""},
        {"1 3/4\" x 11 7/8\" LVL, 3 ply", "", 3, 11.875, 5.25, "LVL, 1 3/4\" x 11 7/8\""},
        {"3 1/2\" x 11 7/8\" PSL", "", 1, 11.875, 3.5, "PSL beam, 3 1/2\" x 11 7/8\""},
        {"5 1/8\" x 12\" glulam", "", 1, 12.0, 5.125, "Glulam beam, 5 1/8\" x 12\""},
        {"5 1/2\" x 13 1/2\" glulam", "", 1, 13.5, 5.5, "Glulam beam, 5 1/2\" x 13 1/2\""},
        {"W8x18 steel beam", "", 1, 8.14, 5.25, "Steel beam, W8x18"},
        {"W10x22 steel beam", "", 1, 10.17, 5.75, "Steel beam, W10x22"},
    };
    return options;
}

const HeaderOption *headerOption(const QString &name)
{
    for (const HeaderOption &o : headerOptions())
        if (name == QLatin1String(o.name))
            return &o;
    return nullptr;
}

QString headerFor(const Project &p, const Opening &o)
{
    if (!o.header.isEmpty() && headerOption(o.header))
        return o.header;
    return autoHeaderFor(p, o);
}

double studDepthFor(const Wall &w)
{
    return units::inches(w.thickness >= units::inches(6) ? 5.5 : 3.5);
}

WallFraming wallFraming(const Project &p, const Wall &w)
{
    WallFraming f;
    f.wall = w.id;
    const bool six = w.thickness >= units::inches(6);
    f.stud = six ? QStringLiteral("2x6") : QStringLiteral("2x4");
    f.studDepth = studDepthFor(w);
    const double len = w.length();
    if (len < kStudThickness)
        return f;
    const bool ext = w.kind == WallKind::Exterior;

    // Rough openings: 1/2" each side of the unit for shimming.
    struct Hole {
        double from, to;
        Id id;
    };
    std::vector<Hole> holes;
    for (const Opening &o : p.openingsOnWall(w.id)) {
        const double half = o.width / 2 + units::inches(0.5);
        holes.push_back({o.offset - half, o.offset + half, o.id});
    }
    std::sort(holes.begin(), holes.end(), [](const Hole &a, const Hole &b) { return a.from < b.from; });
    const double t = kStudThickness;
    auto inHoleZone = [&](double c) {
        // Common studs give way to the opening and its jack and king studs.
        for (const Hole &h : holes)
            if (c > h.from - 2 * t - t / 2 && c < h.to + 2 * t + t / 2)
                return true;
        return false;
    };

    // The ends: through a corner to the other wall's outside face, or butted
    // against it; and walls that butt into this one along its length.
    const Vec2 dir = (w.end - w.start) * (1.0 / len);
    f.from = 0.0;
    f.to = len;
    for (int end = 0; end < 2; ++end) {
        const Vec2 pt = end ? w.end : w.start;
        const Vec2 inward = end ? dir * -1.0 : dir;
        std::vector<const Wall *> others;
        for (const Wall &o : p.walls())
            if (o.id != w.id && o.level == w.level && o.length() > 1.0 && (distance(o.start, pt) < 1.0 || distance(o.end, pt) < 1.0))
                others.push_back(&o);
        if (others.empty()) {
            // Teed into another wall along its length: stop at its face.
            for (const Wall &o : p.walls()) {
                if (o.id == w.id || o.level != w.level || o.length() < 1.0)
                    continue;
                const Vec2 od = (o.end - o.start).normalized();
                const double along = dot(pt - o.start, od);
                if (std::abs(cross(od, pt - o.start)) < o.thickness / 2 + 1.0 && along > 1.0 && along < o.length() - 1.0 &&
                    std::abs(cross(od, dir)) > 0.17) {
                    (end ? f.to : f.from) = (end ? len : 0.0) + dot(inward, dir) * o.thickness / 2;
                    break;
                }
            }
            continue;
        }
        bool continues = false;
        for (const Wall *o : others) {
            const Vec2 od = (o->end - o->start).normalized();
            if (std::abs(cross(od, dir)) < 0.17)
                continues = true;
        }
        if (continues)
            continue;
        double oHalf = 0;
        bool through = others.size() == 1;
        for (const Wall *o : others) {
            oHalf = std::max(oHalf, o->thickness / 2);
            // At an L the earlier-drawn wall runs through; it gets the backer.
            through = through && w.id < o->id;
        }
        const double cornerAt = end ? len : 0.0;
        if (through) {
            (end ? f.to : f.from) = cornerAt - dot(inward, dir) * oHalf;
            f.cornerBackers.push_back(cornerAt + dot(inward, dir) * (oHalf + t / 2 - units::inches(1)));
        } else {
            (end ? f.to : f.from) = cornerAt + dot(inward, dir) * oHalf;
        }
    }
    std::vector<double> tees;
    for (const Wall &o : p.walls()) {
        if (o.id == w.id || o.level != w.level || o.length() < 1.0)
            continue;
        const Vec2 od = (o.end - o.start).normalized();
        if (std::abs(cross(od, dir)) < 0.17)
            continue;
        for (Vec2 pt : {o.start, o.end}) {
            const double along = dot(pt - w.start, dir);
            const double off = std::abs(cross(dir, pt - w.start));
            if (off < w.thickness / 2 + 1.0 && along > w.thickness && along < len - w.thickness) {
                const double reach = o.thickness / 2 + t / 2 - units::inches(1);
                for (double c : {along - reach, along + reach})
                    if (!inHoleZone(c))
                        f.tBackers.push_back(c);
            }
        }
    }

    // Common studs on 16" centres from the start, with one flush at each end.
    f.studs.push_back(f.from + t / 2);
    for (double c = f.from + kStudSpacing; c < f.to - t; c += kStudSpacing)
        if (!inHoleZone(c))
            f.studs.push_back(c);
    f.studs.push_back(f.to - t / 2);
    f.studs.erase(std::remove_if(f.studs.begin(), f.studs.end(), [&](double c) { return inHoleZone(c); }), f.studs.end());
    // A backer takes the place of a common stud it would crowd.
    std::vector<double> backers = f.cornerBackers;
    backers.insert(backers.end(), f.tBackers.begin(), f.tBackers.end());
    f.studs.erase(std::remove_if(f.studs.begin(), f.studs.end(),
                                 [&](double c) {
                                     if (c < f.from + t || c > f.to - t)
                                         return false;  // the end studs stay
                                     return std::any_of(backers.begin(), backers.end(), [&](double b) { return std::abs(b - c) < t * 1.5; });
                                 }),
                  f.studs.end());

    for (const Hole &h : holes) {
        const double from = std::max(h.from, 0.0), to = std::min(h.to, len);
        f.jacks.push_back(from - t / 2);
        f.jacks.push_back(to + t / 2);
        f.kings.push_back(from - 1.5 * t);
        f.kings.push_back(to + 1.5 * t);
        QString size = headerSize(to - from, ext);
        if (const Opening *o = p.opening(h.id))
            size = headerFor(p, *o);
        const HeaderOption *opt = headerOption(size);
        f.headers.push_back({h.id, from - t, to + t, size, opt ? units::inches(opt->depthIn) : units::inches(9.25)});
    }
    for (double &c : f.jacks)
        c = std::clamp(c, f.from + t / 2, f.to - t / 2);
    for (double &c : f.kings)
        c = std::clamp(c, f.from + t / 2, f.to - t / 2);
    return f;
}

QString framePieceName(FramePiece::Kind kind)
{
    switch (kind) {
    case FramePiece::Kind::BottomPlate: return QStringLiteral("Bottom plate");
    case FramePiece::Kind::TopPlate: return QStringLiteral("Top plate");
    case FramePiece::Kind::Stud: return QStringLiteral("Stud");
    case FramePiece::Kind::King: return QStringLiteral("King stud");
    case FramePiece::Kind::Jack: return QStringLiteral("Jack stud");
    case FramePiece::Kind::Header: return QStringLiteral("Header");
    case FramePiece::Kind::Cripple: return QStringLiteral("Cripple");
    case FramePiece::Kind::Sill: return QStringLiteral("Rough sill");
    case FramePiece::Kind::CornerBacker: return QStringLiteral("Corner backer");
    case FramePiece::Kind::TBacker: return QStringLiteral("T backer");
    case FramePiece::Kind::FireBlock: return QStringLiteral("Fire block");
    }
    return {};
}

std::vector<double> fireBlockHeights(double height)
{
    std::vector<double> out;
    const double clear = height - 3 * kStudThickness;
    const int bays = int(std::ceil(clear / units::feet(10) - 1e-6));
    for (int k = 1; k < bays; ++k)
        out.push_back(kStudThickness + clear * k / bays);
    return out;
}

std::vector<FramePiece> wallFramePieces(const Project &p, const Wall &w)
{
    return wallFramePieces(p, w, p.openingsOnWall(w.id), w.height);
}

std::vector<FramePiece> wallFramePieces(const Project &p, const Wall &w, const std::vector<Opening> &openings, double height)
{
    using K = FramePiece::Kind;
    std::vector<FramePiece> out;
    const WallFraming f = wallFraming(p, w);
    if (f.to - f.from < kStudThickness)
        return out;
    const double t = kStudThickness;
    const double plateTop = height - 2 * t;  // underside of the double top plate
    auto add = [&](K kind, double a, double b, double z0, double z1) {
        if (b - a > 1.0 && z1 - z0 > 1.0)
            out.push_back({kind, a, b, z0, z1});
    };
    auto stud = [&](K kind, double c, double z0, double z1) { add(kind, c - t / 2, c + t / 2, z0, z1); };
    add(K::BottomPlate, f.from, f.to, 0, t);
    add(K::TopPlate, f.from, f.to, plateTop, plateTop + t);
    add(K::TopPlate, f.from, f.to, plateTop + t, height);
    for (double c : f.studs)
        stud(K::Stud, c, t, plateTop);
    for (double c : f.kings)
        stud(K::King, c, t, plateTop);
    for (double c : f.cornerBackers)
        stud(K::CornerBacker, c, t, plateTop);
    for (double c : f.tBackers)
        stud(K::TBacker, c, t, plateTop);
    struct Hole {
        double a, b, sill, head;
    };
    std::vector<Hole> holes;
    for (const HeaderSpec &hd : f.headers) {
        const auto o = std::find_if(openings.begin(), openings.end(), [&](const Opening &x) { return x.id == hd.opening; });
        if (o == openings.end())
            continue;
        const double head = std::min(o->sill + o->height + units::inches(0.5), plateTop - 10);
        const double top = std::min(head + hd.depth, plateTop);
        add(K::Header, hd.from, hd.to, head, top);
        stud(K::Jack, hd.from + t / 2, t, head);
        stud(K::Jack, hd.to - t / 2, t, head);
        // Cripples above the header on the 16" layout, and below a window's
        // rough sill on the layout and against each jack.
        const double in0 = hd.from + t, in1 = hd.to - t;
        const bool window = openingBottom(*o) > 0;  // windows, pass-throughs and niches have a rough sill
        const double sill = o->sill - units::inches(0.5);
        const bool sillHere = window && sill > 2 * t;
        if (sillHere)
            add(K::Sill, in0, in1, sill - t, sill);
        holes.push_back({in0, in1, sillHere ? sill : 0.0, top});
        std::vector<double> below;
        if (sillHere) {
            below.push_back(in0 + t / 2);
            below.push_back(in1 - t / 2);
        }
        for (double c = std::ceil((in0 - f.from) / kStudSpacing) * kStudSpacing + f.from; c < in1 - t / 2; c += kStudSpacing) {
            if (top < plateTop - 1)
                stud(K::Cripple, c, top, plateTop);
            if (sillHere && std::none_of(below.begin(), below.end(), [&](double b) { return std::abs(b - c) < t; }))
                below.push_back(c);
        }
        for (double c : below)
            stud(K::Cripple, c, t, sill - t);
    }
    // Fire blocking in tall walls: a row of blocks between the uprights.
    for (double z : fireBlockHeights(height)) {
        std::vector<std::pair<double, double>> uprights;
        for (const FramePiece &pc : out)
            if (pc.vertical() && pc.z0 <= z - t / 2 && pc.z1 >= z + t / 2)
                uprights.push_back({pc.from, pc.to});
        std::sort(uprights.begin(), uprights.end());
        for (size_t i = 0; i + 1 < uprights.size(); ++i) {
            const double a = uprights[i].second, b = uprights[i + 1].first;
            const double mid = (a + b) / 2;
            if (b - a < 10.0 || std::any_of(holes.begin(), holes.end(), [&](const Hole &h) { return mid > h.a && mid < h.b && z > h.sill && z < h.head; }))
                continue;
            add(K::FireBlock, a, b, z - t / 2, z + t / 2);
        }
    }
    return out;
}

OverheadFraming overheadLayout(const Project &p, Id level)
{
    if (p.hasDemolition())
        return overheadLayout(asBuilt(p), level);
    OverheadFraming o;
    const Polygon outline = exteriorOutline(p, level);
    if (outline.size() < 3)
        return o;
    double minX = 1e18, maxX = -1e18, minY = 1e18, maxY = -1e18;
    for (Vec2 v : outline) {
        minX = std::min(minX, v.x);
        maxX = std::max(maxX, v.x);
        minY = std::min(minY, v.y);
        maxY = std::max(maxY, v.y);
    }
    // Members span the short way across the house.
    const bool spanY = (maxX - minX) >= (maxY - minY);
    o.direction = spanY ? Vec2{0, 1} : Vec2{1, 0};
    o.span = spanY ? maxY - minY : maxX - minX;
    o.valid = true;
    return o;
}

OverheadFraming overheadFraming(const Project &p, Id level)
{
    if (p.hasDemolition())
        return overheadFraming(asBuilt(p), level);
    OverheadFraming o = overheadLayout(p, level);
    if (!o.valid)
        return o;
    const Level *lvl = p.level(level);
    const bool top = !lvl || p.levels().back().id == level;
    if (!top) {
        // Floor joists: 2x10 at 16" as far as they reach between bearings (walls
        // square to them and beams), then 2x12, then engineered I-joists.
        const JoistSpan js = longestJoistSpan(p, level);
        const JoistChoice jc = floorJoistsFor(js.span);
        QStringList marks;
        for (const FloorBeam &b : p.floorBeams)
            if (b.level == level)
                marks << beamMark(p, b.id);
        const QString on = marks.isEmpty() ? QStringLiteral("bearing on the walls")
                                           : QStringLiteral("bearing on the walls and beam%1 %2")
                                                 .arg(marks.size() > 1 ? QStringLiteral("s") : QString(), marks.join(QStringLiteral(", ")));
        o.text = QStringLiteral("%1 floor joists @ 16\" o.c., %2; longest span %3%4")
                     .arg(jc.name, on, units::formatLength(js.span), jc.fits ? QString() : QStringLiteral(" (too long: add a beam)"));
    } else if (p.roof.enabled || !p.roofPlanes.empty()) {
        if (p.roof.framing == RoofFraming::Rafters) {
            const RoofModel roof = buildRoof(p);
            double run = 0;
            for (const RoofMember &m : roofMembers(roof, RoofFraming::Rafters))
                run = std::max(run, distance(m.a, m.b));
            const ClearSpan clear = longestClearSpan(p, level);
            const QString ceiling = ceilingJoistSizeFor(p, clear.valid ? clear.span : o.span);
            o.text = QStringLiteral("%1 rafters @ 16\" o.c., %2 in 12, on a ridge board; %3 ceiling joists @ 16\" o.c.; framed gable walls")
                         .arg(rafterSize(p, run - roof.overhang))
                         .arg(p.roof.pitch)
                         .arg(ceiling.isEmpty() ? QStringLiteral("2x12") : ceiling);
        } else {
            o.text = QStringLiteral("Roof trusses @ 24\" o.c., %1 in 12, by the truss maker; gable-end trusses flush at the gables")
                         .arg(p.roof.pitch);
        }
    } else {
        const ClearSpan clear = longestClearSpan(p, level);
        const QString ceiling = ceilingJoistSizeFor(p, clear.valid ? clear.span : o.span);
        o.text = QStringLiteral("%1 ceiling joists @ 16\" o.c.").arg(ceiling.isEmpty() ? QStringLiteral("2x12") : ceiling);
    }
    return o;
}

namespace {
QString compass(Vec2 outward, double northAngle)
{
    double deg = std::atan2(outward.x, outward.y) * 180.0 / 3.14159265358979 - northAngle;
    deg = std::fmod(deg + 720.0, 360.0);
    static const char *names[] = {"north", "northeast", "east", "southeast", "south", "southwest", "west", "northwest"};
    return QString::fromLatin1(names[int(std::floor((deg + 22.5) / 45.0)) % 8]);
}
} // namespace

WallFramingElevation wallFramingElevation(const Project &p, const Wall &w)
{
    WallFramingElevation e;
    e.wall = w.id;
    e.level = w.level;
    const WallFraming f = wallFraming(p, w);
    e.stud = f.stud;
    e.height = w.height;
    e.length = f.to - f.from;
    const Level *lvl = p.level(w.level);
    const QString floor = lvl ? lvl->name : QString();
    const Vec2 dir = (w.end - w.start).normalized(), right{dir.y, -dir.x};
    bool mirrored = false;
    if (w.kind == WallKind::Exterior) {
        // Seen from outside: the start is on the left when the outside is to the wall's right.
        const Polygon outline = exteriorOutline(p, w.level);
        const Vec2 mid = (w.start + w.end) * 0.5;
        const bool rightOutside = outline.size() < 3 || !containsPoint(outline, mid + right * (w.thickness / 2 + 100.0));
        mirrored = !rightOutside;
        e.title = QStringLiteral("%1 exterior wall, faces %2").arg(floor, compass(rightOutside ? right : right * -1.0, p.site.northAngle)).trimmed();
    } else {
        e.title = QStringLiteral("%1 interior wall").arg(floor).trimmed();
    }
    auto X = [&](double along) { return mirrored ? f.to - along : along - f.from; };
    e.pieces = wallFramePieces(p, w);
    for (FramePiece &pc : e.pieces) {
        const double a = X(pc.from), b = X(pc.to);
        pc.from = std::min(a, b);
        pc.to = std::max(a, b);
    }
    std::sort(e.pieces.begin(), e.pieces.end(), [](const FramePiece &a, const FramePiece &b) { return a.from < b.from; });
    for (const HeaderSpec &hd : f.headers) {
        const Opening *o = p.opening(hd.opening);
        if (!o)
            continue;
        const double half = o->width / 2 + units::inches(0.5);
        const double a = X(o->offset - half), b = X(o->offset + half);
        const bool door = openingBottom(*o) <= 0;
        const double z0 = door ? kStudThickness : o->sill - units::inches(0.5);
        const double z1 = std::min(o->sill + o->height + units::inches(0.5), w.height - 2 * kStudThickness - 10);
        e.openings.push_back({std::min(a, b), std::max(a, b), z0, z1, door});
        e.labels.push_back({std::min(X(hd.from), X(hd.to)), std::max(X(hd.from), X(hd.to)), z1 + hd.depth, hd.size});
    }
    // Cut list: like pieces of like length together.
    for (const FramePiece &pc : e.pieces) {
        const bool horizontal = !pc.vertical();
        const double len = horizontal ? pc.to - pc.from : pc.z1 - pc.z0;
        QString stock = f.stud;
        if (pc.kind == FramePiece::Kind::Header) {
            const auto hd = std::find_if(f.headers.begin(), f.headers.end(), [&](const HeaderSpec &h) {
                return std::abs(std::min(X(h.from), X(h.to)) - pc.from) < 1.0;
            });
            stock = hd != f.headers.end() ? hd->size : QString();
        }
        const QString part = framePieceName(pc.kind);
        if (pc.kind == FramePiece::Kind::FireBlock) {
            // Blocks are cut to fit from stock: listed as one line, by their total length.
            auto it = std::find_if(e.cutList.begin(), e.cutList.end(), [&](const WallFramingElevation::Cut &c) { return c.total; });
            if (it == e.cutList.end())
                e.cutList.push_back({part, stock, len, 1, true});
            else {
                it->length += len;
                ++it->count;
            }
            continue;
        }
        const double rounded = std::round(len / (25.4 / 8)) * (25.4 / 8);
        auto it = std::find_if(e.cutList.begin(), e.cutList.end(), [&](const WallFramingElevation::Cut &c) {
            return c.part == part && c.stock == stock && std::abs(c.length - rounded) < 0.5;
        });
        if (it == e.cutList.end())
            e.cutList.push_back({part, stock, rounded, 1});
        else
            ++it->count;
    }
    return e;
}

std::vector<WallFramingElevation> wallFramingElevations(const Project &p)
{
    if (p.hasDemolition())
        return wallFramingElevations(asBuilt(p));
    std::vector<WallFramingElevation> out;
    int n = 0;
    for (const Level &l : p.levels())
        for (WallKind kind : {WallKind::Exterior, WallKind::Interior})
            for (const Wall &w : p.walls())
                if (w.level == l.id && w.kind == kind && w.length() > units::inches(12)) {
                    WallFramingElevation e = wallFramingElevation(p, w);
                    if (e.pieces.empty())
                        continue;
                    e.mark = QStringLiteral("W%1").arg(++n);
                    out.push_back(std::move(e));
                }
    return out;
}

QStringList framingNotes(const Project &p, Id level)
{
    if (p.hasDemolition())
        return framingNotes(asBuilt(p), level);
    QStringList notes;
    notes << QStringLiteral("Studs at 16\" on centre; exterior walls 2x6, interior walls 2x4")
          << QStringLiteral("One bottom plate and a double top plate; lap top plate joints at least 48\"")
          << QStringLiteral("Each door and window: a king stud and a jack stud each side, header as labelled")
          << QStringLiteral("Exterior wall headers sized for one storey and roof above: check with your engineer or local span tables")
          << QStringLiteral("Interior walls drawn as non-bearing: confirm before removing or cutting any wall")
          << QStringLiteral("7/16\" OSB sheathing on exterior walls, nailed 6\" at edges and 12\" in the field");
    notes << QStringLiteral("Backer studs at every inside corner and where a wall tees in, for drywall nailing; window sills with cripples at 16\" and against each jack");
    if (std::any_of(p.walls().begin(), p.walls().end(), [&](const Wall &w) { return w.level == level && !fireBlockHeights(w.height).empty(); }))
        notes << QStringLiteral("Walls over 10' tall: a row of 2x fire blocking so no stud bay is open more than 10' (IRC R602.8)");
    if (p.levels().size() > 1)
        notes << QStringLiteral("Floors above: joists at 16\" on centre with 3/4\" T&G subfloor, glued and screwed");
    return notes;
}

} // namespace hewn
