#include "roof.h"

#include "skeleton.h"
#include "serialization.h"
#include "spans.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <deque>
#include <functional>
#include <map>

#include <algorithm>
#include <tuple>
#include <cmath>
#include <numbers>

namespace hewn {

QString roofStyleName(RoofStyle s)
{
    switch (s) {
    case RoofStyle::Hip: return QStringLiteral("Hip");
    case RoofStyle::Gable: return QStringLiteral("Gable");
    case RoofStyle::Shed: return QStringLiteral("Shed");
    case RoofStyle::Flat: return QStringLiteral("Flat");
    case RoofStyle::Gambrel: return QStringLiteral("Gambrel");
    case RoofStyle::Mansard: return QStringLiteral("Mansard");
    case RoofStyle::DutchHip: return QStringLiteral("Dutch hip");
    }
    return QStringLiteral("Hip");
}

bool roofStyleHasGables(RoofStyle s)
{
    return s == RoofStyle::Gable || s == RoofStyle::Gambrel || s == RoofStyle::DutchHip || s == RoofStyle::Shed;
}

namespace {

constexpr double kMerge = 1.0;   // mm: points closer than this are the same corner
constexpr double kTie = 0.01;    // mm: roof heights closer than this are equal
constexpr double kFascia = 200;  // mm: depth of the fascia board along the eaves
constexpr double kGableBackInset = 12.7;  // mm: inside face of a gable or dormer wall, behind its siding

// a*x + b*y + c >= 0 is inside.
struct HalfPlane {
    double a = 0, b = 0, c = 0;
    double at(Vec2 p) const { return a * p.x + b * p.y + c; }
    HalfPlane flipped() const { return {-a, -b, -c}; }
};

Polygon clip(const Polygon &poly, const HalfPlane &h)
{
    Polygon out;
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec2 p = poly[i], q = poly[(i + 1) % n];
        const double dp = h.at(p), dq = h.at(q);
        if (dp >= 0)
            out.push_back(p);
        if ((dp >= 0) != (dq >= 0)) {
            const double t = dp / (dp - dq);
            out.push_back(p + (q - p) * t);
        }
    }
    return out;
}

// Empty, or a sliver thinner than a millimetre (left over where two roofs tie).
bool tiny(const Polygon &poly)
{
    if (poly.size() < 3)
        return true;
    double perimeter = 0;
    for (size_t i = 0; i < poly.size(); ++i)
        perimeter += distance(poly[i], poly[(i + 1) % poly.size()]);
    const double a = area(poly);
    return a < 1.0 || 2 * a / perimeter < 1.0;
}

// Inward half-planes of a convex counter-clockwise polygon.
std::vector<HalfPlane> edgesOf(const Polygon &poly)
{
    std::vector<HalfPlane> out;
    for (size_t i = 0; i < poly.size(); ++i) {
        const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
        const Vec2 n = (b - a).perpendicular();  // left of a->b
        out.push_back({n.x, n.y, -(n.x * a.x + n.y * a.y)});
    }
    return out;
}

HalfPlane planeAbove(const RoofPlane &upper, const RoofPlane &lower, double bias = 0)
{
    return {upper.a - lower.a, upper.b - lower.b, upper.c - lower.c + bias};
}

bool samePlane(const RoofPlane &p, const RoofPlane &q, Vec2 at)
{
    return std::abs(p.a - q.a) < 1e-6 && std::abs(p.b - q.b) < 1e-6 && std::abs(p.at(at) - q.at(at)) < kTie;
}

// One simple roof: a convex area whose height is the lowest of its planes.
struct Unit {
    Polygon poly;  // convex, counter-clockwise
    std::vector<RoofPlane> planes;
    std::vector<HalfPlane> edges;
    bool extended[2] = {false, false};  // gable ends run on into another roof
    int group = 0;  // units of one group never overlap (the faces of one skeleton): no need to clip them
    bool dormer = false;  // a dormer's roof: its edges are not steps of the house roof
    std::vector<HalfPlane> hides;  // where it hides lower roofs, if not all of `edges` (a dormer: inside its walls)

    bool contains(Vec2 p) const
    {
        for (const HalfPlane &h : edges)
            if (h.at(p) < -1e-6 * std::max(1.0, std::hypot(h.a, h.b)))
                return false;
        return true;
    }
    // Height and which plane gives it.
    std::pair<double, int> height(Vec2 p) const
    {
        int best = 0;
        for (int i = 1; i < int(planes.size()); ++i)
            if (planes[i].at(p) < planes[best].at(p))
                best = i;
        return {planes[best].at(p), best};
    }
};

RoofPlane slopeFrom(Vec2 a, Vec2 inward, double z0, double s)
{
    // Height rises by s per mm moving inward from the line through a.
    return {s * inward.x, s * inward.y, z0 - s * (inward.x * a.x + inward.y * a.y)};
}

Unit rectUnit(double x0, double y0, double x1, double y1, double z0, double s, bool ridgeAlongX, bool ridgeAlongY)
{
    Unit u;
    u.poly = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    u.edges = edgesOf(u.poly);
    if (!ridgeAlongY) {  // slopes on the long sides of a ridge along x
        u.planes.push_back(slopeFrom({x0, y0}, {0, 1}, z0, s));
        u.planes.push_back(slopeFrom({x0, y1}, {0, -1}, z0, s));
    }
    if (!ridgeAlongX) {
        u.planes.push_back(slopeFrom({x0, y0}, {1, 0}, z0, s));
        u.planes.push_back(slopeFrom({x1, y0}, {-1, 0}, z0, s));
    }
    return u;
}

Vec2 rotate(Vec2 p, double c, double s) { return {p.x * c - p.y * s, p.x * s + p.y * c}; }

// Removes repeated points, spikes (a -> b -> a) and straight-through corners.
Polygon simplify(Polygon poly)
{
    bool changed = true;
    while (changed && poly.size() >= 3) {
        changed = false;
        for (size_t i = 0; i < poly.size() && poly.size() >= 3; ++i) {
            const size_t n = poly.size();
            const Vec2 a = poly[(i + n - 1) % n], b = poly[i], c = poly[(i + 1) % n];
            const double cr = (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
            const double len = std::max(1.0, distance(a, b) * distance(b, c));
            if (distance(a, b) < kMerge || std::abs(cr) / len < 1e-4) {
                poly.erase(poly.begin() + long(i));
                changed = true;
                break;
            }
        }
    }
    return poly.size() >= 3 ? poly : Polygon{};
}

Polygon offsetOutward(const Polygon &ccw, double d)
{
    const size_t n = ccw.size();
    Polygon out;
    for (size_t i = 0; i < n; ++i) {
        const Vec2 p0 = ccw[(i + n - 1) % n], p1 = ccw[i], p2 = ccw[(i + 1) % n];
        const Vec2 d0 = (p1 - p0).normalized(), d1 = (p2 - p1).normalized();
        const Vec2 n0{d0.y, -d0.x}, n1{d1.y, -d1.x};  // right of travel = outside
        // Intersect the two offset lines.
        const Vec2 a = p1 + n0 * d, b = p1 + n1 * d;
        const double den = d0.x * d1.y - d0.y * d1.x;
        if (std::abs(den) < 1e-9) {
            out.push_back(a);
            continue;
        }
        const Vec2 ab = b - a;
        const double t = (ab.x * d1.y - ab.y * d1.x) / den;
        out.push_back(a + d0 * t);
    }
    return out;
}

Polygon convexHull(Polygon pts)
{
    std::sort(pts.begin(), pts.end(), [](Vec2 a, Vec2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    if (pts.size() < 3)
        return pts;
    auto cr = [](Vec2 o, Vec2 a, Vec2 b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
    Polygon h(2 * pts.size());
    size_t k = 0;
    for (size_t i = 0; i < pts.size(); ++i) {
        while (k >= 2 && cr(h[k - 2], h[k - 1], pts[i]) <= 0)
            --k;
        h[k++] = pts[i];
    }
    for (size_t i = pts.size() - 1, t = k + 1; i > 0; --i) {
        while (k >= t && cr(h[k - 2], h[k - 1], pts[i - 1]) <= 0)
            --k;
        h[k++] = pts[i - 1];
    }
    h.resize(k - 1);
    return h;
}

std::vector<double> cluster(std::vector<double> v)
{
    std::sort(v.begin(), v.end());
    std::vector<double> out;
    for (double x : v)
        if (out.empty() || x - out.back() > 2.0)
            out.push_back(x);
    return out;
}

double snapTo(const std::vector<double> &grid, double x)
{
    return *std::min_element(grid.begin(), grid.end(),
                             [x](double a, double b) { return std::abs(a - x) < std::abs(b - x); });
}

// Splits a right-angled outline into roof units. Coordinates are in a frame
// where every edge is along x or y.
// `gables`: points on the eave line (local frame) of walls marked as gable ends.
std::vector<Unit> rectUnits(const Polygon &eaves, RoofStyle style, double z0, double s, const std::vector<Vec2> &gables,
                            bool turnRidge, const std::vector<Vec2> &hips = {})
{
    // Which sides of a rectangle have a marked wall: west, east, south, north.
    auto sidesOf = [&](const std::vector<Vec2> &marks, double x0, double y0, double x1, double y1) {
        constexpr double tol = 300.0;
        std::array<bool, 4> g{false, false, false, false};
        for (Vec2 p : marks) {
            const bool alongY = p.y > y0 - tol && p.y < y1 + tol, alongX = p.x > x0 - tol && p.x < x1 + tol;
            g[0] = g[0] || (alongY && std::abs(p.x - x0) < tol);
            g[1] = g[1] || (alongY && std::abs(p.x - x1) < tol);
            g[2] = g[2] || (alongX && std::abs(p.y - y0) < tol);
            g[3] = g[3] || (alongX && std::abs(p.y - y1) < tol);
        }
        return g;
    };
    auto gableSides = [&](double x0, double y0, double x1, double y1) { return sidesOf(gables, x0, y0, x1, y1); };
    std::vector<double> xs, ys;
    for (Vec2 p : eaves) {
        xs.push_back(p.x);
        ys.push_back(p.y);
    }
    xs = cluster(xs);
    ys = cluster(ys);
    const int nx = int(xs.size()) - 1, ny = int(ys.size()) - 1;
    std::vector<std::vector<char>> inside(nx, std::vector<char>(ny, 0));
    for (int i = 0; i < nx; ++i)
        for (int j = 0; j < ny; ++j)
            inside[i][j] = containsPoint(eaves, {(xs[i] + xs[i + 1]) / 2, (ys[j] + ys[j + 1]) / 2});

    // Counts of usable cells in [0,i) x [0,j), for O(1) rectangle checks.
    auto prefixOf = [&](const std::vector<std::vector<char>> &ok) {
        std::vector<std::vector<int>> pre(nx + 1, std::vector<int>(ny + 1, 0));
        for (int i = 0; i < nx; ++i)
            for (int j = 0; j < ny; ++j)
                pre[i + 1][j + 1] = pre[i][j + 1] + pre[i + 1][j] - pre[i][j] + (ok[i][j] ? 1 : 0);
        return pre;
    };
    auto full = [](const std::vector<std::vector<int>> &pre, int i0, int j0, int i1, int j1) {
        if (i0 < 0 || j0 < 0 || i1 > int(pre.size()) - 1 || j1 > int(pre[0].size()) - 1 || i0 >= i1 || j0 >= j1)
            return false;
        return pre[i1][j1] - pre[i0][j1] - pre[i1][j0] + pre[i0][j0] == (i1 - i0) * (j1 - j0);
    };
    const auto insidePre = prefixOf(inside);

    std::vector<Unit> units;
    if (style == RoofStyle::Hip || style == RoofStyle::Mansard || style == RoofStyle::DutchHip) {
        // Every rectangle that cannot grow in any direction.
        for (int i0 = 0; i0 < nx; ++i0)
            for (int i1 = i0 + 1; i1 <= nx; ++i1)
                for (int j0 = 0; j0 < ny; ++j0)
                    for (int j1 = j0 + 1; j1 <= ny; ++j1) {
                        if (!full(insidePre, i0, j0, i1, j1))
                            continue;
                        if (full(insidePre, i0 - 1, j0, i1, j1) || full(insidePre, i0, j0, i1 + 1, j1) ||
                            full(insidePre, i0, j0 - 1, i1, j1) || full(insidePre, i0, j0, i1, j1 + 1))
                            continue;
                        units.push_back(rectUnit(xs[i0], ys[j0], xs[i1], ys[j1], z0, s, false, false));
                        // Gable-end walls: drop the hip that would slope up from them.
                        const auto g = gableSides(xs[i0], ys[j0], xs[i1], ys[j1]);
                        auto &pl = units.back().planes;  // south, north, west, east
                        for (int k = 3; k >= 0; --k) {
                            const int side = k == 0 ? 2 : k == 1 ? 3 : k == 2 ? 0 : 1;  // plane k rises from side
                            if (g[size_t(side)] && pl.size() > 2)
                                pl.erase(pl.begin() + k);
                        }
                    }
        return units;
    }

    // Gable: take the widest-spanning free rectangle each time (then the biggest),
    // so the main body comes first and every wing is narrower, with a lower
    // ridge that runs into the main roof instead of poking above it.
    std::vector<std::vector<int>> owner(nx, std::vector<int>(ny, -1));
    for (int piece = 0; piece < 64; ++piece) {
        std::vector<std::vector<char>> freeCells(nx, std::vector<char>(ny, 0));
        for (int i = 0; i < nx; ++i)
            for (int j = 0; j < ny; ++j)
                freeCells[i][j] = inside[i][j] && owner[i][j] < 0;
        const auto pre = prefixOf(freeCells);
        double bestArea = 0, bestSpan = 0;
        int b0 = 0, b1 = 0, c0 = 0, c1 = 0;
        for (int i0 = 0; i0 < nx; ++i0)
            for (int i1 = i0 + 1; i1 <= nx; ++i1)
                for (int j0 = 0; j0 < ny; ++j0)
                    for (int j1 = j0 + 1; j1 <= ny; ++j1) {
                        const double a = (xs[i1] - xs[i0]) * (ys[j1] - ys[j0]);
                        const double span = std::min(xs[i1] - xs[i0], ys[j1] - ys[j0]);
                        const bool better = span > bestSpan + 1 || (std::abs(span - bestSpan) <= 1 && a > bestArea + 1);
                        if (better && full(pre, i0, j0, i1, j1)) {
                            bestArea = a;
                            bestSpan = span;
                            b0 = i0, b1 = i1, c0 = j0, c1 = j1;
                        }
                    }
        if (bestArea <= 0)
            break;
        for (int i = b0; i < b1; ++i)
            for (int j = c0; j < c1; ++j)
                owner[i][j] = piece;

        // Which sides touch earlier pieces, by length.
        auto touch = [&](bool alongX, int fixed, int from, int to) {
            double len = 0;
            for (int k = from; k < to; ++k) {
                const int i = alongX ? fixed : k, j = alongX ? k : fixed;
                if (i >= 0 && i < nx && j >= 0 && j < ny && owner[i][j] >= 0 && owner[i][j] < piece)
                    len += alongX ? ys[k + 1] - ys[k] : xs[k + 1] - xs[k];
            }
            return len;
        };
        const double west = touch(true, b0 - 1, c0, c1), east = touch(true, b1, c0, c1);
        const double south = touch(false, c0 - 1, b0, b1), north = touch(false, c1, b0, b1);
        const double w = xs[b1] - xs[b0], h = ys[c1] - ys[c0];
        bool ridgeX;
        if (std::max({west, east, south, north}) > 0)
            ridgeX = std::max(west, east) >= std::max(south, north);  // ridge runs into what it joins
        else
            ridgeX = (w >= h) != turnRidge;
        // Walls marked as gable or hip ends decide it: the ridge runs toward them.
        const auto hipEnds = sidesOf(hips, xs[b0], ys[c0], xs[b1], ys[c1]);
        {
            const auto g = gableSides(xs[b0], ys[c0], xs[b1], ys[c1]);
            const bool gx = g[0] || g[1] || hipEnds[0] || hipEnds[1], gy = g[2] || g[3] || hipEnds[2] || hipEnds[3];
            if (gx != gy)
                ridgeX = gx;
        }

        // Ends that are not on the eave line run on into the roof they join,
        // half their width, so their ridge meets its slope.
        double x0 = xs[b0], x1 = xs[b1], y0 = ys[c0], y1 = ys[c1];
        auto openBeyond = [&](bool alongX, int fixed, int from, int to) {
            for (int k = from; k < to; ++k) {
                const int i = alongX ? fixed : k, j = alongX ? k : fixed;
                if (i >= 0 && i < nx && j >= 0 && j < ny && inside[i][j])
                    return false;
            }
            return true;
        };
        // How far the strip beyond an end stays inside the outline, up to `want`.
        auto reach = [&](bool alongX, bool forward, double want) {
            double got = 0;
            if (alongX) {
                for (int i = forward ? b1 : b0 - 1; i >= 0 && i < nx && got < want; i += forward ? 1 : -1) {
                    bool ok = true;
                    for (int j = c0; j < c1; ++j)
                        ok = ok && inside[i][j];
                    if (!ok)
                        break;
                    got += xs[i + 1] - xs[i];
                }
            } else {
                for (int j = forward ? c1 : c0 - 1; j >= 0 && j < ny && got < want; j += forward ? 1 : -1) {
                    bool ok = true;
                    for (int i = b0; i < b1; ++i)
                        ok = ok && inside[i][j];
                    if (!ok)
                        break;
                    got += ys[j + 1] - ys[j];
                }
            }
            return std::min(got, want);
        };
        // An end that cannot run on (the roof beyond is narrower) keeps a gable
        // wall; the part of it under the other roof is hidden.
        double ext[2] = {0, 0};
        if (ridgeX) {
            if (!openBeyond(true, b0 - 1, c0, c1))
                x0 -= ext[0] = reach(true, false, h / 2);
            if (!openBeyond(true, b1, c0, c1))
                x1 += ext[1] = reach(true, true, h / 2);
        } else {
            if (!openBeyond(false, c0 - 1, b0, b1))
                y0 -= ext[0] = reach(false, false, w / 2);
            if (!openBeyond(false, c1, b0, b1))
                y1 += ext[1] = reach(false, true, w / 2);
        }
        units.push_back(rectUnit(x0, y0, x1, y1, z0, s, ridgeX, !ridgeX));
        units.back().extended[0] = ext[0] > 0;
        units.back().extended[1] = ext[1] > 0;
        // Ends on walls marked as hips slope up from the wall instead of a gable.
        if (ridgeX) {
            if (hipEnds[0] && ext[0] <= 0)
                units.back().planes.push_back(slopeFrom({x0, y0}, {1, 0}, z0, s));
            if (hipEnds[1] && ext[1] <= 0)
                units.back().planes.push_back(slopeFrom({x1, y0}, {-1, 0}, z0, s));
        } else {
            if (hipEnds[2] && ext[0] <= 0)
                units.back().planes.push_back(slopeFrom({x0, y0}, {0, 1}, z0, s));
            if (hipEnds[3] && ext[1] <= 0)
                units.back().planes.push_back(slopeFrom({x0, y1}, {0, -1}, z0, s));
        }
    }
    return units;
}

} // namespace

Id roofLevel(const Project &p)
{
    Id best = 0;
    double top = -1e18;
    for (const Wall &w : p.walls()) {
        if (w.kind != WallKind::Exterior)
            continue;
        const Level *l = p.level(w.level);
        const double e = l ? l->elevation : 0.0;
        if (e > top) {
            top = e;
            best = w.level;
        }
    }
    return best;
}

Polygon exteriorOutline(const Project &p, Id level)
{
    // Corners, merged when they nearly touch.
    std::vector<Vec2> pts;
    auto index = [&](Vec2 v) {
        for (size_t i = 0; i < pts.size(); ++i)
            if (distance(pts[i], v) < kMerge)
                return int(i);
        pts.push_back(v);
        return int(pts.size()) - 1;
    };
    std::vector<std::pair<int, int>> segs;
    for (const Wall &w : p.walls())
        if (w.level == level && w.kind == WallKind::Exterior && w.length() > kMerge)
            segs.push_back({index(w.start), index(w.end)});
    if (segs.size() < 3)
        return {};

    // Split walls where another wall's end meets them part way (a T).
    std::vector<std::vector<int>> adj(pts.size());
    for (auto [a, b] : segs) {
        std::vector<std::pair<double, int>> along{{0.0, a}, {1.0, b}};
        const Vec2 pa = pts[a], pb = pts[b];
        const double len2 = dot(pb - pa, pb - pa);
        for (int k = 0; k < int(pts.size()); ++k) {
            if (k == a || k == b)
                continue;
            const double t = dot(pts[k] - pa, pb - pa) / len2;
            if (t > 0 && t < 1 && distance(closestPointOnSegment(pts[k], pa, pb), pts[k]) < kMerge)
                along.push_back({t, k});
        }
        std::sort(along.begin(), along.end());
        for (size_t i = 0; i + 1 < along.size(); ++i) {
            const int u = along[i].second, v = along[i + 1].second;
            if (std::find(adj[u].begin(), adj[u].end(), v) == adj[u].end()) {
                adj[u].push_back(v);
                adj[v].push_back(u);
            }
        }
    }

    // Walk the outer edge counter-clockwise from the lowest, leftmost corner,
    // always taking the sharpest right turn.
    int start = 0;
    for (int i = 1; i < int(pts.size()); ++i)
        if (pts[i].y < pts[start].y - 1e-9 || (std::abs(pts[i].y - pts[start].y) < 1e-9 && pts[i].x < pts[start].x))
            start = i;
    if (adj[start].empty())
        return {};
    Polygon loop;
    int prev = -1, cur = start;
    Vec2 back{-1, 0};
    int firstNext = -1;
    for (int step = 0; step < 4 * int(pts.size()) + 8; ++step) {
        const double base = std::atan2(back.y, back.x);
        int next = -1;
        double bestTurn = 1e9;
        for (int v : adj[cur]) {
            const Vec2 d = pts[v] - pts[cur];
            double turn = std::atan2(d.y, d.x) - base;
            while (turn <= 1e-9)
                turn += 2 * std::numbers::pi;
            if (v == prev && adj[cur].size() > 1)
                turn = 4 * std::numbers::pi;  // only go back at a dead end
            if (turn < bestTurn) {
                bestTurn = turn;
                next = v;
            }
        }
        if (next < 0)
            return {};
        if (cur == start && firstNext < 0)
            firstNext = next;
        else if (cur == start && next == firstNext)
            break;
        loop.push_back(pts[cur]);
        back = pts[cur] - pts[next];
        prev = cur;
        cur = next;
    }
    loop = simplify(loop);
    if (loop.size() < 3 || signedArea(loop) <= 0)
        return {};
    return loop;
}

namespace {

// Two-slope profiles (gambrel, mansard): each plane becomes a steep one from its
// eave and a shallow one above the break, `brk` in from the eave.
void addBreaks(Unit &u, double z0, double steep, double shallow, double brk)
{
    std::vector<RoofPlane> out;
    for (const RoofPlane &pl : u.planes) {
        const double g = std::hypot(pl.a, pl.b);
        if (g < 1e-9) {
            out.push_back(pl);
            continue;
        }
        const Vec2 in{pl.a / g, pl.b / g};
        const double k = (pl.c - z0) / g;  // distance from the eave = in.p + k
        out.push_back({steep * in.x, steep * in.y, z0 + steep * k});
        out.push_back({shallow * in.x, shallow * in.y, z0 + steep * brk + shallow * (k - brk)});
    }
    u.planes = std::move(out);
}

// Splits a simple polygon into triangles (ear clipping), counter-clockwise.
std::vector<Polygon> earClip(Polygon poly)
{
    std::vector<Polygon> out;
    if (signedArea(poly) < 0)
        std::reverse(poly.begin(), poly.end());
    auto cross = [](Vec2 o, Vec2 a, Vec2 b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
    int guard = 0;
    while (poly.size() > 3 && guard++ < 10000) {
        const size_t n = poly.size();
        bool cut = false;
        for (size_t i = 0; i < n; ++i) {
            const Vec2 a = poly[(i + n - 1) % n], b = poly[i], c = poly[(i + 1) % n];
            if (cross(a, b, c) <= 1e-6)
                continue;
            bool empty = true;
            for (size_t j = 0; j < n && empty; ++j) {
                const Vec2 q = poly[j];
                if (j == i || j == (i + 1) % n || j == (i + n - 1) % n)
                    continue;
                empty = !(cross(a, b, q) > 0 && cross(b, c, q) > 0 && cross(c, a, q) > 0);
            }
            if (!empty)
                continue;
            out.push_back({a, b, c});
            poly.erase(poly.begin() + long(i));
            cut = true;
            break;
        }
        if (!cut)
            break;
    }
    if (poly.size() == 3 && std::abs(signedArea(poly)) > 1.0)
        out.push_back(poly);
    return out;
}

// A simple polygon in convex pieces: triangles merged back together
// wherever the union stays convex (Hertel-Mehlhorn).
std::vector<Polygon> convexPieces(Polygon poly)
{
    poly = simplify(poly);
    if (poly.size() < 3)
        return {};
    if (signedArea(poly) < 0)
        std::reverse(poly.begin(), poly.end());
    auto convex = [](const Polygon &q) {
        for (size_t i = 0; i < q.size(); ++i) {
            const Vec2 a = q[(i + q.size() - 1) % q.size()], b = q[i], c = q[(i + 1) % q.size()];
            if ((b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x) < -1e-6 * std::max(1.0, distance(a, b) * distance(b, c)))
                return false;
        }
        return true;
    };
    if (convex(poly))
        return {poly};
    std::vector<Polygon> parts = earClip(poly);
    bool merged = true;
    while (merged) {
        merged = false;
        for (size_t i = 0; i < parts.size() && !merged; ++i)
            for (size_t j = i + 1; j < parts.size() && !merged; ++j) {
                const Polygon &A = parts[i], &B = parts[j];
                // A shared edge: A has a -> b where B has b -> a.
                for (size_t ia = 0; ia < A.size() && !merged; ++ia) {
                    const Vec2 a = A[ia], b = A[(ia + 1) % A.size()];
                    for (size_t ib = 0; ib < B.size() && !merged; ++ib) {
                        if (distance(B[ib], b) > 1e-6 || distance(B[(ib + 1) % B.size()], a) > 1e-6)
                            continue;
                        Polygon u;
                        for (size_t k = 0; k < A.size(); ++k)
                            u.push_back(A[(ia + 1 + k) % A.size()]);  // b ... a
                        for (size_t k = 2; k < B.size(); ++k)
                            u.push_back(B[(ib + k) % B.size()]);      // after a, round B back to b
                        u = simplify(u);
                        if (u.size() >= 3 && convex(u)) {
                            parts[i] = u;
                            parts.erase(parts.begin() + long(j));
                            merged = true;
                        }
                    }
                }
            }
    }
    return parts;
}

// What the roof does at each edge of the eave line (`local`, counter-clockwise):
// how fast that edge moves in as the roof rises, from its wall's role and pitch.
struct EdgeRoof {
    RoofRole role = RoofRole::Auto;
    double pitch = 0;  // rise per 12; 0: the roof's
};

// The roof over any outline as a weighted straight skeleton (see skeleton.h),
// in convex single-plane units. Gable edges stand up vertically; with
// `autoGables` the ends of each wing (edges whose hip would be a triangle up to
// a ridge) become gables too.
struct SkeletonRoof {
    std::vector<Unit> units;
    std::vector<std::vector<Vec3>> gables;  // vertical faces not at the eave line (Dutch hips), local frame
    std::vector<char> gableEdge;            // per edge: stands up vertically
    bool ok = false;
};

SkeletonRoof skeletonRoof(const Polygon &local, const std::vector<EdgeRoof> &roles, RoofStyle style, double z0, double s,
                          bool turnRidge)
{
    SkeletonRoof out;
    const size_t n = local.size();
    auto slopeOf = [&](size_t i) { return roles[i].pitch > 0 ? std::clamp(roles[i].pitch, 0.5, 24.0) / 12.0 : s; };
    std::vector<SkeletonEdge> edges(n);
    std::vector<char> gable(n, 0);
    for (size_t i = 0; i < n; ++i) {
        gable[i] = roles[i].role == RoofRole::Gable;
        edges[i].speed = gable[i] ? 0.0 : 1.0 / slopeOf(i);
    }
    auto convexCorner = [&](size_t i) {
        const Vec2 a = local[(i + n - 1) % n], b = local[i], c = local[(i + 1) % n];
        return (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x) > 0;
    };
    const bool gableStyle = style == RoofStyle::Gable || style == RoofStyle::Gambrel;
    // A first pass as hips finds the wing ends, and how wide the roof is.
    const Skeleton first = straightSkeleton(local, edges, z0);
    if (gableStyle || style == RoofStyle::DutchHip) {
        // Ends: a triangle whose top is the end of a ridge (a level arc).
        std::vector<std::pair<double, size_t>> ends;
        for (const SkeletonFace &f : first.faces) {
            const size_t e = size_t(f.edge);
            if (f.loop.size() != 3 || gable[e] || roles[e].role != RoofRole::Auto || !convexCorner(e) || !convexCorner((e + 1) % n))
                continue;
            const Vec3 apex = f.loop[2];
            bool ridge = false;
            for (const SkeletonArc &a : first.arcs) {
                const bool at = (std::abs(a.a.x - apex.x) + std::abs(a.a.y - apex.y) < 2.0) ||
                                (std::abs(a.b.x - apex.x) + std::abs(a.b.y - apex.y) < 2.0);
                ridge = ridge || (at && std::abs(a.a.z - a.b.z) < 1.0 && std::hypot(a.a.x - a.b.x, a.a.y - a.b.y) > 10.0);
            }
            if (ridge)
                ends.push_back({-(apex.z - z0), e});  // tallest first
        }
        std::sort(ends.begin(), ends.end());
        std::vector<char> pick(n, 0);
        for (auto [h, e] : ends)
            if (!gable[(e + n - 1) % n] && !gable[(e + 1) % n] && !pick[(e + n - 1) % n] && !pick[(e + 1) % n])
                pick[e] = 1;
        // A plain box: the two short ends, or the long sides with the ridge turned.
        if (n == 4 && gableStyle) {
            const bool anyMarked = std::any_of(roles.begin(), roles.end(), [](const EdgeRoof &r) { return r.role != RoofRole::Auto; });
            if (!anyMarked) {
                const bool firstShort = distance(local[0], local[1]) <= distance(local[1], local[2]);
                const size_t a = (firstShort != turnRidge) ? 0 : 1;
                std::fill(pick.begin(), pick.end(), 0);
                pick[a] = pick[a + 2] = 1;
            }
        }
        for (size_t e = 0; e < n; ++e) {
            if (!pick[e])
                continue;
            if (gableStyle) {
                gable[e] = 1;
                edges[e].speed = 0;
            } else {
                // Dutch hip: the hip end stops a quarter of its width up and stands as a small gable.
                const double d = distance(local[e], local[(e + 1) % n]) / 4;
                edges[e].breakZ = z0 + slopeOf(e) * d;
                edges[e].speed2 = 0;
            }
        }
    }
    // Two-slope profiles: steep from the eave, shallow above a break a quarter of the way in.
    const double halfWidth = std::max(1.0, (first.topZ - z0) / std::max(s, 1e-6));  // plan distance to the top
    if (style == RoofStyle::Gambrel || style == RoofStyle::Mansard) {
        const double steep = style == RoofStyle::Gambrel ? std::clamp(2.2 * s, 1.0, 2.0) : std::clamp(3.0 * s, 1.5, 3.0);
        const double shallow = style == RoofStyle::Gambrel ? s : std::max(s * 0.35, 1.0 / 12.0);
        const double brk = halfWidth / 2;
        for (size_t i = 0; i < n; ++i)
            if (!gable[i]) {
                edges[i].speed = 1.0 / steep;
                edges[i].breakZ = z0 + steep * brk;
                edges[i].speed2 = 1.0 / shallow;
            }
    }
    const Skeleton sk = straightSkeleton(local, edges, z0);
    out.ok = sk.ok;
    out.gableEdge = gable;
    for (const SkeletonFace &f : sk.faces) {
        const size_t e = size_t(f.edge);
        const SkeletonEdge &k = edges[e];
        const Vec2 a = local[e], b = local[(e + 1) % n];
        const Vec2 in = (b - a).normalized().perpendicular();
        Polygon plan;
        for (const Vec3 &v : f.loop)
            plan.push_back({v.x, v.y});
        // The two slopes of the face, split where the edge changes speed.
        struct Part {
            Polygon poly;
            RoofPlane plane;
        };
        std::vector<Part> parts;
        const bool hasBreak = std::isfinite(k.breakZ) && k.breakZ < sk.topZ - 1e-6;
        const double dBreak = hasBreak ? k.speed * (k.breakZ - z0) : 0;
        const HalfPlane below{-in.x, -in.y, dot(in, a) + dBreak};  // distance in <= dBreak
        if (k.speed > 0) {
            const RoofPlane pl = slopeFrom(a, in, z0, 1.0 / k.speed);
            parts.push_back({hasBreak ? clip(plan, below) : plan, pl});
        }
        if (hasBreak) {
            if (k.speed2 > 0) {
                const RoofPlane pl = slopeFrom(a + in * dBreak, in, k.breakZ, 1.0 / k.speed2);
                parts.push_back({clip(plan, below.flipped()), pl});
            } else {
                // Vertical above the break: a gable standing on the hip end.
                std::vector<Vec3> g;
                for (const Vec3 &v : f.loop)
                    if (v.z >= k.breakZ - 1.0)
                        g.push_back(v);
                if (g.size() >= 3)
                    out.gables.push_back(g);
            }
        }
        for (const Part &pt : parts)
            for (const Polygon &piece : convexPieces(pt.poly)) {
                if (tiny(piece))
                    continue;
                Unit u;
                u.poly = piece;
                u.edges = edgesOf(u.poly);
                u.planes = {pt.plane};
                u.group = 1;
                out.units.push_back(u);
            }
    }
    return out;
}

} // namespace

namespace {

// A flat wall face given as a convex outline in (along, z) on the line
// origin + dir * along, with an optional rectangular hole, as triangles
// facing `out`.
void wallFace(std::vector<std::array<Vec3, 3>> &tris, Vec2 origin, Vec2 dir, Vec2 out, const Polygon &shape,
              const double *hole /* a0, a1, z0, z1 */)
{
    std::vector<Polygon> parts{shape};
    if (hole) {
        // Left of the hole, right of it, and the columns below and above.
        parts = {clip(shape, {-1, 0, hole[0]}), clip(shape, {1, 0, -hole[1]}),
                 clip(clip(clip(shape, {1, 0, -hole[0]}), {-1, 0, hole[1]}), {0, -1, hole[2]}),
                 clip(clip(clip(shape, {1, 0, -hole[0]}), {-1, 0, hole[1]}), {0, 1, -hole[3]})};
    }
    auto at = [&](Vec2 q) {
        const Vec2 v = origin + dir * q.x;
        return Vec3{v.x, v.y, q.y};
    };
    for (const Polygon &part : parts) {
        if (tiny(part))
            continue;
        for (size_t i = 1; i + 1 < part.size(); ++i) {
            std::array<Vec3, 3> t{at(part[0]), at(part[i]), at(part[i + 1])};
            const Vec3 n = cross(t[1] - t[0], t[2] - t[0]);
            if (n.x * out.x + n.y * out.y < 0)
                std::swap(t[1], t[2]);
            tris.push_back(t);
        }
    }
}

// The front and cheek walls of a dormer, and its window.
void buildDormerWalls(RoofModel::DormerModel &d)
{
    const double half = d.width / 2, top = d.zPlate + d.heel;
    const bool shed = d.kind == DormerKind::Shed;
    // Front: from the main roof up to its roof, a gable over the plate on a gable dormer.
    Polygon front{{-half, d.zBase}, {half, d.zBase}, {half, top}};
    if (d.kind == DormerKind::Gable)
        front.push_back({0, top + d.slope * half});
    front.push_back({-half, top});
    if (signedArea(front) < 0)
        std::reverse(front.begin(), front.end());
    const double hw = d.windowWidth / 2;
    const double hole[4] = {-hw, hw, d.sill, d.head};
    wallFace(d.walls, d.front, d.across, d.up * -1.0, front, d.window ? hole : nullptr);
    // Cheeks: triangles from the front back to where the plate meets the main roof.
    for (double side : {-1.0, 1.0}) {
        const Vec2 o = d.front + d.across * (side * half);
        const double rise = shed ? d.slope : 0.0;
        Polygon cheek{{0, d.zBase}, {d.cheek, d.zBase + d.mainSlope * d.cheek}, {0, top}};
        if (rise > 0)
            cheek[1].y = top + rise * d.cheek;
        if (signedArea(cheek) < 0)
            std::reverse(cheek.begin(), cheek.end());
        wallFace(d.walls, o, d.up, d.across * side, cheek, nullptr);
    }
    if (!d.window)
        return;
    // Glass set in a little, and trim round it standing out a little.
    auto P = [&](double s, double t, double z) {
        const Vec2 v = d.front + d.across * s + d.up * t;
        return Vec3{v.x, v.y, z};
    };
    const Vec3 outN{-d.up.x, -d.up.y, 0};
    auto quad = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 e, Surface s, Vec3 n) {
        d.parts.push_back({{a, b, c}, n, s});
        d.parts.push_back({{a, c, e}, n, s});
    };
    const double in = 40;
    quad(P(-hw, in, d.sill), P(hw, in, d.sill), P(hw, in, d.head), P(-hw, in, d.head), Surface::Glass, outN);
    const double tw = units::inches(3.5), proud = -20;
    quad(P(-hw - tw, proud, d.head), P(hw + tw, proud, d.head), P(hw + tw, proud, d.head + tw), P(-hw - tw, proud, d.head + tw), Surface::Trim, outN);
    quad(P(-hw - tw, proud, d.sill - tw), P(hw + tw, proud, d.sill - tw), P(hw + tw, proud, d.sill), P(-hw - tw, proud, d.sill), Surface::Trim, outN);
    quad(P(-hw - tw, proud, d.sill), P(-hw, proud, d.sill), P(-hw, proud, d.head), P(-hw - tw, proud, d.head), Surface::Trim, outN);
    quad(P(hw, proud, d.sill), P(hw + tw, proud, d.sill), P(hw + tw, proud, d.head), P(hw, proud, d.head), Surface::Trim, outN);
    // Jambs: the wall's thickness round the opening.
    const double depth = in;
    quad(P(-hw, 0, d.sill), P(hw, 0, d.sill), P(hw, depth, d.sill), P(-hw, depth, d.sill), Surface::Trim, {0, 0, 1});
    quad(P(-hw, 0, d.head), P(hw, 0, d.head), P(hw, depth, d.head), P(-hw, depth, d.head), Surface::Trim, {0, 0, -1});
}

RoofModel buildRoofUncached(const Project &p);

} // namespace

// The roof is asked for by the plan, the 3D view, materials, costs, framing,
// elevations and more, often several times for one edit. Building it samples
// every edge against every roof unit, so keep the last few results, keyed by
// the whole saved plan.
RoofModel buildRoof(const Project &p)
{
    const QByteArray key =
        QCryptographicHash::hash(QJsonDocument(toJson(p)).toJson(QJsonDocument::Compact), QCryptographicHash::Sha1);
    thread_local std::deque<std::pair<QByteArray, RoofModel>> cache;
    for (const auto &[k, model] : cache)
        if (k == key)
            return model;
    RoofModel m = buildRoofUncached(p);
    cache.emplace_front(key, m);
    if (cache.size() > 4)
        cache.pop_back();
    return m;
}

namespace {

RoofModel buildRoofUncached(const Project &p)
{
    if (p.hasDemolition())
        return buildRoofUncached(asBuilt(p));
    RoofModel m;
    m.style = p.roof.style;
    m.eaveReturn = p.roof.eaveReturn;
    const bool autoRoof = p.roof.enabled;
    if (!autoRoof && p.roofPlanes.empty())
        return m;
    m.level = roofLevel(p);
    if (!autoRoof && p.level(p.roofPlanes.front().level))
        m.level = p.roofPlanes.front().level;
    if (!m.level)
        return m;
    if (autoRoof)
        m.wallOutline = exteriorOutline(p, m.level);
    if (autoRoof && m.wallOutline.empty() && p.roofPlanes.empty())
        return m;

    double thick = 0, wallHeight = 0;
    int count = 0;
    for (const Wall &w : p.walls())
        if (w.level == m.level && w.kind == WallKind::Exterior) {
            thick += w.thickness;
            wallHeight = std::max(wallHeight, w.height);
            ++count;
        }
    thick = count ? thick / count : p.defaults.exteriorWallThickness;
    if (!count)
        wallHeight = p.defaults.wallHeight;
    const Level *lvl = p.level(m.level);
    const double floorZ = lvl ? lvl->elevation : 0.0;
    m.wallTop = floorZ + wallHeight;
    // A wall marked as the high or low side of a shed makes the whole roof one slope.
    const Wall *shedWall = nullptr;
    for (const Wall &w : p.walls())
        if (w.level == m.level && w.kind == WallKind::Exterior && w.length() > 1 &&
            (w.roofRole == RoofRole::HighShed || w.roofRole == RoofRole::LowShed)) {
            shedWall = &w;
            break;
        }
    const RoofStyle style = shedWall && p.roof.style != RoofStyle::Flat ? RoofStyle::Shed : p.roof.style;
    m.style = style;
    const double s = style == RoofStyle::Flat ? 0.0 : std::clamp(p.roof.pitch, 0.5, 24.0) / 12.0;
    const double overhang = std::max(0.0, p.roof.overhang);
    m.overhang = overhang;
    constexpr double kFlatRise = 305.0;  // flat roofs: joists and a parapet band above the wall top
    // Rafters and trusses bear on the top plate, so the roof sits a heel
    // above it at the outside face of the wall: trusses a 2x4 bottom chord
    // and top chord, rafters about two thirds of their depth past the
    // birdsmouth seat; plus the sheathing.
    if (style != RoofStyle::Flat) {
        const double cosA = 1.0 / std::sqrt(1 + s * s);
        double depth = units::inches(3.5);
        if (p.roof.framing == RoofFraming::Rafters) {
            double x0 = 1e18, x1 = -1e18, y0 = 1e18, y1 = -1e18;
            for (Vec2 v : m.wallOutline)
                x0 = std::min(x0, v.x), x1 = std::max(x1, v.x), y0 = std::min(y0, v.y), y1 = std::max(y1, v.y);
            const double run = m.wallOutline.empty() ? units::feet(12) : std::min(x1 - x0, y1 - y0) / 2;
            const QString size = rafterSize(p, run);
            depth = units::inches(size == QLatin1String("2x6") ? 5.5 : size == QLatin1String("2x8") ? 7.25
                                  : size == QLatin1String("2x10") ? 9.25 : 11.25);
            m.heel = units::inches(0.5) + depth / cosA * 2.0 / 3.0;
            m.memberDepth = depth;
        } else {
            m.heel = units::inches(0.5) + units::inches(3.5) + depth / cosA;
            m.memberDepth = depth;
        }
    }
    m.eaveHeight = style == RoofStyle::Flat ? m.wallTop + kFlatRise : m.wallTop + m.heel - s * overhang;

    // Work in a frame lined up with the longest wall.
    double cs = 1, sn = 0;
    Polygon local;
    bool square = true;
    std::vector<Unit> units;
    std::vector<std::array<Vec3, 3>> dutchGables;  // local frame
    bool skeleton = false;  // built as a straight skeleton (see skeleton.h)
    if (!m.wallOutline.empty()) {
        m.eaves = offsetOutward(m.wallOutline, thick / 2 + overhang);
        size_t longest = 0;
        for (size_t i = 0; i < m.eaves.size(); ++i)
            if (distance(m.eaves[i], m.eaves[(i + 1) % m.eaves.size()]) >
                distance(m.eaves[longest], m.eaves[(longest + 1) % m.eaves.size()]))
                longest = i;
        const Vec2 dir = (m.eaves[(longest + 1) % m.eaves.size()] - m.eaves[longest]).normalized();
        cs = dir.x, sn = dir.y;  // local -> model rotates by +angle
        for (Vec2 v : m.eaves)
            local.push_back(rotate(v, cs, -sn));

        for (size_t i = 0; i < local.size(); ++i) {
            const Vec2 d = local[(i + 1) % local.size()] - local[i];
            if (std::min(std::abs(d.x), std::abs(d.y)) > 0.01 * d.length() + 1.0)
                square = false;
        }
        // Each eave edge's wall: its role and pitch.
        std::vector<EdgeRoof> edgeRoofs(local.size());
        bool mixedPitch = false;
        for (size_t i = 0; i < m.wallOutline.size(); ++i) {
            const Vec2 a = m.wallOutline[i], b = m.wallOutline[(i + 1) % m.wallOutline.size()];
            const Vec2 dir = (b - a).normalized();
            double best = 0;
            for (const Wall &w : p.walls()) {
                if (w.level != m.level || w.kind != WallKind::Exterior || w.length() < 1)
                    continue;
                if (std::abs(std::abs(dot((w.end - w.start).normalized(), dir)) - 1) > 1e-3)
                    continue;
                if (distance(closestPointOnSegment(w.start, a, b + (b - a) * 1e3), w.start) > w.thickness)
                    continue;  // not on this edge's line
                // How much of the edge this wall covers.
                const double t0 = std::clamp(dot(w.start - a, dir), 0.0, distance(a, b));
                const double t1 = std::clamp(dot(w.end - a, dir), 0.0, distance(a, b));
                const double cover = std::abs(t1 - t0);
                if (cover > best) {
                    best = cover;
                    edgeRoofs[i] = {w.roofRole, w.roofPitch};
                }
            }
            mixedPitch = mixedPitch || (edgeRoofs[i].pitch > 0 && std::abs(edgeRoofs[i].pitch - p.roof.pitch) > 1e-6);
        }
        const bool hipFamily = style == RoofStyle::Hip || style == RoofStyle::Mansard || style == RoofStyle::DutchHip;
        const bool gableFamily = style == RoofStyle::Gable || style == RoofStyle::Gambrel;
        skeleton = hipFamily || (gableFamily && (!square || mixedPitch));

        if (skeleton) {
            SkeletonRoof sr = skeletonRoof(local, edgeRoofs, style, m.eaveHeight, std::max(s, 1e-6), p.roof.turnRidge);
            units = std::move(sr.units);
            for (const auto &g : sr.gables)
                for (size_t i = 1; i + 1 < g.size(); ++i) {
                    std::array<Vec3, 3> t{g[0], g[i], g[i + 1]};
                    // The highest corner last (the Dutch gable check looks there).
                    const size_t top = size_t(std::max_element(t.begin(), t.end(), [](const Vec3 &x, const Vec3 &y) { return x.z < y.z; }) - t.begin());
                    std::rotate(t.begin(), t.begin() + long((top + 1) % 3), t.end());
                    dutchGables.push_back(t);
                }
        } else if (square) {
            std::vector<double> xs, ys;
            for (Vec2 v : local) {
                xs.push_back(v.x);
                ys.push_back(v.y);
            }
            xs = cluster(xs);
            ys = cluster(ys);
            for (Vec2 &v : local)
                v = {snapTo(xs, v.x), snapTo(ys, v.y)};
            std::vector<Vec2> gables, hips;  // where marked walls meet the eave line, local frame
            for (const Wall &w : p.walls()) {
                const bool gable = w.roofRole == RoofRole::Gable, hip = w.roofRole == RoofRole::Hip;
                if ((!gable && !hip) || w.level != m.level || w.kind != WallKind::Exterior || w.length() < 1)
                    continue;
                const Vec2 mid = (w.start + w.end) * 0.5;
                Vec2 n = (w.end - w.start).normalized().perpendicular();
                if (m.wallOutline.size() >= 3 && containsPoint(m.wallOutline, mid + n * w.thickness))
                    n = n * -1.0;
                const Vec2 q = mid + n * (thick / 2 + overhang);
                (gable ? gables : hips).push_back(rotate(q, cs, -sn));
            }
            units = rectUnits(local, style, m.eaveHeight, std::max(s, 1e-6), gables, p.roof.turnRidge, hips);
        } else {
            // A shed or flat roof over angled walls: one plane (set below) over the outline.
            for (const Polygon &piece : convexPieces(local)) {
                Unit u;
                u.poly = piece;
                u.edges = edgesOf(u.poly);
                u.planes = {RoofPlane{0, 0, m.eaveHeight}};
                units.push_back(u);
            }
        }

        // Styles that change the planes of each piece.
        double minY = 1e18, maxY = -1e18;
        for (Vec2 v : local) {
            minY = std::min(minY, v.y);
            maxY = std::max(maxY, v.y);
        }
        // Sheds rise away from the street side (the front, model -y).
        const bool shedFlip = rotate({0, 1}, cs, sn).y < 0;
        auto bbox = [](const Polygon &poly) {
            double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
            for (Vec2 v : poly) {
                x0 = std::min(x0, v.x), y0 = std::min(y0, v.y), x1 = std::max(x1, v.x), y1 = std::max(y1, v.y);
            }
            return std::array<double, 4>{x0, y0, x1, y1};
        };
        switch (skeleton ? RoofStyle::Hip : style) {
        case RoofStyle::Shed: {
            // One slope, rising from the front (the side along the longest wall), or
            // away from the wall marked as its low side, or toward the one marked high.
            RoofPlane plane = shedFlip ? slopeFrom({0, maxY}, {0, -1}, m.eaveHeight, s) : slopeFrom({0, minY}, {0, 1}, m.eaveHeight, s);
            if (shedWall) {
                Vec2 n = (shedWall->end - shedWall->start).normalized().perpendicular();
                const Vec2 mid = (shedWall->start + shedWall->end) * 0.5;
                if (m.wallOutline.size() >= 3 && containsPoint(m.wallOutline, mid + n * shedWall->thickness))
                    n = n * -1.0;  // n points out of the house
                const Vec2 out = rotate(n, cs, -sn);
                // The eave is the outermost eave point on the low side.
                const Vec2 lowDir = shedWall->roofRole == RoofRole::LowShed ? out : out * -1.0;
                Vec2 lowest = local.front();
                for (Vec2 v : local)
                    if (dot(v, lowDir) > dot(lowest, lowDir))
                        lowest = v;
                plane = slopeFrom(lowest, lowDir * -1.0, m.eaveHeight, s);
            }
            for (Unit &u : units)
                u.planes = {plane};
            break;
        }
        case RoofStyle::Flat:
            for (Unit &u : units)
                u.planes = {RoofPlane{0, 0, m.eaveHeight}};
            break;
        case RoofStyle::Gambrel:
        case RoofStyle::Mansard: {
            const double steep = style == RoofStyle::Gambrel ? std::clamp(2.2 * s, 1.0, 2.0) : std::clamp(3.0 * s, 1.5, 3.0);
            const double shallow = style == RoofStyle::Gambrel ? s : std::max(s * 0.35, 1.0 / 12.0);
            for (Unit &u : units) {
                const auto b = bbox(u.poly);
                addBreaks(u, m.eaveHeight, steep, shallow, 0.25 * std::min(b[2] - b[0], b[3] - b[1]));
            }
            break;
        }
        case RoofStyle::DutchHip: {
            if (!square)
                break;
            std::vector<Unit> split;
            for (const Unit &u : units) {
                if (u.planes.size() != 4) {
                    split.push_back(u);
                    continue;
                }
                const auto [x0, y0, x1, y1] = bbox(u.poly);
                const double w = x1 - x0, h = y1 - y0;
                const bool alongX = w >= h;
                const double span = alongX ? h : w, len = alongX ? w : h;
                const double d = std::min(span / 4, len / 2 - 1.0);
                if (d < 300) {
                    split.push_back(u);
                    continue;
                }
                auto piece = [&](double a0, double b0, double a1, double b1, bool sidesOnly) {
                    Unit v;
                    v.poly = {{a0, b0}, {a1, b0}, {a1, b1}, {a0, b1}};
                    v.edges = edgesOf(v.poly);
                    for (const RoofPlane &pl : u.planes)
                        if (!sidesOnly || (alongX ? std::abs(pl.a) < 1e-12 : std::abs(pl.b) < 1e-12))
                            v.planes.push_back(pl);
                    split.push_back(v);
                };
                const double zBase = m.eaveHeight + s * d, zTop = m.eaveHeight + s * span / 2;
                if (alongX) {
                    piece(x0, y0, x0 + d, y1, false);
                    piece(x0 + d, y0, x1 - d, y1, true);
                    piece(x1 - d, y0, x1, y1, false);
                    for (double x : {x0 + d, x1 - d})
                        dutchGables.push_back({Vec3{x, y0 + d, zBase}, Vec3{x, y1 - d, zBase}, Vec3{x, (y0 + y1) / 2, zTop}});
                } else {
                    piece(x0, y0, x1, y0 + d, false);
                    piece(x0, y0 + d, x1, y1 - d, true);
                    piece(x0, y1 - d, x1, y1, false);
                    for (double y : {y0 + d, y1 - d})
                        dutchGables.push_back({Vec3{x0 + d, y, zBase}, Vec3{x1 - d, y, zBase}, Vec3{(x0 + x1) / 2, y, zTop}});
                }
            }
            units = std::move(split);
            break;
        }
        default:
            break;
        }
    }

    // Hand-drawn planes join in as more pieces: the higher roof shows.
    std::vector<Polygon> customLocal;
    for (const CustomRoofPlane &c : p.roofPlanes) {
        if (c.outline.size() < 3)
            continue;
        const Level *cl = p.level(c.level);
        double top = 0;
        for (const Wall &w : p.walls())
            if (w.level == c.level && w.kind == WallKind::Exterior)
                top = std::max(top, w.height);
        if (top <= 0)
            top = p.defaults.wallHeight;
        const double z0 = (cl ? cl->elevation : 0.0) + (c.baseHeight > 0 ? c.baseHeight : top);
        Polygon poly;
        for (Vec2 v : c.outline)
            poly.push_back(rotate(v, cs, -sn));
        const bool reversed = signedArea(poly) < 0;
        const size_t n = poly.size();
        const size_t e = size_t(std::clamp(c.baseEdge, 0, int(n) - 1));
        const Vec2 a = poly[e], b = poly[(e + 1) % n];
        Vec2 inward = (b - a).normalized().perpendicular();  // left of a->b
        if (reversed)
            inward = inward * -1.0;
        const RoofPlane plane = slopeFrom(a, inward, z0, std::max(0.0, c.pitch) / 12.0);
        for (Polygon tri : earClip(poly)) {
            Unit u;
            u.poly = tri;
            u.edges = edgesOf(u.poly);
            u.planes = {plane};
            units.push_back(u);
        }
        customLocal.push_back(poly);
        Polygon model;
        for (Vec2 v : poly)
            model.push_back(rotate(v, cs, sn));
        if (signedArea(model) < 0)
            std::reverse(model.begin(), model.end());
        m.customOutlines.push_back(model);
    }
    if (units.empty())
        return m;

    // Dormers: each a small roof standing on the main roof, its ridge (or
    // shed slope) running back until it dies into the main roof.
    if (autoRoof && style != RoofStyle::Flat) {
        const std::vector<Unit> mainUnits = units;
        for (const Dormer &d : p.dormers) {
            const Vec2 at = rotate(d.at, cs, -sn);
            double z0 = -1e18;
            RoofPlane main;
            for (const Unit &u : mainUnits)
                if (u.contains(at)) {
                    const auto [z, k] = u.height(at);
                    if (z > z0) {
                        z0 = z;
                        main = u.planes[size_t(k)];
                    }
                }
            const double sm = std::hypot(main.a, main.b);
            if (z0 < -1e17 || sm < 0.08)
                continue;  // not over a sloped part of the roof
            const Vec2 up{main.a / sm, main.b / sm}, across = up.perpendicular();
            const double o = overhang, half = d.width / 2;
            double sd = (d.pitch > 0 ? d.pitch : d.kind == DormerKind::Shed ? 3.0 : p.roof.pitch) / 12.0;
            if (d.kind == DormerKind::Shed)
                sd = std::min(sd, sm * 0.75);  // a shed dormer has to be flatter than the roof
            // Its ridge stays under the main roof's top, or it would run out over the far side.
            double mainTop = -1e18;
            for (const Unit &u : mainUnits) {
                double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
                for (Vec2 v : u.poly) {
                    mainTop = std::max(mainTop, u.height(v).first);
                    x0 = std::min(x0, v.x), y0 = std::min(y0, v.y), x1 = std::max(x1, v.x), y1 = std::max(y1, v.y);
                }
                for (int i = 0; i <= 24; ++i)
                    for (int j = 0; j <= 24; ++j) {
                        const Vec2 q{x0 + (x1 - x0) * i / 24.0, y0 + (y1 - y0) * j / 24.0};
                        if (u.contains(q))
                            mainTop = std::max(mainTop, u.height(q).first);
                    }
            }
            double wallHeight = d.wallHeight;
            const double rise = m.heel + (d.kind == DormerKind::Shed ? 0.0 : sd * half);
            wallHeight = std::min(wallHeight, mainTop - units::inches(8) - rise - z0);
            if (wallHeight < units::inches(24))
                continue;  // too high up the roof to stand
            const double zPlate = z0 + wallHeight, zFace = zPlate + m.heel;  // its roof at the wall faces
            const double zEave = zFace - sd * o;
            const double ridge = d.kind == DormerKind::Shed ? zFace : zFace + sd * half;
            const double back = d.kind == DormerKind::Shed ? (zFace - z0) / std::max(1e-3, sm - sd) : (ridge - z0) / sm;
            const double cheek = (zFace - z0) / (d.kind == DormerKind::Shed ? std::max(1e-3, sm - sd) : sm);
            auto P = [&](double t, double s) { return at + up * t + across * s; };
            Unit u;
            u.poly = {P(-o, -half - o), P(back + o, -half - o), P(back + o, half + o), P(-o, half + o)};
            if (signedArea(u.poly) < 0)
                std::reverse(u.poly.begin(), u.poly.end());
            u.edges = edgesOf(u.poly);
            u.dormer = true;
            {
                Polygon inside{P(0, -half), P(back, -half), P(back, half), P(0, half)};
                if (signedArea(inside) < 0)
                    std::reverse(inside.begin(), inside.end());
                u.hides = edgesOf(inside);
            }
            if (d.kind == DormerKind::Shed) {
                u.planes = {slopeFrom(P(-o, 0), up, zEave, sd)};
            } else {
                u.planes = {slopeFrom(P(0, -half - o), across, zEave, sd), slopeFrom(P(0, half + o), across * -1.0, zEave, sd)};
                if (d.kind == DormerKind::Hip)
                    u.planes.push_back(slopeFrom(P(-o, 0), up, zEave, sd));
            }
            units.push_back(u);
            customLocal.push_back(u.poly);

            RoofModel::DormerModel dm;
            dm.id = d.id;
            dm.kind = d.kind;
            dm.front = rotate(at, cs, sn);
            dm.up = rotate(up, cs, sn);
            dm.across = rotate(across, cs, sn);
            dm.width = d.width;
            dm.zBase = z0;
            dm.zPlate = zPlate;
            dm.heel = m.heel;
            dm.slope = sd;
            dm.mainSlope = sm;
            const Vec2 g = rotate({main.a, main.b}, cs, sn);
            dm.mainPlane = {g.x, g.y, main.c};
            dm.cheek = cheek;
            dm.back = back;
            for (Vec2 v : u.poly)
                dm.eaves.push_back(rotate(v, cs, sn));
            // The window, centred under the plate with a header above it.
            dm.window = d.window && d.windowWidth > 100 && d.windowHeight > 100;
            dm.windowWidth = std::min(d.windowWidth, d.width - units::inches(12));
            dm.head = zPlate - units::inches(7);
            dm.sill = std::max(z0 + units::inches(6), dm.head - d.windowHeight);
            dm.window = dm.window && dm.windowWidth > 100 && dm.head - dm.sill > 100;
            m.dormers.push_back(dm);
        }
    }

    // Chimneys, with a cricket on the uphill side of a wide one: a little
    // gable roof whose ridge runs level back from the chimney until it meets
    // the roof, its two sides at the roof's own slope.
    if (autoRoof && style != RoofStyle::Flat) {
        const std::vector<Unit> mainUnits(units.begin(), units.end());
        for (const Chimney &c : p.chimneys) {
            const Vec2 at = rotate(c.at, cs, -sn);
            double z0 = -1e18;
            RoofPlane main;
            for (const Unit &u : mainUnits)
                if (!u.dormer && u.contains(at)) {
                    const auto [z, k] = u.height(at);
                    if (z > z0) {
                        z0 = z;
                        main = u.planes[size_t(k)];
                    }
                }
            if (z0 < -1e17)
                continue;
            const double sm = std::hypot(main.a, main.b);
            const Vec2 up = sm > 1e-6 ? Vec2{main.a / sm, main.b / sm} : Vec2{0, 1}, across = up.perpendicular();
            const double hw = c.width / 2, hd = c.depth / 2;
            auto P = [&](double t, double s) { return at + up * t + across * s; };
            RoofModel::ChimneyModel cm;
            cm.id = c.id;
            Polygon box{P(-hd, -hw), P(hd, -hw), P(hd, hw), P(-hd, hw)};
            if (signedArea(box) < 0)
                std::reverse(box.begin(), box.end());
            // Top: 3' above where it comes through, and 2' above any roof within 10'.
            double through = -1e18, near = -1e18;
            for (const Unit &u : mainUnits) {
                for (Vec2 v : box)
                    if (u.contains(v))
                        through = std::max(through, u.height(v).first);
                for (int i = 0; i < 16; ++i)
                    for (double r : {units::feet(3), units::feet(6), units::feet(10)}) {
                        const double ang = i * 2 * std::numbers::pi / 16;
                        const Vec2 q = at + Vec2{std::cos(ang), std::sin(ang)} * r;
                        if (u.contains(q))
                            near = std::max(near, u.height(q).first);
                    }
            }
            cm.zTop = std::max(through + units::feet(3), near + units::feet(2));
            const Level *lvl = p.level(m.level);
            cm.zBottom = lvl ? lvl->elevation : 0.0;
            for (Vec2 v : box)
                cm.outline.push_back(rotate(v, cs, sn));
            cm.cricket = c.width > units::inches(30) && sm > 0.05;
            if (cm.cricket) {
                const double zb = main.at(P(hd, 0));
                Unit u;
                u.poly = {P(hd, -hw), P(hd + hw + 300, -hw), P(hd + hw + 300, hw), P(hd, hw)};
                if (signedArea(u.poly) < 0)
                    std::reverse(u.poly.begin(), u.poly.end());
                u.edges = edgesOf(u.poly);
                u.dormer = true;
                // Its sides rise from the chimney's back corners, level along the slope.
                u.planes = {slopeFrom(P(hd, -hw), across, zb, sm), slopeFrom(P(hd, hw), across * -1.0, zb, sm)};
                units.push_back(u);
            }
            m.chimneys.push_back(cm);
        }
    }

    // Visible pieces of each roof plane, in the local frame.
    struct Piece {
        Polygon poly;
        RoofPlane plane;
    };
    std::vector<Piece> pieces;
    for (size_t ui = 0; ui < units.size(); ++ui) {
        const Unit &u = units[ui];
        for (size_t pi = 0; pi < u.planes.size(); ++pi) {
            const RoofPlane f = u.planes[pi];
            Polygon face = u.poly;
            for (size_t pj = 0; pj < u.planes.size() && !tiny(face); ++pj)
                if (pj != pi)
                    face = clip(face, planeAbove(u.planes[pj], f));
            if (tiny(face))
                continue;
            std::vector<Polygon> parts{face};
            for (size_t vi = 0; vi < units.size(); ++vi) {
                if (vi == ui || (u.group && u.group == units[vi].group))
                    continue;
                const Unit &v = units[vi];
                // Where v's roof is higher than this face, the face is hidden.
                // On a tie the earlier unit wins, so no two surfaces overlap.
                std::vector<HalfPlane> hidden = v.hides.empty() ? v.edges : v.hides;
                for (const RoofPlane &q : v.planes)
                    hidden.push_back(planeAbove(q, f, vi < ui ? kTie : -kTie));
                std::vector<Polygon> next;
                for (const Polygon &part : parts) {
                    Polygon rest = part;
                    for (const HalfPlane &h : hidden) {
                        Polygon out = clip(rest, h.flipped());
                        if (!tiny(out))
                            next.push_back(out);
                        rest = clip(rest, h);
                        if (tiny(rest))
                            break;
                    }
                }
                parts = std::move(next);
            }
            for (Polygon &part : parts)
                pieces.push_back({part, f});
        }
    }

    auto topAt = [&](Vec2 q) {
        double best = -1e18;
        RoofPlane plane;
        for (const Unit &u : units)
            if (u.contains(q)) {
                const auto [z, k] = u.height(q);
                if (z > best) {
                    best = z;
                    plane = u.planes[k];
                }
            }
        return std::pair{best, plane};
    };
    auto underRoof = [&](Vec2 q) {
        return std::any_of(units.begin(), units.end(), [&](const Unit &u) { return u.contains(q); });
    };
    // Every eave edge with its box, so most edges are ruled out without a distance.
    struct EaveEdge {
        Vec2 a, b;
        double x0, x1, y0, y1;
    };
    std::vector<EaveEdge> eaveEdges;
    auto addEaves = [&](const Polygon &poly) {
        for (size_t i = 0; i < poly.size(); ++i) {
            const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
            eaveEdges.push_back({a, b, std::min(a.x, b.x) - kMerge, std::max(a.x, b.x) + kMerge,
                                 std::min(a.y, b.y) - kMerge, std::max(a.y, b.y) + kMerge});
        }
    };
    addEaves(local);
    for (const Polygon &poly : customLocal)
        addEaves(poly);
    auto onEaves = [&](Vec2 q) {
        return std::any_of(eaveEdges.begin(), eaveEdges.end(), [&](const EaveEdge &e) {
            return q.x >= e.x0 && q.x <= e.x1 && q.y >= e.y0 && q.y <= e.y1 &&
                   distance(closestPointOnSegment(q, e.a, e.b), q) < kMerge;
        });
    };
    auto toModel = [&](Vec2 v) { return rotate(v, cs, sn); };

    for (const Piece &pc : pieces) {
        RoofFace face;
        for (Vec2 v : pc.poly) {
            const Vec2 w = toModel(v);
            face.outline.push_back({w.x, w.y, pc.plane.at(v)});
            m.ridgeHeight = std::max(m.ridgeHeight, pc.plane.at(v));
        }
        // The plane in model coordinates: rotate its slope vector.
        const Vec2 g = rotate({pc.plane.a, pc.plane.b}, cs, sn);
        face.plane = {g.x, g.y, pc.plane.c};
        m.faces.push_back(face);

        // Plan lines: piece edges where the roof on the other side is a different plane.
        for (size_t i = 0; i < pc.poly.size(); ++i) {
            const Vec2 a = pc.poly[i], b = pc.poly[(i + 1) % pc.poly.size()];
            if (distance(a, b) < 5.0)
                continue;
            // Test short stretches, since the roof across one edge can change part way.
            const Vec2 out = (b - a).normalized();
            const Vec2 side = Vec2{out.y, -out.x} * 3.0;  // just outside this ccw piece
            const int steps = std::clamp(int(distance(a, b) / 50.0), 1, 200);
            auto creased = [&](int k) {
                const Vec2 mid = a + (b - a) * ((k + 0.5) / steps);
                if (onEaves(mid) || !underRoof(mid + side))
                    return false;
                const auto [zo, other] = topAt(mid + side);
                if (samePlane(other, pc.plane, mid))
                    return false;
                // Beside a dormer's wall, the dormer's roof stands well above: a wall, not a crease.
                if (std::abs(zo - pc.plane.at(mid + side)) > 50.0 &&
                    std::any_of(units.begin(), units.end(), [&](const Unit &u) { return u.dormer && u.contains(mid + side); }))
                    return false;
                return true;
            };
            for (int k = 0; k < steps;) {
                if (!creased(k)) {
                    ++k;
                    continue;
                }
                int e = k;
                while (e < steps && creased(e))
                    ++e;
                const Vec2 ma = toModel(a + (b - a) * (double(k) / steps)), mb = toModel(a + (b - a) * (double(e) / steps));
                const bool dup = std::any_of(m.lines.begin(), m.lines.end(), [&](const auto &l) {
                    return (distance(l.first, ma) < 5.0 && distance(l.second, mb) < 5.0) ||
                           (distance(l.first, mb) < 5.0 && distance(l.second, ma) < 5.0);
                });
                if (!dup) {
                    const Vec2 la = a + (b - a) * (double(k) / steps), lb = a + (b - a) * (double(e) / steps);
                    const double dz = pc.plane.at(lb) - pc.plane.at(la);
                    m.lines.push_back({ma, mb});
                    m.lineLengths.push_back(std::hypot(distance(la, lb), dz));
                }
                k = e;
            }
        }
    }

    // Steps: where a higher roof's edge stands over a lower roof (a taller
    // block's gable end above a lower block beside it). The lower roof runs on
    // under the higher one's overhang, back to the wall, and the wall above it
    // is sided like the gable. The higher roof's rake overhang carries on over
    // it and dies into the lower roof where they meet.
    if (units.size() > 1) {
        // How far in from a roof edge point (local frame) the face of a wall on
        // this storey is, if one runs under it about an overhang in: tells an
        // overhang edge from a split within one roof. 0: none.
        auto wallFaceIn = [&](Vec2 q, Vec2 out) {
            if (overhang <= 10)
                return 0.0;
            for (const Wall &w : p.walls()) {
                if (w.level != m.level)
                    continue;
                const Vec2 a = rotate(w.start, cs, -sn), b = rotate(w.end, cs, -sn);
                if (std::abs(dot((b - a).normalized(), out)) > 0.05)
                    continue;  // not parallel to the edge
                const Vec2 c = closestPointOnSegment(q, a, b);
                const double in = dot(q - c, out) - w.thickness / 2;  // from the wall's face out to q
                if (std::abs(in - overhang) < 120.0 && distance(c + out * dot(q - c, out), q) < 1.0)
                    return in;
            }
            return 0.0;
        };
        for (size_t ui = 0; ui < units.size(); ++ui) {
            const Unit &u = units[ui];
            if (u.dormer)
                continue;  // its cheek walls are built with it
            for (size_t ei = 0; ei < u.poly.size(); ++ei) {
                const Vec2 a = u.poly[ei], b = u.poly[(ei + 1) % u.poly.size()];
                if (distance(a, b) < 50)
                    continue;
                const Vec2 along = (b - a).normalized();
                const Vec2 out{along.y, -along.x};  // outside this ccw unit
                // An edge out at the overhang: the step and the lower roof go back to the wall.
                // In line with the exterior wall faces, so the gable above runs on flush.
                const bool atOverhang = wallFaceIn((a + b) * 0.5, out) > 0;
                const double toWall = atOverhang ? overhang : 0.0;
                const Vec2 back = out * -toWall;   // from the roof edge in to the wall face
                struct Sample {
                    bool ok = false;
                    double hi = 0, lo = 0, hiIn = 0, loIn = 0;
                    int lower = -1;
                };
                auto eval = [&](double t) {
                    Sample sm;
                    const Vec2 q = a + (b - a) * std::clamp(t, 0.002, 0.998);
                    if (onEaves(q))
                        return sm;
                    const Vec2 qi = q - out * 2.0, qo = q + out * 2.0;
                    const double zu = u.height(qi).first;
                    if (topAt(qi).first > zu + 1.0)
                        return sm;  // another roof covers this edge
                    double zo = -1e18;
                    int vo = -1;
                    for (size_t vi = 0; vi < units.size(); ++vi)
                        if (vi != ui && units[vi].contains(qo) && units[vi].height(qo).first > zo) {
                            zo = units[vi].height(qo).first;
                            vo = int(vi);
                        }
                    if (vo < 0 || zu - zo < 20.0)
                        return sm;
                    const Vec2 w = q + back;
                    sm = {true, zu, zo, u.height(w).first, 0, vo};
                    sm.loIn = std::min(units[size_t(vo)].height(w).first, sm.hiIn);
                    return sm;
                };
                // Sample along the edge, then find where the step starts and stops exactly.
                const int steps = std::clamp(int(distance(a, b) / 100.0), 2, 400);
                std::vector<double> ts;
                std::vector<Sample> ss;
                for (int k = 0; k <= steps; ++k) {
                    const double t = double(k) / steps;
                    const Sample sm = eval(t);
                    if (k > 0 && sm.ok != ss.back().ok) {
                        double lo = ts.back(), hi = t;  // ok at one end only
                        const bool okLo = ss.back().ok;
                        for (int it = 0; it < 24; ++it) {
                            const double mid = (lo + hi) / 2;
                            ((eval(mid).ok == okLo) ? lo : hi) = mid;
                        }
                        const double tb = okLo ? lo : hi;
                        Sample edge = eval(tb);
                        if (!edge.ok)
                            edge = okLo ? ss.back() : sm;  // keep the run's heights
                        edge.ok = true;
                        // The run ends (or starts) exactly at the boundary, with a break on the far side.
                        if (okLo) {
                            ts.push_back(tb), ss.push_back(edge);
                            ts.push_back(tb), ss.push_back(Sample{});
                        } else {
                            ts.push_back(tb), ss.push_back(Sample{});
                            ts.push_back(tb), ss.push_back(edge);
                        }
                    }
                    ts.push_back(t);
                    ss.push_back(sm);
                }
                for (size_t k = 0; k + 1 < ts.size(); ++k) {
                    const Sample &s0 = ss[k], &s1 = ss[k + 1];
                    if (!s0.ok || !s1.ok || ts[k + 1] - ts[k] < 1e-9)
                        continue;
                    const Vec2 l0 = a + (b - a) * ts[k], l1 = a + (b - a) * ts[k + 1];
                    const Vec2 p0 = toModel(l0 + back), p1 = toModel(l1 + back);
                    // The wall over the lower roof, at the wall face, up under the higher roof.
                    const Vec3 A{p0.x, p0.y, s0.loIn}, B{p1.x, p1.y, s1.loIn};
                    const Vec3 C{p1.x, p1.y, s1.hiIn}, D{p0.x, p0.y, s0.hiIn};
                    m.gableEnds.push_back({A, B, C});
                    m.gableEnds.push_back({A, C, D});
                    if (atOverhang) {
                        const Vec2 e0 = toModel(l0), e1 = toModel(l1);
                        m.stepRakes.push_back({Vec3{e0.x, e0.y, s0.hi}, Vec3{e1.x, e1.y, s1.hi}, D, C});
                    }
                    // The lower roof carried on under the overhang to that wall.
                    if (atOverhang && s0.lower == s1.lower) {
                        const Unit &v = units[size_t(s0.lower)];
                        const RoofPlane pl = v.planes[size_t(v.height((l0 + l1) * 0.5 + out * 2.0).second)];
                        RoofFace face;
                        for (Vec2 c : {l0 + back, l1 + back, l1, l0}) {
                            const Vec2 mc = toModel(c);
                            face.outline.push_back({mc.x, mc.y, pl.at(c)});
                        }
                        if (signedArea(Polygon{l0 + back, l1 + back, l1, l0}) < 0)
                            std::reverse(face.outline.begin(), face.outline.end());
                        const Vec2 g = rotate({pl.a, pl.b}, cs, sn);
                        face.plane = {g.x, g.y, pl.c};
                        m.faces.push_back(face);
                        // Where the run meets the lower roof's eave, carry its fascia back to the wall.
                        for (const auto &[at, first] : {std::pair{l0, k == 0 || !ss[k - 1].ok}, std::pair{l1, k + 2 >= ss.size() || !ss[k + 2].ok}}) {
                            if (!first)
                                continue;
                            bool eave = false;
                            const Vec2 probe = at + out * 40.0;
                            for (size_t i = 0; i < local.size() && !eave; ++i)
                                eave = distance(closestPointOnSegment(probe, local[i], local[(i + 1) % local.size()]), probe) < 10.0;
                            if (!eave)
                                continue;
                            const Vec2 e0 = toModel(at), e1 = toModel(at + back);
                            m.stepEaves.push_back({Vec3{e0.x, e0.y, pl.at(at)}, Vec3{e1.x, e1.y, pl.at(at + back)}});
                        }
                    }
                }
            }
        }
    }

    // Wall filled in between each exterior wall's top and the roof above its
    // outside face, flush with the wall below: gable ends, a shed's high side,
    // and walls shorter than their neighbours. Sampled along the wall.
    // The roof bearing on a wall: like topAt, but a roof whose overhang only
    // hangs out over another roof (a higher gable end beside a lower block)
    // does not count, so the lower block's eave wall gets no gable.
    auto wallRoofAt = [&](Vec2 q, Vec2 wallDir) {
        double best = -1e18, fallback = -1e18;
        int holders = 0;
        for (const Unit &u : units)
            holders += u.contains(q);
        for (const Unit &u : units) {
            if (!u.contains(q))
                continue;
            const double z = u.height(q).first;
            fallback = std::max(fallback, z);
            bool overhangOnly = false;
            if (holders > 1)
                for (size_t i = 0; i < u.poly.size() && !overhangOnly; ++i) {
                    const Vec2 a = u.poly[i], b = u.poly[(i + 1) % u.poly.size()];
                    const Vec2 c = closestPointOnSegment(q, a, b);
                    // An end of this roof across the wall, not an eave along it.
                    const bool across = std::abs(dot((b - a).normalized(), wallDir)) < 0.5;
                    overhangOnly = across && distance(c, q) < overhang + thick + 5.0 && !onEaves(c);
                }
            if (!overhangOnly)
                best = std::max(best, z);
        }
        return best > -1e17 ? best : fallback;
    };
    const Polygon outline = m.wallOutline;
    for (const Wall &w : p.walls()) {
        if (w.level != m.level || w.kind != WallKind::Exterior || w.length() < 1)
            continue;
        const Vec2 dir = (w.end - w.start).normalized();
        Vec2 n = dir.perpendicular();
        // n points outside: to the side that is outside the outline along more of
        // the wall. A house wall shared with a garage is inside on both sides
        // except past the garage, so its middle alone can't tell.
        if (outline.size() >= 3) {
            int toN = 0, away = 0;
            for (int k = 0; k < 16; ++k) {
                const Vec2 q = w.start + (w.end - w.start) * ((k + 0.5) / 16);
                toN += !containsPoint(outline, q + n * w.thickness);
                away += !containsPoint(outline, q - n * w.thickness);
            }
            if (away > toN)
                n = n * -1.0;
        }
        const Vec2 a = w.start + n * (w.thickness / 2), b = w.end + n * (w.thickness / 2);
        // The heel: the band between the top plate and the roof at the wall's
        // face is blocked and sided all along the wall.
        if (m.heel > 1.0) {
            const Vec3 A{a.x, a.y, floorZ + w.height}, B{b.x, b.y, floorZ + w.height};
            const Vec3 C{b.x, b.y, floorZ + w.height + m.heel}, D{a.x, a.y, floorZ + w.height + m.heel};
            const bool outward = dot(Vec2{(B - A).y, -(B - A).x}, n) > 0;
            if (outward) {
                m.gableEnds.push_back({A, B, C});
                m.gableEnds.push_back({A, C, D});
            } else {
                m.gableEnds.push_back({B, A, D});
                m.gableEnds.push_back({B, D, C});
            }
        }
        const double base = floorZ + w.height + m.heel;
        const int steps = std::clamp(int(w.length() / 100.0), 2, 600);
        std::vector<Vec2> pts;   // along the face
        std::vector<double> zs;  // roof height there, or below base
        for (int k = 0; k <= steps; ++k) {
            const Vec2 q = a + (b - a) * (double(k) / steps);
            // Just inside the face, so the roof right above the wall counts.
            const double z = wallRoofAt(rotate(q - n * 1.0, cs, -sn), rotate(dir, cs, -sn));
            pts.push_back(q);
            zs.push_back(z);
        }
        RoofModel::GableWall gw;
        gw.wall = w.id;
        size_t k0 = 0;
        for (size_t k = 1; k < pts.size(); ++k) {
            const double z0 = zs[k - 1] - base, z1 = zs[k] - base;
            const bool keep = k + 1 == pts.size();
            // Merge straight runs: keep a point only where the roof profile bends.
            const bool bend = !keep && std::abs((zs[k + 1] - zs[k]) - (zs[k] - zs[k - 1])) > 0.5;
            if (z0 < 1.0 && z1 < 1.0) {
                k0 = k;
                continue;
            }
            if (!(bend || keep || zs[k + 1] - base < 1.0))
                continue;
            const double za = std::max(0.0, zs[k0] - base), zb = std::max(0.0, zs[k] - base);
            if (za + zb > 2.0 && zs[k0] > -1e17 && zs[k] > -1e17) {
                const Vec3 A{pts[k0].x, pts[k0].y, base}, B{pts[k].x, pts[k].y, base};
                const Vec3 C{pts[k].x, pts[k].y, base + zb}, D{pts[k0].x, pts[k0].y, base + za};
                // Wound to face outside (n), whichever way the wall was drawn.
                const bool outward = dot(Vec2{(B - A).y, -(B - A).x}, n) > 0;
                if (zb > 0.5)
                    m.gableEnds.push_back(outward ? std::array<Vec3, 3>{A, B, C} : std::array<Vec3, 3>{B, A, C});
                if (za > 0.5)
                    m.gableEnds.push_back(outward ? std::array<Vec3, 3>{A, C, D} : std::array<Vec3, 3>{A, D, C});
                const double len = distance(pts[k0], pts[k]);
                gw.length += len;
                gw.area += len * (za + zb) / 2;
                gw.rise = std::max({gw.rise, za, zb});
            }
            k0 = k;
        }
        if (gw.area > 0 && gw.rise > 150)
            m.gableWalls.push_back(gw);
    }
    // Dutch hip gables, where they are not under another roof.
    for (const auto &t : dutchGables) {
        const Vec2 apex{t[2].x, t[2].y};
        if (topAt(apex + Vec2{0.5, 0.5}).first > t[2].z + 5 && topAt(apex - Vec2{0.5, 0.5}).first > t[2].z + 5)
            continue;
        // Wound to face outside (the lower hip slope in front of it, the roof
        // over the gable behind), whichever way the roof engine wound it: the
        // mesh sets its painted back in from the siding along that facing.
        std::array<Vec3, 3> lt = t;
        const Vec3 tn = cross(lt[1] - lt[0], lt[2] - lt[0]);
        const double tl = std::hypot(tn.x, tn.y);
        if (tl > 1e-9) {
            const Vec2 face{tn.x / tl, tn.y / tl};
            const Vec2 base{(lt[0].x + lt[1].x) / 2, (lt[0].y + lt[1].y) / 2};
            if (topAt(base + face * 50.0).first > topAt(base - face * 50.0).first)
                std::swap(lt[0], lt[1]);  // the apex stays last
        }
        std::array<Vec3, 3> mt;
        for (int i = 0; i < 3; ++i) {
            const Vec2 v = toModel({lt[size_t(i)].x, lt[size_t(i)].y});
            mt[size_t(i)] = {v.x, v.y, lt[size_t(i)].z};
        }
        m.gableEnds.push_back(mt);
    }
    for (RoofModel::DormerModel &d : m.dormers)
        buildDormerWalls(d);
    buildGutters(p, m);
    return m;
}

} // namespace

double RoofModel::surfaceArea() const
{
    double total = 0;
    for (const RoofFace &f : faces) {
        Polygon plan;
        for (const Vec3 &v : f.outline)
            plan.push_back({v.x, v.y});
        total += area(plan) * std::sqrt(1 + f.plane.a * f.plane.a + f.plane.b * f.plane.b);
    }
    return total;
}

void addRoofToMesh(const RoofModel &roof, Mesh &mesh)
{
    // Roof face outlines in plan, for heights along the edges.
    std::vector<Polygon> plans;
    for (const RoofFace &f : roof.faces) {
        Polygon poly;
        for (const Vec3 &v : f.outline)
            poly.push_back({v.x, v.y});
        plans.push_back(poly);
    }
    // Roof height just inside an edge; near the seams between faces it falls
    // back to the nearest face, so the fascia never has gaps.
    auto heightAt = [&](Vec2 q) {
        double best = -1e18, nearest = 1e18;
        double nearZ = -1e18;
        for (size_t fi = 0; fi < roof.faces.size(); ++fi) {
            const Polygon &poly = plans[fi];
            bool in = true;
            for (size_t i = 0; i < poly.size() && in; ++i) {
                const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
                in = (b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x) >= -1e-3 * distance(a, b);
            }
            if (in) {
                best = std::max(best, roof.faces[fi].plane.at(q));
                continue;
            }
            // Outside: the height at the face's nearest edge point (not the plane carried on, which can spike).
            for (size_t i = 0; i < poly.size(); ++i) {
                const Vec2 c = closestPointOnSegment(q, poly[i], poly[(i + 1) % poly.size()]);
                const double gap = distance(c, q);
                if (gap < nearest) {
                    nearest = gap;
                    nearZ = roof.faces[fi].plane.at(c);
                }
            }
        }
        if (best < -1e17 && nearest < 400)
            return nearZ;
        return best;
    };

    // Where a gable's rake comes down to a level eave (convex corners of the
    // eave line): the eave return detail.
    struct Corner {
        size_t vertex = 0;
        Vec2 c, r, e;  // eave-line corner, up the rake, along the eave (into the soffit)
        double zE = 0, k = 0, len = 0;  // eave height, rise per mm up the rake, box length
    };
    std::vector<Corner> corners;
    const Polygon &E = roof.eaves;
    const double o = roof.overhang;
    const bool details = E.size() >= 3 && o > 50 && !roof.simplified && roof.style != RoofStyle::Flat;
    const bool eavesCcw = E.size() >= 3 && signedArea(E) > 0;
    auto inwardOf = [&](Vec2 a, Vec2 b) {
        const Vec2 in = (b - a).normalized().perpendicular();
        return eavesCcw ? in : in * -1.0;
    };
    // Heights along each eave-line edge, a little in from both ends.
    auto edgeEnds = [&](size_t i) {
        const Vec2 a = E[i], b = E[(i + 1) % E.size()];
        const Vec2 in = inwardOf(a, b) * 2.0, al = (b - a).normalized() * 3.0;
        return std::pair{heightAt(a + in + al), heightAt(b + in - al)};
    };
    std::vector<char> isRake(E.size(), 0);
    for (size_t i = 0; i < E.size(); ++i) {
        // A rake rises along its length (a gable's rakes go up and down again).
        const Vec2 a = E[i], b = E[(i + 1) % E.size()];
        const Vec2 in = inwardOf(a, b) * 2.0;
        const double len = distance(a, b);
        const auto [za, zb] = edgeEnds(i);
        double lo = std::min(za, zb), hi = std::max(za, zb);
        for (int k = 1; k < 8 && len > 10; ++k) {
            const double z = heightAt(a + (b - a) * (k / 8.0) + in);
            lo = std::min(lo, z), hi = std::max(hi, z);
        }
        isRake[i] = lo > -1e17 && hi - lo > 30.0;
    }
    if (details) {
        for (size_t i = 0; i < E.size(); ++i) {
            const size_t prev = (i + E.size() - 1) % E.size();
            const Vec2 c = E[i], pv = E[prev], nx = E[(i + 1) % E.size()];
            const double turn = (c.x - pv.x) * (nx.y - c.y) - (c.y - pv.y) * (nx.x - c.x);
            if ((turn > 0) != eavesCcw || std::abs(turn) < 1e-6)
                continue;  // not an outside corner
            Corner k;
            k.vertex = i;
            k.c = c;
            size_t rakeEdge;
            if (isRake[i] && !isRake[prev]) {
                k.r = (nx - c).normalized(), k.e = (pv - c).normalized(), rakeEdge = i;
            } else if (isRake[prev] && !isRake[i]) {
                k.r = (pv - c).normalized(), k.e = (nx - c).normalized(), rakeEdge = prev;
            } else {
                continue;
            }
            const Vec2 ra = E[rakeEdge], rb = E[(rakeEdge + 1) % E.size()];
            const double rakeLen = distance(ra, rb);
            k.zE = heightAt(c + k.e * 3.0 + k.r * 3.0);
            const double zUp = heightAt(c + k.r * o + k.e * 3.0);
            if (k.zE < -1e17 || zUp < k.zE + 10.0 || rakeLen < 3 * o)
                continue;
            k.k = (zUp - k.zE) / o;
            k.len = roof.eaveReturn == EaveReturn::Flush ? o : std::min(std::max(2.0 * o, 450.0), rakeLen / 2);
            corners.push_back(k);
        }
    }
    auto cornerAt = [&](size_t vertex) -> const Corner * {
        for (const Corner &k : corners)
            if (k.vertex == vertex)
                return &k;
        return nullptr;
    };

    for (size_t fi = 0; fi < roof.faces.size(); ++fi) {
        const RoofFace &f = roof.faces[fi];
        Vec3 n = normalize({-f.plane.a, -f.plane.b, 1});
        const std::vector<Polygon> parts{plans[fi]};
        for (const Polygon &part : parts)
            for (size_t i = 1; i + 1 < part.size(); ++i) {
                auto lift = [&](Vec2 v) { return Vec3{v.x, v.y, f.plane.at(v)}; };
                mesh.triangles.push_back({{lift(part[0]), lift(part[i]), lift(part[i + 1])}, n, Surface::Roof});
            }
    }
    // A sided wall face with its painted back, for looking out from inside.
    // The back is set in a little: in the same plane as the siding it fought it
    // for the depth buffer (nothing is culled), and the wall colour flashed
    // through the siding as the camera moved.
    auto sidedFace = [&](const std::array<Vec3, 3> &t) {
        const Vec3 n = normalize(cross(t[1] - t[0], t[2] - t[0]));
        mesh.triangles.push_back({t, n, Surface::Siding});
        const Vec3 in = n * -kGableBackInset;
        mesh.triangles.push_back({{t[0] + in, t[2] + in, t[1] + in}, n * -1.0, Surface::Wall});
    };
    // Filled-in wall above the wall tops: sided like the wall below, flush with it.
    for (const auto &t : roof.gableEnds)
        sidedFace(t);
    // A higher roof's rake running on over a lower roof: fascia and soffit,
    // until it dies into the lower roof.
    for (const auto &r : roof.stepRakes) {
        const Vec3 e0 = r[0], e1 = r[1], w0 = r[2], w1 = r[3];
        const Vec3 d0{e0.x, e0.y, e0.z - kFascia}, d1{e1.x, e1.y, e1.z - kFascia};
        const Vec3 wd0{w0.x, w0.y, w0.z - kFascia}, wd1{w1.x, w1.y, w1.z - kFascia};
        // The fascia on the edge, like the rest of the rake's.
        const Vec3 out = normalize(Vec3{e0.x - w0.x, e0.y - w0.y, 0});
        mesh.triangles.push_back({{d0, d1, e1}, out, Surface::Fascia});
        mesh.triangles.push_back({{d0, e1, e0}, out, Surface::Fascia});
        mesh.triangles.push_back({{d0, e1, d1}, out * -1.0, Surface::Fascia});
        mesh.triangles.push_back({{d0, e0, e1}, out * -1.0, Surface::Fascia});
        // Soffit from the fascia back to the wall, parallel to the roof.
        mesh.triangles.push_back({{d0, wd0, wd1}, {0, 0, -1}, Surface::Fascia});
        mesh.triangles.push_back({{d0, wd1, d1}, {0, 0, -1}, Surface::Fascia});
        mesh.triangles.push_back({{d0, wd1, wd0}, {0, 0, 1}, Surface::Fascia});
        mesh.triangles.push_back({{d0, d1, wd1}, {0, 0, 1}, Surface::Fascia});
    }

    for (const auto &e : roof.stepEaves) {
        const Vec3 A{e[0].x, e[0].y, e[0].z - kFascia}, B{e[1].x, e[1].y, e[1].z - kFascia};
        const Vec3 n = normalize(cross(B - A, e[0] - A));
        mesh.triangles.push_back({{A, B, e[1]}, n, Surface::Fascia});
        mesh.triangles.push_back({{A, e[1], e[0]}, n, Surface::Fascia});
        mesh.triangles.push_back({{A, e[1], B}, n * -1.0, Surface::Fascia});
        mesh.triangles.push_back({{A, e[0], e[1]}, n * -1.0, Surface::Fascia});
    }

    auto quad = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
        const Vec3 n = normalize(cross(b - a, c - a) + cross(c - a, d - a));  // also for a triangle (d == a)
        mesh.triangles.push_back({{a, b, c}, n, Surface::Fascia});
        mesh.triangles.push_back({{a, c, d}, n, Surface::Fascia});
        // Both sides, so the box reads from any angle.
        mesh.triangles.push_back({{a, c, b}, n * -1.0, Surface::Fascia});
        mesh.triangles.push_back({{a, d, c}, n * -1.0, Surface::Fascia});
    };
    auto at = [](Vec2 p, double z) { return Vec3{p.x, p.y, z}; };

    // Fascia and soffit along an edge loop. Eave soffits close the underside of
    // the overhang back to the wall (`inner`, the same loop moved in), level
    // across; rake soffits run up under the rake, parallel to the roof.
    auto edgeTrim = [&](const Polygon &e, const Polygon *inner, bool eaveLine) {
        if (e.size() < 3)
            return;
        const bool ccw = signedArea(e) > 0;
        for (size_t i = 0; i < e.size(); ++i) {
            const Vec2 a = e[i], b = e[(i + 1) % e.size()];
            const double len = distance(a, b);
            if (len < 1.0)
                continue;
            const Vec2 dir = (b - a) * (1.0 / len);
            Vec2 inUnit = dir.perpendicular();
            if (!ccw)
                inUnit = inUnit * -1.0;
            const Vec2 inward = inUnit * 2.0;
            const bool rake = eaveLine && isRake[i];
            // Where a return detail takes over the ends of a rake.
            const Corner *ka = eaveLine ? cornerAt(i) : nullptr;
            const Corner *kb = eaveLine ? cornerAt((i + 1) % e.size()) : nullptr;
            const double skipA = rake && ka ? ka->len : 0, skipB = rake && kb ? kb->len : 0;
            const int steps = std::clamp(int(len / 150.0), 1, 256);
            auto zAt = [&](double t) {
                // A hair in from the ends, so a corner takes this edge's height.
                const double d = std::clamp(t * len, 3.0, std::max(3.0, len - 3.0));
                return heightAt(a + dir * d + inward);
            };
            // Split the edge where the return details start and stop, so their
            // edges line up with the fascia.
            std::vector<double> ts;
            for (int k = 0; k <= steps; ++k)
                ts.push_back(double(k) / steps);
            for (double d : {skipA, len - skipB})
                if (d > 1 && d < len - 1)
                    ts.push_back(d / len);
            std::sort(ts.begin(), ts.end());
            for (size_t k = 1; k < ts.size(); ++k) {
                const double t0 = ts[k - 1], t1 = ts[k];
                if (t1 - t0 < 1e-6)
                    continue;
                const Vec2 p0 = a + (b - a) * t0, p1 = a + (b - a) * t1;
                const double z0 = zAt(t0), z1 = zAt(t1);
                if (z0 < -1e17 || z1 < -1e17)
                    continue;
                const double mid = (t0 + t1) / 2 * len;
                const bool inA = mid < skipA, inB = mid > len - skipB;
                {
                    const Vec3 A{p0.x, p0.y, z0 - kFascia}, B{p1.x, p1.y, z1 - kFascia}, C{p1.x, p1.y, z1}, D{p0.x, p0.y, z0};
                    const Vec3 n = normalize(cross(B - A, D - A));
                    mesh.triangles.push_back({{A, B, C}, n, Surface::Fascia});
                    mesh.triangles.push_back({{A, C, D}, n, Surface::Fascia});
                }
                if (!inner || inA || inB)
                    continue;
                Vec2 q0, q1;
                if (rake) {
                    // Straight in from the rake, at the rake's height: parallel to the roof.
                    q0 = p0 + inUnit * o;
                    q1 = p1 + inUnit * o;
                } else {
                    const Vec2 ia = (*inner)[i], ib = (*inner)[(i + 1) % inner->size()];
                    q0 = ia + (ib - ia) * t0;
                    q1 = ia + (ib - ia) * t1;
                }
                const Vec3 A{p0.x, p0.y, z0 - kFascia}, B{p1.x, p1.y, z1 - kFascia};
                const Vec3 Ev{q1.x, q1.y, z1 - kFascia}, F{q0.x, q0.y, z0 - kFascia};
                mesh.triangles.push_back({{A, F, Ev}, {0, 0, -1}, Surface::Fascia});
                mesh.triangles.push_back({{A, Ev, B}, {0, 0, -1}, Surface::Fascia});
            }
        }
    };
    if (E.size() >= 3) {
        const Polygon inner = roof.overhang > 10 && !roof.simplified ? offsetOutward(E, -roof.overhang) : Polygon{};
        edgeTrim(E, inner.size() == E.size() ? &inner : nullptr, true);

        for (const Corner &k : corners) {
            const double zb = k.zE - kFascia;  // underside of the eave box
            const Vec2 C = k.c, R = C + k.r * o, W = inner.size() == E.size() ? inner[k.vertex] : C + k.r * o + k.e * o;
            const Vec2 RL = C + k.r * k.len, WL = W + k.r * (k.len - o);
            const double zRake = k.zE + k.k * k.len;  // top of the rake where the detail ends
            // The eave soffit runs out to the rake: fill the corner beside the rake.
            mesh.triangles.push_back({{at(C, zb), at(W, zb), at(R, zb)}, {0, 0, -1}, Surface::Fascia});
            if (roof.eaveReturn == EaveReturn::Flush) {
                // Under the rake board at the corner, down to the eave soffit,
                // and squared off across at the gable wall.
                quad(at(C, zb), at(R, zb), at(R, zRake - kFascia), at(C, zb));
                quad(at(R, zb), at(W, zb), at(W, zRake - kFascia), at(R, zRake - kFascia));
                continue;
            }
            // A box out past the gable wall: level underneath, flush with the rake.
            mesh.triangles.push_back({{at(R, zb), at(W, zb), at(WL, zb)}, {0, 0, -1}, Surface::Fascia});
            mesh.triangles.push_back({{at(R, zb), at(WL, zb), at(RL, zb)}, {0, 0, -1}, Surface::Fascia});
            if (roof.eaveReturn == EaveReturn::BirdBox) {
                quad(at(C, zb), at(RL, zb), at(RL, zRake - kFascia), at(C, zb));
                quad(at(RL, zb), at(WL, zb), at(WL, zRake - kFascia), at(RL, zRake - kFascia));
                continue;
            }
            // Hip return: the eave box stands out past the rake board, with
            // fascia all round and its own little hip roof that runs up under
            // the rake.
            const double x = 150.0;  // out past the rake
            auto P = [&](double along, double in) { return C + k.r * along + k.e * in; };
            const Vec2 F0 = P(0, -x), F1 = P(k.len, -x);
            mesh.triangles.push_back({{at(F0, zb), at(C, zb), at(RL, zb)}, {0, 0, -1}, Surface::Fascia});
            mesh.triangles.push_back({{at(F0, zb), at(RL, zb), at(F1, zb)}, {0, 0, -1}, Surface::Fascia});
            quad(at(F0, zb), at(C, zb), at(C, k.zE), at(F0, k.zE));      // front, the eave fascia carried on
            quad(at(F0, zb), at(F1, zb), at(F1, k.zE), at(F0, k.zE));    // outside
            quad(at(F1, zb), at(WL, zb), at(WL, k.zE), at(F1, k.zE));    // back
            const double w = o + x, d = std::min(w, k.len) / 2;  // hip run
            auto Z = [&](double along, double in) {
                return k.zE + k.k * std::max(0.0, std::min({along, in + x, k.len - along}));
            };
            struct V { double al, in; };
            const double ridgeIn = -x + std::min(d, w);
            const std::vector<std::array<V, 3>> tris = {
                {V{0, -x}, V{0, o}, V{d, ridgeIn}},                  // front
                {V{0, o}, V{d, o}, V{d, ridgeIn}},
                {V{0, -x}, V{d, ridgeIn}, V{k.len - d, ridgeIn}},     // outside
                {V{0, -x}, V{k.len - d, ridgeIn}, V{k.len, -x}},
                {V{k.len, -x}, V{k.len - d, ridgeIn}, V{k.len, o}},   // back
                {V{k.len - d, ridgeIn}, V{k.len - d, o}, V{k.len, o}},
                {V{d, ridgeIn}, V{d, o}, V{k.len - d, o}},            // top, against the wall
                {V{d, ridgeIn}, V{k.len - d, o}, V{k.len - d, ridgeIn}},
            };
            for (const auto &t : tris) {
                Vec3 pts[3];
                for (int j = 0; j < 3; ++j) {
                    const Vec2 p = P(t[size_t(j)].al, t[size_t(j)].in);
                    pts[j] = at(p, Z(t[size_t(j)].al, std::min(t[size_t(j)].in, ridgeIn)));
                }
                const Vec3 cr = cross(pts[1] - pts[0], pts[2] - pts[0]);
                if (std::abs(cr.x) + std::abs(cr.y) + std::abs(cr.z) < 1.0)
                    continue;
                Vec3 n = normalize(cr);
                if (n.z < 0) {
                    std::swap(pts[1], pts[2]);
                    n = n * -1.0;
                }
                mesh.triangles.push_back({{pts[0], pts[1], pts[2]}, n, Surface::Roof});
            }
        }
    }
    for (const Polygon &c : roof.customOutlines)
        edgeTrim(c, nullptr, false);
    for (const RoofModel::ChimneyModel &c : roof.chimneys) {
        const unsigned brick = 0x8a4b3a;
        const Polygon &o = c.outline;
        auto tri = [&](Vec3 a, Vec3 b, Vec3 d) {
            Triangle t{{a, b, d}, normalize(cross(b - a, d - a)), Surface::Concrete};
            t.color = brick;
            mesh.triangles.push_back(t);
        };
        for (size_t i = 0; i < o.size(); ++i) {
            const Vec2 a = o[i], b = o[(i + 1) % o.size()];
            tri({a.x, a.y, c.zBottom}, {b.x, b.y, c.zBottom}, {b.x, b.y, c.zTop});
            tri({a.x, a.y, c.zBottom}, {b.x, b.y, c.zTop}, {a.x, a.y, c.zTop});
        }
        // A cap stepping out a little all round.
        const Vec2 mid = centroid(o);
        Polygon cap;
        for (Vec2 v : o)
            cap.push_back(mid + (v - mid) * 1.12);
        const double z1 = c.zTop + units::inches(4);
        for (size_t i = 0; i < cap.size(); ++i) {
            const Vec2 a = cap[i], b = cap[(i + 1) % cap.size()];
            const Vec3 A{a.x, a.y, c.zTop}, B{b.x, b.y, c.zTop}, C{b.x, b.y, z1}, D{a.x, a.y, z1};
            mesh.triangles.push_back({{A, B, C}, normalize(cross(B - A, C - A)), Surface::Concrete});
            mesh.triangles.push_back({{A, C, D}, normalize(cross(B - A, C - A)), Surface::Concrete});
        }
        for (size_t i = 1; i + 1 < cap.size(); ++i) {
            mesh.triangles.push_back({{Vec3{cap[0].x, cap[0].y, z1}, Vec3{cap[i].x, cap[i].y, z1}, Vec3{cap[i + 1].x, cap[i + 1].y, z1}}, {0, 0, 1}, Surface::Concrete});
            mesh.triangles.push_back({{Vec3{cap[0].x, cap[0].y, c.zTop}, Vec3{cap[i + 1].x, cap[i + 1].y, c.zTop}, Vec3{cap[i].x, cap[i].y, c.zTop}}, {0, 0, -1}, Surface::Concrete});
        }
    }
    for (const RoofModel::DormerModel &d : roof.dormers) {
        edgeTrim(d.eaves, nullptr, false);
        for (const auto &t : d.walls)
            sidedFace(t);
        for (const Triangle &t : d.parts)
            mesh.triangles.push_back(t);
    }
    addGuttersToMesh(roof, mesh);
}

double roofMemberSpacing(RoofFraming framing)
{
    return framing == RoofFraming::Rafters ? 406.4 : 609.6;
}

QString rafterSize(double run)
{
    const double ft = run / 304.8;
    if (ft <= 12)
        return QStringLiteral("2x6");
    if (ft <= 16)
        return QStringLiteral("2x8");
    if (ft <= 19)
        return QStringLiteral("2x10");
    return QStringLiteral("2x12");
}

QString rafterSize(const Project &p, double run)
{
    const QString s = rafterSizeFor(p, run);
    return s.isEmpty() ? QStringLiteral("2x12") : s;
}

namespace {
// A face edge along its slope that lies on the eave line: a rake, with the
// gable wall `overhang` in from it.
bool onEaveLine(const RoofModel &roof, Vec2 p)
{
    const Polygon &e = roof.eaves;
    for (size_t i = 0; i < e.size(); ++i)
        if (distance(closestPointOnSegment(p, e[i], e[(i + 1) % e.size()]), p) < 2.0)
            return true;
    return false;
}
// The rake edge of a face at across == `at`, if there is one.
bool rakeAt(const RoofModel &roof, const RoofFace &f, Vec2 across, double at, Vec2 &a, Vec2 &b)
{
    const size_t n = f.outline.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec2 p{f.outline[i].x, f.outline[i].y}, q{f.outline[(i + 1) % n].x, f.outline[(i + 1) % n].y};
        if (distance(p, q) < 100 || std::abs(dot(p, across) - at) > 1.0 || std::abs(dot(q, across) - at) > 1.0)
            continue;
        if (onEaveLine(roof, (p + q) * 0.5) && onEaveLine(roof, p * 0.25 + q * 0.75)) {
            a = p, b = q;
            return true;
        }
    }
    return false;
}

// The step rakes are sampled in short pieces along the higher roof's edge:
// join the pieces that follow on from each other into runs.
std::vector<std::vector<std::array<Vec3, 4>>> stepChains(const RoofModel &roof)
{
    std::vector<std::vector<std::array<Vec3, 4>>> chains;
    auto flat = [](const Vec3 &v) { return Vec2{v.x, v.y}; };
    for (const auto &piece : roof.stepRakes) {
        bool joined = false;
        for (auto &c : chains) {
            const Vec2 u0 = (flat(c.back()[1]) - flat(c.back()[0])).normalized();
            const Vec2 u1 = (flat(piece[1]) - flat(piece[0])).normalized();
            if (distance(flat(c.back()[1]), flat(piece[0])) < 2.0 && dot(u0, u1) > 0.999) {
                c.push_back(piece);
                joined = true;
                break;
            }
        }
        if (!joined)
            chains.push_back({piece});
    }
    return chains;
}

// The band between a higher roof's wall face (w0-w1) and its edge out over
// the lower roof (e0-e1).
struct StepBand {
    Vec2 e0, e1, w0, w1;
};
std::vector<StepBand> stepBands(const RoofModel &roof)
{
    std::vector<StepBand> out;
    for (const auto &c : stepChains(roof)) {
        const auto &f = c.front(), &l = c.back();
        out.push_back({{f[0].x, f[0].y}, {l[1].x, l[1].y}, {f[3].x, f[3].y}, {l[2].x, l[2].y}});
    }
    return out;
}

// How a face's edge at across == `at` meets a step band, if it does: 1 when
// the face is the higher roof (the band's wall face is inside the face), 2
// when it is the lower roof beyond the band. `wall` is the across position
// of the wall face.
int stepSide(const RoofFace &f, const std::vector<StepBand> &bands, Vec2 d, Vec2 across, double at, double lo, double hi,
             double &wall)
{
    const size_t n = f.outline.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec2 p{f.outline[i].x, f.outline[i].y}, q{f.outline[(i + 1) % n].x, f.outline[(i + 1) % n].y};
        if (distance(p, q) < 100 || std::abs(dot(p, across) - at) > 1.0 || std::abs(dot(q, across) - at) > 1.0)
            continue;
        const double f0 = std::min(dot(p, d), dot(q, d)), f1 = std::max(dot(p, d), dot(q, d));
        for (const StepBand &b : bands) {
            if (std::abs(dot((b.e1 - b.e0).normalized(), across)) > 0.01 || std::abs(dot(b.e0, across) - at) > 2.0)
                continue;
            const double b0 = std::min(dot(b.e0, d), dot(b.e1, d)), b1 = std::max(dot(b.e0, d), dot(b.e1, d));
            // Touching or overlapping along the edge: the lower roof's piece
            // below the higher one's ridge can stop just short of the step.
            if (std::max(f0, b0) - std::min(f1, b1) > units::feet(1))
                continue;
            wall = dot(b.w0, across);
            return wall > lo + 1.0 && wall < hi - 1.0 ? 1 : 2;
        }
    }
    return 0;
}

// A face that lies wholly in a step band: the lower roof carried on under the
// higher one's overhang. No members are laid out on it.
bool inStepBand(const RoofFace &f, const std::vector<StepBand> &bands)
{
    for (const StepBand &b : bands) {
        const Vec2 u = (b.e1 - b.e0).normalized();
        const Vec2 out = u.perpendicular();
        const double s0 = std::min(dot(b.w0, out), dot(b.e0, out)) - 2.0, s1 = std::max(dot(b.w0, out), dot(b.e0, out)) + 2.0;
        const double a0 = std::min(dot(b.e0, u), dot(b.e1, u)) - 2.0, a1 = std::max(dot(b.e0, u), dot(b.e1, u)) + 2.0;
        bool inside = true;
        for (const Vec3 &v : f.outline) {
            const Vec2 q{v.x, v.y};
            if (dot(q, out) < s0 || dot(q, out) > s1 || dot(q, u) < a0 || dot(q, u) > a1)
                inside = false;
        }
        if (inside)
            return true;
    }
    return false;
}
} // namespace

double RoofMember::zAt(Vec2 p) const
{
    const Vec2 d = a - b;
    const double l2 = dot(d, d);
    if (l2 < 1e-9)
        return za;
    return zb + (za - zb) * (dot(p - b, d) / l2);
}

std::vector<RoofRake> roofStepRakes(const RoofModel &roof)
{
    std::vector<RoofRake> out;
    if (roof.overhang < 50 || roof.simplified)
        return out;
    for (const auto &c : stepChains(roof)) {
        // Split where the edge turns from rising to falling (over a ridge).
        size_t from = 0;
        int dir = 0;
        auto addRun = [&](size_t i0, size_t i1) {  // pieces i0..i1 inclusive
            const auto &f = c[i0], &l = c[i1];
            const bool rising = l[1].z >= f[0].z;
            const Vec2 eLo = rising ? Vec2{f[0].x, f[0].y} : Vec2{l[1].x, l[1].y};
            const Vec2 eHi = rising ? Vec2{l[1].x, l[1].y} : Vec2{f[0].x, f[0].y};
            const Vec2 wLo = rising ? Vec2{f[3].x, f[3].y} : Vec2{l[2].x, l[2].y};
            const Vec2 wHi = rising ? Vec2{l[2].x, l[2].y} : Vec2{f[3].x, f[3].y};
            out.push_back({eLo, eHi, wLo, wHi});
        };
        for (size_t i = 0; i < c.size(); ++i) {
            const double dz = c[i][1].z - c[i][0].z;
            const int di = dz > 1.0 ? 1 : dz < -1.0 ? -1 : 0;
            if (di == 0)
                continue;
            if (dir != 0 && di != dir) {
                addRun(from, i - 1);
                from = i;
            }
            dir = di;
        }
        addRun(from, c.size() - 1);
    }
    return out;
}

std::vector<RoofRake> roofRakes(const RoofModel &roof)
{
    std::vector<RoofRake> out;
    if (roof.overhang < 50 || roof.simplified)
        return out;
    for (const RoofFace &f : roof.faces) {
        Vec2 g{f.plane.a, f.plane.b};
        if (g.length() < 1e-6 || f.outline.size() < 3)
            continue;
        const Vec2 d = g * (1.0 / g.length());
        const Vec2 across = d.perpendicular();
        double lo = 1e18, hi = -1e18;
        for (const Vec3 &v : f.outline) {
            lo = std::min(lo, v.x * across.x + v.y * across.y);
            hi = std::max(hi, v.x * across.x + v.y * across.y);
        }
        for (int side = 0; side < 2; ++side) {
            Vec2 a, b;
            if (!rakeAt(roof, f, across, side ? hi : lo, a, b))
                continue;
            if (dot(b - a, d) < 0)
                std::swap(a, b);  // a low, b high
            const Vec2 in = across * (side ? -roof.overhang : roof.overhang);
            out.push_back({a, b, a + in, b + in});
        }
    }
    return out;
}

double EaveReturnFrame::Piece::length() const
{
    const Vec3 d = b - a;
    return std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
}

std::vector<EaveReturnFrame> eaveReturnFraming(const RoofModel &roof, EaveReturn kind)
{
    std::vector<EaveReturnFrame> out;
    if (kind == EaveReturn::Flush)
        return out;
    const double o = roof.overhang, t = units::inches(1.5), half = t / 2;
    const double sheathing = units::inches(0.5), nailer = units::inches(3.5);
    auto top = [&](Vec2 v, double fallback) {
        double z = 0;
        return roofHeightAt(roof, v, z) ? z - sheathing : fallback;
    };
    for (const RoofRake &rk : roofRakes(roof)) {
        const double rakeLen = distance(rk.lowOut, rk.highOut);
        if (rakeLen < 3 * o)
            continue;
        EaveReturnFrame f;
        const Vec2 C = rk.lowOut, r = (rk.highOut - rk.lowOut).normalized(), e = (rk.lowIn - rk.lowOut).normalized();
        const double zE = top(C + r * 5.0 + e * 5.0, roof.wallTop);
        const double k = (top(C + r * o + e * 5.0, zE) - zE) / o;
        const double len = std::min(std::max(2.0 * o, 450.0), rakeLen);
        auto P = [&](double along, double in) { return C + r * along + e * in; };
        auto V = [&](Vec2 q, double z) { return Vec3{q.x, q.y, z}; };
        auto add = [&](Vec3 a, Vec3 b, double hw, double depth, const char *part) {
            f.pieces.push_back({a, b, hw, depth, QString::fromLatin1(part)});
        };
        const double fasciaDepth = units::inches(5.5);
        const double zb = zE - fasciaDepth;  // underside of the box
        if (kind == EaveReturn::BirdBox) {
            const double in0 = half, in1 = o - half;
            // The eave sub-fascia carried out to the rake edge.
            add(V(P(half, 0), zE), V(P(half, o), zE), half, fasciaDepth, "Sub-fascia");
            // Soffit nailers, level: along the rake edge and against the gable wall.
            add(V(P(t, in0), zb + t), V(P(len, in0), zb + t), half, t, "Soffit nailer");
            add(V(P(t, in1), zb + t), V(P(len, in1), zb + t), half, t, "Soffit nailer");
            // Blocking across at 16", and a closing block at the top end.
            for (double al = units::inches(16); al < len - t; al += units::inches(16))
                add(V(P(al, t), zb + nailer), V(P(al, o - t), zb + nailer), half, nailer, "Blocking");
            add(V(P(len - half, t), zb + nailer), V(P(len - half, o - t), zb + nailer), half, nailer, "Blocking");
            // Short posts from the nailer up to the barge rafter at each end of the box.
            for (double al : {t * 1.5, len - t * 1.5}) {
                const double zTop = std::min(top(P(al, in0), zE + k * al), zE + k * al) - units::inches(3.5);
                if (zTop > zb + t + 20)
                    add(V(P(al - half, in0), zTop), V(P(al + half, in0), zTop), half, zTop - (zb + t), "Blocking");
            }
        } else {
            // Hip return: out past the rake by `x`, a hip roof against the gable wall.
            const double x = 150.0, w = o + x, d = std::min(w, len) / 2;
            auto Z = [&](double along, double in) { return zE + k * std::max(0.0, std::min({along, in + x, len - along})); };
            const double inF = -x + half;
            // Sub-fascia round the box: front, outside and back.
            add(V(P(half, inF), zE), V(P(half, o), zE), half, fasciaDepth, "Sub-fascia");
            add(V(P(0, inF), zE), V(P(len, inF), zE), half, fasciaDepth, "Sub-fascia");
            add(V(P(len - half, inF), zE), V(P(len - half, o), zE), half, fasciaDepth, "Sub-fascia");
            // Ledger on the gable wall face, under the rafters' high ends.
            add(V(P(t, o - half), Z(len / 2, o) - nailer), V(P(len - t, o - half), Z(len / 2, o) - nailer), half, nailer,
                "Ledger");
            // Hip rafters from the outside corners up to the ridge.
            const double ridgeIn = -x + d;
            const Vec2 h0 = P(d, ridgeIn), h1 = P(len - d, ridgeIn);
            add(V(P(0, -x), zE), V(h0, Z(d, ridgeIn)), half, nailer, "Hip rafter");
            add(V(P(len, -x), zE), V(h1, Z(len - d, ridgeIn)), half, nailer, "Hip rafter");
            // The ridge from the hips back to the ledger.
            const Vec2 mid = P(len / 2, ridgeIn);
            if (distance(h0, h1) > 10)
                add(V(h0, Z(d, ridgeIn)), V(h1, Z(len - d, ridgeIn)), half, nailer, "Ridge");
            if (o - ridgeIn > t)
                add(V(mid, Z(len / 2, ridgeIn)), V(P(len / 2, o - t), Z(len / 2, o)), half, nailer, "Ridge");
            // Jacks at 16": on the outside face from the fascia up to a hip or the
            // ridge, and on the end faces from the fascia up to a hip.
            const double sp = units::inches(16);
            for (double al = sp; al < len - t; al += sp) {
                const double up = std::min({al, len - al, w});
                if (up < t)
                    continue;
                add(V(P(al, -x), zE), V(P(al, -x + up), Z(al, -x + up)), half, nailer, "Jack rafter");
            }
            for (double in = -x + sp; in < o - t; in += sp) {
                const double run = std::min(in + x, d);
                if (run < t)
                    continue;
                add(V(P(0, in), zE), V(P(run, in), Z(run, in)), half, nailer, "Jack rafter");
                add(V(P(len, in), zE), V(P(len - run, in), Z(len - run, in)), half, nailer, "Jack rafter");
            }
        }
        out.push_back(std::move(f));
    }
    return out;
}

std::vector<RoofMember> roofMembers(const RoofModel &roof, RoofFraming framing)
{
    const double spacing = roofMemberSpacing(framing);
    // Flat roofs: joists across the short way of the eave line.
    double minX = 1e18, maxX = -1e18, minY = 1e18, maxY = -1e18;
    for (Vec2 v : roof.eaves) {
        minX = std::min(minX, v.x);
        maxX = std::max(maxX, v.x);
        minY = std::min(minY, v.y);
        maxY = std::max(maxY, v.y);
    }
    const Vec2 flatDir = (maxX - minX) >= (maxY - minY) ? Vec2{0, 1} : Vec2{1, 0};
    // Each face is clipped on its own; a plane split into several pieces gives
    // pieces of one member, joined up again below by plane and grid line.
    struct Run {
        long pa, pb, pc, line;
        double t0, t1;
        Vec2 origin, d;
        double slope;
        RoofPlane plane;
    };
    std::vector<Run> runs;
    const std::vector<StepBand> bands = roof.overhang > 50 ? stepBands(roof) : std::vector<StepBand>{};
    const double half = units::inches(0.75);
    // A gable's rakes: the end members sit flush with the outside of the
    // gable walls, the rest on a grid from there; the overhang beyond is
    // carried by lookouts (see roofRakes).
    // A step (a higher roof's gable end over a lower roof beside it) is
    // laid out like a rake on the higher roof: its end truss flush with
    // the wall face and nothing out in the overhang. The lower roof runs
    // on under the overhang to that wall, with its first truss right
    // beside the higher roof's end truss.
    struct FaceInfo {
        const RoofFace *f = nullptr;
        Vec2 d, across;
        double slope = 0, lo = 0, hi = 0;
        int stepLo = 0, stepHi = 0;   // see stepSide
        double wallLo = 0, wallHi = 0;  // the wall face at a step, or `overhang` in from a rake
        bool rakeLo = false, rakeHi = false;
        long pa = 0, pb = 0, pc = 0;
        size_t group = 0;
    };
    std::vector<FaceInfo> infos;
    for (const RoofFace &f : roof.faces) {
        if (f.outline.size() < 3 || inStepBand(f, bands))
            continue;
        FaceInfo fi;
        fi.f = &f;
        Vec2 g{f.plane.a, f.plane.b};  // uphill
        fi.slope = g.length();
        fi.d = fi.slope > 1e-6 ? g * (1.0 / fi.slope) : flatDir;
        // The grid runs across the members; give it one sign whichever way the face slopes.
        fi.across = fi.d.perpendicular();
        if (fi.across.x < -1e-9 || (std::abs(fi.across.x) <= 1e-9 && fi.across.y < 0))
            fi.across = fi.across * -1.0;
        fi.lo = 1e18, fi.hi = -1e18;
        for (const Vec3 &v : f.outline) {
            const double s = v.x * fi.across.x + v.y * fi.across.y;
            fi.lo = std::min(fi.lo, s);
            fi.hi = std::max(fi.hi, s);
        }
        Vec2 ra, rb;
        if (!bands.empty()) {
            fi.stepLo = stepSide(f, bands, fi.d, fi.across, fi.lo, fi.lo, fi.hi, fi.wallLo);
            fi.stepHi = stepSide(f, bands, fi.d, fi.across, fi.hi, fi.lo, fi.hi, fi.wallHi);
        }
        if (fi.stepLo == 1)
            fi.rakeLo = true;
        else if (fi.stepLo == 0 && roof.overhang > 50 && rakeAt(roof, f, fi.across, fi.lo, ra, rb))
            fi.rakeLo = true, fi.wallLo = fi.lo + roof.overhang;
        if (fi.stepHi == 1)
            fi.rakeHi = true;
        else if (fi.stepHi == 0 && roof.overhang > 50 && rakeAt(roof, f, fi.across, fi.hi, ra, rb))
            fi.rakeHi = true, fi.wallHi = fi.hi - roof.overhang;
        fi.pa = std::lround(f.plane.a * 1e4), fi.pb = std::lround(f.plane.b * 1e4), fi.pc = std::lround(f.plane.c);
        infos.push_back(fi);
    }
    // The pieces of one roof plane share one grid, laid out from the ends of
    // the whole plane, so a face split by a dormer, a ridge or a valley on
    // the other side does not start a layout of its own. Where two blocks
    // meet the plane is cut: at a step, and at a line straight up the slope
    // from the eaves (where one block's gable end meets the other's roof).
    // The roof beyond is the other block's, with its own layout.
    auto sameAxis = [](Vec2 u, Vec2 v) { return std::abs(u.x * v.y - u.y * v.x) < 1e-3 && dot(u, v) > 0; };
    std::vector<std::pair<Vec2, double>> cuts;  // across axis, position
    for (const FaceInfo &fi : infos) {
        if (fi.stepLo)
            cuts.push_back({fi.across, fi.lo});
        if (fi.stepHi)
            cuts.push_back({fi.across, fi.hi});
    }
    for (const auto &[la, lb] : roof.lines) {
        if (distance(la, lb) < 100 || (!onEaveLine(roof, la) && !onEaveLine(roof, lb)))
            continue;
        const Vec2 u = (lb - la).normalized();
        for (const FaceInfo &fi : infos) {
            if (std::abs(dot(u, fi.across)) > 1e-3)
                continue;
            // Only along an edge of this face: not a ridge out on another part of the roof.
            const double at = dot(la, fi.across), l0 = std::min(dot(la, u), dot(lb, u)), l1 = std::max(dot(la, u), dot(lb, u));
            const std::vector<Vec3> &o = fi.f->outline;
            for (size_t k = 0; k < o.size(); ++k) {
                const Vec2 p{o[k].x, o[k].y}, q{o[(k + 1) % o.size()].x, o[(k + 1) % o.size()].y};
                if (std::abs(dot(p, fi.across) - at) > 2.0 || std::abs(dot(q, fi.across) - at) > 2.0)
                    continue;
                if (std::min(l1, std::max(dot(p, u), dot(q, u))) - std::max(l0, std::min(dot(p, u), dot(q, u))) > 100.0) {
                    cuts.push_back({fi.across, at});
                    break;
                }
            }
        }
    }
    // Where a block's end member stands: the wall face at each rake and step,
    // by across axis and the position of the roof edge.
    struct Stop {
        Vec2 across;
        double edge, wall;
    };
    std::vector<Stop> stops;
    for (const FaceInfo &fi : infos) {
        if (fi.rakeLo || fi.stepLo == 2)
            stops.push_back({fi.across, fi.lo, fi.wallLo});
        if (fi.rakeHi || fi.stepHi == 2)
            stops.push_back({fi.across, fi.hi, fi.wallHi});
    }
    std::vector<size_t> parent(infos.size());
    for (size_t i = 0; i < infos.size(); ++i) {
        parent[i] = i;
        const FaceInfo &A = infos[i];
        for (size_t j = 0; j < i; ++j) {
            const FaceInfo &B = infos[j];
            if (A.pa != B.pa || A.pb != B.pb || std::abs(A.pc - B.pc) > 1)
                continue;
            bool cut = false;
            for (const auto &[axis, at] : cuts)
                if (sameAxis(axis, A.across) &&
                    ((A.hi <= at + 2.0 && B.lo >= at - 2.0) || (B.hi <= at + 2.0 && A.lo >= at - 2.0)))
                    cut = true;
            if (!cut) {
                parent[i] = parent[j];
                break;
            }
        }
    }
    auto root = [&](size_t i) { return parent[i]; };
    struct Group {
        double lo = 1e18, hi = -1e18;
        int endLo = 0, endHi = 0;  // 1: an end member flush with the wall; 2: a first member beside a wall beyond
        double wallLo = 0, wallHi = 0;
        std::vector<double> grid;
    };
    std::map<size_t, Group> groups;
    for (size_t i = 0; i < infos.size(); ++i) {
        const size_t r = root(i);
        if (groups.count(r))
            continue;
        Group &gr = groups[r];
        const Vec2 across = infos[i].across;
        for (size_t j = 0; j < infos.size(); ++j)
            if (root(j) == r)
                gr.lo = std::min(gr.lo, infos[j].lo), gr.hi = std::max(gr.hi, infos[j].hi);
        for (size_t j = 0; j < infos.size(); ++j) {
            const FaceInfo &fi = infos[j];
            if (root(j) != r)
                continue;
            if (fi.rakeLo && std::abs(fi.lo - gr.lo) < 2.0)
                gr.endLo = 1, gr.wallLo = fi.wallLo;
            if (fi.rakeHi && std::abs(fi.hi - gr.hi) < 2.0)
                gr.endHi = 1, gr.wallHi = fi.wallHi;
        }
        // An end at a cut with no rake of its own: the other block's wall stands
        // there. Inside this plane, its end member is flush with that wall;
        // beyond it, this block's first member goes right beside it.
        for (const Stop &st : stops) {
            if (!sameAxis(st.across, across))
                continue;
            if (!gr.endLo && std::abs(st.edge - gr.lo) < 2.0)
                gr.endLo = st.wall > gr.lo + 1.0 ? 1 : 2, gr.wallLo = st.wall;
            if (!gr.endHi && std::abs(st.edge - gr.hi) < 2.0)
                gr.endHi = st.wall < gr.hi - 1.0 ? 1 : 2, gr.wallHi = st.wall;
        }
        const bool rakeLo = gr.endLo == 1, rakeHi = gr.endHi == 1;
        const double lo = gr.lo, hi = gr.hi;
        const double from = rakeLo ? gr.wallLo + half : lo, to = rakeHi ? gr.wallHi - half : hi;
        std::vector<double> &grid = gr.grid;
        if (rakeLo || rakeHi) {
            // Layout from the outside face of the gable wall: an end truss
            // flush with it, then one every `spacing` measured from that face
            // (not from the truss centre, and not added up step by step), and
            // the last bay short if the length is not a multiple of it.
            const double gap = units::inches(1);
            if (rakeLo) {
                const double face = from - half;
                grid.push_back(from);
                for (long k = 1; face + double(k) * spacing < to - (rakeHi ? gap : 1.0); ++k)
                    grid.push_back(face + double(k) * spacing);
                if (rakeHi)
                    grid.push_back(to);
            } else {
                const double face = to + half;
                grid.push_back(to);
                for (long k = 1; face - double(k) * spacing > lo + 1.0; ++k)
                    grid.push_back(face - double(k) * spacing);
            }
        } else {
            for (long k = long(std::ceil((lo + 1.0) / spacing)); k * spacing < hi - 1.0; ++k)
                grid.push_back(k * spacing);
        }
    }
    for (size_t fiIndex = 0; fiIndex < infos.size(); ++fiIndex) {
        const FaceInfo &fi = infos[fiIndex];
        const RoofFace &f = *fi.f;
        const Vec2 d = fi.d, across = fi.across;
        const Group &gr = groups[root(fiIndex)];
        std::vector<std::pair<double, double>> lines;  // across position, and where to clip the face there
        for (double g : gr.grid)
            lines.push_back({g, g});
        // The lower roof's first truss, beside the wall back under the
        // overhang: the face runs on under it, so clip at the face's edge.
        if (gr.endLo == 2 && std::abs(fi.lo - gr.lo) < 2.0)
            lines.push_back({gr.wallLo + half, fi.lo + 1.0});
        if (gr.endHi == 2 && std::abs(fi.hi - gr.hi) < 2.0)
            lines.push_back({gr.wallHi - half, fi.hi - 1.0});
        for (size_t li = 0; li < lines.size(); ++li) {
            const double s = lines[li].first, clipAt = lines[li].second;
            const long k = std::lround(s);
            // Clip the line {p : p.across == clipAt} to the convex face.
            const Vec2 origin = across * s, clipOrigin = across * clipAt;
            double t0 = 1e18, t1 = -1e18;
            const size_t n = f.outline.size();
            for (size_t i = 0; i < n; ++i) {
                const Vec2 p{f.outline[i].x, f.outline[i].y}, q{f.outline[(i + 1) % n].x, f.outline[(i + 1) % n].y};
                const double sp = dot(p, across) - clipAt, sq = dot(q, across) - clipAt;
                if ((sp < 0) == (sq < 0) && sp != 0 && sq != 0)
                    continue;
                const double denom = sp - sq;
                const Vec2 hit = std::abs(denom) < 1e-12 ? p : p + (q - p) * (sp / denom);
                const double t = dot(hit - clipOrigin, d);
                t0 = std::min(t0, t);
                t1 = std::max(t1, t);
            }
            if (t1 - t0 < 1.0)
                continue;
            runs.push_back({fi.pa, fi.pb, fi.pc, k, t0, t1, origin, d, fi.slope, f.plane});
        }
    }
    std::sort(runs.begin(), runs.end(), [](const Run &x, const Run &y) {
        return std::tie(x.pa, x.pb, x.pc, x.line, x.t0) < std::tie(y.pa, y.pb, y.pc, y.line, y.t0);
    });
    std::vector<RoofMember> out;
    auto addMember = [&](const Run &r) {
        if (r.t1 - r.t0 < 50.0)
            return;
        RoofMember m;
        m.a = r.origin + r.d * r.t1;
        m.b = r.origin + r.d * r.t0;
        m.length = (r.t1 - r.t0) * std::sqrt(1 + r.slope * r.slope);
        m.za = r.plane.at(m.a);
        m.zb = r.plane.at(m.b);
        out.push_back(m);
    };
    for (size_t i = 0; i < runs.size();) {
        Run cur = runs[i];
        size_t j = i + 1;
        while (j < runs.size() && runs[j].pa == cur.pa && runs[j].pb == cur.pb && std::abs(runs[j].pc - cur.pc) <= 1 &&
               runs[j].line == cur.line && runs[j].t0 <= cur.t1 + 5.0) {
            cur.t1 = std::max(cur.t1, runs[j].t1);
            ++j;
        }
        addMember(cur);
        i = j;
    }
    return out;
}

bool roofHeightAt(const RoofModel &roof, Vec2 p, double &z)
{
    bool found = false;
    for (const RoofFace &f : roof.faces) {
        Polygon poly;
        for (const Vec3 &v : f.outline)
            poly.push_back({v.x, v.y});
        if (containsPoint(poly, p)) {
            const double h = f.plane.at(p);
            z = found ? std::max(z, h) : h;
            found = true;
        }
    }
    if (found)
        return true;
    // A point right on a hip, valley or ridge can fall outside both faces it
    // touches by a rounding error. Take the faces it lies on the edge of.
    for (const RoofFace &f : roof.faces) {
        for (size_t i = 0; i < f.outline.size(); ++i) {
            const Vec2 a{f.outline[i].x, f.outline[i].y};
            const Vec2 b{f.outline[(i + 1) % f.outline.size()].x, f.outline[(i + 1) % f.outline.size()].y};
            if (distance(p, closestPointOnSegment(p, a, b)) < 0.5) {
                const double h = f.plane.at(p);
                z = found ? std::max(z, h) : h;
                found = true;
                break;
            }
        }
    }
    return found;
}

std::vector<RoofLineKind> roofLineKinds(const RoofModel &roof)
{
    std::vector<RoofLineKind> out;
    for (size_t i = 0; i < roof.lines.size(); ++i) {
        const auto &[a, b] = roof.lines[i];
        const double plan = distance(a, b);
        const double sloped = i < roof.lineLengths.size() ? roof.lineLengths[i] : plan;
        if (plan < 1.0 || sloped - plan < plan * 0.01) {
            out.push_back(RoofLineKind::Ridge);
            continue;
        }
        // A hip is a high point across the line, a valley a low point.
        const Vec2 m = (a + b) * 0.5, n = (b - a).normalized().perpendicular();
        double z0 = 0, z1 = 0, z2 = 0;
        const bool ok = roofHeightAt(roof, m + n * 150.0, z1) && roofHeightAt(roof, m - n * 150.0, z2) && roofHeightAt(roof, m, z0);
        out.push_back(ok && z1 + z2 > 2 * z0 + 1.0 ? RoofLineKind::Valley : RoofLineKind::Hip);
    }
    return out;
}

double RidgeCapRun::length() const
{
    const Vec3 d = b - a;
    return std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
}

std::vector<RidgeCapRun> ridgeCapRuns(const RoofModel &roof)
{
    std::vector<RidgeCapRun> out;
    if (!roof.valid() || roof.style == RoofStyle::Flat)
        return out;
    std::vector<Polygon> plans;
    for (const RoofFace &f : roof.faces) {
        Polygon poly;
        for (const Vec3 &v : f.outline)
            poly.push_back({v.x, v.y});
        plans.push_back(poly);
    }
    const std::vector<RoofLineKind> kinds = roofLineKinds(roof);
    const double probe = 60.0;  // mm either side of the line
    for (size_t i = 0; i < roof.lines.size() && i < kinds.size(); ++i) {
        if (kinds[i] == RoofLineKind::Valley)
            continue;
        const auto &[a, b] = roof.lines[i];
        if (distance(a, b) < 50.0)
            continue;
        const Vec2 m = (a + b) * 0.5, n = (b - a).normalized().perpendicular();
        double zLine = 0;
        if (!roofHeightAt(roof, m, zLine))
            continue;
        // The face on one side that meets the line (and is not hidden under another).
        auto sideFace = [&](double s, RoofPlane &plane) {
            const Vec2 q = m + n * (s * probe);
            double zTop = 0;
            if (!roofHeightAt(roof, q, zTop))
                return false;
            for (size_t fi = 0; fi < roof.faces.size(); ++fi) {
                const RoofPlane &pl = roof.faces[fi].plane;
                if (std::abs(pl.at(m) - zLine) > 10.0 || std::abs(pl.at(q) - zTop) > 1.0 || !containsPoint(plans[fi], q))
                    continue;
                plane = pl;
                // A peak: the face falls away from the line.
                return pl.at(q) < zLine - probe * 0.02;
            }
            return false;
        };
        RidgeCapRun run;
        if (!sideFace(1.0, run.left) || !sideFace(-1.0, run.right))
            continue;
        run.kind = kinds[i];
        run.a = {a.x, a.y, (run.left.at(a) + run.right.at(a)) / 2};
        run.b = {b.x, b.y, (run.left.at(b) + run.right.at(b)) / 2};
        out.push_back(run);
    }
    return out;
}

void addRidgeCapToMesh(const RoofModel &roof, Mesh &mesh, unsigned color)
{
    // Pre-cut cap shingles 12" wide, folded over the peak (6" down each
    // face) and laid one over the next at a 6 5/8" exposure: each piece's
    // butt stands proud of the one under it, and its corners are clipped.
    // Hips are capped from the eave up so the butts face down the slope.
    const double half = units::inches(6), exposure = units::inches(6.625), clip = units::inches(1.5);
    const double lo = units::inches(0.3), hi = units::inches(0.75), fold = units::inches(0.2);
    auto add = [&](Vec3 p0, Vec3 p1, Vec3 p2, Vec3 want) {
        Vec3 nrm = normalize(cross(p1 - p0, p2 - p0));
        if (nrm.x * want.x + nrm.y * want.y + nrm.z * want.z < 0) {
            std::swap(p1, p2);
            nrm = nrm * -1.0;
        }
        Triangle t{{p0, p1, p2}, nrm, Surface::Roof};
        t.color = color;
        t.finish = kRidgeCapFinish;
        mesh.triangles.push_back(t);
    };
    auto quad = [&](Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3, Vec3 want) {
        add(p0, p1, p2, want);
        add(p0, p2, p3, want);
    };
    for (RidgeCapRun r : ridgeCapRuns(roof)) {
        if (r.kind == RoofLineKind::Hip && r.b.z < r.a.z) {
            std::swap(r.a, r.b);
            std::swap(r.left, r.right);
        }
        const Vec2 a{r.a.x, r.a.y}, b{r.b.x, r.b.y};
        const double run = distance(a, b);
        const Vec2 d = (b - a).normalized(), n = d.perpendicular();
        const double rise = (r.b.z - r.a.z) / run;  // along the line, per mm of plan
        const double alongK = std::sqrt(1 + rise * rise);
        // Plan offset per mm measured down a face's slope, across the line.
        auto acrossK = [](const RoofPlane &pl, Vec2 u) {
            const double k = pl.a * u.x + pl.b * u.y;
            return 1 / std::sqrt(1 + k * k);
        };
        const double kl = acrossK(r.left, n), kr = acrossK(r.right, n * -1.0);
        // Across the cap: from the left edge over the crown to the right edge
        // (mm along the slope, + to the left), and how far back each point's
        // butt sits (the clipped corners).
        const double across[5] = {half, half - clip, 0, -(half - clip), -half};
        const double back[5] = {clip, 0, 0, 0, clip};
        // A point on the cap: `s` mm (plan) along the line, `w` across, `lift` above the roof.
        auto at = [&](double s, double w, double lift) {
            const Vec2 q = a + d * s;
            if (std::abs(w) < 1e-6)
                return Vec3{q.x, q.y, r.a.z + rise * s + lift + fold};
            const Vec2 p = w > 0 ? q + n * (w * kl) : q - n * (-w * kr);
            return Vec3{p.x, p.y, (w > 0 ? r.left : r.right).at(p) + lift};
        };
        const double step = exposure / alongK;
        const Vec3 up{0, 0, 1}, fwd{d.x, d.y, rise}, toLeft{n.x, n.y, 0};
        for (double s0 = 0; s0 < run - 1.0; s0 += step) {
            const double s1 = std::min(run, s0 + step);
            const bool first = s0 < 1.0;
            const double under = first ? 0 : lo;  // what the butt stands on
            Vec3 top0[5], top1[5], foot[5];
            for (int k = 0; k < 5; ++k) {
                const double sb = std::min(s1, s0 + back[k] / alongK);
                const double t = (sb - s0) / (s1 - s0 > 1 ? s1 - s0 : 1);
                top0[k] = at(sb, across[k], hi + (lo - hi) * t);
                top1[k] = at(s1, across[k], s1 >= run ? hi + (lo - hi) * (s1 - s0) / step : lo);
                foot[k] = at(sb, across[k], under);
            }
            for (int k = 0; k < 4; ++k) {
                quad(top0[k], top0[k + 1], top1[k + 1], top1[k], up);
                quad(foot[k], foot[k + 1], top0[k + 1], top0[k], fwd * -1.0);  // the butt
            }
            // Sides down to the field shingles, and the top end of the run.
            quad(at(s0 + back[0] / alongK, across[0], 0), at(s1, across[0], 0), top1[0], top0[0], toLeft);
            quad(at(s0 + back[4] / alongK, across[4], 0), top0[4], top1[4], at(s1, across[4], 0), toLeft * -1.0);
            if (s1 >= run)
                for (int k = 0; k < 4; ++k)
                    quad(at(run, across[k], 0), top1[k], top1[k + 1], at(run, across[k + 1], 0), fwd);
        }
    }
}

} // namespace hewn
