#include "terrain.h"

#include "foundation.h"
#include "grading.h"
#include "materials.h"
#include "planassist.h"
#include "roof.h"
#include "site.h"
#include "units.h"

#include <QObject>
#include <algorithm>
#include <cmath>
#include <limits>

namespace hewn {

namespace {

constexpr double kWoodClearance = 203.2;  // 8": wood framing above finished grade (IRC R317.1)
constexpr double kSidingSetback = 19.05;  // stepped concrete stands 3/4" behind the siding above it

QString len(double mm) { return units::formatLength(mm, units::System::Imperial, 4); }

// The storey a level is a split of has its own foundation; a level with nothing
// under it is a wing. The share of `poly` not covered by any of `below`.
double uncoveredShare(const Polygon &poly, const std::vector<Polygon> &below)
{
    const double total = std::abs(area(poly));
    if (total < 1)
        return 0;
    std::vector<Polygon> parts;
    for (const auto &t : triangulate(poly))
        parts.push_back({poly[t[0]], poly[t[1]], poly[t[2]]});
    for (const Polygon &cut : below)
        for (const auto &t : triangulate(cut)) {
            const Polygon tri{cut[t[0]], cut[t[1]], cut[t[2]]};
            std::vector<Polygon> next;
            for (const Polygon &part : parts)
                for (Polygon &left : subtractConvex(part, tri))
                    next.push_back(std::move(left));
            parts = std::move(next);
        }
    double left = 0;
    for (const Polygon &q : parts)
        left += std::abs(area(q));
    return left / total;
}

double wallThicknessOn(const Project &p, Id level)
{
    for (const Wall &w : p.walls())
        if (w.level == level && w.kind == WallKind::Exterior)
            return w.thickness;
    return p.defaults.exteriorWallThickness;
}

// The outside face of a storey's exterior walls, counter-clockwise; empty if they don't close.
Polygon outsideOutline(const Project &p, Id level)
{
    Polygon c = exteriorOutline(p, level);
    if (c.size() < 3)
        return {};
    if (signedArea(c) < 0)
        std::reverse(c.begin(), c.end());
    return offsetPolygon(c, wallThicknessOn(p, level) / 2);
}

Vec2 snapAxis(Vec2 v)
{
    if (std::abs(v.x) >= std::abs(v.y))
        return {v.x >= 0 ? 1.0 : -1.0, 0.0};
    return {0.0, v.y >= 0 ? 1.0 : -1.0};
}

void quad(Mesh &m, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Surface s)
{
    const Vec3 n = normalize(cross(b - a, c - a));
    m.triangles.push_back({{a, b, c}, n, s});
    m.triangles.push_back({{a, c, d}, n, s});
}

void ring(Mesh &m, const Polygon &outer, const Polygon &inner, double z0, double z1, Surface s, Surface outside)
{
    if (outer.size() != inner.size() || outer.size() < 3 || z1 - z0 < 0.5)
        return;
    const size_t n = outer.size();
    for (size_t i = 0; i < n; ++i) {
        const size_t j = (i + 1) % n;
        const Vec2 a = outer[i], b = outer[j], c = inner[i], d = inner[j];
        quad(m, {a.x, a.y, z0}, {b.x, b.y, z0}, {b.x, b.y, z1}, {a.x, a.y, z1}, outside);
        quad(m, {d.x, d.y, z0}, {c.x, c.y, z0}, {c.x, c.y, z1}, {d.x, d.y, z1}, s);
        quad(m, {a.x, a.y, z1}, {b.x, b.y, z1}, {d.x, d.y, z1}, {c.x, c.y, z1}, s);
        quad(m, {c.x, c.y, z0}, {d.x, d.y, z0}, {b.x, b.y, z0}, {a.x, a.y, z0}, s);
    }
}

void slabOver(Mesh &m, const Polygon &poly, double z0, double z1, Surface top, Surface edge)
{
    for (const auto &t : triangulate(poly)) {
        Vec3 a{poly[t[0]].x, poly[t[0]].y, z1}, b{poly[t[1]].x, poly[t[1]].y, z1}, c{poly[t[2]].x, poly[t[2]].y, z1};
        if (cross(b - a, c - a).z < 0)
            std::swap(b, c);
        m.triangles.push_back({{a, b, c}, {0, 0, 1}, top});
        Vec3 a0 = a, b0 = b, c0 = c;
        a0.z = b0.z = c0.z = z0;
        m.triangles.push_back({{a0, c0, b0}, {0, 0, -1}, top});
    }
    const Polygon q = signedArea(poly) < 0 ? Polygon(poly.rbegin(), poly.rend()) : poly;
    for (size_t i = 0; i < q.size(); ++i) {
        const Vec2 a = q[i], b = q[(i + 1) % q.size()];
        quad(m, {a.x, a.y, z0}, {b.x, b.y, z0}, {b.x, b.y, z1}, {a.x, a.y, z1}, edge);
    }
}

// A level that is a full storey under part of the house (a basement storey with walls).
bool basementStoreyDrawn(const Project &p, const FoundationPlan &plan)
{
    const Level *l = p.level(plan.level);
    return l && l->elevation < -units::inches(12);
}

} // namespace

QString walkoutName(Walkout w)
{
    switch (w) {
    case Walkout::None: return QObject::tr("None");
    case Walkout::Front: return QObject::tr("Front");
    case Walkout::Back: return QObject::tr("Back");
    case Walkout::Left: return QObject::tr("Left side");
    case Walkout::Right: return QObject::tr("Right side");
    }
    return {};
}

std::optional<Vec2> walkoutFacing(const Project &p)
{
    if (p.foundation.walkout == Walkout::None)
        return std::nullopt;
    return houseSideFacing(p, HouseSide(int(p.foundation.walkout) - 1));
}

bool hasWalkout(const Project &p)
{
    return p.foundation.kind == FoundationKind::Basement && p.foundation.walkout != Walkout::None && !foundationPlan(p).empty();
}

GroundSlope houseGround(const Project &p)
{
    GroundSlope g;
    const FoundationPlan plan = foundationPlan(p);
    if (plan.empty())
        return g;
    const FloorSystem fs = floorSystem(p);
    g.z0 = g.z1 = fs.grade;
    auto extent = [](const Polygon &poly, Vec2 d, double &lo, double &hi) {
        lo = std::numeric_limits<double>::infinity(), hi = -lo;
        for (Vec2 v : poly) {
            lo = std::min(lo, dot(v, d));
            hi = std::max(hi, dot(v, d));
        }
    };
    if (p.foundation.kind == FoundationKind::Basement && p.foundation.walkout != Walkout::None) {
        const Vec2 d = walkoutFacing(p).value_or(Vec2{0, -1});
        const double low = fs.slabTop - p.foundation.walkoutSlabAboveGrade;
        if (fs.grade - low < 25)
            return g;
        g.on = true;
        g.down = d;
        extent(plan.outline, d, g.s0, g.s1);
        g.z1 = low;
        return g;
    }
    // A split level wing below the main floor's grade: the ground falls toward it.
    const FoundationWing *lowest = nullptr;
    const std::vector<FoundationWing> wings = foundationWings(p);
    for (const FoundationWing &w : wings)
        if (w.slab && w.grade < fs.grade - units::inches(6) && (!lowest || w.grade < lowest->grade))
            lowest = &w;
    if (!lowest)
        return g;
    const Vec2 d = snapAxis(centroid(lowest->outline) - centroid(plan.outline));
    double lo, hi, wlo, whi;
    extent(plan.outline, d, lo, hi);
    extent(lowest->outline, d, wlo, whi);
    // The main floor's ground stays level; it falls across the lower wing.
    g.on = true;
    g.down = d;
    g.s0 = std::min(hi, whi - units::feet(4));
    g.s1 = whi;
    g.z1 = lowest->grade;
    return g;
}

namespace {

// Foundation walls around `outline` (outside face, counter-clockwise) stepped to the
// ground: tops in whole steps up from `minTop`, at least 8" over the grade, and
// within a step of `maxTop` running full height (no stub of framing); footings down
// from `baseBottom` in whole steps to stay `frost` below the grade.
std::vector<FoundationRun> stepRuns(const Polygon &outline, const GroundSlope &ground, double minTop, double maxTop,
                                    double baseBottom, double frost, double footingDepth)
{
    std::vector<FoundationRun> runs;
    auto topFor = [&](double grade) {
        const double need = grade + kWoodClearance;
        if (need >= maxTop - kFoundationStep)
            return maxTop;
        const double top = minTop + std::ceil(std::max(0.0, need - minTop) / kFoundationStep - 1e-9) * kFoundationStep;
        return maxTop - top < kFoundationStep ? maxTop : top;
    };
    auto bottomFor = [&](double grade) {
        const double need = grade - frost;
        if (need >= baseBottom - 1)
            return baseBottom;
        return baseBottom - std::ceil((baseBottom - need) / kFoundationStep - 1e-9) * kFoundationStep;
    };
    const size_t n = outline.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = outline[i], b = outline[(i + 1) % n];
        const double length = distance(a, b);
        if (length < 1)
            continue;
        const int samples = std::max(1, int(std::ceil(length / units::inches(6))));
        FoundationRun cur;
        bool open = false;
        for (int k = 0; k < samples; ++k) {
            const Vec2 p0 = a + (b - a) * (double(k) / samples), p1 = a + (b - a) * (double(k + 1) / samples);
            // The lowest ground along this bit sets it.
            const double g = std::min(ground.at(p0), ground.at(p1));
            const double top = topFor(g), bottom = bottomFor(g);
            if (open && std::abs(top - cur.wallTop) < 1 && std::abs(bottom - cur.footingBottom) < 1) {
                cur.b = p1;
                cur.grade = std::min(cur.grade, g);
                continue;
            }
            if (open)
                runs.push_back(cur);
            cur = FoundationRun{};
            cur.a = p0;
            cur.b = p1;
            cur.wallTop = top;
            cur.footingBottom = bottom;
            cur.footingTop = bottom + footingDepth;
            cur.grade = g;
            cur.framedAbove = top < maxTop - 1;
            open = true;
        }
        if (open)
            runs.push_back(cur);
    }
    return runs;
}

} // namespace

std::vector<FoundationRun> foundationRuns(const Project &p, const FoundationPlan &plan)
{
    if (plan.empty() || p.foundation.kind != FoundationKind::Basement || p.foundation.walkout == Walkout::None)
        return {};
    const GroundSlope ground = houseGround(p);
    if (!ground.on)
        return {};
    const FloorSystem fs = floorSystem(p);
    return stepRuns(plan.outline, ground, fs.slabTop, fs.wallTop, fs.footingBottom, p.foundation.frostDepth, p.foundation.footingDepth);
}

std::vector<FoundationRun> wingRuns(const Project &p, const FoundationWing &w)
{
    const GroundSlope ground = houseGround(p);
    if (!w.slab || !ground.on)
        return {};
    // A lower wing on the slope: concrete walls hold back the higher ground.
    const double maxTop = std::max(w.slabTop, ground.z0 + kWoodClearance);
    return stepRuns(w.outline, ground, w.slabTop, maxTop, w.footingBottom, p.foundation.frostDepth, p.foundation.footingDepth);
}

WalkoutInfo walkoutInfo(const Project &p)
{
    WalkoutInfo info;
    if (!hasWalkout(p))
        return info;
    const GroundSlope g = houseGround(p);
    if (!g.on)
        return info;
    info.on = true;
    info.side = walkoutName(p.foundation.walkout).toLower();
    info.uphillGrade = g.z0;
    info.walkoutGrade = g.z1;
    info.fall = g.z0 - g.z1;
    const std::vector<FoundationRun> runs = foundationRuns(p, foundationPlan(p));
    for (size_t i = 0; i < runs.size(); ++i) {
        const FoundationRun &r = runs[i], &next = runs[(i + 1) % runs.size()];
        if (r.framedAbove)
            info.exposed += distance(r.a, r.b);
        if (std::abs(r.wallTop - next.wallTop) > 1 || std::abs(r.footingBottom - next.footingBottom) > 1)
            ++info.steps;
    }
    return info;
}

LotFall lotFall(const Project &p)
{
    LotFall out;
    const SitePlan plan = sitePlan(p);
    if (plan.empty())
        return out;
    const Vec2 c = centroid(plan.footprint);
    if (!siteGround(plan, c))
        return out;
    out.known = true;
    double bestFall = -1e18;
    for (int k = 1; k <= int(kLastWalkout); ++k) {
        const Vec2 d = houseSideFacing(p, HouseSide(k - 1));
        double lo = std::numeric_limits<double>::infinity(), hi = -lo;
        for (Vec2 v : plan.footprint) {
            lo = std::min(lo, dot(v - c, d));
            hi = std::max(hi, dot(v - c, d));
        }
        const auto zLow = siteGround(plan, c + d * (hi + units::feet(5)));
        const auto zHigh = siteGround(plan, c + d * (lo - units::feet(5)));
        if (!zLow || !zHigh)
            continue;
        const double fall = *zHigh - *zLow;
        if (fall > bestFall) {
            bestFall = fall;
            out.low = Walkout(k);
            out.fall = fall;
        }
    }
    if (out.low == Walkout::None) {
        out.known = false;
        return out;
    }
    const QString side = walkoutName(out.low).toLower();
    if (out.fall < units::feet(1))
        out.text = QObject::tr("The lot is nearly level here (it falls %1 at most), so a walkout means digging out the %2 yard.")
                       .arg(len(std::max(0.0, out.fall)), side);
    else
        out.text = QObject::tr("The lot falls %1 across the house toward the %2.").arg(len(out.fall), side);
    return out;
}

double splitRise(const Project &p, Id from)
{
    const Level *l = p.level(from);
    const double h = l ? l->height : p.defaults.wallHeight + p.defaults.floorStructure;
    return std::round(h / 2 / units::inches(1)) * units::inches(1);
}

Id addSplitLevel(Project &p, Id from, bool up, double rise)
{
    const Level *l = p.level(from);
    if (!l)
        return 0;
    if (rise <= 0)
        rise = splitRise(p, from);
    Level split;
    split.name = up ? QObject::tr("Upper level") : QObject::tr("Lower level");
    split.elevation = l->elevation + (up ? rise : -rise);
    split.height = l->height;
    split.split = true;
    return p.addLevel(split);
}

std::vector<FoundationWing> foundationWings(const Project &p)
{
    std::vector<FoundationWing> wings;
    if (p.hasDemolition())
        return foundationWings(asBuilt(p));
    const FoundationPlan main = foundationPlan(p);
    if (main.empty())
        return wings;
    const FoundationSettings &f = p.foundation;
    const FloorSystem fs = floorSystem(p);
    for (const Level &l : p.levels()) {
        if (!l.split || l.attic || l.id == main.level)
            continue;
        const Polygon outline = outsideOutline(p, l.id);
        if (outline.size() < 3)
            continue;
        // Over a lower storey (the main floor, or a split below it): nothing to build.
        std::vector<Polygon> below;
        for (const Level &o : p.levels())
            if (o.id != l.id && !o.attic && o.elevation < l.elevation - 1)
                if (Polygon q = o.id == main.level ? main.outline : outsideOutline(p, o.id); q.size() >= 3)
                    below.push_back(std::move(q));
        if (uncoveredShare(outline, below) < 0.5)
            continue;
        FoundationWing w;
        w.level = l.id;
        w.outline = outline;
        w.floor = l.elevation;  // like floorSystem(), from the first floor
        w.area = std::abs(area(outline));
        for (size_t i = 0; i < outline.size(); ++i)
            w.perimeter += distance(outline[i], outline[(i + 1) % outline.size()]);
        w.wallOuter = outline;
        if (w.floor <= 0) {
            // Down a half flight: a slab on grade with a thickened edge, the ground just under it.
            w.slab = true;
            w.slabTop = w.floor;
            w.slabBottom = w.floor - f.slabThickness;
            w.grade = w.floor - std::max(units::inches(6), std::min(f.slabAboveGrade, units::inches(8)));
            w.footingTop = w.slabBottom;
            w.footingBottom = std::min(w.slabBottom - f.footingDepth, w.grade - f.frostDepth);
            w.wallTop = w.slabTop;
            w.wallInner = offsetPolygon(outline, -f.footingWidth);
            w.footingOuter = w.wallOuter;
            w.footingInner = w.wallInner;
        } else {
            // Up a half flight with nothing under it: stem walls and a framed floor.
            w.joistTop = w.floor - f.subfloorThickness;
            w.joistBottom = w.joistTop - floorJoistDepth(f.joist);
            w.wallTop = w.joistBottom - kSillThickness;
            w.grade = fs.grade;
            w.footingBottom = w.grade - f.frostDepth;
            w.footingTop = w.footingBottom + f.footingDepth;
            w.wallInner = offsetPolygon(outline, -f.wallThickness);
            const double mid = -f.wallThickness / 2;
            w.footingOuter = offsetPolygon(outline, mid + f.footingWidth / 2);
            w.footingInner = offsetPolygon(outline, mid - f.footingWidth / 2);
        }
        wings.push_back(std::move(w));
    }
    return wings;
}

QStringList slopeNotes(const Project &p)
{
    QStringList notes;
    const FoundationSettings &f = p.foundation;
    if (const WalkoutInfo w = walkoutInfo(p); w.on) {
        notes << QStringLiteral("Walkout basement to the %1: finished grade falls %2 across the house, from %3 below the first floor "
                                "on the high side to %4 at the walkout, where the slab is %5 above grade")
                     .arg(w.side, len(w.fall), len(-w.uphillGrade), len(-w.walkoutGrade), len(f.walkoutSlabAboveGrade));
        if (w.steps > 0)
            notes << QStringLiteral("Walls and footings step down with the grade in %1 steps (%2 steps): concrete at least 8\" above "
                                    "finished grade, footings at least %3 below it; stepped footings per IRC R403.1.5")
                         .arg(len(kFoundationStep))
                         .arg(w.steps)
                         .arg(len(f.frostDepth));
        if (w.exposed > 0)
            notes << QStringLiteral("%1 of framed 2x6 wall on the stepped concrete, treated sill on sill seal with anchor bolts; "
                                    "sheathe and side it like the walls above")
                         .arg(len(w.exposed));
        notes << QStringLiteral("Damp-proof the walls below grade; drain tile at the footing daylights at the walkout side or goes to a sump");
    }
    for (const FoundationWing &w : foundationWings(p)) {
        const Level *l = p.level(w.level);
        const QString name = l ? l->name : QStringLiteral("Split level");
        if (w.slab && !wingRuns(p, w).empty())
            notes << QStringLiteral("%1 (split level): %2 slab %3 %4 the first floor, inside %5 concrete walls that step up with the "
                                    "grade to 8\" above it, damp-proofed where earth is against them; footings %6 below grade")
                         .arg(name, len(f.slabThickness), len(std::abs(w.floor)), w.floor < 0 ? QStringLiteral("below") : QStringLiteral("above"),
                              len(f.wallThickness), len(f.frostDepth));
        else if (w.slab)
            notes << QStringLiteral("%1 (split level): %2 slab on grade with a thickened edge, floor %3 %4 the first floor, "
                                    "footing %5 below grade")
                         .arg(name, len(f.slabThickness), len(std::abs(w.floor)), w.floor < 0 ? QStringLiteral("below") : QStringLiteral("above"),
                              len(w.grade - w.footingBottom));
        else
            notes << QStringLiteral("%1 (split level): %2 stem walls and a framed floor %3 above the first floor")
                         .arg(name, len(f.wallThickness), len(w.floor));
    }
    return notes;
}

void addFoundationRunsToMesh(const Project &p, const std::vector<FoundationRun> &runs, double wallThickness, double footingWidth,
                             Mesh &mesh)
{
    const FoundationPlan plan = foundationPlan(p);
    if (plan.empty())
        return;
    const FloorSystem fs = floorSystem(p);
    const bool storeyDrawn = basementStoreyDrawn(p, plan);
    auto atCorner = [&](Vec2 v) {
        return std::any_of(plan.outline.begin(), plan.outline.end(), [&](Vec2 c) { return distance(c, v) < 1; });
    };
    for (const FoundationRun &r : runs) {
        const double length = distance(r.a, r.b);
        if (length < 1)
            continue;
        const Vec2 dir = (r.b - r.a) * (1.0 / length), in = dir.perpendicular();  // the outline is counter-clockwise
        const double ea = atCorner(r.a) ? wallThickness / 2 : 0, eb = atCorner(r.b) ? wallThickness / 2 : 0;
        // The concrete's face sits just behind the siding of a wall standing on it.
        const double inset = kSidingSetback + wallThickness / 2;
        const Vec2 a = r.a + in * inset - dir * ea, b = r.b + in * inset + dir * eb;
        const double spread = (footingWidth - wallThickness) / 2;  // the footing reaches past the wall at corners
        addBeam(mesh, a - dir * (ea > 0 ? spread : 0.0), b + dir * (eb > 0 ? spread : 0.0), footingWidth / 2, r.footingBottom,
                r.footingTop, Surface::Concrete);
        addBeam(mesh, a, b, wallThickness / 2, r.footingTop, r.wallTop, Surface::Concrete);
        if (r.framedAbove && !storeyDrawn) {
            // A framed wall on the concrete up to the sill, sided like the house.
            const double t = units::inches(6.5);
            const Vec2 fa = r.a + in * (t / 2) - dir * (ea > 0 ? t / 2 : 0), fb = r.b + in * (t / 2) + dir * (eb > 0 ? t / 2 : 0);
            addBeam(mesh, fa, fb, t / 2, r.wallTop, fs.wallTop, Surface::Siding);
        }
    }
}

void addWingsToMesh(const Project &p, Mesh &mesh)
{
    const Surface C = Surface::Concrete, L = Surface::Lumber;
    const FoundationSettings &f = p.foundation;
    for (const FoundationWing &w : foundationWings(p)) {
        if (const std::vector<FoundationRun> runs = wingRuns(p, w); !runs.empty()) {
            const Polygon inner = offsetPolygon(w.outline, -f.wallThickness);
            for (const FoundationRun &r : runs) {
                const double l = distance(r.a, r.b);
                if (l < 1)
                    continue;
                const Vec2 dir = (r.b - r.a) * (1.0 / l), in = dir.perpendicular();
                const bool ca = std::any_of(w.outline.begin(), w.outline.end(), [&](Vec2 c) { return distance(c, r.a) < 1; });
                const bool cb = std::any_of(w.outline.begin(), w.outline.end(), [&](Vec2 c) { return distance(c, r.b) < 1; });
                const double t = f.wallThickness;
                const Vec2 a = r.a + in * (kSidingSetback + t / 2) - dir * (ca ? t / 2 : 0.0),
                           b = r.b + in * (kSidingSetback + t / 2) + dir * (cb ? t / 2 : 0.0);
                addBeam(mesh, a, b, f.footingWidth / 2, r.footingBottom, r.footingTop, C);
                addBeam(mesh, a, b, t / 2, r.footingTop, r.wallTop, C);
            }
            slabOver(mesh, inner, w.slabBottom, w.slabTop, C, C);
        } else if (w.slab) {
            ring(mesh, w.footingOuter, w.footingInner, w.footingBottom, w.footingTop, C, C);
            slabOver(mesh, w.outline, w.slabBottom, w.slabTop, C, C);
        } else {
            ring(mesh, w.footingOuter, w.footingInner, w.footingBottom, w.footingTop, C, C);
            ring(mesh, w.wallOuter, w.wallInner, w.footingTop, w.wallTop, C, C);
            const Polygon sillInner = offsetPolygon(w.outline, -units::inches(5.5));
            ring(mesh, w.outline, sillInner, w.wallTop, w.joistBottom, L, L);
            const Polygon rimInner = offsetPolygon(w.outline, -units::inches(1.5));
            ring(mesh, w.outline, rimInner, w.joistBottom, w.joistTop, L, Surface::Siding);
            slabOver(mesh, w.outline, w.joistTop, w.floor, L, Surface::Siding);
            Q_UNUSED(f);
        }
    }
}

void addSlopeMaterials(const Project &p, std::vector<MaterialLine> &lines)
{
    const QString cat = QStringLiteral("Foundation");
    auto add = [&](const QString &item, double qty, const QString &unit, const QString &note = {}) {
        if (qty > 0)
            lines.push_back({cat, item, qty, unit, note});
    };
    auto up = [](double x) { return std::ceil(x - 1e-9); };
    const double ft = 304.8, sqft = ft * ft, cuyd = 27 * sqft * ft;
    const FoundationSettings &f = p.foundation;
    const FoundationPlan plan = foundationPlan(p);
    // The framed part of a walkout wall, when no basement storey is drawn to count it with the walls.
    if (!plan.empty() && !basementStoreyDrawn(p, plan)) {
        const FloorSystem fs = floorSystem(p);
        double wallLf = 0, wallSf = 0;
        for (const FoundationRun &r : foundationRuns(p, plan))
            if (r.framedAbove) {
                const double l = distance(r.a, r.b);
                wallLf += l / ft;
                wallSf += l * (fs.wallTop - r.wallTop) / sqft;
            }
        if (wallLf > 0) {
            const double tallest = std::ceil(wallSf / wallLf);
            add(QStringLiteral("2x6 x %1' studs").arg(std::max(8.0, tallest + 1)), up(wallLf * 12 / 16 * 1.15 + 4), QStringLiteral("pcs"),
                QStringLiteral("Walkout wall on the stepped concrete, 16\" on centre"));
            add(QStringLiteral("2x6 x 16' treated sill plate"), up(wallLf * 1.1 / 16), QStringLiteral("pcs"), QStringLiteral("On sill seal, walkout wall"));
            add(QStringLiteral("2x6 x 16' plates"), up(wallLf * 2 * 1.1 / 16), QStringLiteral("pcs"), QStringLiteral("Double top plate, walkout wall"));
            add(QStringLiteral("7/16\" OSB wall sheathing, 4x8"), up(wallSf * 1.1 / 32), QStringLiteral("sheets"), QStringLiteral("Walkout wall"));
        }
    }
    // Split level wings.
    double concrete = 0, slabArea = 0, perimFt = 0;
    for (const FoundationWing &w : foundationWings(p)) {
        perimFt += w.perimeter / ft;
        if (const std::vector<FoundationRun> runs = wingRuns(p, w); !runs.empty()) {
            for (const FoundationRun &r : runs) {
                const double l = distance(r.a, r.b);
                concrete += l * f.footingWidth * f.footingDepth + l * f.wallThickness * (r.wallTop - r.footingTop);
            }
            const double inside = std::abs(area(offsetPolygon(w.outline, -f.wallThickness)));
            concrete += inside * f.slabThickness;
            slabArea += inside;
        } else if (w.slab) {
            concrete += w.perimeter * f.footingWidth * (w.slabTop - w.footingBottom) + std::abs(area(w.wallInner)) * f.slabThickness;
            slabArea += std::abs(area(w.wallInner));
        } else {
            concrete += w.perimeter * f.footingWidth * f.footingDepth + w.perimeter * f.wallThickness * (w.wallTop - w.footingTop);
        }
    }
    if (concrete > 0) {
        add(QStringLiteral("Ready-mix concrete, 3000 psi"), up(concrete / cuyd * 1.05 * 2) / 2, QStringLiteral("cu yd"),
            QStringLiteral("Split level footings and slabs, plus 5%"));
        add(QStringLiteral("#4 rebar, 20'"), up(perimFt * 3 * 1.1 / 20), QStringLiteral("pcs"), QStringLiteral("Split level footings"));
    }
    if (slabArea > 0) {
        add(QStringLiteral("Welded wire mesh, 5' x 10' sheets"), up(slabArea / sqft * 1.1 / 50), QStringLiteral("sheets"), QStringLiteral("Split level slab"));
        add(QStringLiteral("10 mil vapor barrier"), up(slabArea / sqft * 1.15), QStringLiteral("sq ft"), QStringLiteral("Under the split level slab"));
        add(QStringLiteral("Gravel base, 4\" compacted"), up(slabArea / sqft * (4.0 / 12) / 27 * 1.1), QStringLiteral("cu yd"),
            QStringLiteral("Under the split level slab"));
    }
}

} // namespace hewn
