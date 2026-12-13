#include "section.h"
#include "storypole.h"
#include "catalog.h"

#include "finishes.h"
#include "foundation.h"
#include "terrain.h"
#include "roof.h"
#include "units.h"

#include <algorithm>
#include <cmath>

namespace hewn {

namespace {

double cross(Vec2 u, Vec2 v) { return u.x * v.y - u.y * v.x; }
double in(double inches) { return units::inches(inches); }

struct Builder {
    SectionDrawing &d;
    void rect(SectionPart part, double x0, double y0, double x1, double y1)
    {
        if (x1 - x0 < 0.5 || y1 - y0 < 0.5)
            return;
        d.shapes.push_back({part, {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}});
    }
    void poly(SectionPart part, Polygon p)
    {
        if (p.size() >= 3 && area(p) > 1.0)
            d.shapes.push_back({part, std::move(p)});
    }
    void line(Vec2 a, Vec2 b) { d.lines.push_back({a, b}); }
    void callout(Vec2 at, const QString &text, bool left = false) { d.callouts.push_back({at, text, left}); }
};

double sidingThickness(SidingKind k)
{
    switch (k) {
    case SidingKind::BoardAndBatten: return in(1.5);
    case SidingKind::Stucco: return in(0.875);
    case SidingKind::Brick: return in(3.625);
    default: return in(0.75);
    }
}

double roofingThickness(RoofingKind k)
{
    switch (k) {
    case RoofingKind::StandingSeamMetal: return in(1.0);
    case RoofingKind::ConcreteTile: return in(2.0);
    default: return in(0.5);
    }
}

QString studSize(const Project &p) { return p.defaults.exteriorWallThickness >= in(6) ? QStringLiteral("2x6") : QStringLiteral("2x4"); }
QString wallR(const Project &p) { return p.defaults.exteriorWallThickness >= in(6) ? QStringLiteral("R-21") : QStringLiteral("R-13"); }

} // namespace

void SectionDrawing::fit()
{
    xMin = yMin = 1e18;
    xMax = yMax = -1e18;
    auto add = [&](Vec2 v) {
        xMin = std::min(xMin, v.x), xMax = std::max(xMax, v.x);
        yMin = std::min(yMin, v.y), yMax = std::max(yMax, v.y);
    };
    for (const SectionShape &s : shapes)
        for (Vec2 v : s.shape)
            add(v);
    for (const auto &[a, b] : lines)
        add(a), add(b);
    for (const auto &[a, b] : dashed)
        add(a), add(b);
    for (const SectionDim &dm : dims) {
        const Vec2 n = (dm.b - dm.a).normalized().perpendicular() * dm.offset;
        add(dm.a + n), add(dm.b + n);
    }
    if (xMin > xMax)
        xMin = xMax = yMin = yMax = 0;
}

std::vector<std::pair<double, double>> cutIntervals(const Polygon &poly, Vec2 a, Vec2 dir, double length)
{
    std::vector<double> ts{0.0, length};
    for (size_t i = 0; i < poly.size(); ++i) {
        const Vec2 p = poly[i], e = poly[(i + 1) % poly.size()] - p;
        const double denom = cross(dir, e);
        if (std::abs(denom) < 1e-9)
            continue;
        const double t = cross(p - a, e) / denom, s = cross(p - a, dir) / denom;
        if (s >= -1e-9 && s <= 1 + 1e-9 && t > 0 && t < length)
            ts.push_back(t);
    }
    std::sort(ts.begin(), ts.end());
    std::vector<std::pair<double, double>> out;
    for (size_t i = 0; i + 1 < ts.size(); ++i) {
        if (ts[i + 1] - ts[i] < 1e-6)
            continue;
        if (!containsPoint(poly, a + dir * ((ts[i] + ts[i + 1]) / 2)))
            continue;
        if (!out.empty() && std::abs(out.back().second - ts[i]) < 1e-6)
            out.back().second = ts[i + 1];
        else
            out.push_back({ts[i], ts[i + 1]});
    }
    return out;
}

SectionCut defaultSectionCut(const Project &p)
{
    if (p.hasDemolition())
        return defaultSectionCut(asBuilt(p));
    if (p.levels().empty())
        return {};
    if (p.sectionCutSet && distance(p.sectionCutA, p.sectionCutB) > 100)
        return {p.sectionCutA, p.sectionCutB};
    const Polygon outline = exteriorOutline(p, p.levels().front().id);
    if (outline.size() < 3)
        return {};
    Vec2 lo{1e18, 1e18}, hi{-1e18, -1e18};
    for (Vec2 v : outline) {
        lo = {std::min(lo.x, v.x), std::min(lo.y, v.y)};
        hi = {std::max(hi.x, v.x), std::max(hi.y, v.y)};
    }
    // Cut across the short side, so the roof's slope shows.
    const bool vertical = hi.x - lo.x >= hi.y - lo.y;
    const double margin = units::feet(4);
    const double mid = vertical ? (lo.x + hi.x) / 2 : (lo.y + hi.y) / 2;
    for (double shift : {0.0, 2.0, -2.0, 4.0, -4.0, 6.0, -6.0, 1.0, -1.0, 3.0, -3.0}) {
        const double at = mid + units::feet(shift);
        SectionCut cut = vertical ? SectionCut{{at, lo.y - margin}, {at, hi.y + margin}}
                                  : SectionCut{{lo.x - margin, at}, {hi.x + margin, at}};
        // Stay clear of walls that run along the cut line.
        bool clear = true;
        const Vec2 dir = (cut.b - cut.a).normalized();
        for (const Wall &w : p.walls()) {
            const Vec2 wd = (w.end - w.start).normalized();
            if (std::abs(cross(wd, dir)) > 0.2)
                continue;
            for (const auto &[t0, t1] : cutIntervals(w.outline(), cut.a, dir, distance(cut.a, cut.b)))
                if (t1 - t0 > w.thickness * 2)
                    clear = false;
        }
        if (clear)
            return cut;
    }
    const double at = mid + units::feet(0.5);
    return vertical ? SectionCut{{at, lo.y - margin}, {at, hi.y + margin}} : SectionCut{{lo.x - margin, at}, {hi.x + margin, at}};
}

SectionDrawing buildingSection(const Project &p, const SectionCut &cut)
{
    if (p.hasDemolition())
        return buildingSection(asBuilt(p), cut);
    SectionDrawing d;
    if (!cut.valid() || p.levels().empty())
        return d;
    Builder b{d};
    const Vec2 dir = (cut.b - cut.a).normalized();
    const double L = distance(cut.a, cut.b);
    const Vec2 n = dir.perpendicular();
    const Defaults &df = p.defaults;
    const FoundationSettings &f = p.foundation;
    const Level &ground = p.levels().front();
    const auto groundIv = cutIntervals(exteriorOutline(p, ground.id), cut.a, dir, L);
    if (groundIv.empty())
        return d;

    // Walls the cut passes through, with the openings they cross.
    double sx0 = 1e18, sx1 = -1e18;  // outer faces of the first floor's exterior walls
    std::vector<std::pair<double, double>> groundWalls;
    double sideT = sidingThickness(p.exterior.siding);
    Vec2 wallTarget{-1, -1};
    for (const Level &l : p.levels()) {
        const Polygon outline = exteriorOutline(p, l.id);
        for (const Wall &w : p.walls()) {
            if (w.level != l.id)
                continue;
            const Vec2 wd = (w.end - w.start).normalized();
            if (std::abs(cross(wd, dir)) < 0.2)
                continue;  // running along the cut
            const double h = w.height > 0 ? w.height : df.wallHeight;
            for (const auto &[t0, t1] : cutIntervals(w.outline(), cut.a, dir, L)) {
                const Vec2 mid = cut.a + dir * ((t0 + t1) / 2);
                const double along = dot(mid - w.start, wd);
                std::vector<std::pair<double, double>> gaps;
                for (const Opening &o : p.openings()) {
                    if (o.wallId != w.id || std::abs(along - o.offset) >= o.width / 2 || (o.kind == OpeningKind::Door && o.doorStyle == DoorStyle::Niche))
                        continue;
                    gaps.push_back({o.sill, o.sill + o.height});
                    if (o.kind == OpeningKind::Window) {
                        const double c = (t0 + t1) / 2;
                        b.rect(SectionPart::Glass, c - in(0.6), l.elevation + o.sill, c + in(0.6), l.elevation + o.sill + o.height);
                    }
                }
                std::sort(gaps.begin(), gaps.end());
                const SectionPart part = w.kind == WallKind::Exterior ? SectionPart::Insulation : SectionPart::Framing;
                double z = 0;
                for (const auto &[g0, g1] : gaps) {
                    b.rect(part, t0, l.elevation + z, t1, l.elevation + std::max(z, g0));
                    if (g0 > z)
                        b.rect(SectionPart::Lumber, t0, l.elevation + g1, t1, l.elevation + g1 + in(9.25));  // header
                    z = std::max(z, g1 + in(9.25));
                }
                b.rect(part, t0, l.elevation + std::min(z, h), t1, l.elevation + h);
                if (w.kind == WallKind::Exterior) {
                    // Siding on the outside face.
                    const bool outsideBefore = !containsPoint(outline, cut.a + dir * (t0 - in(2)));
                    if (outsideBefore)
                        b.rect(SectionPart::Siding, t0 - sideT, l.elevation - (l.id == ground.id ? in(2) : df.floorStructure), t0, l.elevation + h);
                    else
                        b.rect(SectionPart::Siding, t1, l.elevation - (l.id == ground.id ? in(2) : df.floorStructure), t1 + sideT, l.elevation + h);
                    if (l.id == ground.id) {
                        groundWalls.push_back({t0, t1});
                        sx0 = std::min(sx0, t0);
                        sx1 = std::max(sx1, t1);
                        if (wallTarget.x < 0 && gaps.empty())
                            wallTarget = {(t0 + t1) / 2, h * 0.3};
                    }
                }
            }
        }
    }
    if (sx0 > sx1) {
        sx0 = groundIv.front().first;
        sx1 = groundIv.back().second;
    }

    // Foundation and the first floor.
    const double fs = df.floorStructure;
    const FloorSystem sys = floorSystem(p);
    const bool slab = isSlabFoundation(f.kind);
    const double grade = sys.grade;
    // On a slope (a walkout or split level) each side has its own grade, and a
    // walkout's walls and footings step down with it (see terrain.h).
    const GroundSlope slope = houseGround(p);
    const std::vector<FoundationRun> runs = foundationRuns(p, foundationPlan(p));
    double deep = sys.footingBottom - units::feet(1);
    for (const FoundationRun &r : runs)
        deep = std::min(deep, r.footingBottom - units::feet(1));
    auto groundAt = [&](double t) { return slope.on ? slope.at(cut.a + dir * t) : grade; };
    const double gradeL = groundAt(sx0 - units::feet(1)), gradeR = groundAt(sx1 + units::feet(1));
    b.rect(SectionPart::Earth, 0, deep, sx0, gradeL);
    b.rect(SectionPart::Earth, sx1, deep, L, gradeR);
    b.line({0, gradeL}, {sx0, gradeL});
    b.line({sx1, gradeR}, {L, gradeR});
    if (std::abs(gradeL - gradeR) > units::inches(12))
        b.callout({gradeL < gradeR ? units::feet(1.5) : L - units::feet(1.5), std::min(gradeL, gradeR)},
                  QStringLiteral("Walkout grade, %1 below the uphill side").arg(units::formatLength(std::abs(gradeL - gradeR), units::System::Imperial)),
                  gradeL < gradeR);
    if (sys.slab) {
        // A floor slab: the first floor, or the basement floor.
        b.rect(SectionPart::Earth, sx0, deep, sx1, sys.slabBottom - in(4));
        b.rect(SectionPart::Gravel, sx0, sys.slabBottom - in(4), sx1, sys.slabBottom);
        b.rect(SectionPart::Concrete, sx0, sys.slabBottom, sx1, sys.slabTop);
        b.callout({(sx0 + sx1) / 2 + units::feet(2), (sys.slabBottom + sys.slabTop) / 2},
                  QStringLiteral("%1 concrete %2 on vapor barrier and 4\" gravel")
                      .arg(units::formatLength(f.slabThickness, units::System::Imperial),
                           f.kind == FoundationKind::Basement ? QStringLiteral("basement slab") : QStringLiteral("slab")));
    } else {
        b.rect(SectionPart::Earth, sx0, deep, sx1, sys.crawlFloor);
        b.line({sx0, sys.crawlFloor}, {sx1, sys.crawlFloor});
    }
    if (sys.framed) {
        b.rect(SectionPart::Lumber, sx0, sys.joistBottom, sx1, sys.joistTop);
        b.rect(SectionPart::Board, sx0, sys.joistTop, sx1, 0);
        b.callout({(sx0 + sx1) / 2 + units::feet(2), (sys.joistBottom + sys.joistTop) / 2},
                  QStringLiteral("%1: 2x10 floor joists at 16\" o.c., 3/4\" subfloor")
                      .arg(f.kind == FoundationKind::Basement ? QStringLiteral("Basement") : QStringLiteral("Crawlspace")));
    }
    for (const auto &[w0, w1] : groundWalls) {
        const double c = (w0 + w1) / 2;
        double footBottom = sys.footingBottom, footTop = sys.footingTop, wallTop = sys.wallTop;
        bool framedWall = false;
        if (!runs.empty()) {
            // The stepped run the cut crosses here.
            const Vec2 at = cut.a + dir * c;
            double best = 1e18;
            for (const FoundationRun &r : runs)
                if (const double dd = distance(closestPointOnSegment(at, r.a, r.b), at); dd < best) {
                    best = dd;
                    footBottom = r.footingBottom, footTop = r.footingTop, wallTop = r.wallTop;
                    framedWall = r.framedAbove;
                }
        }
        b.rect(SectionPart::Concrete, c - f.footingWidth / 2, footBottom, c + f.footingWidth / 2, footTop);
        if (f.kind == FoundationKind::Slab)
            b.rect(SectionPart::Concrete, w0, sys.footingTop, w1, sys.slabBottom);
        else
            b.rect(SectionPart::Concrete, c - f.wallThickness / 2, footTop, c + f.wallThickness / 2, wallTop);
        if (framedWall) {
            b.rect(SectionPart::Insulation, c - f.wallThickness / 2, wallTop, c + f.wallThickness / 2, sys.wallTop);
            b.callout({c, (wallTop + sys.wallTop) / 2}, QStringLiteral("Framed 2x6 walkout wall on treated sill, concrete 8\" min. above grade"),
                      c < (sx0 + sx1) / 2);
        }
        if (sys.framed)
            b.rect(SectionPart::Lumber, c - f.wallThickness / 2, sys.wallTop, c + f.wallThickness / 2, sys.joistBottom);
    }
    if (!groundWalls.empty()) {
        const double c = (groundWalls.front().first + groundWalls.front().second) / 2;
        b.callout({c, (sys.footingBottom + sys.footingTop) / 2},
                  QStringLiteral("Footing %1 below grade").arg(units::formatLength(grade - sys.footingBottom, units::System::Imperial)));
    }
    Q_UNUSED(slab);
    Q_UNUSED(fs);

    // Upper floors.
    for (size_t i = 1; i < p.levels().size(); ++i) {
        const Level &l = p.levels()[i];
        auto iv = cutIntervals(exteriorOutline(p, l.id), cut.a, dir, L);
        if (iv.empty())
            iv = groundIv;
        for (const auto &[x0, x1] : iv) {
            b.rect(SectionPart::Lumber, x0, l.elevation - fs, x1, l.elevation - in(0.75));
            b.rect(SectionPart::Board, x0, l.elevation - in(0.75), x1, l.elevation);
        }
    }

    // Roof.
    const RoofModel roof = (p.roof.enabled || !p.roofPlanes.empty()) ? buildRoof(p) : RoofModel{};
    const double k = p.roof.pitch / 12.0, slopeK = std::sqrt(1 + k * k);
    const double chord = in(3.5) * slopeK, rt = roofingThickness(p.exterior.roofing) * slopeK, sv = in(0.4375) * slopeK;
    struct Seg { double t0, z0, t1, z1; };
    std::vector<Seg> segs;
    for (const RoofFace &face : roof.faces) {
        std::vector<Vec2> pts;  // (t, z)
        const size_t m = face.outline.size();
        for (size_t i = 0; i < m; ++i) {
            const Vec3 u = face.outline[i], v = face.outline[(i + 1) % m];
            const double su = dot(Vec2{u.x, u.y} - cut.a, n), sv2 = dot(Vec2{v.x, v.y} - cut.a, n);
            if ((su <= 0 && sv2 > 0) || (su > 0 && sv2 <= 0)) {
                const double k2 = su / (su - sv2);
                const Vec3 q = u + (v - u) * k2;
                pts.push_back({dot(Vec2{q.x, q.y} - cut.a, dir), q.z});
            }
        }
        if (pts.size() < 2)
            continue;
        std::sort(pts.begin(), pts.end(), [](Vec2 x, Vec2 y) { return x.x < y.x; });
        const Vec2 s0 = pts.front(), s1 = pts.back();
        if (s1.x - s0.x < in(1))
            continue;
        segs.push_back({s0.x, s0.y, s1.x, s1.y});
        b.poly(SectionPart::Lumber, {{s0.x, s0.y - chord - sv}, {s1.x, s1.y - chord - sv}, {s1.x, s1.y - sv}, {s0.x, s0.y - sv}});
        b.poly(SectionPart::Board, {{s0.x, s0.y - sv}, {s1.x, s1.y - sv}, {s1.x, s1.y}, {s0.x, s0.y}});
        b.poly(SectionPart::Roofing, {{s0.x, s0.y}, {s1.x, s1.y}, {s1.x, s1.y + rt}, {s0.x, s0.y + rt}});
    }
    if (!segs.empty()) {
        const Seg &s = segs.front();
        const Vec2 at{s.t0 + (s.t1 - s.t0) * 0.6, s.z0 + (s.z1 - s.z0) * 0.6 + rt / 2};
        b.callout(at, roofingDisplayName(p.exterior) + QStringLiteral(" on underlayment and 7/16\" OSB"));
        const Vec2 tr{s.t0 + (s.t1 - s.t0) * 0.75, s.z0 + (s.z1 - s.z0) * 0.75 - sv - chord / 2};
        b.callout(tr, p.roof.framing == RoofFraming::Rafters ? QStringLiteral("Rafters at 16\" o.c.")
                                                             : QStringLiteral("Roof trusses at 24\" o.c."));
    }

    // Top floor ceiling and attic insulation.
    const Id topId = roofLevel(p);
    if (const Level *top = p.level(topId)) {
        const double ceil = top->elevation + df.wallHeight;
        auto roofBottom = [&](double t) {
            double z = 1e18;
            for (const Seg &s : segs)
                if (t >= s.t0 && t <= s.t1)
                    z = std::min(z, s.z0 + (s.z1 - s.z0) * (t - s.t0) / (s.t1 - s.t0) - sv - chord);
            return z;
        };
        auto iv = cutIntervals(exteriorOutline(p, topId), cut.a, dir, L);
        for (const auto &[x0, x1] : iv) {
            b.rect(SectionPart::Board, x0, ceil - in(0.625), x1, ceil);
            b.rect(SectionPart::Lumber, x0, ceil, x1, ceil + in(3.5));
            if (segs.empty())
                continue;
            Polygon ins;
            const int steps = 48;
            for (int i = 0; i <= steps; ++i)
                ins.push_back({x0 + (x1 - x0) * i / steps, ceil + in(3.5)});
            for (int i = steps; i >= 0; --i) {
                const double t = x0 + (x1 - x0) * i / steps;
                ins.push_back({t, std::max(ceil + in(3.5), std::min(ceil + in(3.5) + in(14), roofBottom(t) - in(1)))});
            }
            b.poly(SectionPart::Insulation, ins);
            b.callout({(x0 + x1) / 2 + units::feet(3), ceil + in(3.5) + in(7)}, QStringLiteral("R-49 attic insulation"));
        }
    }
    if (wallTarget.x >= 0)
        b.callout(wallTarget, QStringLiteral("%1 studs at 16\" o.c., %2 batts").arg(studSize(p), wallR(p)));

    // Room names, and the floor heights.
    for (const Level &l : p.levels()) {
        for (const Room &r : p.rooms()) {
            if (r.level != l.id || r.name.isEmpty())
                continue;
            for (const auto &[x0, x1] : cutIntervals(r.boundary, cut.a, dir, L))
                if (x1 - x0 > units::feet(4))
                    d.labels.push_back({{(x0 + x1) / 2, l.elevation + df.wallHeight * 0.45}, r.name.toUpper(), x1 - x0});
        }
        if (!p.storyPole.show)
            d.marks.push_back({l.elevation, QStringLiteral("%1  %2").arg(l.name.toUpper(), units::formatLength(l.elevation, p.unitSystem))});
    }
    if (p.storyPole.show) {
        // The story pole: every height from the footing to the ridge.
        for (const StoryMark &m : storyPole(p))
            d.marks.push_back({m.z, QStringLiteral("%1  %2").arg(m.label, units::formatLength(m.z, p.unitSystem))});
        d.storyPole = true;
        d.unitSystem = p.unitSystem;
    } else if (const Level *top = p.level(topId))
        d.marks.push_back({top->elevation + df.wallHeight,
                           QStringLiteral("TOP PLATE  %1").arg(units::formatLength(top->elevation + df.wallHeight, p.unitSystem))});
    d.fit();
    return d;
}

SectionDrawing wallSectionDetail(const Project &p)
{
    if (p.hasDemolition())
        return wallSectionDetail(asBuilt(p));
    SectionDrawing d;
    Builder b{d};
    const Defaults &df = p.defaults;
    const FoundationSettings &f = p.foundation;
    const bool six = df.exteriorWallThickness >= in(6);
    const double D = six ? in(5.5) : in(3.5);
    const double sh = in(0.4375), dw = in(0.5);
    const double xs0 = sh, xs1 = sh + D, xd = xs1 + dw;
    const double W = xd + units::feet(2.5);  // how far inside the drawing reaches
    const double sideT = sidingThickness(p.exterior.siding);
    const double sideIn = p.exterior.siding == SidingKind::Brick ? in(1) : 0;  // air space behind brick
    const double s0 = -sideIn - sideT, s1 = -sideIn;
    const QString size = six ? QStringLiteral("2x6") : QStringLiteral("2x4");

    // Tall walls get a break, so the detail stays at a readable scale.
    const double H = df.wallHeight;
    const double keep = units::feet(2), gap = in(4);
    const bool broken = H > 2 * keep + units::feet(1);
    const double topStart = broken ? keep + gap : H - keep;
    const double shift = broken ? (H - keep) - topStart : 0;
    auto Y = [&](double y) { return broken && y > keep ? y - shift : y; };
    auto wallPart = [&](SectionPart part, double x0, double x1, double y0, double y1) {
        if (broken && y0 < keep && y1 > H - keep) {
            b.rect(part, x0, y0, x1, keep);
            b.rect(part, x0, topStart, x1, Y(y1));
        } else {
            b.rect(part, x0, Y(y0), x1, Y(y1));
        }
    };
    const double T = Y(H);

    // Roof geometry, from the outside face of the studs.
    const double k = p.roof.pitch / 12.0, slopeK = std::sqrt(1 + k * k);
    const double cd = in(3.5) * slopeK, sv = in(0.4375) * slopeK, rt = roofingThickness(p.exterior.roofing) * slopeK;
    const double xe = s0 - p.roof.overhang;
    auto zb = [&](double x) { return T + in(3.5) + (x - xs0) * k; };
    const double fasciaTop = zb(xe) + cd, fasciaBottom = fasciaTop - in(5.5);
    const double soffit = fasciaBottom;
    const double sidingTop = std::min(T, soffit);

    // Foundation and floor.
    const FloorSystem sys = floorSystem(p);
    const double deep = sys.footingBottom - in(8);
    const double grade = sys.grade;
    double wallBottom;
    const QString belowGrade = units::formatLength(grade - sys.footingBottom, units::System::Imperial);
    if (f.kind == FoundationKind::Slab) {
        const double sl = f.slabThickness;
        wallBottom = -in(2);
        const double edge = f.footingWidth;
        b.rect(SectionPart::Earth, -units::feet(2.5), deep, 0, grade);
        b.rect(SectionPart::Earth, edge, deep, W, -sl - in(4));
        b.rect(SectionPart::Earth, 0, deep, edge, sys.footingBottom);  // under the thickened edge
        b.rect(SectionPart::Gravel, edge + in(8), -sl - in(4), W, -sl);
        b.poly(SectionPart::Concrete, {{0, 0}, {W, 0}, {W, -sl}, {edge + in(8), -sl}, {edge, sys.footingBottom}, {0, sys.footingBottom}});
        b.line({edge + in(8), -sl}, {W, -sl});
        b.line({xs0 + D / 2, -in(7)}, {xs0 + D / 2, in(2.5)});  // anchor bolt
        b.callout({W - units::feet(1), -sl / 2}, QStringLiteral("%1 concrete slab, wire mesh").arg(units::formatLength(sl, units::System::Imperial)));
        b.callout({W - units::feet(0.5), -sl - in(2)}, QStringLiteral("10 mil vapor barrier on 4\" compacted gravel"));
        b.callout({edge / 2, sys.footingBottom + in(6)},
                  QStringLiteral("Monolithic thickened edge %1 wide, %2 below grade, two #4 bars")
                      .arg(units::formatLength(edge, units::System::Imperial), belowGrade),
                  true);
        b.callout({xs0 + D / 2, in(0.75)}, QStringLiteral("Treated bottom plate on sill seal, 1/2\" anchor bolts at 6' o.c."));
    } else {
        const double wt = f.wallThickness;
        const double stem0 = sh, stem1 = sh + wt, fc = sh + wt / 2;
        b.rect(SectionPart::Earth, -units::feet(2.5), deep, stem0, grade);
        b.rect(SectionPart::Earth, stem0, deep, stem1, sys.footingBottom);  // under the footing
        b.rect(SectionPart::Concrete, fc - f.footingWidth / 2, sys.footingBottom, fc + f.footingWidth / 2, sys.footingTop);
        b.rect(SectionPart::Concrete, stem0, sys.footingTop, stem1, sys.wallTop);
        const QString footing = QStringLiteral("Footing %1 x %2, %3 below grade, two #4 bars")
                                    .arg(units::formatLength(f.footingWidth, units::System::Imperial),
                                         units::formatLength(f.footingDepth, units::System::Imperial), belowGrade);
        if (sys.slab) {
            // Slab inside the wall: the first floor, or the basement floor.
            b.rect(SectionPart::Earth, stem1, deep, W, sys.slabBottom - in(4));
            b.rect(SectionPart::Gravel, stem1, sys.slabBottom - in(4), W, sys.slabBottom);
            b.rect(SectionPart::Concrete, stem1, sys.slabBottom, W, sys.slabTop);
            b.callout({W - units::feet(1), (sys.slabBottom + sys.slabTop) / 2},
                      QStringLiteral("%1 concrete %2 on vapor barrier and 4\" gravel")
                          .arg(units::formatLength(f.slabThickness, units::System::Imperial),
                               f.kind == FoundationKind::Basement ? QStringLiteral("basement slab") : QStringLiteral("slab")));
        } else {
            b.rect(SectionPart::Earth, stem1, deep, W, sys.crawlFloor);
            b.line({stem1, sys.crawlFloor}, {W, sys.crawlFloor});
            b.callout({W - units::feet(1), sys.crawlFloor}, QStringLiteral("6 mil vapor barrier on the crawlspace ground"));
        }
        if (sys.framed) {
            wallBottom = sys.wallTop + in(0.5);
            b.rect(SectionPart::Lumber, sh, sys.wallTop, sh + in(5.5), sys.joistBottom);         // sill
            b.rect(SectionPart::Lumber, sh, sys.joistBottom, sh + in(1.5), sys.joistTop);       // rim
            b.rect(SectionPart::Lumber, sh + in(1.5), sys.joistBottom, W, sys.joistTop);        // joist
            b.rect(SectionPart::Board, sh, sys.joistTop, W, 0);                                  // subfloor
            b.line({sh + in(2.75), sys.wallTop - in(7)}, {sh + in(2.75), sys.wallTop + in(2.5)});  // anchor bolt
            b.callout({W - units::feet(1), -in(0.375)}, QStringLiteral("3/4\" T&G subfloor on 2x10 joists at 16\" o.c."));
            b.callout({sh + in(4), sys.wallTop + in(0.75)}, QStringLiteral("Treated 2x6 sill on sill seal, 1/2\" anchor bolts at 6' o.c."));
            b.callout({sh + in(1), (sys.footingTop + sys.wallTop) / 2},
                      f.kind == FoundationKind::Basement
                          ? QStringLiteral("%1 concrete basement wall, damp-proofed outside, drain tile at the footing")
                                .arg(units::formatLength(wt, units::System::Imperial))
                          : QStringLiteral("%1 concrete stem wall, foundation vents").arg(units::formatLength(wt, units::System::Imperial)),
                      true);
        } else {
            wallBottom = -in(2);
            b.line({xs0 + D / 2, -in(7)}, {xs0 + D / 2, in(2.5)});  // anchor bolt
            b.callout({sh + in(1), (sys.footingTop + sys.wallTop) / 2},
                      QStringLiteral("%1 concrete stem wall, slab poured inside with an isolation joint")
                          .arg(units::formatLength(wt, units::System::Imperial)),
                      true);
            b.callout({xs0 + D / 2, in(0.75)}, QStringLiteral("Treated bottom plate on sill seal, 1/2\" anchor bolts at 6' o.c."));
        }
        b.callout({fc, (sys.footingBottom + sys.footingTop) / 2}, footing, true);
    }
    const bool slab = f.kind == FoundationKind::Slab;
    b.line({-units::feet(2.5), grade}, {slab ? 0.0 : sh, grade});
    b.callout({-units::feet(1.8), grade}, QStringLiteral("Finished grade, slope away 6\" in 10'"), true);

    // The wall.
    b.rect(SectionPart::Lumber, xs0, 0, xs1, in(1.5));
    wallPart(SectionPart::Insulation, xs0, xs1, in(1.5), H - in(3));
    b.rect(SectionPart::Lumber, xs0, Y(H - in(3)), xs1, Y(H - in(1.5)));
    b.rect(SectionPart::Lumber, xs0, Y(H - in(1.5)), xs1, T);
    wallPart(SectionPart::Board, xs1, xd, in(0.5), H - in(0.625));
    wallPart(SectionPart::Board, 0, sh, wallBottom, H);
    if (broken) {
        b.rect(SectionPart::Siding, s0, wallBottom, s1, keep);
        b.rect(SectionPart::Siding, s0, topStart, s1, sidingTop);
    } else {
        b.rect(SectionPart::Siding, s0, wallBottom, s1, sidingTop);
    }
    if (broken)
        for (double y : {keep, topStart}) {
            // A zigzag break line across the wall.
            const double x0 = s0 - in(3), x1 = xd + in(3), m = (x0 + x1) / 2;
            b.line({x0, y}, {m - in(1.5), y});
            b.line({m - in(1.5), y}, {m - in(0.5), y + in(1.5)});
            b.line({m - in(0.5), y + in(1.5)}, {m + in(0.5), y - in(1.5)});
            b.line({m + in(0.5), y - in(1.5)}, {m + in(1.5), y});
            b.line({m + in(1.5), y}, {x1, y});
        }
    b.callout({(s0 + s1) / 2, keep - in(6)}, sidingDisplayName(p.exterior), true);
    b.callout({sh / 2, keep - in(14)}, QStringLiteral("7/16\" OSB sheathing, house wrap"), true);
    b.callout({xs0 + D / 2, keep - in(10)}, QStringLiteral("%1 studs at 16\" o.c., %2 batts").arg(size, six ? QStringLiteral("R-21") : QStringLiteral("R-13")));
    b.callout({xs1 + dw / 2, keep - in(22)}, QStringLiteral("1/2\" drywall"));
    b.callout({xs1 - in(1), Y(H - in(1.5))},
              QStringLiteral("Double %1 top plate, %2 above the floor").arg(size, units::formatLength(H, p.unitSystem)));

    // Ceiling, truss, insulation and roof.
    b.rect(SectionPart::Board, xs1, T - in(0.625), W, T);
    b.rect(SectionPart::Lumber, xs0, T, W, T + in(3.5));
    b.poly(SectionPart::Lumber, {{xe, zb(xe)}, {W, zb(W)}, {W, zb(W) + cd}, {xe, zb(xe) + cd}});
    b.poly(SectionPart::Board, {{xe, zb(xe) + cd}, {W, zb(W) + cd}, {W, zb(W) + cd + sv}, {xe, zb(xe) + cd + sv}});
    b.poly(SectionPart::Roofing, {{xe, zb(xe) + cd + sv}, {W, zb(W) + cd + sv}, {W, zb(W) + cd + sv + rt}, {xe, zb(xe) + cd + sv + rt}});
    b.rect(SectionPart::Lumber, xe - in(0.75), fasciaBottom, xe, fasciaTop);
    b.rect(SectionPart::Board, xe, soffit, s0, soffit + in(0.375));
    {
        Polygon ins;
        const int steps = 40;
        const double base = T + in(3.5), x0 = xs0;
        for (int i = 0; i <= steps; ++i)
            ins.push_back({x0 + (W - x0) * i / steps, base});
        for (int i = steps; i >= 0; --i) {
            const double x = x0 + (W - x0) * i / steps;
            ins.push_back({x, std::max(base, std::min(base + in(14), zb(x) - in(1)))});
        }
        b.poly(SectionPart::Insulation, ins);
    }
    b.callout({xe + in(8), zb(xe + in(8)) + cd + sv + rt / 2}, roofingDisplayName(p.exterior) + QStringLiteral(" on synthetic underlayment"), true);
    b.callout({xe - in(0.4), (fasciaTop + fasciaBottom) / 2}, QStringLiteral("1x6 fascia with drip edge"), true);
    b.callout({(xe + s0) / 2, soffit}, QStringLiteral("Vented soffit"), true);
    b.callout({W - in(8), zb(W - in(8)) + cd + sv / 2}, QStringLiteral("7/16\" OSB roof sheathing, %1 in 12 pitch").arg(p.roof.pitch));
    b.callout({W - in(14), zb(W - in(14)) + cd / 2}, p.roof.framing == RoofFraming::Rafters
                  ? QStringLiteral("Rafters at 16\" o.c. on a ridge board, 2x6 ceiling joists, hurricane tie at each")
                  : QStringLiteral("Roof trusses at 24\" o.c., hurricane tie at each"));
    b.callout({W - in(10), T + in(3.5) + in(7)}, QStringLiteral("R-49 blown attic insulation, baffles at the eaves"));
    b.callout({W - in(18), T - in(0.3)}, QStringLiteral("5/8\" drywall ceiling"));

    d.fit();
    return d;
}

} // namespace hewn
