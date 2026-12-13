#include "grading.h"

#include "foundation.h"
#include "terrain.h"
#include "roof.h"
#include "survey.h"
#include "units.h"

#include <QObject>
#include <algorithm>
#include <array>
#include <cmath>

namespace hewn {

namespace {

// z = a + b x + c y by least squares.
std::optional<std::array<double, 3>> fitPlane(const std::vector<std::pair<Vec2, double>> &pts)
{
    if (pts.size() < 3)
        return std::nullopt;
    // Centre the points so the sums stay well conditioned.
    Vec2 o;
    for (const auto &[v, z] : pts)
        o = o + v;
    o = o * (1.0 / double(pts.size()));
    double sxx = 0, sxy = 0, syy = 0, sxz = 0, syz = 0, sz = 0;
    for (const auto &[v, z] : pts) {
        const double x = v.x - o.x, y = v.y - o.y;
        sxx += x * x, sxy += x * y, syy += y * y, sxz += x * z, syz += y * z, sz += z;
    }
    const double det = sxx * syy - sxy * sxy;
    const double n = double(pts.size());
    double b = 0, c = 0;
    if (std::abs(det) > 1e-9 * std::max(1.0, sxx * syy)) {
        b = (sxz * syy - syz * sxy) / det;
        c = (syz * sxx - sxz * sxy) / det;
    }
    const double a = sz / n - b * o.x - c * o.y;
    return std::array<double, 3>{a, b, c};
}

std::optional<double> inTriangle(Vec2 p, Vec2 a, Vec2 b, Vec2 c, double za, double zb, double zc)
{
    const double d = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
    if (std::abs(d) < 1e-9)
        return std::nullopt;
    const double l1 = ((b.y - c.y) * (p.x - c.x) + (c.x - b.x) * (p.y - c.y)) / d;
    const double l2 = ((c.y - a.y) * (p.x - c.x) + (a.x - c.x) * (p.y - c.y)) / d;
    const double l3 = 1 - l1 - l2;
    const double eps = -1e-9;
    if (l1 < eps || l2 < eps || l3 < eps)
        return std::nullopt;
    return l1 * za + l2 * zb + l3 * zc;
}

double distanceToPolygon(const Polygon &poly, Vec2 p)
{
    double best = 1e300;
    for (size_t i = 0; i < poly.size(); ++i) {
        const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
        const Vec2 ab = b - a;
        const double l2 = dot(ab, ab);
        const double t = l2 > 0 ? std::clamp(dot(p - a, ab) / l2, 0.0, 1.0) : 0.0;
        best = std::min(best, distance(p, a + ab * t));
    }
    return best;
}

QString sideName(Vec2 out)
{
    if (out.y < -0.7)
        return QObject::tr("front");
    if (out.y > 0.7)
        return QObject::tr("rear");
    return out.x < 0 ? QObject::tr("left") : QObject::tr("right");
}

Vec2 outwardNormal(const Polygon &poly, size_t i)
{
    const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
    Vec2 n = (b - a).normalized().perpendicular();
    const Vec2 m = (a + b) * 0.5;
    if (containsPoint(poly, m + n * 10.0))
        n = n * -1.0;
    return n;
}

QString len(const Project &p, double mm) { return units::formatLength(mm, p.unitSystem); }

// Intersection of the lines p + t d and q + s e; nothing when parallel.
std::optional<Vec2> lineHit(Vec2 p, Vec2 d, Vec2 q, Vec2 e)
{
    const double den = d.x * e.y - d.y * e.x;
    if (std::abs(den) < 1e-9)
        return std::nullopt;
    const double t = ((q.x - p.x) * e.y - (q.y - p.y) * e.x) / den;
    return p + d * t;
}

constexpr double kTen = 3048.0;  // 10'

} // namespace

std::optional<double> siteGround(const SitePlan &plan, Vec2 at)
{
    const SiteSettings &s = plan.site;
    if (s.surveyPoints.size() >= 3) {
        if (const auto z = groundElevation(s, at))
            return z;
        std::vector<std::pair<Vec2, double>> pts;
        for (const SurveyPoint &sp : s.surveyPoints)
            pts.push_back({sp.at, sp.z});
        if (const auto f = fitPlane(pts))
            return (*f)[0] + (*f)[1] * at.x + (*f)[2] * at.y;
        return std::nullopt;
    }
    const size_t n = plan.lot.size();
    if (n < 3 || s.cornerElevations.size() != n)
        return std::nullopt;
    for (size_t k = 1; k + 1 < n; ++k)
        if (const auto z = inTriangle(at, plan.lot[0], plan.lot[k], plan.lot[k + 1], s.cornerElevations[0], s.cornerElevations[k],
                                      s.cornerElevations[k + 1]))
            return z;
    std::vector<std::pair<Vec2, double>> pts;
    for (size_t i = 0; i < n; ++i)
        pts.push_back({plan.lot[i], s.cornerElevations[i]});
    if (const auto f = fitPlane(pts))
        return (*f)[0] + (*f)[1] * at.x + (*f)[2] * at.y;
    return std::nullopt;
}

GradingPlan gradingPlan(const Project &p, const SitePlan &plan)
{
    GradingPlan g;
    if (plan.empty())
        return g;
    const Polygon &fp = plan.footprint;
    g.hasGround = siteGround(plan, centroid(fp)).has_value();
    const double six = units::inches(6);

    // Arrows off the middle of each wall longer than 4'.
    for (size_t i = 0; i < fp.size(); ++i) {
        const Vec2 a = fp[i], b = fp[(i + 1) % fp.size()];
        if (distance(a, b) < units::feet(4))
            continue;
        const Vec2 n = outwardNormal(fp, i), m = (a + b) * 0.5;
        DrainageArrow ar;
        ar.from = m + n * units::feet(2);
        ar.to = m + n * units::feet(9);
        ar.side = sideName(n);
        const auto z0 = siteGround(plan, m + n * units::feet(0.5));
        const auto z1 = siteGround(plan, m + n * (kTen + units::feet(0.5)));
        if (z0 && z1) {
            ar.known = true;
            ar.existingFall = *z0 - *z1;
            ar.ok = ar.existingFall >= six - 1;
        }
        g.arrows.push_back(ar);
    }
    g.notes << QObject::tr("Slope finished grade away from the house at least 6\" in the first 10' (5%), or to swales or drains "
                           "where the lot doesn't allow it (IRC R401.3). Paving at the house falls at least 2%.");
    QStringList toward, flat;
    for (const DrainageArrow &ar : g.arrows) {
        if (!ar.known || ar.ok)
            continue;
        QStringList &list = ar.existingFall < -units::inches(1) ? toward : flat;
        if (!list.contains(ar.side))
            list << ar.side;
    }
    if (!toward.isEmpty())
        g.problems << QObject::tr("The ground runs toward the house on the %1 side. Fill against the walls to fall 6\" in 10', "
                                  "and cut a swale uphill to carry water around.")
                          .arg(toward.join(QObject::tr(" and ")));
    if (!flat.isEmpty())
        g.problems << QObject::tr("The ground falls less than 6\" in 10' on the %1 side. Shape the finished grade to 5%.")
                          .arg(flat.join(QObject::tr(" and ")));
    if (!g.hasGround)
        g.notes << QObject::tr("No grades are given, so the drainage is not checked against the ground. "
                               "Enter lot corner grades or import a survey.");

    // Driveways: the end at the house against the street end.
    std::vector<Polygon> drives;
    if (plan.driveway.size() >= 3)
        drives.push_back(plan.driveway);
    for (const Deck &d : p.decks())
        if (d.kind == OutdoorKind::Driveway && d.boundary.size() >= 3)
            drives.push_back(d.boundary);
    double garageZ = 0;
    bool garageKnown = false;
    if (plan.site.floorElevation != 0) {
        garageZ = plan.site.floorElevation - usualStepDown(p);
        garageKnown = true;
    } else if (const HouseGrades hg = houseGrades(p); hg.valid) {
        garageZ = hg.suggestedGarage;
        garageKnown = true;
    }
    const double maxSlope = plan.site.maxDrivewaySlope > 0 ? plan.site.maxDrivewaySlope : 12.0;
    for (const Polygon &d : drives) {
        DrivewaySlope ds;
        double nearD = 1e300, farD = -1;
        for (size_t i = 0; i < d.size(); ++i) {
            const Vec2 m = (d[i] + d[(i + 1) % d.size()]) * 0.5;
            const double dist = distanceToPolygon(fp, m);
            if (dist < nearD)
                nearD = dist, ds.top = m;
            if (dist > farD)
                farD = dist, ds.bottom = m;
        }
        ds.length = distance(ds.top, ds.bottom);
        if (ds.length < units::feet(4))
            continue;
        const auto zb = siteGround(plan, ds.bottom);
        std::optional<double> zt;
        if (garageKnown && nearD < units::feet(2))
            zt = garageZ;
        else
            zt = siteGround(plan, ds.top);
        if (zt && zb) {
            ds.known = true;
            ds.topZ = *zt;
            ds.bottomZ = *zb;
            ds.percent = (*zt - *zb) / ds.length * 100.0;
            const QString pct = QString::number(std::abs(ds.percent), 'f', 1);
            if (ds.percent > maxSlope)
                ds.problem = QObject::tr("The driveway falls %1% to the street, steeper than %2%. Lower the garage, curve the "
                                         "drive to lengthen it, or check what the town allows.")
                                 .arg(pct)
                                 .arg(maxSlope, 0, 'g', 3);
            else if (ds.percent < -maxSlope)
                ds.problem = QObject::tr("The driveway climbs %1% from the street to the garage, steeper than %2%.")
                                 .arg(pct)
                                 .arg(maxSlope, 0, 'g', 3);
            else if (ds.percent < -0.5)
                ds.problem = QObject::tr("The driveway drains toward the garage (%1%). Add a trench drain at the door, "
                                         "or raise the garage slab.")
                                 .arg(pct);
            else if (std::abs(ds.percent) < 1.0)
                ds.problem = QObject::tr("The driveway is nearly flat (%1%). Give it at least 1% so water runs off.").arg(pct);
            if (!ds.problem.isEmpty())
                g.problems << ds.problem;
            else
                g.notes << QObject::tr("Driveway falls %1% over %2 to the street.").arg(pct, len(p, ds.length));
        }
        g.driveways.push_back(ds);
    }
    // Downspouts: the water should run on away from where it lands.
    QStringList backward;
    for (const DownspoutOutlet &o : downspoutOutlets(p)) {
        DownspoutFlow f;
        f.at = o.at;
        f.out = o.out.length() > 0 ? o.out.normalized() : Vec2{0, -1};
        f.side = sideName(f.out);
        const auto z0 = siteGround(plan, f.at), z1 = siteGround(plan, f.at + f.out * units::feet(5));
        if (z0 && z1) {
            f.known = true;
            f.ok = *z1 < *z0 - units::inches(1);
            if (!f.ok && !backward.contains(f.side))
                backward << f.side;
        }
        g.downspouts.push_back(f);
    }
    if (!g.downspouts.empty())
        g.notes << QObject::tr("Downspouts onto splash blocks or into 4\" drain pipe carried at least 5' from the foundation, to daylight or a swale.");
    if (!backward.isEmpty())
        g.problems << QObject::tr("Downspouts on the %1 side let out where the ground doesn't fall away. Pipe them underground to a swale or to daylight.")
                          .arg(backward.join(QObject::tr(" and ")));
    if (!plan.site.swales.empty())
        g.notes << QObject::tr("Swales: shallow grassed channels about 6\" deep with gentle sides, falling at least 1% "
                               "to daylight or a drain, at least 10' from the walls.");
    // A walkout or split level: spot grades at the house corners, and whether the lot suits it.
    if (const GroundSlope slope = houseGround(p); slope.on) {
        for (Vec2 c : fp) {
            GradeSpot spot;
            spot.at = c;
            spot.z = slope.at(c);
            if (plan.site.floorElevation != 0) {
                spot.elevation = plan.site.floorElevation + spot.z;
                spot.hasElevation = true;
            }
            g.spots.push_back(spot);
        }
        const double fall = slope.z0 - slope.z1;
        if (const WalkoutInfo w = walkoutInfo(p); w.on)
            g.notes << QObject::tr("Walkout to the %1: finished grade falls %2 along the sides of the house to the walkout, "
                                   "then away from it at 5%.")
                           .arg(w.side, len(p, fall));
        else
            g.notes << QObject::tr("Split level: finished grade falls %1 across the house to the lower level.").arg(len(p, fall));
        const LotFall lot = lotFall(p);
        if (lot.known && p.foundation.walkout != Walkout::None) {
            const QString side = walkoutName(p.foundation.walkout).toLower();
            if (lot.low != p.foundation.walkout && lot.fall > units::feet(2))
                g.problems << QObject::tr("The walkout is on the %1, but the lot falls toward the %2. Turn the house or move the walkout.")
                                  .arg(side, walkoutName(lot.low).toLower());
            else if (lot.fall < fall - units::feet(2))
                g.problems << QObject::tr("The lot falls %1 toward the %2, but the walkout needs %3: about %4 of digging out at the walkout, "
                                          "or raise the house.")
                                  .arg(len(p, std::max(0.0, lot.fall)), side, len(p, fall), len(p, fall - std::max(0.0, lot.fall)));
            else if (lot.fall > fall + units::feet(3))
                g.problems << QObject::tr("The lot falls %1 toward the %2, more than the walkout's %3: fill at the walkout or step the yard down "
                                          "with a retaining wall.")
                                  .arg(len(p, lot.fall), side, len(p, fall));
        }
    }
    return g;
}

std::vector<Polygon> suggestSwales(const Project &p, const SitePlan &plan)
{
    (void)p;
    std::vector<Polygon> out;
    if (plan.empty())
        return out;
    const Polygon &fp = plan.footprint;
    const size_t n = fp.size();
    if (!siteGround(plan, centroid(fp)))
        return out;
    // Which walls face uphill: the ground 10' out is higher than at the wall.
    std::vector<char> uphill(n, 0);
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = fp[i], b = fp[(i + 1) % n];
        if (distance(a, b) < units::feet(2))
            continue;
        const Vec2 nn = outwardNormal(fp, i), m = (a + b) * 0.5;
        const auto z0 = siteGround(plan, m + nn * units::feet(0.5));
        const auto z1 = siteGround(plan, m + nn * (kTen + units::feet(0.5)));
        uphill[i] = z0 && z1 && *z1 > *z0 + units::inches(2);
    }
    if (std::none_of(uphill.begin(), uphill.end(), [](char c) { return c; }))
        return out;
    // Runs of uphill walls, going round from a wall that isn't uphill.
    size_t start = 0;
    while (start < n && uphill[start])
        ++start;
    std::vector<std::vector<size_t>> runs;
    if (start == n) {
        // Every wall is uphill (a house in a hollow): one swale round the uphill half isn't defined; skip.
        return out;
    }
    for (size_t k = 1; k <= n; ++k) {
        const size_t i = (start + k) % n;
        if (uphill[i]) {
            if (runs.empty() || runs.back().empty() || (runs.back().back() + 1) % n != i)
                runs.push_back({});
            runs.back().push_back(i);
        }
    }
    const double off = units::feet(10), reach = units::feet(10), tail = units::feet(15);
    // Inside the lot, 2' clear of its lines.
    auto inside = [&](Vec2 v) {
        return plan.lot.size() < 3 || (containsPoint(plan.lot, v) && distanceToPolygon(plan.lot, v) >= units::feet(2));
    };
    // How far out from a wall the swale can go: 10', or less where the lot line is closer (never under 3').
    auto offsetFor = [&](size_t i) {
        const Vec2 a = fp[i], b = fp[(i + 1) % n], nn = outwardNormal(fp, i);
        double o = off;
        while (o > units::feet(3) && !(inside(a + nn * o) && inside(b + nn * o) && inside((a + b) * 0.5 + nn * o)))
            o -= units::inches(6);
        return o;
    };
    for (const auto &run : runs) {
        // The offset lines of each wall in the run, joined where they meet.
        Polygon path;
        for (size_t j = 0; j < run.size(); ++j) {
            const size_t i = run[j];
            const double oi = offsetFor(i);
            const Vec2 a = fp[i], b = fp[(i + 1) % n], d = (b - a).normalized(), nn = outwardNormal(fp, i);
            const Vec2 pa = a + nn * oi;
            if (j == 0)
                path.push_back(pa - d * reach);
            if (j + 1 < run.size()) {
                const size_t i2 = run[j + 1];
                const Vec2 a2 = fp[i2], b2 = fp[(i2 + 1) % n], d2 = (b2 - a2).normalized(), n2 = outwardNormal(fp, i2);
                if (const auto hit = lineHit(pa, d, a2 + n2 * offsetFor(i2), d2); hit && distance(*hit, b) < off * 3)
                    path.push_back(*hit);
                else
                    path.push_back(b + nn * oi);
            } else {
                path.push_back(b + nn * oi + d * reach);
            }
        }
        if (path.size() < 2)
            continue;
        auto pullIn = [&](Vec2 &end, Vec2 toward) {
            if (inside(end) || !inside(toward))
                return;
            double lo = 0, hi = 1;  // fraction of the way back to `toward`
            for (int k = 0; k < 30; ++k) {
                const double mid = (lo + hi) / 2;
                (inside(end + (toward - end) * mid) ? hi : lo) = mid;
            }
            end = end + (toward - end) * hi;
        };
        if (path.size() == 2) {
            const Vec2 mid = (path[0] + path[1]) * 0.5;
            pullIn(path.front(), mid);
            pullIn(path.back(), mid);
        } else {
            pullIn(path.front(), path[1]);
            pullIn(path.back(), path[path.size() - 2]);
        }
        // A tail running on downhill from the low end, away from the house.
        auto addTail = [&](Polygon &sw) {
            const Vec2 last = sw.back(), prev = sw[sw.size() - 2];
            const Vec2 along = (last - prev).normalized();
            // Downhill at the end, from the ground a foot either way.
            Vec2 downhill;
            if (const auto zx0 = siteGround(plan, last - Vec2{304.8, 0}), zx1 = siteGround(plan, last + Vec2{304.8, 0}),
                zy0 = siteGround(plan, last - Vec2{0, 304.8}), zy1 = siteGround(plan, last + Vec2{0, 304.8});
                zx0 && zx1 && zy0 && zy1)
                downhill = Vec2{*zx0 - *zx1, *zy0 - *zy1}.normalized();
            // The lowest of: straight on, halfway to downhill, downhill; never back toward the house.
            Vec2 dir = along;
            double lowest = 1e300;
            for (Vec2 cand : {along, (along + downhill).normalized(), downhill}) {
                if (cand.length() < 0.5)
                    continue;
                const Vec2 e = last + cand * tail;
                if (distanceToPolygon(fp, e) < off * 0.5 || !inside(e))
                    continue;
                if (const auto z = siteGround(plan, e); z && *z < lowest - 1)
                    lowest = *z, dir = cand;
            }
            Vec2 end = last + dir * tail;
            for (double f = 0.9; f > 0.1 && !inside(end); f -= 0.1)  // stop short of the lot line
                end = last + dir * (tail * f);
            if (distance(end, last) > units::feet(2))
                sw.push_back(end);
        };
        const auto zs = siteGround(plan, path.front()), ze = siteGround(plan, path.back());
        if (zs && ze && std::abs(*zs - *ze) < units::inches(3)) {
            // Level along the house: split in the middle and run each half off its own end.
            double total = 0;
            for (size_t k = 0; k + 1 < path.size(); ++k)
                total += distance(path[k], path[k + 1]);
            double walked = 0;
            Polygon first, second;
            bool split = false;
            Vec2 mid;
            first.push_back(path.front());
            for (size_t k = 0; k + 1 < path.size(); ++k) {
                const double l = distance(path[k], path[k + 1]);
                if (!split && walked + l >= total / 2) {
                    mid = path[k] + (path[k + 1] - path[k]) * ((total / 2 - walked) / std::max(l, 1e-9));
                    first.push_back(mid);
                    second.push_back(mid);
                    split = true;
                }
                (split ? second : first).push_back(path[k + 1]);
                walked += l;
            }
            std::reverse(first.begin(), first.end());  // from the middle out
            for (Polygon *half : {&first, &second}) {
                half->erase(std::unique(half->begin(), half->end(), [](Vec2 u, Vec2 v) { return distance(u, v) < 1; }), half->end());
                if (half->size() >= 2) {
                    addTail(*half);
                    out.push_back(*half);
                }
            }
            continue;
        }
        // Round a corner whose bend is higher than both ends: split at the peak and run each way.
        if (path.size() >= 3 && zs && ze) {
            size_t peak = 0;
            double top = -1e300;
            for (size_t k = 1; k + 1 < path.size(); ++k)
                if (const auto z = siteGround(plan, path[k]); z && *z > top)
                    top = *z, peak = k;
            if (peak && top > *zs + units::inches(1) && top > *ze + units::inches(1)) {
                Polygon first(path.begin(), path.begin() + long(peak) + 1), second(path.begin() + long(peak), path.end());
                std::reverse(first.begin(), first.end());
                for (Polygon *half : {&first, &second}) {
                    addTail(*half);
                    out.push_back(*half);
                }
                continue;
            }
        }
        if (zs && ze && *zs < *ze)
            std::reverse(path.begin(), path.end());  // highest end first
        addTail(path);
        out.push_back(path);
    }
    return out;
}

} // namespace hewn
