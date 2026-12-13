#include "wallsections.h"

#include "catalog.h"
#include "details.h"
#include "finishes.h"
#include "foundation.h"
#include "planset.h"
#include "planassist.h"
#include "roof.h"
#include "units.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace hewn {

namespace {

double in(double inches) { return units::inches(inches); }
double ft(double feet) { return units::feet(feet); }
double cross(Vec2 u, Vec2 v) { return u.x * v.y - u.y * v.x; }
QString len(double mm) { return units::formatLength(mm, units::System::Imperial); }

struct Pen {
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
    // A callout; `detail` names the library detail that shows the part closer up, if it is drawn.
    void callout(Vec2 at, const QString &text, bool left = false, const char *detail = nullptr)
    {
        SectionCallout c{at, text, left, {}};
        if (detail && detailIsDrawn(QString::fromLatin1(detail)))
            c.detail = QString::fromLatin1(detail);
        d.callouts.push_back(std::move(c));
    }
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

QString studName(double depth) { return depth >= in(5) ? QStringLiteral("2x6") : QStringLiteral("2x4"); }
QString battName(double depth) { return depth >= in(5) ? QStringLiteral("R-21") : QStringLiteral("R-13"); }

// Floor joists that fill `depth`: the foundation's joist when it fits, else by depth.
QString joistName(const Project &p, double depth)
{
    if (std::abs(depth - floorJoistDepth(p.foundation.joist)) < in(0.5))
        return floorJoistName(p.foundation.joist);
    const std::pair<double, const char *> sizes[] = {{7.25, "2x8"}, {9.25, "2x10"}, {11.25, "2x12"}, {11.875, "11 7/8\" I-joist"},
                                                     {14, "14\" I-joist"}, {16, "16\" I-joist"}};
    for (const auto &[d, name] : sizes)
        if (std::abs(depth - in(d)) < in(0.4))
            return QString::fromLatin1(name);
    return QStringLiteral("%1 deep").arg(len(depth));
}

// ---------------------------------------------------------------- breaks

Polygon clipHalf(const Polygon &poly, double y, bool keepBelow)
{
    Polygon out;
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = poly[i], b = poly[(i + 1) % n];
        const bool ia = keepBelow ? a.y <= y : a.y >= y, ib = keepBelow ? b.y <= y : b.y >= y;
        if (ia)
            out.push_back(a);
        if (ia != ib) {
            const double t = (y - a.y) / (b.y - a.y);
            out.push_back({a.x + (b.x - a.x) * t, y});
        }
    }
    return out;
}

// The part of a->b on one side of the line y.
bool clipSegment(Vec2 &a, Vec2 &b, double y, bool keepBelow)
{
    const bool ia = keepBelow ? a.y <= y : a.y >= y, ib = keepBelow ? b.y <= y : b.y >= y;
    if (!ia && !ib)
        return false;
    if (ia && ib)
        return true;
    const double t = (y - a.y) / (b.y - a.y);
    const Vec2 m{a.x + (b.x - a.x) * t, y};
    (ia ? b : a) = m;
    return true;
}

// Takes the band y0..y1 out of the drawing, leaving `gap` of it, with a
// zig-zag break line across x0..x1 on each side of what is left.
void collapseBand(SectionDrawing &d, double y0, double y1, double gap, double x0, double x1)
{
    const double shift = (y1 - y0) - gap;
    if (shift <= 0)
        return;
    auto mapY = [&](double y) { return y >= y1 ? y - shift : y > y0 ? y0 + (y - y0) * gap / (y1 - y0) : y; };
    std::vector<SectionShape> shapes;
    for (const SectionShape &s : d.shapes) {
        bool below = true, above = true;
        for (Vec2 v : s.shape) {
            below &= v.y <= y0;
            above &= v.y >= y1;
        }
        if (below) {
            shapes.push_back(s);
            continue;
        }
        if (above) {
            SectionShape t = s;
            for (Vec2 &v : t.shape)
                v.y -= shift;
            shapes.push_back(std::move(t));
            continue;
        }
        Polygon lo = clipHalf(s.shape, y0, true), hi = clipHalf(s.shape, y1, false);
        if (lo.size() >= 3 && area(lo) > 1.0)
            shapes.push_back({s.part, std::move(lo)});
        for (Vec2 &v : hi)
            v.y -= shift;
        if (hi.size() >= 3 && area(hi) > 1.0)
            shapes.push_back({s.part, std::move(hi)});
    }
    d.shapes = std::move(shapes);
    auto cutLines = [&](std::vector<std::pair<Vec2, Vec2>> &lines) {
        std::vector<std::pair<Vec2, Vec2>> out;
        for (const auto &[a, b] : lines) {
            Vec2 la = a, lb = b, ha = a, hb = b;
            if (clipSegment(la, lb, y0, true) && distance(la, lb) > 0.5)
                out.push_back({la, lb});
            if (clipSegment(ha, hb, y1, false) && distance(ha, hb) > 0.5)
                out.push_back({{ha.x, ha.y - shift}, {hb.x, hb.y - shift}});
        }
        lines = std::move(out);
    };
    cutLines(d.lines);
    cutLines(d.dashed);
    for (SectionCallout &c : d.callouts)
        c.target.y = mapY(c.target.y);
    for (SectionLabel &l : d.labels)
        l.at.y = mapY(l.at.y);
    for (auto &[y, text] : d.marks)
        y = mapY(y);
    for (SectionDim &dm : d.dims)
        dm.a.y = mapY(dm.a.y), dm.b.y = mapY(dm.b.y);
    for (double y : {y0, y0 + gap}) {
        const double m = (x0 + x1) / 2;
        d.lines.push_back({{x0, y}, {m - in(1.5), y}});
        d.lines.push_back({{m - in(1.5), y}, {m - in(0.5), y + in(1.5)}});
        d.lines.push_back({{m - in(0.5), y + in(1.5)}, {m + in(0.5), y - in(1.5)}});
        d.lines.push_back({{m + in(0.5), y - in(1.5)}, {m + in(1.5), y}});
        d.lines.push_back({{m + in(1.5), y}, {x1, y}});
    }
}

// ---------------------------------------------------------------- drawing

SectionDrawing drawSpec(const Project &p, const WallSectionSpec &s)
{
    SectionDrawing d;
    d.unitSystem = p.unitSystem;
    if (s.stories.empty())
        return d;
    Pen b{d};
    const FoundationSettings &f = p.foundation;
    const FloorSystem sys = floorSystem(p);
    const double sh = in(0.4375), dw = in(0.5), xs0 = sh;
    double maxD = 0;
    for (const WallSectionStory &st : s.stories)
        maxD = std::max(maxD, st.studDepth);
    const double W = xs0 + maxD + dw + ft(2.5);  // how far inside the drawing reaches
    const double sideT = sidingThickness(p.exterior.siding);
    const double sideIn = p.exterior.siding == SidingKind::Brick ? in(1) : 0;
    const double s0 = -sideIn - sideT, s1 = -sideIn;
    const double keep = ft(2), gap = in(4);
    std::vector<std::pair<double, double>> bands;  // to take out, bottom up

    // ---- Foundation.
    const WallSectionStory &first = s.stories.front();
    const double D0 = first.studDepth;
    const double grade = sys.grade;
    const QString bars = QStringLiteral("rebar where required (SDC D0-D2) or by design");
    double wallBottom = 0;
    double deep = 0;
    if (s.slab && f.kind != FoundationKind::Slab) {
        // A garage or porch slab floating inside a frost wall.
        const double top = first.floor, wt = f.wallThickness, sl = std::max(f.slabThickness, in(3.5));
        const double footBottom = grade - std::max(f.frostDepth, in(12)), footTop = footBottom + f.footingDepth;
        const double stem0 = sh, stem1 = sh + wt, fc = sh + wt / 2;
        deep = footBottom - in(8);
        b.rect(SectionPart::Earth, -ft(2.5), deep, W, top - sl - in(4));
        b.rect(SectionPart::Earth, -ft(2.5), top - sl - in(4), stem0, grade);
        b.rect(SectionPart::Gravel, stem1, top - sl - in(4), W, top - sl);
        b.rect(SectionPart::Concrete, stem1 + in(0.5), top - sl, W, top);
        b.rect(SectionPart::Rigid, stem1, top - sl, stem1 + in(0.5), top);
        b.rect(SectionPart::Concrete, fc - f.footingWidth / 2, footBottom, fc + f.footingWidth / 2, footTop);
        b.rect(SectionPart::Concrete, stem0, footTop, stem1, top);
        b.line({xs0 + D0 / 2, top - in(7)}, {xs0 + D0 / 2, top + in(2.5)});
        wallBottom = top - in(2);
        b.callout({W - ft(1), top - sl / 2}, QStringLiteral("%1 concrete garage slab on 4\" gravel, sloped to the door, isolation joint at the wall").arg(len(sl)), false,
                  "FD-24");
        b.callout({sh + in(1), (footTop + top) / 2}, QStringLiteral("%1 concrete frost wall").arg(len(wt)), true, "FD-24");
        b.callout({fc, (footBottom + footTop) / 2},
                  QStringLiteral("Footing %1 x %2, %3 below grade; %4").arg(len(f.footingWidth), len(f.footingDepth), len(grade - footBottom), bars),
                  true, "FD-01");
        b.callout({xs0 + D0 / 2, top + in(0.75)}, QStringLiteral("Treated bottom plate on sill seal, 1/2\" anchor bolts at 6' o.c."), false,
                  "FD-10");
    } else if (s.slab || f.kind == FoundationKind::Slab) {
        const double top = s.slab ? first.floor : 0.0;
        const double sl = std::max(f.slabThickness, in(3.5));
        const double footBottom = s.slab ? grade - std::max(f.frostDepth, in(12)) : sys.footingBottom;
        const double edge = f.footingWidth;
        deep = footBottom - in(8);
        b.rect(SectionPart::Earth, -ft(2.5), deep, 0, grade);
        b.rect(SectionPart::Earth, edge, deep, W, top - sl - in(4));
        b.rect(SectionPart::Earth, 0, deep, edge, footBottom);
        b.rect(SectionPart::Gravel, edge + in(8), top - sl - in(4), W, top - sl);
        b.poly(SectionPart::Concrete, {{0, top}, {W, top}, {W, top - sl}, {edge + in(8), top - sl}, {edge, footBottom}, {0, footBottom}});
        b.line({edge + in(8), top - sl}, {W, top - sl});
        b.line({xs0 + D0 / 2, top - in(7)}, {xs0 + D0 / 2, top + in(2.5)});  // anchor bolt
        wallBottom = top - in(2);
        b.callout({W - ft(1), top - sl / 2},
                  QStringLiteral("%1 concrete %2 on 10 mil vapor barrier and 4\" compacted gravel")
                      .arg(len(sl), s.slab ? QStringLiteral("garage slab, sloped to the door,") : QStringLiteral("slab, wire mesh,")));
        b.callout({edge / 2, (top + footBottom) / 2},
                  QStringLiteral("Thickened edge %1 wide, %2 below grade; %3").arg(len(edge), len(grade - footBottom), bars), true,
                  "FD-02");
        b.callout({xs0 + D0 / 2, top + in(0.75)}, QStringLiteral("Treated bottom plate on sill seal, 1/2\" anchor bolts at 6' o.c."), false,
                  "FD-10");
    } else {
        const double wt = f.wallThickness;
        const double stem0 = sh, stem1 = sh + wt, fc = sh + wt / 2;
        deep = sys.footingBottom - in(8);
        b.rect(SectionPart::Earth, -ft(2.5), deep, stem0, grade);
        b.rect(SectionPart::Earth, stem0, deep, stem1, sys.footingBottom);
        b.rect(SectionPart::Concrete, fc - f.footingWidth / 2, sys.footingBottom, fc + f.footingWidth / 2, sys.footingTop);
        b.rect(SectionPart::Concrete, stem0, sys.footingTop, stem1, sys.wallTop);
        const bool basement = f.kind == FoundationKind::Basement;
        if (sys.slab) {
            b.rect(SectionPart::Earth, stem1, deep, W, sys.slabBottom - in(4));
            b.rect(SectionPart::Gravel, stem1, sys.slabBottom - in(4), W, sys.slabBottom);
            b.rect(SectionPart::Concrete, stem1, sys.slabBottom, W, sys.slabTop);
            b.callout({W - ft(1), (sys.slabBottom + sys.slabTop) / 2},
                      QStringLiteral("%1 concrete %2 on vapor barrier and 4\" gravel")
                          .arg(len(f.slabThickness), basement ? QStringLiteral("basement slab") : QStringLiteral("slab")));
        } else {
            b.rect(SectionPart::Earth, stem1, deep, W, grade);
            b.line({stem1, grade}, {W, grade});
            b.callout({W - ft(1), grade}, QStringLiteral("6 mil (Class I) vapor retarder on the crawlspace ground"), false, "FD-04");
        }
        if (basement) {
            // Drain at the footing, in washed gravel.
            const double fx = fc - f.footingWidth / 2;
            b.rect(SectionPart::Gravel, fx - in(12), sys.footingBottom, stem0, sys.footingTop + in(6));
            b.rect(SectionPart::Steel, fx - in(8), sys.footingBottom + in(2), fx - in(4), sys.footingBottom + in(6));
            b.callout({fx - in(6), sys.footingBottom + in(4)},
                      QStringLiteral("4\" perforated drain on 2\" of washed gravel, covered 6\", filter fabric"), true, "FD-17");
        }
        if (sys.framed) {
            wallBottom = sys.wallTop + in(0.5);
            const double jd = sys.joistTop - sys.joistBottom;
            b.rect(SectionPart::LumberEnd, sh, sys.wallTop, sh + in(5.5), sys.joistBottom);  // sill
            b.rect(SectionPart::Lumber, sh, sys.joistBottom, sh + in(1.5), sys.joistTop);      // rim
            b.rect(SectionPart::Lumber, sh + in(1.5), sys.joistBottom, W, sys.joistTop);       // joist
            b.rect(SectionPart::Rigid, sh + in(1.5), sys.joistBottom + in(0.5), sh + in(3.5), sys.joistTop - in(0.5));
            b.rect(SectionPart::Board, sh, sys.joistTop, W, 0);                                 // subfloor
            b.line({sh + in(2.75), sys.wallTop - in(7)}, {sh + in(2.75), sys.wallTop + in(2.5)});  // anchor bolt
            b.callout({W - ft(1), sys.joistTop + (0 - sys.joistTop) / 2},
                      QStringLiteral("%1 subfloor on %2 joists at %3 o.c.")
                          .arg(subfloorName(f.subfloorThickness), joistName(p, jd), len(f.joistSpacing)),
                      false, "FL-01");
            b.callout({sh + in(2.5), (sys.joistBottom + sys.joistTop) / 2}, QStringLiteral("Rim joist, insulated and air sealed"), false, "FL-01");
            b.callout({sh + in(4), sys.wallTop + in(0.75)}, QStringLiteral("Treated 2x6 sill on sill seal, 1/2\" anchor bolts at 6' o.c."), false,
                      "FD-10");
            b.callout({sh + in(1), (sys.footingTop + sys.wallTop) / 2},
                      basement ? QStringLiteral("%1 concrete basement wall, damp-proofed outside").arg(len(wt))
                               : QStringLiteral("%1 concrete stem wall, foundation vents").arg(len(wt)),
                      true, basement ? "FD-06" : "FD-04");
        } else {
            wallBottom = -in(2);
            b.line({xs0 + D0 / 2, -in(7)}, {xs0 + D0 / 2, in(2.5)});
            b.callout({sh + in(1), (sys.footingTop + sys.wallTop) / 2},
                      QStringLiteral("%1 concrete stem wall, slab poured inside with an isolation joint").arg(len(wt)), true, "FD-03");
            b.callout({xs0 + D0 / 2, in(0.75)}, QStringLiteral("Treated bottom plate on sill seal, 1/2\" anchor bolts at 6' o.c."), false,
                      "FD-10");
        }
        b.callout({fc, (sys.footingBottom + sys.footingTop) / 2},
                  QStringLiteral("Footing %1 x %2, %3 below grade; %4")
                      .arg(len(f.footingWidth), len(f.footingDepth), len(grade - sys.footingBottom), bars),
                  true, "FD-01");
    }
    const bool slabEdge = f.kind == FoundationKind::Slab;
    b.line({-ft(2.5), grade}, {slabEdge ? 0.0 : sh, grade});
    b.callout({-ft(1.8), grade}, QStringLiteral("Finished grade, slope away 6\" in 10'"), true);

    // ---- Walls and the floors between them.
    for (size_t i = 0; i < s.stories.size(); ++i) {
        const WallSectionStory &st = s.stories[i];
        const double z = st.floor, H = st.height, t = z + H, D = st.studDepth;
        const double xs1 = xs0 + D, xd = xs1 + dw;
        const QString size = studName(D);
        b.rect(SectionPart::LumberEnd, xs0, z, xs1, z + in(1.5));
        b.rect(SectionPart::Insulation, xs0, z + in(1.5), xs1, t - in(3));
        b.rect(SectionPart::LumberEnd, xs0, t - in(3), xs1, t - in(1.5));
        b.rect(SectionPart::LumberEnd, xs0, t - in(1.5), xs1, t);
        b.rect(SectionPart::Board, xs1, z + in(0.5), xd, t - in(0.625));
        const double low = z + std::min(keep, H / 2);
        if (i == 0) {
            b.callout({(s0 + s1) / 2, low - in(6)}, sidingDisplayName(p.exterior), true);
            b.callout({sh / 2, low - in(14)}, QStringLiteral("7/16\" OSB sheathing, house wrap"), true);
            b.callout({xs1 + dw / 2, low - in(20)}, QStringLiteral("1/2\" drywall"));
        }
        // Upper floors are only called out where they differ from the floor below.
        const bool sameStuds = i > 0 && std::abs(s.stories[i - 1].studDepth - D) < 1.0;
        const bool sameHeight = i > 0 && std::abs(s.stories[i - 1].height - H) < in(1) && !(i == 1 && s.slab);
        if (!sameStuds)
            b.callout({xs0 + D / 2, low - in(10)}, QStringLiteral("%1 studs at 16\" o.c., %2 batts").arg(size, battName(D)));
        if (i == 0 || !sameHeight || !sameStuds)
                b.callout({xs1 - in(1), t - in(1.5)},
                          QStringLiteral("Double %1 top plate, %2 above the floor, splices 24\" min.").arg(size, len(H)));
        if (H > 2 * keep + ft(1))
            bands.push_back({z + keep, t - keep});

        if (i + 1 < s.stories.size()) {
            const double f1 = s.stories[i + 1].floor, sub = std::max(f.subfloorThickness, in(0.5));
            const double jd = f1 - t - sub;
            if (jd > in(3)) {
                b.rect(SectionPart::Lumber, xs0, t, xs0 + in(1.5), t + jd);  // rim
                b.rect(SectionPart::Lumber, xs0 + in(1.5), t, W, t + jd);    // joist
                b.rect(SectionPart::Rigid, xs0 + in(1.5), t + in(0.5), xs0 + in(3.5), t + jd - in(0.5));
                b.rect(SectionPart::Board, xs0, t + jd, W, f1);
                b.rect(SectionPart::Board, xd, t - in(0.625), W, t);  // the ceiling below
                b.callout({xs0 + in(0.75), t + jd / 2}, QStringLiteral("Rim, 8d toe-nails to the top plate at 6\" o.c.; rigid foam behind, sealed"),
                          true, "FL-13");
                b.callout({W - ft(1), t + jd / 2},
                          QStringLiteral("%1 floor joists at 16\" o.c., %2 subfloor glued and nailed").arg(joistName(p, jd), subfloorName(sub)), false,
                          "FL-13");
            }
        }
    }

    // ---- The top: an eave or a gable end.
    const WallSectionStory &last = s.stories.back();
    const double T = last.floor + last.height, D = last.studDepth;
    const double xs1 = xs0 + D, xd = xs1 + dw;
    const double sv = in(0.4375), rtBase = roofingThickness(p.exterior.roofing);
    const bool trusses = p.roof.framing == RoofFraming::Trusses;
    double sidingTop = T, sheathTop = T;
    if (s.top == WallTop::Eave) {
        const double k = p.roof.pitch / 12.0, slopeK = std::sqrt(1 + k * k);
        const double cd = in(3.5) * slopeK, svk = sv * slopeK, rt = rtBase * slopeK;
        const double xe = s0 - p.roof.overhang;
        auto zb = [&](double x) { return T + in(3.5) + (x - xs0) * k; };
        const double fasciaTop = zb(xe) + cd, fasciaBottom = fasciaTop - in(5.5);
        const double soffit = fasciaBottom;
        sidingTop = std::min(T, soffit);
        b.rect(SectionPart::Board, xd, T - in(0.625), W, T);
        b.rect(SectionPart::Lumber, xs0, T, W, T + in(3.5));
        b.poly(SectionPart::Lumber, {{xe, zb(xe)}, {W, zb(W)}, {W, zb(W) + cd}, {xe, zb(xe) + cd}});
        b.poly(SectionPart::Board, {{xe, zb(xe) + cd}, {W, zb(W) + cd}, {W, zb(W) + cd + svk}, {xe, zb(xe) + cd + svk}});
        b.poly(SectionPart::Roofing, {{xe, zb(xe) + cd + svk}, {W, zb(W) + cd + svk}, {W, zb(W) + cd + svk + rt}, {xe, zb(xe) + cd + svk + rt}});
        b.rect(SectionPart::Lumber, xe - in(0.75), fasciaBottom, xe, fasciaTop);
        b.rect(SectionPart::Board, xe, soffit, s0, soffit + in(0.375));
        Polygon ins;
        const int steps = 40;
        const double base = T + in(3.5);
        for (int i = 0; i <= steps; ++i)
            ins.push_back({xs0 + (W - xs0) * i / steps, base});
        for (int i = steps; i >= 0; --i) {
            const double x = xs0 + (W - xs0) * i / steps;
            ins.push_back({x, std::max(base, std::min(base + in(14), zb(x) - in(1)))});
        }
        b.poly(SectionPart::Insulation, ins);
        b.callout({xe + in(8), zb(xe + in(8)) + cd + svk + rt / 2}, roofingDisplayName(p.exterior) + QStringLiteral(" on synthetic underlayment"), true,
                  "EN-12");
        b.callout({xe - in(0.4), (fasciaTop + fasciaBottom) / 2}, QStringLiteral("1x6 fascia with drip edge, ice barrier where required"), true,
                  "EN-12");
        b.callout({(xe + s0) / 2, soffit}, QStringLiteral("Vented soffit"), true, trusses ? nullptr : "RF-04");
        b.callout({W - in(8), zb(W - in(8)) + cd + svk / 2}, QStringLiteral("7/16\" OSB roof sheathing, %1 in 12 pitch").arg(p.roof.pitch));
        b.callout({W - in(14), zb(W - in(14)) + cd / 2},
                  trusses ? QStringLiteral("Roof trusses at 24\" o.c., uplift connector at each")
                          : QStringLiteral("Rafters at 16\" o.c., ceiling joists, uplift connector at each"),
                  false, trusses ? "RF-01" : "RF-04");
        b.callout({W - in(10), T + in(3.5) + in(7)}, QStringLiteral("R-49 blown attic insulation, baffles at the eaves"), false,
                  trusses ? "RF-03" : nullptr);
        b.callout({W - in(18), T - in(0.3)}, QStringLiteral("5/8\" drywall ceiling"));
        sheathTop = T;
    } else {
        // Cut along the ridge: the roof is level here, carried out over the gable on lookouts.
        const double G = std::clamp(s.gableRise / 2, ft(2.5), ft(6));
        const double roofY = T + G;                 // top of the lookouts
        const double xe = s0 - p.roof.overhang;     // the rake
        const double chord = in(3.5), gx1 = xs0 + in(3.5);
        b.rect(SectionPart::Board, xd, T - in(0.625), W, T);  // ceiling
        b.rect(SectionPart::Insulation, xd, T, W, T + in(14));
        // Gable end truss, flush with the wall's outside face: bottom chord, studs, dropped top chord.
        b.rect(SectionPart::LumberEnd, xs0, T, gx1, T + chord);
        b.rect(SectionPart::Framing, xs0, T + chord, gx1, roofY - chord - in(3.5));
        b.rect(SectionPart::LumberEnd, xs0, roofY - chord - in(3.5), gx1, roofY - chord);
        // The next common truss, cut across: bottom chord over the ceiling, top chord under the deck.
        for (double x = xs0 + in(24); x + in(1.5) < W - in(2); x += in(24)) {
            b.rect(SectionPart::LumberEnd, x - in(0.75), T, x + in(0.75), T + chord);
            b.rect(SectionPart::LumberEnd, x - in(0.75), roofY - chord, x + in(0.75), roofY);
        }
        b.rect(SectionPart::Lumber, xe, roofY - chord, W, roofY);  // lookout
        b.rect(SectionPart::Board, xe, roofY, W, roofY + sv);
        b.rect(SectionPart::Roofing, xe, roofY + sv, W, roofY + sv + rtBase);
        b.rect(SectionPart::Lumber, xe - in(0.75), roofY + sv - in(5.5), xe, roofY + sv);  // rake board
        b.rect(SectionPart::Board, xe, roofY - chord - in(0.375), s0, roofY - chord);    // rake soffit
        sidingTop = roofY - chord - in(0.375);
        sheathTop = roofY - chord;
        b.callout({xe + in(8), roofY + sv + rtBase / 2}, roofingDisplayName(p.exterior) + QStringLiteral(" on synthetic underlayment"), true);
        b.callout({xe - in(0.4), roofY + sv - in(2.75)}, QStringLiteral("1x rake board with drip edge"), true, "EN-12");
        b.callout({(xe + s0) / 2, roofY - chord - in(0.2)}, QStringLiteral("Rake soffit"), true);
        b.callout({W - in(6), roofY + sv / 2}, QStringLiteral("7/16\" OSB roof sheathing"));
        b.callout({(xe + W) / 2 + in(6), roofY - chord / 2},
                  QStringLiteral("2x4 lookouts at 24\" o.c., %1 past the gable, nailed to the first common %2")
                      .arg(len(p.roof.overhang), trusses ? QStringLiteral("truss") : QStringLiteral("rafter")),
                  false, trusses ? "RF-23" : nullptr);
        b.callout({(xs0 + gx1) / 2, roofY - chord - in(1.75)},
                  trusses ? QStringLiteral("Gable end truss dropped 3 1/2\" for the lookouts, braced to the ceiling")
                          : QStringLiteral("Framed gable wall, studs at 16\" o.c., braced to the ceiling"),
                  false, trusses ? "RF-23" : nullptr);
        b.callout({W - in(10), T + in(7)}, QStringLiteral("R-49 blown attic insulation"));
        b.callout({W - in(18), T - in(0.3)}, QStringLiteral("5/8\" drywall ceiling"));
        b.callout({(s0 + s1) / 2, roofY - chord - ft(1)}, QStringLiteral("Siding and sheathing up the gable"), true);
        if (roofY - chord - in(3.5) - (T + in(18)) > ft(1))
            bands.push_back({T + in(18), roofY - chord - in(3.5) - in(6)});
    }
    // Sheathing and siding up the whole wall.
    b.rect(SectionPart::Board, 0, wallBottom, sh, sheathTop);
    b.rect(SectionPart::Siding, s0, wallBottom, s1, sidingTop);

    // Take out the tall parts, top down so the bands below stay put.
    std::sort(bands.begin(), bands.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    for (const auto &[y0, y1] : bands)
        collapseBand(d, y0, y1, gap, s0 - in(3), xs0 + maxD + dw + in(3));
    d.fit();
    return d;
}

// ---------------------------------------------------------------- the assemblies

struct Stack {
    std::vector<const Wall *> walls;  // bottom up
    WallSectionSpec spec;
};

double wallHeightOf(const Project &p, const Wall &w) { return w.height > 0 ? w.height : usualWallHeight(p, w.level); }

QString keyOf(const WallSectionSpec &s)
{
    QStringList parts;
    for (const WallSectionStory &st : s.stories)
        parts << QStringLiteral("%1:%2@%3")
                     .arg(st.studDepth >= in(5) ? 6 : 4)
                     .arg(std::lround(st.height / in(1)))
                     .arg(std::lround(st.floor / in(1)));
    parts << (s.slab ? QStringLiteral("slab") : QStringLiteral("house"));
    parts << (s.top == WallTop::Gable ? QStringLiteral("gable") : QStringLiteral("eave"));
    return parts.join(QLatin1Char('|'));
}

QString titleOf(const WallSectionSpec &s, bool garage)
{
    static const char *counts[] = {"One-story", "Two-story", "Three-story", "Four-story"};
    const size_t n = s.stories.size();
    QString title = n <= 4 ? QString::fromLatin1(counts[n - 1]) : QStringLiteral("%1-story").arg(n);
    QStringList sizes;
    for (const WallSectionStory &st : s.stories)
        if (!sizes.contains(studName(st.studDepth)))
            sizes << studName(st.studDepth);
    title += QStringLiteral(" %1 wall").arg(sizes.join(QStringLiteral(" and ")));
    if (s.slab)
        title += garage ? QStringLiteral(" on the garage slab") : QStringLiteral(" on the porch slab");
    title += s.top == WallTop::Gable ? QStringLiteral(" at the gable end") : QStringLiteral(" at the eave");
    return title;
}

} // namespace

std::vector<WallSectionType> wallSectionTypes(const Project &p)
{
    if (p.hasDemolition())
        return wallSectionTypes(asBuilt(p));
    std::vector<WallSectionType> out;
    const Id baseLevel = foundationLevel(p);
    const Level *base = p.level(baseLevel);
    if (!base)
        return out;
    std::vector<const Level *> above;
    for (const Level &l : p.levels())
        if (l.elevation > base->elevation + 1.0 && !l.attic)
            above.push_back(&l);
    std::sort(above.begin(), above.end(), [](const Level *a, const Level *b) { return a->elevation < b->elevation; });
    auto exterior = [&](Id level) {
        std::vector<const Wall *> ws;
        for (const Wall &w : p.walls())
            if (w.level == level && w.kind == WallKind::Exterior && !w.kneeWall && w.length() > ft(1))
                ws.push_back(&w);
        return ws;
    };
    const std::vector<const Wall *> baseWalls = exterior(baseLevel);
    if (baseWalls.empty())
        return out;
    const Polygon outline = exteriorOutline(p, baseLevel);

    // Gable ends of the automatic roof.
    std::map<Id, double> gables;
    const Id topLevel = roofLevel(p);
    if (p.roof.enabled) {
        const RoofModel roof = buildRoof(p);
        for (const RoofModel::GableWall &g : roof.gableWalls)
            if (g.rise > ft(1) && g.length > ft(2))
                gables[g.wall] = std::max(gables[g.wall], g.rise);
    }

    std::map<QString, size_t> index;
    std::map<QString, double> lengths, markLength;
    for (const Wall *w : baseWalls) {
        Stack st;
        st.walls.push_back(w);
        const Wall *cur = w;
        for (const Level *l : above) {
            const Vec2 d = (cur->end - cur->start).normalized(), n = d.perpendicular();
            const Wall *best = nullptr;
            double bestOverlap = 0;
            for (const Wall *u : exterior(l->id)) {
                const Vec2 du = (u->end - u->start).normalized();
                if (std::abs(cross(d, du)) > 0.02)
                    continue;
                // Outside faces lined up, give or take the walls' thickness difference.
                const double off = dot((u->start + u->end) * 0.5 - cur->start, n);
                if (std::abs(off) > std::max(cur->thickness, u->thickness) / 2 + in(1))
                    continue;
                double a = dot(u->start - cur->start, d), b = dot(u->end - cur->start, d);
                if (a > b)
                    std::swap(a, b);
                const double overlap = std::min(b, cur->length()) - std::max(a, 0.0);
                if (overlap > std::min(ft(2), cur->length() / 2) && overlap > bestOverlap)
                    best = u, bestOverlap = overlap;
            }
            if (!best)
                break;
            st.walls.push_back(best);
            cur = best;
        }

        // What the bottom wall stands on.
        bool garage = false;
        const Vec2 mid = (w->start + w->end) * 0.5, n = (w->end - w->start).normalized().perpendicular();
        for (const Room &r : p.rooms()) {
            if (r.level != baseLevel || r.boundary.size() < 3 || !roomOnSlab(p, r))
                continue;
            for (double side : {1.0, -1.0})
                if (containsPoint(r.boundary, mid + n * (side * (w->thickness / 2 + in(6))))) {
                    st.spec.slab = true;
                    st.spec.stepDown = roomStepDown(p, r);
                    garage = roomTypeOf(r) == RoomType::Garage;
                }
        }
        for (const Wall *sw : st.walls) {
            const Level *l = p.level(sw->level);
            WallSectionStory story;
            story.level = sw->level;
            story.floor = l ? l->elevation - base->elevation : 0;
            story.height = wallHeightOf(p, *sw);
            story.studDepth = sw->thickness >= in(6) ? in(5.5) : in(3.5);
            if (sw == w && st.spec.slab) {
                story.floor -= st.spec.stepDown;
                story.height += st.spec.stepDown;
            }
            st.spec.stories.push_back(story);
        }
        const Wall *top = st.walls.back();
        if (top->level == topLevel)
            if (auto it = gables.find(top->id); it != gables.end()) {
                st.spec.top = WallTop::Gable;
                st.spec.gableRise = it->second;
            }

        const QString key = keyOf(st.spec);
        auto [it, fresh] = index.try_emplace(key, out.size());
        if (fresh) {
            WallSectionType t;
            t.key = key;
            t.title = titleOf(st.spec, garage);
            t.spec = st.spec;
            out.push_back(std::move(t));
        }
        WallSectionType &t = out[it->second];
        for (const Wall *sw : st.walls)
            if (std::find(t.walls.begin(), t.walls.end(), sw->id) == t.walls.end())
                t.walls.push_back(sw->id);
        lengths[key] += w->length();
        // Mark it on the longest wall that has it.
        if (w->length() > markLength[key]) {
            markLength[key] = w->length();
            t.markLevel = baseLevel;
            t.markAt = mid;
            const bool inward = outline.size() >= 3 && containsPoint(outline, mid + n * (w->thickness / 2 + ft(1)));
            t.look = inward ? n : n * -1.0;
            t.markWallThickness = w->thickness;
        }
    }
    std::stable_sort(out.begin(), out.end(), [&](const WallSectionType &a, const WallSectionType &b) { return lengths[a.key] > lengths[b.key] + 1.0; });
    return out;
}

SectionDrawing wallSectionDrawing(const Project &project, const WallSectionType &type)
{
    if (project.hasDemolition())
        return drawSpec(asBuilt(project), type.spec);
    return drawSpec(project, type.spec);
}

SectionDrawing wallSectionDrawing(const Project &project, const QString &key)
{
    for (const WallSectionType &t : wallSectionTypes(project))
        if (t.key == key)
            return wallSectionDrawing(project, t);
    return {};
}

QStringList wallSectionDetails(const Project &project)
{
    QStringList out;
    for (const WallSectionType &t : wallSectionTypes(project))
        for (const SectionCallout &c : wallSectionDrawing(project, t).callouts)
            if (!c.detail.isEmpty() && !out.contains(c.detail))
                out << c.detail;
    return out;
}

void addDetailReferences(SectionDrawing &d, const std::map<QString, DetailRef> &refs)
{
    for (SectionCallout &c : d.callouts) {
        if (c.detail.isEmpty())
            continue;
        const auto it = refs.find(c.detail);
        if (it != refs.end() && !it->second.sheet.isEmpty())
            c.text += QStringLiteral(" (see %1/%2)").arg(it->second.number).arg(it->second.sheet);
        else
            c.text += QStringLiteral(" (see detail %1)").arg(c.detail);
    }
}

int sectionsPages(const Project &project)
{
    const int n = int(wallSectionTypes(project).size());
    if (n <= kWallSectionsOnFirstSheet)
        return 1;
    return 1 + (n - kWallSectionsOnFirstSheet + kWallSectionsPerSheet - 1) / kWallSectionsPerSheet;
}

int wallSectionPage(int index)
{
    return index < kWallSectionsOnFirstSheet ? 0 : 1 + (index - kWallSectionsOnFirstSheet) / kWallSectionsPerSheet;
}

QString wallSectionLetter(int index)
{
    return index < 25 ? QString(QChar(char16_t(u'B' + index))) : QStringLiteral("W%1").arg(index + 1);
}

std::map<QString, QString> wallSectionSheets(const Project &project)
{
    std::map<QString, QString> out;
    const std::vector<WallSectionType> types = wallSectionTypes(project);
    if (!project.layout.sheets.empty()) {
        for (const LayoutSheet &sheet : project.layout.sheets)
            for (const LayoutView &v : sheet.views)
                if (v.kind == LayoutViewKind::WallSection) {
                    const QString key = v.arg.isEmpty() && !types.empty() ? types.front().key : v.arg;
                    out.try_emplace(key, sheet.number);
                }
        return out;
    }
    for (const NumberedSheet &n : numberedSheets(project)) {
        if (n.sheet.kind != SheetKind::Sections)
            continue;
        const QString first = n.number.section(QLatin1Char(' '), 0, 0);
        const int dash = int(first.indexOf(QLatin1Char('-')));
        const QString prefix = first.left(dash + 1);
        const int start = first.mid(dash + 1).toInt();
        for (size_t i = 0; i < types.size(); ++i)
            out[types[i].key] = prefix + QString::number(start + wallSectionPage(int(i)));
        break;
    }
    return out;
}

} // namespace hewn
