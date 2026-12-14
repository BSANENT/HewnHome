#include "spans.h"

#include "beams.h"
#include "foundation.h"
#include "framing.h"
#include "planassist.h"
#include "roof.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QIODevice>
#include <QJsonDocument>
#include <QObject>
#include <QRegularExpression>
#include <algorithm>
#include <tuple>
#include <cmath>
#include <deque>
#include <map>

#include "serialization.h"

namespace hewn {

namespace {
constexpr double kIn = units::kMmPerInch;
constexpr double kFt = units::kMmPerFoot;
double in(double x) { return x * kIn; }
double ft(double x) { return x * kFt; }
double cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }

QString len(units::System s, double mm) { return units::formatLength(mm, s, 1); }
QString inchText(double inches)
{
    if (std::abs(inches - std::round(inches)) < 0.01)
        return QStringLiteral("%1\"").arg(int(std::round(inches)));
    return QStringLiteral("%1\"").arg(inches, 0, 'g', 3);
}

int nominalOf(const QString &stock)
{
    static const QRegularExpression re(QStringLiteral("2x(\\d+)"));
    const auto m = re.match(stock);
    return m.hasMatch() ? m.captured(1).toInt() : 0;
}
} // namespace

// ------------------------------------------------------------ lumber and loads

QString lumberSpeciesName(LumberSpecies s)
{
    switch (s) {
    case LumberSpecies::DouglasFirLarch: return QObject::tr("Douglas fir-larch #2");
    case LumberSpecies::HemFir: return QObject::tr("Hem-fir #2");
    case LumberSpecies::SouthernPine: return QObject::tr("Southern pine #2");
    case LumberSpecies::SprucePineFir: return QObject::tr("Spruce-pine-fir #2");
    }
    return {};
}

LumberSpecies parseLumberSpecies(const QString &text)
{
    const QString t = text.toLower().simplified();
    if (t.contains(QLatin1String("hem")))
        return LumberSpecies::HemFir;
    if (t.contains(QLatin1String("spf")) || t.contains(QLatin1String("spruce")))
        return LumberSpecies::SprucePineFir;
    if (t.contains(QLatin1String("syp")) || t.contains(QLatin1String("southern")) || t.contains(QLatin1String("yellow pine")) ||
        t == QLatin1String("sp") || t.startsWith(QLatin1String("sp ")) || t.startsWith(QLatin1String("pine")))
        return LumberSpecies::SouthernPine;
    return LumberSpecies::DouglasFirLarch;
}

LumberSpecies lumberSpecies(const Project &p) { return parseLumberSpecies(p.info.lumber); }

double actualDepthIn(int nominal)
{
    switch (nominal) {
    case 4: return 3.5;
    case 6: return 5.5;
    case 8: return 7.25;
    case 10: return 9.25;
    case 12: return 11.25;
    }
    return nominal - 0.75;
}

LumberValues lumberValues(LumberSpecies s, int nominal)
{
    // NDS size factor for bending, 2" thick dimension lumber.
    const double cf = nominal <= 4 ? 1.5 : nominal == 6 ? 1.3 : nominal == 8 ? 1.2 : nominal == 10 ? 1.1 : 1.0;
    switch (s) {
    case LumberSpecies::DouglasFirLarch: return {900 * cf, 180, 1.6e6, 625};
    case LumberSpecies::HemFir: return {850 * cf, 150, 1.3e6, 405};
    case LumberSpecies::SprucePineFir: return {875 * cf, 135, 1.4e6, 425};
    case LumberSpecies::SouthernPine: {
        // Southern pine values are published by size, the size factor built in.
        const double fb = nominal <= 4 ? 1100 : nominal == 6 ? 1000 : nominal == 8 ? 925 : nominal == 10 ? 800 : 750;
        return {fb, 175, 1.4e6, 565};
    }
    }
    return {};
}

double parsePsf(const QString &text)
{
    static const QRegularExpression num(QStringLiteral("(\\d+(?:\\.\\d+)?)"));
    const auto m = num.match(text);
    if (!m.hasMatch())
        return 0;
    double v = m.captured(1).toDouble();
    if (text.contains(QLatin1String("kpa"), Qt::CaseInsensitive) || text.contains(QLatin1String("kn"), Qt::CaseInsensitive))
        v *= 20.885;  // kPa to psf
    return v;
}

DesignLoads designLoads(const Project &p)
{
    DesignLoads d;
    d.groundSnow = parsePsf(p.info.snowLoad);
    d.snowGiven = d.groundSnow > 0;
    if (p.exterior.roofing == RoofingKind::ConcreteTile)
        d.roofDead = 20;
    return d;
}

double sawnSpanIn(LumberSpecies species, int nominal, double spacingIn, const MemberLoad &load)
{
    const LumberValues v = lumberValues(species, nominal);
    const double b = 1.5, d = actualDepthIn(nominal);
    const double S = b * d * d / 6, I = b * d * d * d / 12, A = b * d;
    const double perIn = spacingIn / 12.0 / 12.0;  // psf to lb per inch of joist
    const double wT = (load.live + load.dead) * perIn, wL = load.live * perIn;
    if (wT <= 0)
        return 1e9;
    const double fb = v.fb * 1.15 * load.duration;  // repetitive member
    const double bending = std::sqrt(8 * fb * S / wT);
    const double shear = 4 * v.fv * load.duration * A / (3 * wT);
    const double deflection = wL > 0 ? std::cbrt(384 * v.e * I / (5 * load.deflection * wL)) : 1e9;
    return std::min({bending, shear, deflection});
}

namespace {
BeamSection woodSection(double fb, double fv, double e, double fcPerp, double width, double depth)
{
    BeamSection s;
    s.fb = fb, s.fv = fv, s.e = e, s.fcPerp = fcPerp;
    s.width = width, s.depth = depth;
    s.s = width * depth * depth / 6;
    s.i = width * depth * depth * depth / 12;
    s.area = width * depth;
    return s;
}
// Typical published values for the engineered beams; deeper than 12" they lose a little to size.
BeamSection engineered(const QString &kind, double width, double depth, double fcPerp)
{
    const double size = depth > 12 ? std::pow(12 / depth, 1.0 / 9) : 1.0;
    if (kind == QLatin1String("psl"))
        return woodSection(2900 * size, 290, 2.0e6, std::max(fcPerp, 625.0), width, depth);
    if (kind == QLatin1String("glulam"))
        return woodSection(2400 * size, 265, 1.8e6, std::max(fcPerp, 625.0), width, depth);
    return woodSection(2600 * size, 285, 2.0e6, std::max(fcPerp, 625.0), width, depth);  // LVL
}
// W-shapes: section modulus, moment of inertia and web, ASD with Fy = 50 ksi.
std::optional<BeamSection> steel(const QString &name, double fcPerp)
{
    struct W {
        const char *name;
        double d, tw, sx, ix;
    };
    static const W shapes[] = {{"W8x18", 8.14, 0.23, 15.2, 61.9},   {"W8x24", 7.93, 0.245, 20.9, 82.7},
                               {"W10x22", 10.17, 0.24, 23.2, 118},  {"W10x26", 10.33, 0.26, 27.9, 144},
                               {"W12x26", 12.22, 0.23, 33.4, 204}};
    for (const W &w : shapes)
        if (name.contains(QLatin1String(w.name))) {
            BeamSection s;
            s.steel = true;
            s.fb = 33000, s.fv = 20000, s.e = 29e6, s.fcPerp = fcPerp;
            s.s = w.sx, s.i = w.ix, s.area = 1.5 * w.d * w.tw;  // so 4·fv·A/3 is fv times the web
            s.depth = w.d;
            return s;
        }
    return std::nullopt;
}
} // namespace

BeamSection headerSection(const Project &p, const QString &name)
{
    const LumberSpecies sp = lumberSpecies(p);
    const HeaderOption *o = headerOption(name);
    if (!o)
        return {};
    const double fcPerp = lumberValues(sp, 6).fcPerp;
    if (auto s = steel(name, fcPerp))
        return *s;
    const QString n = name.toLower();
    if (n.contains(QLatin1String("lvl")))
        return engineered(QStringLiteral("lvl"), o->widthIn, o->depthIn, fcPerp);
    if (n.contains(QLatin1String("psl")))
        return engineered(QStringLiteral("psl"), o->widthIn, o->depthIn, fcPerp);
    if (n.contains(QLatin1String("glulam")))
        return engineered(QStringLiteral("glulam"), o->widthIn, o->depthIn, fcPerp);
    const int nominal = nominalOf(QString::fromLatin1(o->stock));
    const LumberValues v = lumberValues(sp, std::max(4, nominal));
    if (n.contains(QLatin1String("flat")))  // a 2x4 laid flat: 1 1/2" deep
        return woodSection(v.fb * 1.1, v.fv, v.e, v.fcPerp, 3.5, 1.5);
    return woodSection(v.fb, v.fv, v.e, v.fcPerp, o->plies * 1.5, actualDepthIn(nominal));
}

BeamSection girderSection(const Project &p, const QString &key)
{
    const BeamSize &b = beamSize(key);
    const LumberSpecies sp = lumberSpecies(p);
    const double fcPerp = lumberValues(sp, 6).fcPerp;
    const double w = b.width / kIn, d = b.depth / kIn;
    switch (b.material) {
    case BeamMaterial::Steel:
        if (auto s = steel(b.key, fcPerp))
            return *s;
        return {};
    case BeamMaterial::Lvl: return engineered(QStringLiteral("lvl"), w, d, fcPerp);
    case BeamMaterial::Glulam: return engineered(QStringLiteral("glulam"), w, d, fcPerp);
    case BeamMaterial::Lumber: {
        const int nominal = int(std::round(d + 0.75));
        const LumberValues v = lumberValues(sp, nominal);
        return woodSection(v.fb, v.fv, v.e, v.fcPerp, w, d);
    }
    }
    return {};
}

double beamSpanIn(const BeamSection &b, double totalPlf, double livePlf, double duration, double deflection)
{
    if (b.s <= 0)
        return 0;
    const double wT = totalPlf / 12.0, wL = livePlf / 12.0;
    if (wT <= 0)
        return 1e9;
    const double cd = b.steel ? 1.0 : duration;
    const double bending = std::sqrt(8 * b.fb * cd * b.s / wT);
    const double shear = 4 * b.fv * cd * b.area / (3 * wT);
    const double defl = wL > 0 ? std::cbrt(384 * b.e * b.i / (5 * deflection * wL)) : 1e9;
    return std::min({bending, shear, defl});
}

// ------------------------------------------------------------ member loads

namespace {
MemberLoad floorLoad(const DesignLoads &d) { return {d.floorLive, d.floorDead, 1.0, 360}; }
MemberLoad ceilingLoad(const DesignLoads &d) { return {d.atticLive, d.atticDead, 1.0, 240}; }
MemberLoad rafterLoad(const Project &p, const DesignLoads &d, bool ceilingAttached)
{
    return {d.roofLoad(), d.roofDead, d.roofDuration(), ceilingAttached ? 240.0 : 180.0};
}
// Rooms under the roof with a sloped ceiling fastened to the rafters.
bool vaultedTopFloor(const Project &p)
{
    if (p.levels().empty())
        return false;
    const Id top = p.levels().back().id;
    for (const Room &r : p.rooms())
        if (r.level == top && r.ceiling == CeilingKind::Vaulted)
            return true;
    return false;
}
QString basisText(const MemberLoad &m)
{
    return QObject::tr("%1 psf live, %2 dead, L/%3").arg(m.live).arg(m.dead).arg(m.deflection);
}
QString smallestSawn(const Project &p, double clearSpan, double spacing, const MemberLoad &load, int from)
{
    const LumberSpecies sp = lumberSpecies(p);
    for (int nominal : {4, 6, 8, 10, 12})
        if (nominal >= from && sawnSpanIn(sp, nominal, spacing / kIn, load) * kIn >= clearSpan - 1.0)
            return QStringLiteral("2x%1").arg(nominal);
    return {};
}
} // namespace

QString rafterSizeFor(const Project &p, double clearSpan, double spacing)
{
    return smallestSawn(p, clearSpan, spacing, rafterLoad(p, designLoads(p), vaultedTopFloor(p)), 6);
}

QString floorJoistSizeFor(const Project &p, double clearSpan, double spacing)
{
    return smallestSawn(p, clearSpan, spacing, floorLoad(designLoads(p)), 8);
}

QString ceilingJoistSizeFor(const Project &p, double clearSpan, double spacing)
{
    return smallestSawn(p, clearSpan, spacing, ceilingLoad(designLoads(p)), 6);
}

// ------------------------------------------------------------ clear spans

namespace {
// The members over a storey run along `d` (axis-aligned); stations run across them.
struct Frame {
    Vec2 d{0, 1}, across{1, 0};
    Polygon outline;
    double extThickness = 0;
    struct Line {
        double t;          // along the members
        double s0, s1;     // across them
        double thickness;
    };
    std::vector<Line> lines;  // bearing walls square to the members
    double lo = 0, hi = 0;    // station range
    bool valid = false;
};

Frame frameFor(const Project &p, Id level)
{
    Frame f;
    const OverheadFraming o = overheadLayout(p, level);
    if (!o.valid)
        return f;
    f.d = o.direction;
    f.across = std::abs(f.d.x) > 0.5 ? Vec2{0, 1} : Vec2{1, 0};
    f.outline = exteriorOutline(p, level);
    if (f.outline.size() < 3)
        return f;
    f.extThickness = p.defaults.exteriorWallThickness;
    for (const Wall &w : p.walls())
        if (w.level == level && w.kind == WallKind::Exterior) {
            f.extThickness = w.thickness;
            break;
        }
    f.lo = 1e18, f.hi = -1e18;
    for (Vec2 v : f.outline)
        f.lo = std::min(f.lo, dot(v, f.across)), f.hi = std::max(f.hi, dot(v, f.across));
    for (Id id : bearingWalls(p, level)) {
        const Wall *w = p.wall(id);
        if (!w || std::abs(dot((w->end - w->start).normalized(), f.d)) >= 0.26)
            continue;
        double s0 = dot(w->start, f.across), s1 = dot(w->end, f.across);
        if (s0 > s1)
            std::swap(s0, s1);
        f.lines.push_back({dot((w->start + w->end) * 0.5, f.d), s0, s1, w->thickness});
    }
    f.valid = true;
    return f;
}

// Bearing lines along the chord through station `s` that holds `t` (or every
// chord when `t` is NaN), as centre positions and thicknesses, sorted.
struct ChordLines {
    std::vector<std::pair<double, double>> at;  // t, thickness
};
std::vector<ChordLines> chordLines(const Frame &f, double s)
{
    std::vector<ChordLines> out;
    const bool alongX = std::abs(f.d.x) > 0.5;  // members along x: chords are lines y = s
    for (const Segment &c : polygonChords(f.outline, s, alongX)) {
        double ta = dot(c.a, f.d), tb = dot(c.b, f.d);
        if (ta > tb)
            std::swap(ta, tb);
        ChordLines cl;
        cl.at.push_back({ta, f.extThickness});
        for (const Frame::Line &l : f.lines)
            if (s >= l.s0 - in(3) && s <= l.s1 + in(3) && l.t > ta + in(12) && l.t < tb - in(12))
                cl.at.push_back({l.t, l.thickness});
        cl.at.push_back({tb, f.extThickness});
        std::sort(cl.at.begin(), cl.at.end());
        out.push_back(cl);
    }
    return out;
}

std::vector<double> stations(const Frame &f)
{
    std::vector<double> out;
    const double w = f.hi - f.lo;
    if (w <= in(12))
        return {(f.lo + f.hi) / 2};
    const int n = std::clamp(int(w / ft(1)), 4, 200);
    for (int k = 0; k <= n; ++k)
        out.push_back(f.lo + in(6) + (w - in(12)) * k / n);
    return out;
}

// What the members over `level` put on a wall at `at` (its centre line square
// to the members): the width of floor or roof each foot of wall carries.
// Zero when the wall isn't a bearing line there.
double tributary(const Frame &f, Vec2 at, double wallThickness)
{
    if (!f.valid)
        return 0;
    const double s = dot(at, f.across), t = dot(at, f.d);
    for (const ChordLines &cl : chordLines(f, s)) {
        if (t < cl.at.front().first - wallThickness || t > cl.at.back().first + wallThickness)
            continue;
        for (size_t i = 0; i < cl.at.size(); ++i) {
            if (std::abs(cl.at[i].first - t) > std::max(wallThickness, in(4)))
                continue;
            double trib = 0;
            if (i > 0)
                trib += (cl.at[i].first - cl.at[i - 1].first) / 2;
            if (i + 1 < cl.at.size())
                trib += (cl.at[i + 1].first - cl.at[i].first) / 2;
            return trib;
        }
    }
    return 0;
}

bool hipLike(RoofStyle s) { return s == RoofStyle::Hip || s == RoofStyle::Mansard || s == RoofStyle::DutchHip; }
bool hasRoof(const Project &p) { return p.roof.enabled || !p.roofPlanes.empty(); }
bool isTop(const Project &p, Id level) { return !p.levels().empty() && p.levels().back().id == level; }
} // namespace

ClearSpan longestClearSpan(const Project &p, Id level)
{
    ClearSpan best;
    const Frame f = frameFor(p, level);
    if (!f.valid)
        return best;
    for (double s : stations(f))
        for (const ChordLines &cl : chordLines(f, s))
            for (size_t i = 1; i < cl.at.size(); ++i) {
                const double faceA = cl.at[i - 1].first + cl.at[i - 1].second / 2, faceB = cl.at[i].first - cl.at[i].second / 2;
                if (faceB - faceA > best.span) {
                    best.span = faceB - faceA;
                    best.a = f.d * faceA + f.across * s;
                    best.b = f.d * faceB + f.across * s;
                    best.valid = true;
                }
            }
    return best;
}

// ------------------------------------------------------------ headers

namespace {
// Per storey, shared by every opening while the plan is unchanged.
struct StoreyCache {
    std::map<Id, Frame> frames;
    std::map<Id, double> layoutSpan;
    const Frame &frame(const Project &p, Id level)
    {
        auto it = frames.find(level);
        if (it == frames.end())
            it = frames.emplace(level, frameFor(p, level)).first;
        return it->second;
    }
    double span(const Project &p, Id level)
    {
        auto it = layoutSpan.find(level);
        if (it == layoutSpan.end())
            it = layoutSpan.emplace(level, overheadLayout(p, level).span).first;
        return it->second;
    }
};
HeaderLoad computeHeaderLoad(const Project &p, const Opening &o, StoreyCache &storeys);

// What a header's load depends on, cheap to build: the plan redraws, the 3D
// view and the framing all ask for every opening's header after each edit.
QByteArray headerFingerprint(const Project &p)
{
    QByteArray b;
    QDataStream ds(&b, QIODevice::WriteOnly);
    for (const Level &l : p.levels())
        ds << quint64(l.id) << l.elevation << l.height << l.attic;
    for (const Wall &w : p.walls())
        ds << quint64(w.id) << quint64(w.level) << w.start.x << w.start.y << w.end.x << w.end.y << w.thickness << w.height << int(w.kind)
           << int(w.roofRole) << w.roofPitch;
    for (const Room &r : p.rooms()) {
        ds << quint64(r.id) << quint64(r.level) << qint32(r.boundary.size());
        for (Vec2 v : r.boundary)
            ds << v.x << v.y;
    }
    ds << p.roof.enabled << int(p.roof.style) << p.roof.pitch << p.roof.overhang << int(p.roof.framing) << p.roof.turnRidge
       << qint32(p.roofPlanes.size()) << int(p.exterior.roofing) << p.info.snowLoad << p.info.lumber
       << p.defaults.exteriorWallThickness;
    return QCryptographicHash::hash(b, QCryptographicHash::Sha1);
}
} // namespace

HeaderLoad headerLoad(const Project &p, const Opening &o)
{
    struct Entry {
        QByteArray key;
        std::map<std::tuple<Id, Id, double, double>, HeaderLoad> loads;
        StoreyCache storeys;
    };
    thread_local std::deque<Entry> cache;
    const QByteArray key = headerFingerprint(p);
    auto it = std::find_if(cache.begin(), cache.end(), [&](const Entry &e) { return e.key == key; });
    if (it == cache.end()) {
        cache.push_front({key, {}, {}});
        if (cache.size() > 3)
            cache.pop_back();
        it = cache.begin();
    }
    const auto at = std::make_tuple(o.id, o.wallId, o.offset, o.width);
    if (auto f = it->loads.find(at); f != it->loads.end())
        return f->second;
    HeaderLoad h = computeHeaderLoad(p, o, it->storeys);
    it->loads.emplace(at, h);
    return h;
}

namespace {
HeaderLoad computeHeaderLoad(const Project &p, const Opening &o, StoreyCache &storeys)
{
    HeaderLoad h;
    const Wall *w = p.wall(o.wallId);
    if (!w)
        return h;
    const DesignLoads d = designLoads(p);
    const Vec2 dir = (w->end - w->start).normalized();
    const Vec2 at = w->start + dir * o.offset;
    const bool outside = w->kind == WallKind::Exterior;
    double roofTrib = 0, floorTrib = 0, wallAbove = 0;
    QStringList what;

    // Walk up the storeys while a wall stands over this one.
    const auto &levels = p.levels();
    size_t k = 0;
    while (k < levels.size() && levels[k].id != w->level)
        ++k;
    for (; k < levels.size(); ++k) {
        const Id lvl = levels[k].id;
        if (lvl != w->level) {
            // Is there a wall over this spot on the storey above?
            const Wall *over = nullptr;
            for (const Wall &u : p.walls())
                if (u.level == lvl && std::abs(cross(dir, (u.end - u.start).normalized())) < 0.05 &&
                    distance(closestPointOnSegment(at, u.start, u.end), at) < in(12)) {
                    over = &u;
                    break;
                }
            if (!over)
                break;
            wallAbove += over->height;
        }
        const Frame &f = storeys.frame(p, lvl);
        const bool square = f.valid && std::abs(dot(dir, f.d)) < 0.26;
        if (!isTop(p, lvl)) {
            if (square)
                floorTrib += tributary(f, at, w->thickness);
            continue;
        }
        // The top floor: the roof over it, and ceiling joists under rafters or with no roof.
        if (hasRoof(p) && outside && (square || hipLike(p.roof.style)))
            roofTrib += storeys.span(p, lvl) / 2 + p.roof.overhang;
        if (square && (!hasRoof(p) || p.roof.framing == RoofFraming::Rafters)) {
            const double t = tributary(f, at, w->thickness);
            h.total += t / kFt * (d.atticLive + d.atticDead);
            h.live += t / kFt * d.atticLive;
            if (t > 0)
                what << QObject::tr("ceiling joists");
        }
    }
    const double roofFt = roofTrib / kFt, floorFt = floorTrib / kFt;
    h.total += roofFt * (d.roofLoad() + d.roofDead + d.ceilingDead) + floorFt * (d.floorLive + d.floorDead) +
               wallAbove / kFt * d.wallDead;
    h.live += roofFt * d.roofLoad() + floorFt * d.floorLive;
    h.bearing = roofFt > 0 || floorFt > 0 || !what.isEmpty();
    if (floorFt > 0)
        what.prepend(QObject::tr("%1 of floor").arg(units::formatLength(floorTrib, p.unitSystem, 1)));
    if (roofFt > 0)
        what.prepend(QObject::tr("%1 of roof and ceiling").arg(units::formatLength(roofTrib, p.unitSystem, 1)));
    if (wallAbove > 0)
        what << QObject::tr("the wall above");
    h.carries = what.join(QStringLiteral(", "));
    h.duration = floorFt > 0 ? 1.0 : d.roofDuration();
    h.deflection = floorFt > 0 ? 360 : 240;
    return h;
}
} // namespace

namespace {
double headerClearSpan(const Opening &o) { return o.width + in(1); }  // the rough opening

// Headers to try in order, lightest first; three-ply and wide beams only in 2x6 walls.
QStringList headerLadder(double wallThickness)
{
    const bool wide = wallThickness >= in(6);
    QStringList out{QStringLiteral("(2) 2x6"), QStringLiteral("(2) 2x8"), QStringLiteral("(2) 2x10"), QStringLiteral("(2) 2x12")};
    if (wide)
        out << QStringLiteral("(3) 2x10") << QStringLiteral("(3) 2x12");
    out << QStringLiteral("1 3/4\" x 11 7/8\" LVL, 2 ply") << QStringLiteral("1 3/4\" x 14\" LVL, 2 ply");
    if (wide)
        out << QStringLiteral("1 3/4\" x 11 7/8\" LVL, 3 ply") << QStringLiteral("5 1/2\" x 13 1/2\" glulam");
    out << QStringLiteral("3 1/2\" x 11 7/8\" PSL") << QStringLiteral("W8x18 steel beam") << QStringLiteral("W10x22 steel beam");
    return out;
}

double headerAllowed(const Project &p, const QString &name, const HeaderLoad &h)
{
    return beamSpanIn(headerSection(p, name), h.total, h.live, h.duration, h.deflection) * kIn;
}
} // namespace

QString autoHeaderFor(const Project &p, const Opening &o)
{
    const Wall *w = p.wall(o.wallId);
    const bool exterior = !w || w->kind == WallKind::Exterior;
    if (!w)
        return headerSize(headerClearSpan(o), exterior);
    const HeaderLoad h = headerLoad(p, o);
    if (!h.bearing)
        return headerSize(headerClearSpan(o), exterior);  // the usual header over a non-bearing opening
    const QStringList ladder = headerLadder(w->thickness);
    for (const QString &name : ladder)
        if (headerAllowed(p, name, h) >= headerClearSpan(o) - 1.0)
            return name;
    return ladder.back();
}

// ------------------------------------------------------------ the checks

QString spanKindName(SpanKind k)
{
    switch (k) {
    case SpanKind::FloorJoists: return QObject::tr("Floor joists");
    case SpanKind::CeilingJoists: return QObject::tr("Ceiling joists");
    case SpanKind::Rafters: return QObject::tr("Rafters");
    case SpanKind::Header: return QObject::tr("Header");
    case SpanKind::Girder: return QObject::tr("Girder");
    }
    return {};
}

QString SpanCheck::label(units::System s) const
{
    if (!checked)
        return QObject::tr("%1: %2 span").arg(member, len(s, span));
    return QObject::tr("%1: %2 of %3%4").arg(member, len(s, span), len(s, allowed), ok() ? QString() : QObject::tr(" TOO LONG"));
}

QString SpanCheck::summary(units::System s) const
{
    QString what = kind == SpanKind::Header ? QObject::tr("The %1 header").arg(member)
                 : kind == SpanKind::Girder ? QObject::tr("The %1 girder").arg(member)
                                            : QObject::tr("%1 %2").arg(member, spanKindName(kind).toLower());
    if (!checked)
        return QObject::tr("%1 span %2: sized by the maker (%3)").arg(member, len(s, span), basis);
    if (ok())
        return QObject::tr("%1 spans %2 and can span %3 (%4)").arg(what, len(s, span), len(s, allowed), basis);
    QString t = QObject::tr("%1 spans %2 but can only span %3 (%4)").arg(what, len(s, span), len(s, allowed), basis);
    if (!needs.isEmpty())
        t += QObject::tr(": use %1").arg(needs);
    else if (kind == SpanKind::Header)
        t += QObject::tr(": no stock header carries it, so have it engineered or add a post");
    else
        t += QObject::tr(": add a bearing wall or beam, or have it engineered");
    return t;
}

namespace {
QString spacingText(double spacing) { return inchText(spacing / kIn); }

void addOverheadChecks(const Project &p, Id level, std::vector<SpanCheck> &out)
{
    const DesignLoads d = designLoads(p);
    const LumberSpecies sp = lumberSpecies(p);
    const bool top = isTop(p, level);
    if (top && hasRoof(p) && p.roof.framing == RoofFraming::Trusses) {
        const ClearSpan c = longestClearSpan(p, level);
        if (!c.valid)
            return;
        SpanCheck k;
        k.kind = SpanKind::Rafters;
        k.level = level;
        k.member = QObject::tr("Roof trusses @ 24\" o.c.");
        k.span = c.span, k.a = c.a, k.b = c.b;
        k.checked = false;
        k.basis = QObject::tr("designed by the truss maker for %1 psf roof load").arg(d.roofLoad());
        out.push_back(k);
        return;
    }
    if (!top) {
        // Floor joists: the beam-aware span and the joists the framing plan
        // picks, checked for this species. Spans nothing reaches are flagged
        // with the beams (add a beam), not here.
        const JoistSpan js = longestJoistSpan(p, level);
        if (js.valid && js.span > 0) {
            const JoistChoice jc = floorJoistsFor(js.span);
            SpanCheck k;
            k.kind = SpanKind::FloorJoists;
            k.level = level;
            k.span = js.span, k.a = js.a, k.b = js.b;
            const double spacing = in(16);
            k.member = QObject::tr("%1 @ %2 o.c.").arg(jc.name, spacingText(spacing));
            if (jc.name.startsWith(QStringLiteral("2x")) && jc.fits) {
                const MemberLoad load = floorLoad(d);
                k.allowed = sawnSpanIn(sp, nominalOf(jc.name), spacing / kIn, load) * kIn;
                k.basis = QObject::tr("%1, %2").arg(lumberSpeciesName(sp), basisText(load));
            } else {
                k.checked = false;
                k.basis = jc.fits ? QObject::tr("the I-joist maker's span table") : QObject::tr("too long for joists: add a beam");
            }
            out.push_back(k);
        }
    }
    const ClearSpan c = top ? longestClearSpan(p, level) : ClearSpan{};
    if (c.valid) {
        SpanCheck k;
        k.level = level;
        k.span = c.span, k.a = c.a, k.b = c.b;
        const double spacing = in(16);
        MemberLoad load;
        QString size;
        if (top) {
            k.kind = SpanKind::CeilingJoists;
            load = ceilingLoad(d);
            size = ceilingJoistSizeFor(p, c.span, spacing);
        } else {
            k.kind = SpanKind::FloorJoists;
            load = floorLoad(d);
            size = floorJoistSizeFor(p, c.span, spacing);
        }
        if (size.isEmpty() && !top) {
            // Past a 2x12: I-joists, sized from their maker's table.
            k.member = QObject::tr("11 7/8\" I-joists @ 16\" o.c.");
            k.checked = false;
            k.basis = QObject::tr("the I-joist maker's span table");
        } else {
            k.member = QObject::tr("%1 @ %2 o.c.").arg(size.isEmpty() ? QStringLiteral("2x12") : size, spacingText(spacing));
            const int nominal = size.isEmpty() ? 12 : nominalOf(size);
            k.allowed = sawnSpanIn(sp, nominal, spacing / kIn, load) * kIn;
            k.basis = QObject::tr("%1, %2").arg(lumberSpeciesName(sp), basisText(load));
        }
        out.push_back(k);
    }
    if (top && hasRoof(p) && p.roof.framing == RoofFraming::Rafters) {
        const RoofModel roof = buildRoof(p);
        double run = 0;
        Vec2 a, b;
        for (const RoofMember &m : roofMembers(roof, RoofFraming::Rafters))
            if (distance(m.a, m.b) > run)
                run = distance(m.a, m.b), a = m.a, b = m.b;
        if (run > 0) {
            const double clear = std::max(0.0, run - roof.overhang);
            const MemberLoad load = rafterLoad(p, d, vaultedTopFloor(p));
            const QString size = rafterSizeFor(p, clear);
            SpanCheck k;
            k.kind = SpanKind::Rafters;
            k.level = level;
            k.member = QObject::tr("%1 @ 16\" o.c.").arg(size.isEmpty() ? QStringLiteral("2x12") : size);
            k.span = clear;
            k.a = a;
            k.b = a + (b - a).normalized() * clear;
            k.allowed = sawnSpanIn(sp, size.isEmpty() ? 12 : nominalOf(size), 16, load) * kIn;
            k.basis = QObject::tr("%1, %2%3").arg(lumberSpeciesName(sp), basisText(load),
                                                  d.snowGiven ? QObject::tr(", %1 psf ground snow").arg(d.groundSnow) : QString());
            out.push_back(k);
        }
    }
}

void addHeaderChecks(const Project &p, Id level, std::vector<SpanCheck> &out)
{
    for (const Opening &o : p.openings()) {
        const Wall *w = p.wall(o.wallId);
        if (!w || w->level != level || o.phase == Phase::Demolish)
            continue;
        const HeaderLoad h = headerLoad(p, o);
        if (!h.bearing)
            continue;  // only the wall over it: any header does
        SpanCheck k;
        k.kind = SpanKind::Header;
        k.level = level;
        k.id = o.id;
        k.member = headerFor(p, o);
        k.span = headerClearSpan(o);
        const Vec2 dir = (w->end - w->start).normalized();
        k.a = w->start + dir * (o.offset - o.width / 2);
        k.b = w->start + dir * (o.offset + o.width / 2);
        k.allowed = headerAllowed(p, k.member, h);
        k.basis = QObject::tr("carries %1, %2 plf").arg(h.carries).arg(std::round(h.total));
        if (!k.ok()) {
            const QString need = autoHeaderFor(p, o);
            if (need != k.member && headerAllowed(p, need, h) >= k.span - 1.0)
                k.needs = need;
        }
        // Jack studs to carry the end reaction in bearing on the plate (Fc perp).
        const BeamSection sec = headerSection(p, k.member);
        const double reaction = h.total * (k.span / kFt) / 2;  // lb
        const double perJack = 1.5 * (w->thickness >= in(6) ? 5.5 : 3.5) * sec.fcPerp;
        const int jacks = perJack > 0 ? std::max(1, int(std::ceil(reaction / perJack))) : 1;
        if (jacks > 1)
            k.note = QObject::tr("%1 jack studs each end").arg(jacks);
        out.push_back(k);
    }
}

void addFoundationChecks(const Project &p, std::vector<SpanCheck> &out)
{
    const FoundationSettings &f = p.foundation;
    if (!hasFramedFloor(f.kind))
        return;
    const FoundationPlan plan = foundationPlan(p);
    if (plan.empty())
        return;
    const DesignLoads d = designLoads(p);
    const LumberSpecies sp = lumberSpecies(p);
    // The joists: the widest bay between the walls and girders, drawn through the middle.
    const Vec2 jd = plan.joistDirection, across = std::abs(jd.x) > 0.5 ? Vec2{0, 1} : Vec2{1, 0};
    double lo = 1e18, hi = -1e18, s0 = 1e18, s1 = -1e18;
    for (Vec2 v : plan.wallInner) {
        lo = std::min(lo, dot(v, jd)), hi = std::max(hi, dot(v, jd));
        s0 = std::min(s0, dot(v, across)), s1 = std::max(s1, dot(v, across));
    }
    std::vector<std::pair<double, double>> lines{{lo, 0}, {hi, 0}};
    for (const FoundationBeam &b : plan.beams)
        if (distance(b.a, b.b) > 1 && std::abs(dot((b.b - b.a).normalized(), jd)) < 0.2)
            lines.push_back({dot((b.a + b.b) * 0.5, jd), beamSize(b.size).width});
    std::sort(lines.begin(), lines.end());
    double best = 0, from = lo, to = hi;
    for (size_t i = 1; i < lines.size(); ++i) {
        const double a = lines[i - 1].first + lines[i - 1].second / 2, b = lines[i].first - lines[i].second / 2;
        if (b - a > best)
            best = b - a, from = a, to = b;
    }
    const double mid = (s0 + s1) / 2;
    SpanCheck k;
    k.kind = SpanKind::FloorJoists;
    k.level = plan.level;
    k.span = best;
    k.a = jd * from + across * mid;
    k.b = jd * to + across * mid;
    const MemberLoad load = floorLoad(d);
    k.member = QObject::tr("%1 @ %2 o.c.").arg(floorJoistName(f.joist), spacingText(f.joistSpacing));
    if (isIJoist(f.joist)) {
        k.allowed = maxJoistSpan(f);
        k.basis = QObject::tr("a typical I-joist series; check the maker's table");
    } else {
        const int nominal = f.joist == FloorJoist::TwoBy8 ? 8 : f.joist == FloorJoist::TwoBy10 ? 10 : 12;
        k.allowed = sawnSpanIn(sp, nominal, f.joistSpacing / kIn, load) * kIn;
        k.basis = QObject::tr("%1, %2").arg(lumberSpeciesName(sp), basisText(load));
        if (!k.ok())
            for (int n : {10, 12})
                if (n > nominal && sawnSpanIn(sp, n, f.joistSpacing / kIn, load) * kIn >= best - 1.0) {
                    k.needs = QObject::tr("2x%1 joists, or a girder under them").arg(n);
                    break;
                }
    }
    k.note = QObject::tr("Floor over the %1").arg(f.kind == FoundationKind::Basement ? QObject::tr("basement") : QObject::tr("crawlspace"));
    out.push_back(k);

    // Girders: each carries half the joist bay on either side.
    for (const FoundationBeam &b : plan.beams) {
        const BeamBearing bearing = beamBearing(plan, b);
        if (bearing.longestSpan <= 0)
            continue;
        double trib = 0;
        const double t = dot((b.a + b.b) * 0.5, jd);
        for (size_t i = 0; i < lines.size(); ++i)
            if (std::abs(lines[i].first - t) < in(2)) {
                if (i > 0)
                    trib += (lines[i].first - lines[i - 1].first) / 2;
                if (i + 1 < lines.size())
                    trib += (lines[i + 1].first - lines[i].first) / 2;
                break;
            }
        if (trib <= 0)
            trib = best;
        const double total = trib / kFt * (d.floorLive + d.floorDead), live = trib / kFt * d.floorLive;
        SpanCheck g;
        g.kind = SpanKind::Girder;
        g.level = plan.level;
        g.id = b.id;
        g.member = beamSize(b.size).name;
        g.span = bearing.longestSpan;
        g.a = b.a, g.b = b.b;
        g.allowed = beamSpanIn(girderSection(p, b.size), total, live, 1.0, 360) * kIn;
        g.basis = QObject::tr("carries %1 of floor, %2 plf").arg(units::formatLength(trib, p.unitSystem, 1)).arg(std::round(total));
        if (!g.ok()) {
            for (const BeamSize &s : beamSizes())
                if (beamSpanIn(girderSection(p, s.key), total, live, 1.0, 360) * kIn >= g.span - 1.0 && s.width <= in(5.5)) {
                    g.needs = QObject::tr("%1, or posts closer together").arg(s.name);
                    break;
                }
            if (g.needs.isEmpty())
                g.needs = QObject::tr("posts closer together");
        }
        out.push_back(g);
    }
}

// Beams in the floors and ceilings, from their own design (beams.h). Their
// problems are listed with the beams, so these are for the plan and the list.
void addFloorBeamChecks(const Project &p, std::vector<SpanCheck> &out)
{
    for (const FloorBeam &b : p.floorBeams) {
        const BeamDesign d = designBeam(p, b);
        if (!d.valid || d.longestSpan <= 0)
            continue;
        SpanCheck g;
        g.kind = SpanKind::Girder;
        g.level = b.level;
        g.id = b.id;
        g.member = d.mark.isEmpty() ? d.sizeName : QObject::tr("%1: %2").arg(d.mark, d.sizeName);
        g.span = d.longestSpan;
        g.a = b.a, g.b = b.b;
        g.allowed = d.allowed;
        g.basis = d.basis;
        g.needs = d.needs;
        out.push_back(g);
    }
}

// Every check, cached by the saved plan: the plan, the checker and the
// properties panel ask for them often.
const std::vector<SpanCheck> &allChecks(const Project &p)
{
    const QByteArray key =
        QCryptographicHash::hash(QJsonDocument(toJson(p)).toJson(QJsonDocument::Compact), QCryptographicHash::Sha1);
    thread_local std::deque<std::pair<QByteArray, std::vector<SpanCheck>>> cache;
    for (const auto &[k, checks] : cache)
        if (k == key)
            return checks;
    std::vector<SpanCheck> out;
    for (const Level &l : p.levels()) {
        addOverheadChecks(p, l.id, out);
        addHeaderChecks(p, l.id, out);
    }
    addFoundationChecks(p, out);
    addFloorBeamChecks(p, out);
    cache.emplace_front(key, std::move(out));
    if (cache.size() > 3)
        cache.pop_back();
    return cache.front().second;
}
} // namespace

std::vector<SpanCheck> spanChecks(const Project &p, Id level)
{
    std::vector<SpanCheck> out;
    for (const SpanCheck &c : allChecks(p))
        if (level == 0 || c.level == level)
            out.push_back(c);
    return out;
}

std::vector<PlanIssue> spanIssues(const Project &p)
{
    std::vector<PlanIssue> out;
    for (const SpanCheck &c : spanChecks(p)) {
        if (c.ok())
            continue;
        if (c.kind == SpanKind::Girder && std::any_of(p.floorBeams.begin(), p.floorBeams.end(), [&](const FloorBeam &b) { return b.id == c.id; }))
            continue;  // the beam checker lists it, with its fix
        PlanIssue i;
        i.category = QObject::tr("Structure");
        i.level = c.level;
        i.at = (c.a + c.b) * 0.5;
        if (c.id)
            i.ids = {c.id};
        i.text = c.summary(p.unitSystem);
        out.push_back(i);
    }
    return out;
}

bool fixHeaderSpan(Project &p, Id openingId)
{
    const Opening *o = p.opening(openingId);
    if (!o)
        return false;
    Opening copy = *o;
    const QString need = autoHeaderFor(p, copy);
    if (need == headerFor(p, copy))
        return false;
    copy.header = need;
    p.replaceOpening(copy);
    return true;
}

} // namespace hewn
