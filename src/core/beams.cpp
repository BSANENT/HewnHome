#include "beams.h"

#include "foundation.h"
#include "materials.h"
#include "roof.h"  // exteriorOutline
#include "stairs.h"  // levelAbove

#include <QObject>
#include <map>
#include <algorithm>
#include <cmath>
#include <optional>

namespace hewn {

namespace {

constexpr double kIn = 25.4;
constexpr double kFt = 304.8;
double in(double v) { return v * kIn; }
double ft(double v) { return v * kFt; }
QString len(const Project &p, double mm) { return units::formatLength(mm, p.unitSystem); }

// ------------------------------------------------------------ design values

// A beam's section and allowable stresses: psi, in, in³, in⁴, in².
struct Section {
    double fb = 0, fv = 0, e = 0;
    double s = 0, i = 0, area = 0;
    bool steel = false;
};

Section woodSection(double fb, double fv, double e, double w, double d)
{
    return {fb, fv, e, w * d * d / 6, w * d * d * d / 12, w * d, false};
}

// #2 Douglas fir-larch (NDS Supplement Table 4A) with its size factor; LVL,
// glulam and steel W-shapes at typical published values (ASD, Fy = 50 ksi).
Section sectionFor(const BeamSize &b)
{
    const double w = b.width / kIn, d = b.depth / kIn;
    switch (b.material) {
    case BeamMaterial::Lumber: {
        const int nominal = int(std::round(d + 0.75));
        const double cf = nominal <= 8 ? 1.2 : nominal == 10 ? 1.1 : 1.0;
        return woodSection(900 * cf, 180, 1.6e6, w, d);
    }
    case BeamMaterial::Lvl: {
        const double size = d > 12 ? std::pow(12 / d, 1.0 / 9) : 1.0;
        return woodSection(2600 * size, 285, 2.0e6, w, d);
    }
    case BeamMaterial::Glulam: {
        const double size = d > 12 ? std::pow(12 / d, 1.0 / 9) : 1.0;
        return woodSection(2400 * size, 265, 1.8e6, w, d);
    }
    case BeamMaterial::Steel: {
        struct W {
            const char *name;
            double d, tw, sx, ix;
        };
        static const W shapes[] = {{"W8x18", 8.14, 0.23, 15.2, 61.9},
                                   {"W8x24", 7.93, 0.245, 20.9, 82.7},
                                   {"W10x26", 10.33, 0.26, 27.9, 144},
                                   {"W12x26", 12.22, 0.23, 33.4, 204}};
        for (const W &s : shapes)
            if (b.key == QLatin1String(s.name))
                return {33000, 20000, 29e6, s.sx, s.ix, 1.5 * s.d * s.tw, true};
        return {};
    }
    }
    return {};
}

// Allowable span, mm, of a simply supported beam under a uniform load (plf).
double allowedSpan(const BeamSize &b, double totalPlf, double livePlf, double deflection)
{
    const Section s = sectionFor(b);
    if (s.s <= 0)
        return 0;
    const double wT = totalPlf / 12.0, wL = livePlf / 12.0;
    if (wT <= 0)
        return 1e12;
    const double bending = std::sqrt(8 * s.fb * s.s / wT);
    const double shear = 4 * s.fv * s.area / (3 * wT);
    const double defl = wL > 0 ? std::cbrt(384 * s.e * s.i / (5 * deflection * wL)) : 1e9;
    return std::min({bending, shear, defl}) * kIn;
}

// Sawn #2 DF-L joists at 16" on centre (repetitive member), mm.
double sawnJoistSpan(int nominal, double live, double dead, double deflection)
{
    const double d = nominal == 8 ? 7.25 : nominal == 10 ? 9.25 : 11.25;
    const double cf = nominal == 8 ? 1.2 : nominal == 10 ? 1.1 : 1.0;
    const Section s = woodSection(900 * cf * 1.15, 180, 1.6e6, 1.5, d);
    const double perIn = 16.0 / 144.0;
    const double wT = (live + dead) * perIn, wL = live * perIn;
    const double bending = std::sqrt(8 * s.fb * s.s / wT);
    const double shear = 4 * s.fv * s.area / (3 * wT);
    const double defl = std::cbrt(384 * s.e * s.i / (5 * deflection * wL));
    return std::min({bending, shear, defl}) * kIn;
}

// Candidates for an automatic size, cheapest first: built-up lumber, then LVL,
// glulam and steel, each from the smallest section up.
std::vector<const BeamSize *> autoCandidates()
{
    std::vector<const BeamSize *> out;
    for (const BeamSize &b : beamSizes())
        out.push_back(&b);
    std::stable_sort(out.begin(), out.end(), [](const BeamSize *a, const BeamSize *b) {
        if (a->material != b->material)
            return int(a->material) < int(b->material);
        return a->width * a->depth < b->width * b->depth;
    });
    return out;
}

std::vector<const Wall *> wallsOn(const Project &p, Id level)
{
    std::vector<const Wall *> out;
    for (const Wall &w : p.walls())
        if (w.level == level && w.phase != Phase::Demolish && w.length() > 1)
            out.push_back(&w);
    return out;
}

// The wall on `level` that `pt` sits on (within its thickness and `slack`).
const Wall *wallUnder(const Project &p, Id level, Vec2 pt, double slack)
{
    const Wall *best = nullptr;
    double bestD = 1e18;
    for (const Wall *w : wallsOn(p, level)) {
        const double d = distance(pt, closestPointOnSegment(pt, w->start, w->end));
        if (d <= w->thickness / 2 + slack && d < bestD)
            best = w, bestD = d;
    }
    return best;
}

double ceilingHeight(const Project &p, const Level &l)
{
    double h = 0;
    for (const Wall *w : wallsOn(p, l.id))
        h = std::max(h, w->height);
    return h > 0 ? h : p.defaults.wallHeight;
}

// Where something crossing the joists stops them: a position along the
// joists and its half-width.
struct Stop {
    double t, half;
};

// Interior walls square to the joists and long enough to bear on, and the
// beams, on `level`, as segments with their half-widths.
struct Bearer {
    Vec2 a, b;
    double half;
};
std::vector<Bearer> bearers(const Project &p, Id level, Vec2 dir, Id skipBeam = 0)
{
    std::vector<Bearer> out;
    for (const Wall *w : wallsOn(p, level))
        if (w->kind != WallKind::Exterior && w->height >= in(60) && w->length() >= ft(3) &&
            std::abs(dot((w->end - w->start).normalized(), dir)) < 0.26)
            out.push_back({w->start, w->end, w->thickness / 2});
    for (const FloorBeam &b : p.floorBeams)
        if (b.level == level && b.id != skipBeam && std::abs(dot((b.b - b.a).normalized(), dir)) < 0.5)
            out.push_back({b.a, b.b, beamSize(b.size.isEmpty() ? QStringLiteral("3-lvl11.875") : b.size).width / 2});
    return out;
}

// Where the line through `at` along the axis `alongY` crosses a bearer, as a
// position along that axis.
std::optional<double> crossing(const Bearer &br, double at, bool alongY)
{
    const double a0 = alongY ? br.a.x : br.a.y, b0 = alongY ? br.b.x : br.b.y;
    if ((at - a0) * (at - b0) > 0 || std::abs(b0 - a0) < 1e-6)
        return std::nullopt;
    const double k = (at - a0) / (b0 - a0);
    const Vec2 q = br.a + (br.b - br.a) * k;
    return alongY ? q.y : q.x;
}

// The clear stretches between bearings along the joists' line at `at` (an x
// when the joists run along y).
struct Gap {
    double from, to;  // faces of the bearings
};
std::vector<Gap> joistGaps(const Project &p, Id level, const Polygon &outline, double at, bool alongY,
                           const std::vector<Bearer> &bs)
{
    std::vector<Gap> out;
    const double ext = p.defaults.exteriorWallThickness;
    for (const Segment &chord : polygonChords(outline, at, !alongY)) {
        double lo = alongY ? chord.a.y : chord.a.x, hi = alongY ? chord.b.y : chord.b.x;
        if (lo > hi)
            std::swap(lo, hi);
        std::vector<Stop> stops{{lo, ext}, {hi, ext}};
        for (const Bearer &b : bs)
            if (auto t = crossing(b, at, alongY); t && *t > lo + ext && *t < hi - ext)
                stops.push_back({*t, b.half});
        std::sort(stops.begin(), stops.end(), [](const Stop &x, const Stop &y) { return x.t < y.t; });
        for (size_t i = 0; i + 1 < stops.size(); ++i) {
            const double from = i == 0 ? stops[i].t + stops[i].half : stops[i].t + stops[i].half;
            const double to = stops[i + 1].t - stops[i + 1].half;
            if (to > from)
                out.push_back({from, to});
        }
    }
    return out;
}

Vec2 axisPoint(double at, double t, bool alongY) { return alongY ? Vec2{at, t} : Vec2{t, at}; }

} // namespace

// ------------------------------------------------------------ editing

FloorBeam *floorBeam(Project &p, Id id)
{
    for (FloorBeam &b : p.floorBeams)
        if (b.id == id)
            return &b;
    return nullptr;
}

const FloorBeam *floorBeam(const Project &p, Id id)
{
    for (const FloorBeam &b : p.floorBeams)
        if (b.id == id)
            return &b;
    return nullptr;
}

QString beamMark(const Project &p, Id id)
{
    for (size_t i = 0; i < p.floorBeams.size(); ++i)
        if (p.floorBeams[i].id == id)
            return QStringLiteral("B%1").arg(i + 1);
    return {};
}

QString beamPostKindName(BeamPostKind kind)
{
    switch (kind) {
    case BeamPostKind::Post6x6: return QObject::tr("6x6 post");
    case BeamPostKind::BuiltUp2x6: return QObject::tr("Built-up (3) 2x6 post");
    case BeamPostKind::SteelColumn: return QObject::tr("Adjustable steel column");
    }
    return {};
}

Id addFloorBeam(Project &p, Id level, Vec2 a, Vec2 b, bool flush)
{
    FloorBeam beam;
    beam.id = p.nextId();
    beam.level = level;
    beam.a = a, beam.b = b;
    beam.flush = flush;
    for (const auto &[end, along] : {std::pair{a, 0.0}, std::pair{b, distance(a, b)}})
        if (!wallUnder(p, level, end, in(1)))
            beam.posts.push_back(along);
    p.floorBeams.push_back(beam);
    return beam.id;
}

bool removeFloorBeam(Project &p, Id id)
{
    const auto n = p.floorBeams.size();
    std::erase_if(p.floorBeams, [id](const FloorBeam &b) { return b.id == id; });
    return p.floorBeams.size() != n;
}

bool addBeamPost(Project &p, Id id, double along)
{
    FloorBeam *b = floorBeam(p, id);
    if (!b)
        return false;
    along = std::clamp(along, 0.0, distance(b->a, b->b));
    if (std::any_of(b->posts.begin(), b->posts.end(), [&](double x) { return std::abs(x - along) < in(6); }))
        return false;
    b->posts.push_back(along);
    std::sort(b->posts.begin(), b->posts.end());
    return true;
}

bool removeBeamPost(Project &p, Id id, int index)
{
    FloorBeam *b = floorBeam(p, id);
    if (!b || index < 0 || index >= int(b->posts.size()))
        return false;
    b->posts.erase(b->posts.begin() + index);
    return true;
}

int addPostsToSpan(Project &p, Id id, double maxSpan)
{
    const FloorBeam *b = floorBeam(p, id);
    if (!b)
        return 0;
    if (maxSpan <= 0) {
        const BeamDesign d = designBeam(p, *b);
        maxSpan = d.allowed;
    }
    maxSpan = std::max(maxSpan, ft(4));
    int added = 0;
    for (int guard = 0; guard < 20; ++guard) {
        const BeamDesign d = designBeam(p, *floorBeam(p, id));
        size_t worst = 0;
        double longest = 0;
        for (size_t i = 0; i + 1 < d.supports.size(); ++i)
            if (const double s = d.supports[i + 1].along - d.supports[i].along; s > longest)
                longest = s, worst = i;
        if (longest <= maxSpan + 1.0 || d.supports.size() < 2)
            break;
        // Split the longest span evenly.
        const int pieces = int(std::ceil(longest / maxSpan));
        const double from = d.supports[worst].along;
        for (int k = 1; k < pieces; ++k)
            added += addBeamPost(p, id, from + longest * k / pieces) ? 1 : 0;
    }
    return added;
}

void extendFloorBeamToWalls(Project &p, Id id)
{
    FloorBeam *b = floorBeam(p, id);
    if (!b || distance(b->a, b->b) < 1)
        return;
    const Vec2 u = (b->b - b->a).normalized();
    const double oldLen = distance(b->a, b->b);
    auto reach = [&](Vec2 from, Vec2 dir) {
        // The nearest wall face ahead (or the far side of the house).
        double best = ft(60);
        for (const Wall *w : wallsOn(p, b->level)) {
            const Vec2 wd = w->end - w->start;
            const double den = dir.x * wd.y - dir.y * wd.x;
            if (std::abs(den) < 1e-9)
                continue;
            const Vec2 r = w->start - from;
            const double t = (r.x * wd.y - r.y * wd.x) / den;
            const double s = (r.x * dir.y - r.y * dir.x) / den;
            if (t > -1 && s >= -0.02 && s <= 1.02)
                best = std::min(best, std::max(0.0, t));
        }
        return best;
    };
    const double back = wallUnder(p, b->level, b->a, 0) ? 0.0 : reach(b->a, u * -1.0);
    const double fwd = wallUnder(p, b->level, b->b, 0) ? 0.0 : reach(b->b, u);
    if (back >= ft(60) || fwd >= ft(60))
        return;
    b->a = b->a - u * back;
    b->b = b->b + u * fwd;
    // Posts keep their places on the plan; end posts that now land on walls go.
    const double newLen = distance(b->a, b->b);
    std::vector<double> kept;
    for (double x : b->posts) {
        // End posts go with their ends, and go when the end now lands on a wall.
        const double at = x < 1.0 ? 0.0 : x > oldLen - 1.0 ? newLen : x + back;
        if ((at < 1.0 || at > newLen - 1.0) && wallUnder(p, b->level, b->a + u * at, in(1)))
            continue;
        kept.push_back(at);
    }
    b->posts = kept;
}

Vec2 joistDirection(const Project &p, Id level)
{
    const Polygon outline = exteriorOutline(p, level);
    double minX = 1e18, maxX = -1e18, minY = 1e18, maxY = -1e18;
    for (Vec2 v : outline) {
        minX = std::min(minX, v.x), maxX = std::max(maxX, v.x);
        minY = std::min(minY, v.y), maxY = std::max(maxY, v.y);
    }
    return (maxX - minX) >= (maxY - minY) ? Vec2{0, 1} : Vec2{1, 0};
}

// ------------------------------------------------------------ joist spans

JoistChoice floorJoistsFor(double clear)
{
    for (int n : {10, 12}) {
        const double allowed = sawnJoistSpan(n, 40, 10, 360);
        if (clear <= allowed + 1.0)
            return {QStringLiteral("2x%1").arg(n), in(n == 10 ? 9.25 : 11.25), allowed, true};
    }
    // Engineered I-joists at 16": typical published spans for 40/10, L/480.
    if (clear <= ft(19) + 1.0)
        return {QStringLiteral("11 7/8\" I-joist"), in(11.875), ft(19), true};
    if (clear <= ft(21) + 1.0)
        return {QStringLiteral("14\" I-joist"), in(14), ft(21), true};
    return {QStringLiteral("14\" I-joist"), in(14), ft(21), false};
}

JoistSpan longestJoistSpan(const Project &p, Id level)
{
    JoistSpan out;
    const Polygon outline = exteriorOutline(p, level);
    if (outline.size() < 3)
        return out;
    const Vec2 dir = joistDirection(p, level);
    const bool alongY = std::abs(dir.y) > 0.5;
    out.direction = dir;
    out.valid = true;
    double lo = 1e18, hi = -1e18;
    for (Vec2 v : outline)
        lo = std::min(lo, alongY ? v.x : v.y), hi = std::max(hi, alongY ? v.x : v.y);
    const std::vector<Bearer> bs = bearers(p, level, dir);
    const double ext = p.defaults.exteriorWallThickness;
    for (double at = lo + ext + in(8); at < hi - ext - in(4); at += in(16))
        for (const Gap &g : joistGaps(p, level, outline, at, alongY, bs))
            if (g.to - g.from > out.span) {
                out.span = g.to - g.from;
                out.a = axisPoint(at, g.from, alongY);
                out.b = axisPoint(at, g.to, alongY);
            }
    return out;
}

// ------------------------------------------------------------ design

QString autoBeamSize(const Project &p, const FloorBeam &beam)
{
    FloorBeam probe = beam;
    probe.size = QStringLiteral("auto");  // not empty, so designBeam doesn't recurse
    BeamDesign d = designBeam(p, probe);
    const BeamSize *last = nullptr;
    for (const BeamSize *b : autoCandidates()) {
        if (beam.flush && b->depth < d.joistDepth - 1.0)
            continue;  // a flush beam is at least as deep as the joists hanging on it
        if (b->width > in(5.5))
            continue;  // fits in a 2x6 wall
        last = b;
        if (allowedSpan(*b, d.totalPlf, d.livePlf, d.deflection) >= d.longestSpan - 1.0)
            return b->key;
    }
    return last ? last->key : QStringLiteral("3-lvl11.875");
}

BeamDesign designBeam(const Project &p, const FloorBeam &beam)
{
    BeamDesign d;
    const Level *lvl = p.level(beam.level);
    d.length = distance(beam.a, beam.b);
    if (!lvl || d.length < 1)
        return d;
    d.valid = true;
    d.mark = beamMark(p, beam.id);
    d.direction = (beam.b - beam.a).normalized();
    const Level *above = levelAbove(p, beam.level);
    d.carriesFloor = above && !above->attic;
    const Vec2 jd = joistDirection(p, beam.level);
    d.squareToJoists = std::abs(dot(d.direction, jd)) < 0.5;

    // What it carries: half the joist span on each side, the most anywhere along it.
    const Polygon outline = exteriorOutline(p, beam.level);
    const bool alongY = std::abs(jd.y) > 0.5;
    const std::vector<Bearer> bs = bearers(p, beam.level, jd);
    if (d.squareToJoists && outline.size() >= 3) {
        for (int k = 1; k < 8; ++k) {
            const Vec2 q = beam.a + (beam.b - beam.a) * (k / 8.0);
            const double at = alongY ? q.x : q.y, t = alongY ? q.y : q.x;
            double side[2] = {0, 0};
            for (const Gap &g : joistGaps(p, beam.level, outline, at, alongY, bs)) {
                if (g.to <= t + in(6) && g.to >= t - in(6))
                    side[0] = std::max(side[0], g.to - g.from);
                else if (g.from >= t - in(6) && g.from <= t + in(6))
                    side[1] = std::max(side[1], g.to - g.from);
            }
            d.tributary = std::max(d.tributary, (side[0] + side[1]) / 2);
        }
    }
    if (d.tributary <= 0)
        d.tributary = in(16);  // along the joists: about one joist's share
    double live = 40, dead = 10;
    d.deflection = 360;
    if (!d.carriesFloor) {
        live = 20, dead = 10, d.deflection = 240;  // ceiling joists, attic with limited storage
    }
    d.livePlf = d.tributary / kFt * live;
    d.totalPlf = d.tributary / kFt * (live + dead);
    // A wall standing on it on the floor above adds its weight.
    double wallPlf = 0;
    if (above)
        for (const Wall *w : wallsOn(p, above->id))
            if (std::abs(dot((w->end - w->start).normalized(), d.direction.perpendicular())) < 0.05 &&
                std::abs(dot(w->start - beam.a, d.direction.perpendicular())) < in(8)) {
                const double s = dot(w->start - beam.a, d.direction), e = dot(w->end - beam.a, d.direction);
                if (std::max(s, e) > in(12) && std::min(s, e) < d.length - in(12))
                    wallPlf = std::max(wallPlf, w->height / kFt * 10);  // 10 psf of wall
            }
    d.totalPlf += wallPlf;
    d.basis = QObject::tr("carries %1 of %2: %3 plf (%4 live, %5 dead%6), L/%7")
                  .arg(len(p, d.tributary), d.carriesFloor ? QObject::tr("floor") : QObject::tr("ceiling and attic"))
                  .arg(std::round(d.totalPlf))
                  .arg(live)
                  .arg(dead)
                  .arg(wallPlf > 0 ? QObject::tr(", plus the wall on it") : QString())
                  .arg(d.deflection);

    // Joists and heights.
    d.floorZ = lvl->elevation;
    d.ceiling = lvl->elevation + ceilingHeight(p, *lvl);
    if (d.carriesFloor) {
        const JoistSpan js = longestJoistSpan(p, beam.level);
        const JoistChoice jc = floorJoistsFor(js.span);
        d.joists = QObject::tr("%1 floor joists").arg(jc.name);
        d.joistDepth = jc.depth;
        const double joistTop = above->elevation - p.foundation.subfloorThickness;
        d.top = beam.flush ? joistTop : joistTop - d.joistDepth;
    } else {
        d.joists = QObject::tr("2x6 ceiling joists");
        d.joistDepth = in(5.5);
        const double ceiling = lvl->elevation + ceilingHeight(p, *lvl);
        d.top = beam.flush ? ceiling + d.joistDepth : ceiling;
    }

    // Supports: the ends on walls, and the posts.
    std::vector<BeamSupport> sup;
    for (const auto &[end, along] : {std::pair{beam.a, 0.0}, std::pair{beam.b, d.length}})
        if (const Wall *w = wallUnder(p, beam.level, end, in(1))) {
            BeamSupport s;
            s.along = along, s.at = end, s.wall = true, s.wallId = w->id, s.end = true;
            sup.push_back(s);
        }
    for (double x : beam.posts) {
        if (std::any_of(sup.begin(), sup.end(), [&](const BeamSupport &s) { return std::abs(s.along - x) < in(3); }))
            continue;
        BeamSupport s;
        s.along = std::clamp(x, 0.0, d.length);
        s.at = beam.a + d.direction * s.along;
        s.end = s.along < in(6) || s.along > d.length - in(6);
        sup.push_back(s);
    }
    std::sort(sup.begin(), sup.end(), [](const BeamSupport &x, const BeamSupport &y) { return x.along < y.along; });
    for (size_t i = 0; i + 1 < sup.size(); ++i)
        d.longestSpan = std::max(d.longestSpan, sup[i + 1].along - sup[i].along);
    const bool startFree = sup.empty() || sup.front().along > in(6), endFree = sup.empty() || sup.back().along < d.length - in(6);
    if (startFree || endFree) {
        d.unsupportedEnd = startFree && endFree ? QObject::tr("Neither end has a wall or post under it")
                           : startFree          ? QObject::tr("The start end has no wall or post under it")
                                                : QObject::tr("The far end has no wall or post under it");
        d.problems << d.unsupportedEnd;
    }
    if (sup.size() < 2)
        d.longestSpan = d.length;

    // Size.
    d.autoSized = beam.size.isEmpty();
    d.sizeKey = d.autoSized ? autoBeamSize(p, beam) : beam.size == QLatin1String("auto") ? QStringLiteral("3-lvl11.875") : beam.size;
    const BeamSize &size = beamSize(d.sizeKey);
    d.sizeKey = size.key;
    d.sizeName = size.name;
    d.width = size.width, d.depth = size.depth;
    d.bottom = d.top - d.depth;
    d.allowed = allowedSpan(size, d.totalPlf, d.livePlf, d.deflection);
    if (!d.ok()) {
        for (const BeamSize *b : autoCandidates())
            if (b->width <= in(5.5) && (!beam.flush || b->depth >= d.joistDepth - 1.0) &&
                allowedSpan(*b, d.totalPlf, d.livePlf, d.deflection) >= d.longestSpan - 1.0) {
                d.needs = QObject::tr("%1, or a post to shorten the span").arg(b->name);
                break;
            }
        if (d.needs.isEmpty())
            d.needs = QObject::tr("posts to shorten the span");
        d.undersized = QObject::tr("A %1 spans %2 here; %3 needs %4").arg(size.name, len(p, d.allowed), len(p, d.longestSpan), d.needs);
        d.problems << d.undersized;
    }
    if (beam.flush && d.depth < d.joistDepth - 1.0)
        d.problems << QObject::tr("Shallower than the %1: they can't hang on it flush").arg(d.joists);
    if (!d.squareToJoists)
        d.problems << QObject::tr("Runs the same way as the joists, so it carries little of the floor");

    // Reactions, and what carries each support down to the ground.
    const double perFt = d.totalPlf;
    const std::vector<Level> &levels = p.levels();
    const bool lowest = !levels.empty() && levels.front().id == beam.level;
    const Level *below = p.levelBelow(beam.level);
    for (size_t i = 0; i < sup.size(); ++i) {
        BeamSupport &s = sup[i];
        const double left = i > 0 ? s.along - sup[i - 1].along : (s.along > 0 ? s.along : 0);
        const double right = i + 1 < sup.size() ? sup[i + 1].along - s.along : d.length - s.along;
        s.reaction = perFt * (left / 2 + right / 2) / kFt;
        if (i == 0)
            s.reaction += perFt * s.along / kFt / 2;  // any overhang
        // Bearing on a wall plate (625 psi across the grain): studs to match.
        const double bearingIn = s.reaction / (625.0 * std::max(1.5, d.width / kIn));
        s.studs = std::max(2, int(std::ceil(bearingIn / 1.5)));
        s.postHeight = std::max(0.0, d.bottom - lvl->elevation);
        if (s.wall)
            s.text = QObject::tr("Wall, (%1) studs under it").arg(s.studs);
        else
            s.text = beam.postKind == BeamPostKind::BuiltUp2x6 ? QObject::tr("(%1) 2x6 post").arg(std::max(3, s.studs))
                                                               : beamPostKindName(beam.postKind);
        // Below this storey.
        const double psf = 1500;  // presumptive soil bearing, IRC Table R401.4.1
        auto padFor = [&](double lb) {
            const double side = std::max(2.0, std::ceil(std::sqrt(lb / psf) * 6) / 6);  // to the 2"
            return ft(side);
        };
        if (lowest || !below) {
            const FoundationKind fk = p.foundation.kind;
            s.onFoundation = true;
            const bool onPerimeter = s.wall && p.wall(s.wallId) && p.wall(s.wallId)->kind == WallKind::Exterior;
            if (onPerimeter) {
                s.below = QObject::tr("the foundation wall and footing");
                s.onFoundation = false;
            } else if (hasFramedFloor(fk)) {
                s.pad = padFor(s.reaction);
                s.padDepth = in(10);
                s.below = QObject::tr("solid blocking in the floor, a pier on a %1 x %1 x 10\" footing below")
                              .arg(units::formatLength(s.pad, p.unitSystem));
            } else {
                s.pad = padFor(s.reaction);
                s.padDepth = in(12);
                s.below = QObject::tr("a %1 x %1 x 12\" footing under the slab").arg(units::formatLength(s.pad, p.unitSystem));
            }
        } else {
            const Wall *w = wallUnder(p, below->id, s.at, in(2));
            bool onBeam = false;
            for (const FloorBeam &other : p.floorBeams)
                if (other.level == below->id &&
                    distance(s.at, closestPointOnSegment(s.at, other.a, other.b)) < beamSize(other.size).width / 2 + in(2))
                    onBeam = true;
            if (w) {
                s.below = QObject::tr("squash blocks, then the wall below (studs to match)");
            } else if (onBeam) {
                s.below = QObject::tr("squash blocks, then the beam below");
            } else {
                s.below = QObject::tr("nothing on the %1: add a post or wall under it").arg(below->name.toLower());
                s.belowOk = false;
                d.problems << QObject::tr("A support %1 from the start has nothing under it on the %2")
                                  .arg(len(p, s.along), below->name.toLower());
            }
        }
    }
    d.supports = sup;
    return d;
}

// ------------------------------------------------------------ plan checks

int addBeamsForLongSpans(Project &p, Id level)
{
    const Level *lvl = p.level(level);
    if (!lvl || !levelAbove(p, level))
        return 0;
    const Polygon outline = exteriorOutline(p, level);
    if (outline.size() < 3)
        return 0;
    const Vec2 dir = joistDirection(p, level);
    const bool alongY = std::abs(dir.y) > 0.5;
    const double reach = floorJoistsFor(0).allowed;  // what 2x10s span; 2x12s past it are a choice, a beam is better
    const double ext = p.defaults.exteriorWallThickness;
    int added = 0;
    for (int round = 0; round < 6; ++round) {
        // The stretch across the house (at positions `at`) where the joists span too far.
        double lo = 1e18, hi = -1e18;
        for (Vec2 v : outline)
            lo = std::min(lo, alongY ? v.x : v.y), hi = std::max(hi, alongY ? v.x : v.y);
        const std::vector<Bearer> bs = bearers(p, level, dir);
        struct Long {
            double at, from, to;
        };
        std::vector<Long> longs;
        for (double at = lo + ext + in(2); at < hi - ext - in(1); at += in(6))
            for (const Gap &g : joistGaps(p, level, outline, at, alongY, bs))
                if (g.to - g.from > reach + 1.0)
                    longs.push_back({at, g.from, g.to});
        if (longs.empty())
            break;
        // The first run of neighbouring positions with the same gap.
        const Long first = longs.front();
        double runEnd = first.at;
        for (const Long &l : longs)
            if (std::abs(l.from - first.from) < in(3) && std::abs(l.to - first.to) < in(3) && l.at - runEnd <= in(6) + 1)
                runEnd = l.at;
        // Where along the joists: on the line of an interior wall square to them
        // that splits the gap best, else mid-span.
        double best = (first.from + first.to) / 2;
        double bestWorst = std::max(best - first.from, first.to - best);
        for (const Wall *w : wallsOn(p, level)) {
            if (w->kind == WallKind::Exterior || std::abs(dot((w->end - w->start).normalized(), dir)) > 0.05)
                continue;
            const double t = alongY ? w->start.y : w->start.x;
            if (t <= first.from + ft(4) || t >= first.to - ft(4))
                continue;
            const double worst = std::max(t - first.from, first.to - t);
            if (worst <= reach && worst < bestWorst + ft(2))
                best = t, bestWorst = std::min(bestWorst, worst);
        }
        // From the wall (or outside wall) at one side of the run to the other.
        const Vec2 mid = axisPoint((first.at + runEnd) / 2, best, alongY);
        const Vec2 across = alongY ? Vec2{1, 0} : Vec2{0, 1};
        auto stop = [&](Vec2 from, Vec2 way) {
            double bestT = ft(80);
            Vec2 hit = from + way * bestT;
            for (const Wall *w : wallsOn(p, level)) {
                const Vec2 wd = w->end - w->start;
                const double den = way.x * wd.y - way.y * wd.x;
                const Vec2 r = w->start - from;
                if (std::abs(den) < 1e-9) {
                    // Along the same line: the wall's nearer end, where the beam butts into it.
                    if (std::abs(r.x * way.y - r.y * way.x) > in(1))
                        continue;
                    for (Vec2 e : {w->start, w->end})
                        if (const double t = dot(e - from, way); t > in(6) && t < bestT)
                            bestT = t, hit = e;
                    continue;
                }
                const double t = (r.x * wd.y - r.y * wd.x) / den;
                const double s = (r.x * way.y - r.y * way.x) / den;
                if (t > in(6) && t < bestT && s >= -0.01 && s <= 1.01)
                    bestT = t, hit = from + way * t;
            }
            return hit;
        };
        const Vec2 a = stop(mid, across * -1.0), b = stop(mid, across);
        if (distance(a, b) < ft(2))
            break;
        const Id id = addFloorBeam(p, level, a, b, false);
        addPostsToSpan(p, id, ft(16));
        ++added;
    }
    return added;
}

std::vector<PlanIssue> beamIssues(const Project &p)
{
    std::vector<PlanIssue> out;
    const QString cat = QObject::tr("Structure");
    for (size_t i = 0; i + 1 < p.levels().size(); ++i) {
        const Level &l = p.levels()[i];
        if (p.levels()[i + 1].attic)
            continue;
        const JoistSpan js = longestJoistSpan(p, l.id);
        if (!js.valid)
            continue;
        const JoistChoice jc = floorJoistsFor(js.span);
        if (!jc.fits) {
            PlanIssue is;
            is.category = cat;
            is.level = l.id;
            is.at = (js.a + js.b) * 0.5;
            is.text = QObject::tr("The floor joists over the %1 span %2 with nothing under them (I-joists reach %3): add a beam")
                          .arg(l.name.toLower(), len(p, js.span), len(p, jc.allowed));
            is.fix = IssueFix::Custom;
            is.customFix = FixAddBeams;
            is.fixLabel = QObject::tr("Add a beam");
            is.warning = true;
            out.push_back(is);
        } else if (jc.name != QLatin1String("2x10")) {
            PlanIssue is;
            is.category = cat;
            is.level = l.id;
            is.at = (js.a + js.b) * 0.5;
            is.text = QObject::tr("The floor joists over the %1 span %2, too far for 2x10s: they need to be %3, or add a beam")
                          .arg(l.name.toLower(), len(p, js.span), jc.name);
            is.fix = IssueFix::Custom;
            is.customFix = FixAddBeams;
            is.fixLabel = QObject::tr("Add a beam");
            is.warning = true;
            out.push_back(is);
        }
    }
    for (const FloorBeam &b : p.floorBeams) {
        const BeamDesign d = designBeam(p, b);
        if (!d.valid)
            continue;
        for (const QString &problem : d.problems) {
            PlanIssue is;
            is.category = cat;
            is.level = b.level;
            is.at = (b.a + b.b) * 0.5;
            is.ids = {b.id};
            is.text = QObject::tr("Beam %1: %2").arg(d.mark, problem);
            is.warning = true;
            if (problem == d.undersized && !b.size.isEmpty()) {
                is.fix = IssueFix::Custom;
                is.customFix = FixSizeBeam;
                is.fixLabel = QObject::tr("Size it from its load");
            } else if (problem == d.undersized || problem == d.unsupportedEnd) {
                is.fix = IssueFix::Custom;
                is.customFix = FixBeamPosts;
                is.fixLabel = QObject::tr("Add posts");
            }
            out.push_back(is);
        }
    }
    return out;
}

bool fixBeamIssue(Project &p, const PlanIssue &issue)
{
    switch (issue.customFix) {
    case FixAddBeams: return addBeamsForLongSpans(p, issue.level) > 0;
    case FixSizeBeam: {
        FloorBeam *b = issue.ids.empty() ? nullptr : floorBeam(p, issue.ids[0]);
        if (!b)
            return false;
        b->size.clear();
        if (!designBeam(p, *b).ok())
            addPostsToSpan(p, b->id);
        return true;
    }
    case FixBeamPosts: {
        FloorBeam *b = issue.ids.empty() ? nullptr : floorBeam(p, issue.ids[0]);
        if (!b)
            return false;
        const double L = distance(b->a, b->b);
        bool any = false;
        for (const auto &[end, along] : {std::pair{b->a, 0.0}, std::pair{b->b, L}})
            if (!wallUnder(p, b->level, end, in(1)))
                any = addBeamPost(p, b->id, along) || any;
        if (!designBeam(p, *floorBeam(p, issue.ids[0])).ok())
            any = addPostsToSpan(p, issue.ids[0]) > 0 || any;
        return any;
    }
    }
    return false;
}

void addBeamMaterials(const Project &p, std::vector<MaterialLine> &lines)
{
    if (p.floorBeams.empty())
        return;
    const QString cat = QStringLiteral("Framing");
    auto add = [&](const QString &item, double q, const QString &unit, const QString &note) {
        if (q > 0)
            lines.push_back({cat, item, q, unit, note});
    };
    std::map<QString, std::pair<double, QStringList>> beamFt;  // size key -> feet, marks
    std::map<QString, int> boards;                             // "2x10 x 16'" -> pieces
    std::map<QString, QStringList> boardMarks;
    std::map<BeamPostKind, std::pair<int, double>> posts;      // kind -> count, tallest
    std::map<QString, int> hangers;                            // joist name -> count
    int bearingStuds = 0;
    double footingCuFt = 0;
    int footings = 0;
    for (const FloorBeam &b : p.floorBeams) {
        const BeamDesign d = designBeam(p, b);
        if (!d.valid)
            continue;
        const BeamSize &size = beamSize(d.sizeKey);
        // Bearing: 3" onto a wall at each end that sits on one.
        double feet = d.length / kFt;
        for (const BeamSupport &s : d.supports)
            feet += s.wall && s.end ? 3.0 / 12 : 0.0;
        if (size.material == BeamMaterial::Lumber) {
            const QString board = d.sizeKey.section(QLatin1Char('-'), 1);
            const int stock = std::min(20, std::max(8, 2 * int(std::ceil(feet / 2))));
            const int pieces = size.plies * int(std::ceil(feet / stock));
            const QString item = QStringLiteral("%1 x %2' beam plies").arg(board).arg(stock);
            boards[item] += pieces;
            boardMarks[item] << d.mark;
        } else {
            beamFt[d.sizeKey].first += feet;
            beamFt[d.sizeKey].second << d.mark;
        }
        for (const BeamSupport &s : d.supports) {
            if (s.wall) {
                bearingStuds += s.studs;
            } else {
                auto &[count, tallest] = posts[b.postKind];
                ++count;
                tallest = std::max(tallest, s.postHeight);
            }
            if (s.pad > 0) {
                footingCuFt += (s.pad / kFt) * (s.pad / kFt) * (s.padDepth / kFt);
                ++footings;
            }
        }
        if (b.flush) {
            const QString joist = d.joists.section(QLatin1Char(' '), 0, 0);  // "2x10"
            const QString name = joist.startsWith(QLatin1String("2x")) ? joist : QStringLiteral("I-joist");
            hangers[name] += 2 * int(std::ceil(d.length / in(16)));
        }
    }
    for (const auto &[item, pieces] : boards)
        add(item, pieces, QStringLiteral("pcs"), QObject::tr("Built-up beam %1: nailed per the IRC, joints over a support")
                                                    .arg(boardMarks[item].join(QStringLiteral(", "))));
    for (const auto &[key, v] : beamFt) {
        const BeamSize &size = beamSize(key);
        const QString marks = v.second.join(QStringLiteral(", "));
        const double feet = std::ceil(v.first * 1.05);
        switch (size.material) {
        case BeamMaterial::Lvl:
            add(QStringLiteral("LVL, 1 3/4\" x %1").arg(units::formatInches(size.depth)), std::ceil(v.first * size.plies * 1.05),
                QStringLiteral("lin ft"), QObject::tr("Beam %1: %2 plies, nailed or bolted per the maker").arg(marks).arg(size.plies));
            break;
        case BeamMaterial::Glulam:
            add(QStringLiteral("Glulam beam, %1").arg(size.name.left(size.name.lastIndexOf(QLatin1String(" glulam")))), feet, QStringLiteral("lin ft"),
                QObject::tr("Beam %1, one piece").arg(marks));
            break;
        case BeamMaterial::Steel:
            add(QStringLiteral("Steel beam, %1").arg(key), feet, QStringLiteral("lin ft"),
                QObject::tr("Beam %1, with a 2x nailer bolted on top").arg(marks));
            break;
        case BeamMaterial::Lumber: break;
        }
    }
    for (const auto &[kind, v] : posts) {
        const auto [count, tallest] = v;
        const int stock = std::max(8, 2 * int(std::ceil(tallest / kFt / 2)));
        switch (kind) {
        case BeamPostKind::Post6x6:
            add(QStringLiteral("6x6 x %1' posts").arg(stock), count, QStringLiteral("pcs"), QObject::tr("Under the beams, cut to fit"));
            add(QStringLiteral("Post caps, 6x6"), count, QStringLiteral("pcs"), QObject::tr("Beam to post"));
            add(QStringLiteral("Post bases, 6x6"), count, QStringLiteral("pcs"), QObject::tr("Post to floor or footing"));
            break;
        case BeamPostKind::BuiltUp2x6:
            add(QStringLiteral("2x6 x %1' studs, built-up posts").arg(stock), 3 * count, QStringLiteral("pcs"),
                QObject::tr("Three 2x6s nailed together for each post"));
            break;
        case BeamPostKind::SteelColumn:
            add(QStringLiteral("Adjustable steel columns"), count, QStringLiteral("pcs"), QObject::tr("Under the beams, with top and bottom plates"));
            break;
        }
    }
    if (bearingStuds > 0)
        add(QStringLiteral("2x6 x 10' studs, beam bearing packs"), bearingStuds, QStringLiteral("pcs"),
            QObject::tr("Studs under each beam end that sits on a wall"));
    for (const auto &[joist, count] : hangers)
        add(QStringLiteral("%1 joist hangers").arg(joist), count, QStringLiteral("pcs"), QObject::tr("Joists hung on flush beams, both sides"));
    if (footings > 0)
        add(QStringLiteral("Concrete mix, 80 lb bags, post footings"), std::ceil(footingCuFt / 0.6 * 1.1), QStringLiteral("bags"),
            QObject::tr("%n footing pad(s) under posts and beam ends, #4 bars each way", nullptr, footings));
}

QStringList beamNotes(const Project &p, Id level)
{
    QStringList out;
    for (const FloorBeam &b : p.floorBeams) {
        if (b.level != level)
            continue;
        const BeamDesign d = designBeam(p, b);
        int posts = 0;
        for (const BeamSupport &s : d.supports)
            posts += s.wall ? 0 : 1;
        out << QObject::tr("%1: %2, %3 (%4), %5 long; %6%7")
                   .arg(d.mark, d.sizeName, b.flush ? QObject::tr("flush, joists in hangers") : QObject::tr("dropped, joists bear on top"),
                        d.basis, len(p, d.length),
                        posts ? QObject::tr("%n post(s), %1, ", nullptr, posts).arg(beamPostKindName(b.postKind).toLower()) : QString(),
                        QObject::tr("longest span %1").arg(len(p, d.longestSpan)));
    }
    return out;
}

} // namespace hewn
