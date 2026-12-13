#include "site.h"
#include "grading.h"
#include "landscape.h"
#include "survey.h"

#include "foundation.h"
#include "materials.h"
#include "roof.h"
#include "units.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hewn {

namespace {

struct Box {
    Vec2 lo{1e18, 1e18}, hi{-1e18, -1e18};
    void add(Vec2 v)
    {
        lo = {std::min(lo.x, v.x), std::min(lo.y, v.y)};
        hi = {std::max(hi.x, v.x), std::max(hi.y, v.y)};
    }
    void add(const Polygon &poly)
    {
        for (Vec2 v : poly)
            add(v);
    }
    bool valid() const { return lo.x <= hi.x; }
};

Polygon rect(Vec2 lo, Vec2 hi) { return {lo, {hi.x, lo.y}, hi, {lo.x, hi.y}}; }

// Outside face of a floor's exterior walls.
Polygon outsideFace(const Project &p, Id level)
{
    const Polygon centre = exteriorOutline(p, level);
    if (centre.size() < 3)
        return {};
    double t = 0;
    for (const Wall &w : p.walls())
        if (w.level == level && w.kind == WallKind::Exterior)
            t = std::max(t, w.thickness);
    return offsetPolygon(centre, t / 2);
}

Box houseBox(const Project &p)
{
    Box b;
    for (const Level &l : p.levels())
        b.add(outsideFace(p, l.id));
    return b;
}

QString len(const Project &p, double mm) { return units::formatLength(mm, p.unitSystem); }


// Keeps the part of a polygon where dot(p - origin, normal) >= 0.
Polygon clipHalfPlane(const Polygon &poly, Vec2 origin, Vec2 normal)
{
    Polygon out;
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = poly[i], b = poly[(i + 1) % n];
        const double da = dot(a - origin, normal), db = dot(b - origin, normal);
        if (da >= 0)
            out.push_back(a);
        if ((da >= 0) != (db >= 0))
            out.push_back(a + (b - a) * (da / (da - db)));
    }
    return out;
}

Vec2 centroidOf(const Polygon &poly)
{
    Vec2 c;
    for (Vec2 v : poly)
        c = c + v;
    return poly.empty() ? c : c * (1.0 / double(poly.size()));
}

} // namespace

std::optional<double> parseBearing(const QString &input)
{
    QString t = input.trimmed().toUpper();
    if (t.isEmpty())
        return std::nullopt;
    for (const QString &mark : {QStringLiteral("°"), QStringLiteral("'"), QStringLiteral("\""), QStringLiteral("-"),
                                QStringLiteral("D"), QStringLiteral(":"), QStringLiteral("’"), QStringLiteral("”")})
        t.replace(mark, QStringLiteral(" "));
    t = t.simplified();
    bool ok = false;
    const double plain = t.toDouble(&ok);
    if (ok)
        return std::fmod(std::fmod(plain, 360.0) + 360.0, 360.0);
    if (t.size() < 3)
        return std::nullopt;
    const QChar ns = t.front(), ew = t.back();
    if ((ns != QLatin1Char('N') && ns != QLatin1Char('S')) || (ew != QLatin1Char('E') && ew != QLatin1Char('W')))
        return std::nullopt;
    const QStringList parts = t.mid(1, t.size() - 2).simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.isEmpty() || parts.size() > 3)
        return std::nullopt;
    double angle = 0, scale = 1;
    for (const QString &part : parts) {
        const double v = part.toDouble(&ok);
        if (!ok)
            return std::nullopt;
        angle += v / scale;
        scale *= 60;
    }
    if (angle < 0 || angle > 90)
        return std::nullopt;
    if (ns == QLatin1Char('N'))
        return ew == QLatin1Char('E') ? angle : std::fmod(360.0 - angle, 360.0);
    return ew == QLatin1Char('E') ? 180.0 - angle : 180.0 + angle;
}

QString formatBearing(double azimuth)
{
    azimuth = std::fmod(std::fmod(azimuth, 360.0) + 360.0, 360.0);
    QChar ns = QLatin1Char('N'), ew = QLatin1Char('E');
    double a = azimuth;
    if (azimuth <= 90) {
        a = azimuth;
    } else if (azimuth <= 180) {
        ns = QLatin1Char('S');
        a = 180 - azimuth;
    } else if (azimuth <= 270) {
        ns = QLatin1Char('S');
        ew = QLatin1Char('W');
        a = azimuth - 180;
    } else {
        ew = QLatin1Char('W');
        a = 360 - azimuth;
    }
    long seconds = std::lround(a * 3600);
    const long d = seconds / 3600, m = (seconds / 60) % 60;
    seconds %= 60;
    return QStringLiteral("%1 %2°%3'%4\" %5").arg(ns).arg(d, 2, 10, QLatin1Char('0')).arg(m, 2, 10, QLatin1Char('0'))
        .arg(seconds, 2, 10, QLatin1Char('0')).arg(ew);
}

Polygon lotOutline(const SiteSettings &s, double *closureError)
{
    if (closureError)
        *closureError = 0;
    if (s.courses.size() < 3)
        return rect(s.lotCorner, s.lotCorner + Vec2{s.lotWidth, s.lotDepth});
    const double theta = s.northAngle * std::numbers::pi / 180.0;
    Polygon out{s.lotCorner};
    Vec2 at = s.lotCorner;
    for (const LotCourse &c : s.courses) {
        const double a = theta + c.bearing * std::numbers::pi / 180.0;
        at = at + Vec2{std::sin(a), std::cos(a)} * c.distance;
        out.push_back(at);
    }
    if (closureError)
        *closureError = distance(out.back(), out.front());
    out.pop_back();  // the last line comes back to the start
    return out;
}

Vec2 houseOffset(const Project &p, const SiteSettings &site)
{
    const Box b = houseBox(p);
    if (!b.valid())
        return {};
    return b.lo - site.lotCorner;
}

Vec2 lotCornerFor(const Project &p, Vec2 offset)
{
    const Box b = houseBox(p);
    return b.valid() ? b.lo - offset : Vec2{};
}

SiteSettings effectiveSite(const Project &p)
{
    SiteSettings s = p.site;
    if (s.placed)
        return s;
    const Box b = houseBox(p);
    if (!b.valid())
        return s;
    // Big enough for the house, its setbacks and some yard.
    const Vec2 size = b.hi - b.lo;
    s.lotWidth = std::max(s.lotWidth, size.x + 2 * s.sideSetback + units::feet(10));
    s.lotDepth = std::max(s.lotDepth, size.y + s.frontSetback + s.rearSetback + units::feet(20));
    const double left = (s.lotWidth - size.x) / 2;
    const double front = s.frontSetback + units::feet(5);
    s.lotCorner = b.lo - Vec2{left, front};
    return s;
}

SitePlan sitePlan(const Project &p)
{
    if (p.hasDemolition())
        return sitePlan(asBuilt(p));
    SitePlan plan;
    if (p.levels().empty())
        return plan;
    plan.footprint = outsideFace(p, p.levels().front().id);
    if (plan.empty())
        return plan;
    const SiteSettings s = plan.site = effectiveSite(p);
    const Vec2 c = s.lotCorner;
    plan.lot = lotOutline(s, &plan.closureError);

    Box house;
    house.add(plan.footprint);
    for (size_t i = 1; i < p.levels().size(); ++i) {
        Polygon up = outsideFace(p, p.levels()[i].id);
        if (up.size() < 3)
            continue;
        Box ub;
        ub.add(up);
        house.add(up);
        Box fb;
        fb.add(plan.footprint);
        if (ub.lo.x < fb.lo.x - 1 || ub.lo.y < fb.lo.y - 1 || ub.hi.x > fb.hi.x + 1 || ub.hi.y > fb.hi.y + 1)
            plan.upper.push_back(up);
    }
    if (p.roof.enabled || !p.roofPlanes.empty()) {
        const RoofModel roof = buildRoof(p);
        if (roof.valid())
            plan.eaves = roof.eaves;
    }
    for (const Deck &d : p.decks())
        if (d.boundary.size() >= 3) {
            if (d.kind == OutdoorKind::Outbuilding)
                continue;  // counted below
            if (d.flatwork())
                plan.flatwork.push_back({d.boundary, d.name, d.kind == OutdoorKind::PaverPatio});
            else
                plan.decks.push_back(d.boundary);
        }

    // A driveway straight from each garage door that faces the street.
    const bool drawnDriveway = std::any_of(p.decks().begin(), p.decks().end(), [](const Deck &d) { return d.kind == OutdoorKind::Driveway; });
    if (s.driveway && !drawnDriveway) {
        const Id ground = p.levels().front().id;
        for (const Opening &o : p.openings()) {
            if (o.kind != OpeningKind::Door || o.doorStyle != DoorStyle::Garage)
                continue;
            const Wall *w = p.wall(o.wallId);
            if (!w || w->level != ground)
                continue;
            const Vec2 dir = (w->end - w->start).normalized();
            const Vec2 mid = w->start + dir * o.offset;
            Vec2 out = dir.perpendicular();
            if (containsPoint(plan.footprint, mid + out * (w->thickness)))
                out = out * -1.0;
            if (out.y > -0.7)
                continue;  // not facing the street
            const double half = o.width / 2 + units::feet(1);
            const double top = mid.y - w->thickness / 2;
            if (top <= c.y)
                continue;
            plan.driveway = rect({mid.x - half, c.y}, {mid.x + half, top});
            break;
        }
    }

    plan.lotArea = std::abs(area(plan.lot));
    plan.houseArea = area(plan.footprint);
    plan.coveredArea = plan.houseArea + area(plan.driveway);
    for (const SitePlan::Flat &fl : plan.flatwork)
        plan.coveredArea += std::abs(area(fl.outline));
    for (const Polygon &d : plan.decks)
        plan.coveredArea += area(d);
    for (const Deck &d : p.decks())
        if (d.kind == OutdoorKind::Outbuilding && d.boundary.size() >= 3) {
            plan.outbuildings.push_back(d.boundary);
            plan.coveredArea += std::abs(area(d.boundary));
        }

    // Lot lines: which way is in, which is front, side or rear, and how far the house is from each.
    const size_t n = plan.lot.size();
    const Vec2 middle = centroidOf(plan.lot);
    std::vector<Vec2> houseCorners = plan.footprint;
    for (const Polygon &up : plan.upper)
        houseCorners.insert(houseCorners.end(), up.begin(), up.end());
    const double theta = s.northAngle * std::numbers::pi / 180.0;
    for (size_t i = 0; i < n; ++i) {
        SitePlan::Edge e;
        e.a = plan.lot[i];
        e.b = plan.lot[(i + 1) % n];
        e.length = distance(e.a, e.b);
        const Vec2 d = (e.b - e.a).normalized();
        const double planAngle = std::atan2(d.x, d.y);  // clockwise from up the page
        e.bearing = std::fmod((planAngle - theta) * 180.0 / std::numbers::pi + 720.0, 360.0);
        plan.edges.push_back(e);
    }
    auto inward = [&](const SitePlan::Edge &e) {
        Vec2 nrm = (e.b - e.a).normalized().perpendicular();
        if (dot(middle - (e.a + e.b) * 0.5, nrm) < 0)
            nrm = nrm * -1.0;
        return nrm;
    };
    if (n >= 3) {
        // The rear line is the one farthest back from the street.
        const Vec2 frontIn = inward(plan.edges[0]);
        size_t rear = 0;
        double farthest = -1;
        for (size_t i = 1; i < n; ++i) {
            const double depthHere = dot((plan.edges[i].a + plan.edges[i].b) * 0.5 - plan.edges[0].a, frontIn);
            if (depthHere > farthest) {
                farthest = depthHere;
                rear = i;
            }
        }
        plan.edges[0].role = SitePlan::Edge::Front;
        if (rear)
            plan.edges[rear].role = SitePlan::Edge::Rear;
        plan.buildable = plan.lot;
        const Vec2 frontDir = (plan.edges[0].b - plan.edges[0].a).normalized();
        const Vec2 frontMid = (plan.edges[0].a + plan.edges[0].b) * 0.5;
        plan.left = plan.right = 1e18;
        for (size_t i = 0; i < n; ++i) {
            SitePlan::Edge &e = plan.edges[i];
            e.setback = e.role == SitePlan::Edge::Front ? s.frontSetback : e.role == SitePlan::Edge::Rear ? s.rearSetback : s.sideSetback;
            const Vec2 in = inward(e);
            plan.buildable = clipHalfPlane(plan.buildable, e.a + in * e.setback, in);
            e.distance = 1e18;
            for (Vec2 v : houseCorners) {
                const double dist = dot(v - e.a, in);
                if (dist < e.distance) {
                    e.distance = dist;
                    e.housePoint = v;
                    e.linePoint = v - in * dist;
                }
            }
            if (e.role == SitePlan::Edge::Front)
                plan.front = e.distance;
            else if (e.role == SitePlan::Edge::Rear)
                plan.rear = e.distance;
            else if (dot((e.a + e.b) * 0.5 - frontMid, frontDir) < 0)
                plan.left = std::min(plan.left, e.distance);
            else
                plan.right = std::min(plan.right, e.distance);
            if (e.distance < e.setback - 1.0) {
                const QString side = e.role == SitePlan::Edge::Front ? QStringLiteral("front")
                                     : e.role == SitePlan::Edge::Rear ? QStringLiteral("rear")
                                     : n == 4 ? (dot((e.a + e.b) * 0.5 - frontMid, frontDir) < 0 ? QStringLiteral("left") : QStringLiteral("right"))
                                              : QStringLiteral("side (line %1)").arg(i + 1);
                plan.problems << QStringLiteral("The house is %1 from the %2 lot line; the setback is %3.")
                                     .arg(len(p, std::max(0.0, e.distance)), side, len(p, e.setback));
            }
        }
        if (plan.left > 1e17)
            plan.left = 0;
        if (plan.right > 1e17)
            plan.right = 0;
        if (plan.buildable.size() < 3)
            plan.buildable.clear();
        // Easements: strips inside the lot along their lines.
        for (const Easement &es : s.easements)
            if (es.line >= 0 && size_t(es.line) < n && es.width > 0) {
                const SitePlan::Edge &e = plan.edges[size_t(es.line)];
                const Vec2 in = inward(e);
                plan.easements.push_back({{e.a, e.b, e.b + in * es.width, e.a + in * es.width},
                                          es.label.isEmpty() ? QStringLiteral("%1 easement").arg(len(p, es.width)) : es.label});
            }
        // Contours from the survey's ground, or from the corner grades on a fan of triangles from the first corner.
        if (s.surveyPoints.size() >= 3 && s.contourInterval > 0) {
            for (const ContourLine &c : surveyContours(s, s.contourInterval))
                plan.contours.push_back({c.segments, c.elevation, c.major});
        } else if (s.cornerElevations.size() == n && s.contourInterval > 0) {
            const double lo = *std::min_element(s.cornerElevations.begin(), s.cornerElevations.end());
            const double hi = *std::max_element(s.cornerElevations.begin(), s.cornerElevations.end());
            const double step = s.contourInterval;
            if ((hi - lo) / step < 200)
                for (double z = std::ceil(lo / step) * step; z <= hi + 1e-6; z += step) {
                    SitePlan::Contour contour;
                    contour.elevation = z;
                    contour.major = std::lround(z / step) % 5 == 0;
                    for (size_t k = 1; k + 1 < n; ++k) {
                        const Vec2 pts[3] = {plan.lot[0], plan.lot[k], plan.lot[k + 1]};
                        const double h[3] = {s.cornerElevations[0], s.cornerElevations[k], s.cornerElevations[k + 1]};
                        std::vector<Vec2> cut;
                        for (int j = 0; j < 3; ++j) {
                            const int q = (j + 1) % 3;
                            if ((h[j] - z) * (h[q] - z) < 0 || (h[j] == z && h[q] != z))
                                cut.push_back(pts[j] + (pts[q] - pts[j]) * ((z - h[j]) / (h[q] - h[j])));
                        }
                        if (cut.size() >= 2 && distance(cut[0], cut[1]) > 1)
                            contour.segments.push_back({cut[0], cut[1]});
                    }
                    if (!contour.segments.empty())
                        plan.contours.push_back(contour);
                }
        }
        // Service lines straight in from the street to the front of the house.
        const std::pair<bool, const char *> services[] = {
            {s.showWater, "Water"}, {s.showSewer, "Sewer"}, {s.showGas, "Gas"}, {s.showElectric, "Electric"}};
        int count = 0;
        for (const auto &[on, name] : services)
            count += on;
        if (count && !plan.footprint.empty()) {
            const SitePlan::Edge &f = plan.edges[0];
            const Vec2 dir = (f.b - f.a).normalized();
            double t0 = 1e18, t1 = -1e18, reach = 1e18;
            for (Vec2 v : plan.footprint) {
                t0 = std::min(t0, dot(v - f.a, dir));
                t1 = std::max(t1, dot(v - f.a, dir));
                reach = std::min(reach, dot(v - f.a, frontIn));
            }
            int k = 0;
            for (const auto &[on, name] : services) {
                if (!on)
                    continue;
                ++k;
                const Vec2 from = f.a + dir * (t0 + (t1 - t0) * k / (count + 1));
                plan.services.push_back({QString::fromLatin1(name), from, from + frontIn * reach});
            }
        }
    }
    return plan;
}

QStringList siteNotes(const Project &p, const SitePlan &plan)
{
    QStringList notes;
    const SiteSettings &s = plan.site;
    auto sq = [&](double a) { return units::formatArea(a, p.unitSystem); };
    if (s.courses.size() >= 3) {
        notes << QStringLiteral("Lot from the survey: %1 lines, %2 (%3 acres).")
                     .arg(s.courses.size())
                     .arg(sq(plan.lotArea))
                     .arg(plan.lotArea / (43560.0 * 304.8 * 304.8), 0, 'f', 3);
        if (plan.closureError > units::inches(1))
            notes << QStringLiteral("The lot lines miss closing by %1. Check the bearings and distances against the survey.")
                         .arg(len(p, plan.closureError));
    } else {
        notes << QStringLiteral("Lot %1 x %2, %3.").arg(len(p, s.lotWidth), len(p, s.lotDepth), sq(plan.lotArea));
    }
    notes << QStringLiteral("House footprint %1; house, decks, outbuildings and paving cover %2 (%3% of the lot).")
                 .arg(sq(plan.houseArea), sq(plan.coveredArea))
                 .arg(plan.lotArea > 0 ? std::round(plan.coveredArea / plan.lotArea * 1000) / 10 : 0.0);
    notes << QStringLiteral("Setbacks: front %1, sides %2, rear %3.")
                 .arg(len(p, s.frontSetback), len(p, s.sideSetback), len(p, s.rearSetback));
    for (const SitePlan::Strip &e : plan.easements)
        notes << QStringLiteral("%1: keep buildings out of it.").arg(e.label);
    if (s.floorElevation != 0)
        notes << QStringLiteral("Finished floor elevation %1.").arg(units::formatLength(s.floorElevation, p.unitSystem));
    if (plan.problems.isEmpty())
        notes << QStringLiteral("The house sits inside all setbacks.");
    else
        notes << plan.problems;
    if (s.showDrainage || !s.swales.empty()) {
        const GradingPlan g = gradingPlan(p, plan);
        notes << g.notes << g.problems;
    }
    notes << landscapeNotes(p);
    notes << QStringLiteral("Lot lines and setbacks are as entered. Confirm them with a survey and the local zoning code.");
    return notes;
}

void addSiteMaterials(const Project &p, std::vector<MaterialLine> &lines)
{
    const SitePlan plan = sitePlan(p);
    if (plan.empty() || plan.driveway.size() < 3)
        return;
    const double ft = 304.8, sqft = ft * ft;
    const double a = area(plan.driveway) / sqft;
    auto up = [](double x) { return std::ceil(x - 1e-9); };
    const QString cat = QStringLiteral("Site work");
    lines.push_back({cat, QStringLiteral("Ready-mix concrete, 4000 psi"), up(a * (4.0 / 12) / 27 * 1.05 * 2) / 2, QStringLiteral("cu yd"),
                     QStringLiteral("Driveway, %1 sq ft at 4\", plus 5%").arg(std::lround(a))});
    lines.push_back({cat, QStringLiteral("Gravel base, 4\" compacted"), up(a * (4.0 / 12) / 27 * 1.1), QStringLiteral("cu yd"), {}});
    lines.push_back({cat, QStringLiteral("Welded wire mesh, 5' x 10' sheets"), up(a * 1.1 / 50), QStringLiteral("sheets"), {}});
    lines.push_back({cat, QStringLiteral("Expansion joint, 1/2\" x 4\""), up((plan.driveway[1].x - plan.driveway[0].x) / ft * (1 + a / 400)),
                     QStringLiteral("lin ft"), QStringLiteral("At the garage and every 10'")});
}

} // namespace hewn
