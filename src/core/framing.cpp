#include "framing.h"

#include "roof.h"

#include <QStringList>
#include <algorithm>
#include <cmath>

namespace hewn {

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
    const Wall *w = p.wall(o.wallId);
    return headerSize(o.width + units::inches(1), !w || w->kind == WallKind::Exterior);
}

WallFraming wallFraming(const Project &p, const Wall &w)
{
    WallFraming f;
    f.wall = w.id;
    const bool six = w.thickness >= units::inches(6);
    f.stud = six ? QStringLiteral("2x6") : QStringLiteral("2x4");
    f.studDepth = units::inches(six ? 5.5 : 3.5);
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

    // Common studs on 16" centres from the start, with one flush at each end.
    f.studs.push_back(t / 2);
    for (double c = kStudSpacing; c < len - t; c += kStudSpacing)
        if (!inHoleZone(c))
            f.studs.push_back(c);
    f.studs.push_back(len - t / 2);
    f.studs.erase(std::remove_if(f.studs.begin(), f.studs.end(), [&](double c) { return inHoleZone(c); }), f.studs.end());

    for (const Hole &h : holes) {
        const double from = std::max(h.from, 0.0), to = std::min(h.to, len);
        f.jacks.push_back(from - t / 2);
        f.jacks.push_back(to + t / 2);
        f.kings.push_back(from - 1.5 * t);
        f.kings.push_back(to + 1.5 * t);
        QString size = headerSize(to - from, ext);
        if (const Opening *o = p.opening(h.id); o && !o->header.isEmpty() && headerOption(o->header))
            size = o->header;
        const HeaderOption *opt = headerOption(size);
        f.headers.push_back({h.id, from - t, to + t, size, opt ? units::inches(opt->depthIn) : units::inches(9.25)});
    }
    for (double &c : f.jacks)
        c = std::clamp(c, t / 2, len - t / 2);
    for (double &c : f.kings)
        c = std::clamp(c, t / 2, len - t / 2);
    return f;
}

OverheadFraming overheadFraming(const Project &p, Id level)
{
    if (p.hasDemolition())
        return overheadFraming(asBuilt(p), level);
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
    const Level *lvl = p.level(level);
    const bool top = !lvl || p.levels().back().id == level;
    if (!top) {
        // Floor joists: 2x10 at 16" to about 14', then 2x12, then engineered I-joists.
        const double ftSpan = o.span / 304.8;
        if (ftSpan <= 28)
            o.text = QStringLiteral("%1 floor joists @ 16\" o.c., bearing on a centre wall or beam")
                         .arg(ftSpan <= 26 ? QStringLiteral("2x10") : QStringLiteral("2x12"));
        else
            o.text = QStringLiteral("11 7/8\" I-joist floor @ 16\" o.c., bearing on a centre wall or beam");
    } else if (p.roof.enabled || !p.roofPlanes.empty()) {
        if (p.roof.framing == RoofFraming::Rafters) {
            const RoofModel roof = buildRoof(p);
            double run = 0;
            for (const RoofMember &m : roofMembers(roof, RoofFraming::Rafters))
                run = std::max(run, distance(m.a, m.b));
            o.text = QStringLiteral("%1 rafters @ 16\" o.c., %2 in 12, on a ridge board; 2x6 ceiling joists @ 16\" o.c.; framed gable walls")
                         .arg(rafterSize(run - roof.overhang))
                         .arg(p.roof.pitch);
        } else {
            o.text = QStringLiteral("Roof trusses @ 24\" o.c., %1 in 12, by the truss maker; gable-end trusses flush at the gables")
                         .arg(p.roof.pitch);
        }
    } else {
        o.text = QStringLiteral("2x8 ceiling joists @ 16\" o.c.");
    }
    return o;
}

QStringList framingNotes(const Project &p, Id level)
{
    if (p.hasDemolition())
        return framingNotes(asBuilt(p), level);
    Q_UNUSED(level);
    QStringList notes;
    notes << QStringLiteral("Studs at 16\" on centre; exterior walls 2x6, interior walls 2x4")
          << QStringLiteral("One bottom plate and a double top plate; lap top plate joints at least 48\"")
          << QStringLiteral("Each door and window: a king stud and a jack stud each side, header as labelled")
          << QStringLiteral("Exterior wall headers sized for one storey and roof above: check with your engineer or local span tables")
          << QStringLiteral("Interior walls drawn as non-bearing: confirm before removing or cutting any wall")
          << QStringLiteral("7/16\" OSB sheathing on exterior walls, nailed 6\" at edges and 12\" in the field");
    if (p.levels().size() > 1)
        notes << QStringLiteral("Floors above: joists at 16\" on centre with 3/4\" T&G subfloor, glued and screwed");
    return notes;
}

} // namespace hewn
