#include "roof.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hewn {

QString roofStyleName(RoofStyle s)
{
    return s == RoofStyle::Gable ? QStringLiteral("Gable") : QStringLiteral("Hip");
}

namespace {

constexpr double kMerge = 1.0;   // mm: points closer than this are the same corner
constexpr double kTie = 0.01;    // mm: roof heights closer than this are equal
constexpr double kFascia = 200;  // mm: depth of the fascia board along the eaves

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
std::vector<Unit> rectUnits(const Polygon &eaves, RoofStyle style, double z0, double s)
{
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
    if (style == RoofStyle::Hip) {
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
            ridgeX = w >= h;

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

RoofModel buildRoof(const Project &p)
{
    if (p.hasDemolition())
        return buildRoof(asBuilt(p));
    RoofModel m;
    if (!p.roof.enabled)
        return m;
    m.level = roofLevel(p);
    if (!m.level)
        return m;
    m.wallOutline = exteriorOutline(p, m.level);
    if (m.wallOutline.empty())
        return m;

    double thick = 0, wallHeight = 0;
    int count = 0;
    for (const Wall &w : p.walls())
        if (w.level == m.level && w.kind == WallKind::Exterior) {
            thick += w.thickness;
            wallHeight = std::max(wallHeight, w.height);
            ++count;
        }
    thick /= std::max(1, count);
    const Level *lvl = p.level(m.level);
    m.wallTop = (lvl ? lvl->elevation : 0.0) + wallHeight;
    const double s = std::clamp(p.roof.pitch, 0.5, 24.0) / 12.0;
    const double overhang = std::max(0.0, p.roof.overhang);
    m.eaveHeight = m.wallTop - s * overhang;
    m.eaves = offsetOutward(m.wallOutline, thick / 2 + overhang);

    // Work in a frame lined up with the longest wall.
    size_t longest = 0;
    for (size_t i = 0; i < m.eaves.size(); ++i)
        if (distance(m.eaves[i], m.eaves[(i + 1) % m.eaves.size()]) >
            distance(m.eaves[longest], m.eaves[(longest + 1) % m.eaves.size()]))
            longest = i;
    const Vec2 dir = (m.eaves[(longest + 1) % m.eaves.size()] - m.eaves[longest]).normalized();
    const double cs = dir.x, sn = dir.y;  // local -> model rotates by +angle
    Polygon local;
    for (Vec2 v : m.eaves)
        local.push_back(rotate(v, cs, -sn));

    bool square = true;
    for (size_t i = 0; i < local.size(); ++i) {
        const Vec2 d = local[(i + 1) % local.size()] - local[i];
        if (std::min(std::abs(d.x), std::abs(d.y)) > 0.01 * d.length() + 1.0)
            square = false;
    }

    std::vector<Unit> units;
    if (square) {
        std::vector<double> xs, ys;
        for (Vec2 v : local) {
            xs.push_back(v.x);
            ys.push_back(v.y);
        }
        xs = cluster(xs);
        ys = cluster(ys);
        for (Vec2 &v : local)
            v = {snapTo(xs, v.x), snapTo(ys, v.y)};
        units = rectUnits(local, p.roof.style, m.eaveHeight, s);
    } else {
        m.simplified = true;
        Unit u;
        u.poly = convexHull(local);
        u.edges = edgesOf(u.poly);
        for (size_t i = 0; i < u.poly.size(); ++i) {
            const Vec2 a = u.poly[i], b = u.poly[(i + 1) % u.poly.size()];
            u.planes.push_back(slopeFrom(a, (b - a).normalized().perpendicular(), m.eaveHeight, s));
        }
        units.push_back(u);
        // The plan's eave line follows the simplified roof.
        m.eaves.clear();
        for (Vec2 v : u.poly)
            m.eaves.push_back(rotate(v, cs, sn));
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
                if (vi == ui)
                    continue;
                const Unit &v = units[vi];
                // Where v's roof is higher than this face, the face is hidden.
                // On a tie the earlier unit wins, so no two surfaces overlap.
                std::vector<HalfPlane> hidden = v.edges;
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
    auto onEaves = [&](Vec2 q) {
        for (size_t i = 0; i < local.size(); ++i)
            if (distance(closestPointOnSegment(q, local[i], local[(i + 1) % local.size()]), q) < kMerge)
                return true;
        return false;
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
                if (onEaves(mid) || !containsPoint(local, mid + side))
                    return false;
                return !samePlane(topAt(mid + side).second, pc.plane, mid);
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

    // Gable walls: the triangle between the wall top and the ridge, in the wall's plane.
    if (square && p.roof.style == RoofStyle::Gable) {
        for (const Unit &u : units) {
            if (u.planes.size() != 2)
                continue;
            const bool ridgeX = u.planes[0].a == 0;  // slopes face +-y, so the ridge runs along x
            const double x0 = u.poly[0].x, y0 = u.poly[0].y, x1 = u.poly[2].x, y1 = u.poly[2].y;
            const double inset = overhang + thick / 2;  // eave line back to the wall's centre line
            const double ridgeZ = m.eaveHeight + s * (ridgeX ? (y1 - y0) : (x1 - x0)) / 2;
            for (int end = 0; end < 2; ++end) {
                Vec2 a, b, c;
                if (ridgeX) {
                    const double x = end ? x1 : x0;
                    if (u.extended[end])
                        continue;  // this end runs into another roof
                    const double xw = end ? x - inset : x + inset;
                    a = {xw, y0 + inset}, b = {xw, y1 - inset}, c = {xw, (y0 + y1) / 2};
                } else {
                    const double y = end ? y1 : y0;
                    if (u.extended[end])
                        continue;
                    const double yw = end ? y - inset : y + inset;
                    a = {x0 + inset, yw}, b = {x1 - inset, yw}, c = {(x0 + x1) / 2, yw};
                }
                const double zWall = m.eaveHeight + s * inset;
                const Vec2 A = toModel(a), B = toModel(b), C = toModel(c);
                m.gableEnds.push_back({Vec3{A.x, A.y, zWall}, Vec3{B.x, B.y, zWall}, Vec3{C.x, C.y, ridgeZ}});
            }
        }
    }
    return m;
}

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
    for (const RoofFace &f : roof.faces) {
        Vec3 n = normalize({-f.plane.a, -f.plane.b, 1});
        for (size_t i = 1; i + 1 < f.outline.size(); ++i)
            mesh.triangles.push_back({{f.outline[0], f.outline[i], f.outline[i + 1]}, n, Surface::Roof});
    }
    for (const auto &t : roof.gableEnds)
        mesh.triangles.push_back({t, normalize(cross(t[1] - t[0], t[2] - t[0])), Surface::Wall});

    // Fascia: a band under the roof edge all the way round, following rakes up to the ridge.
    auto heightAt = [&](Vec2 q) {
        double best = -1e18;
        for (const RoofFace &f : roof.faces) {
            Polygon poly;
            for (const Vec3 &v : f.outline)
                poly.push_back({v.x, v.y});
            bool in = true;
            for (size_t i = 0; i < poly.size() && in; ++i) {
                const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
                in = (b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x) >= -1e-3 * distance(a, b);
            }
            if (in)
                best = std::max(best, f.plane.at(q));
        }
        return best;
    };
    const Polygon &e = roof.eaves;
    for (size_t i = 0; i < e.size(); ++i) {
        const Vec2 a = e[i], b = e[(i + 1) % e.size()];
        const Vec2 inward = (b - a).normalized().perpendicular() * 2.0;
        const int steps = std::clamp(int(distance(a, b) / 150.0), 1, 128);
        Vec2 p0 = a;
        double z0 = heightAt(a + inward);
        for (int k = 1; k <= steps; ++k) {
            const Vec2 p1 = a + (b - a) * (double(k) / steps);
            const double z1 = heightAt(p1 + inward);
            if (z0 > -1e17 && z1 > -1e17) {
                const Vec3 A{p0.x, p0.y, z0 - kFascia}, B{p1.x, p1.y, z1 - kFascia}, C{p1.x, p1.y, z1}, D{p0.x, p0.y, z0};
                const Vec3 n = normalize(cross(B - A, D - A));
                mesh.triangles.push_back({{A, B, C}, n, Surface::Fascia});
                mesh.triangles.push_back({{A, C, D}, n, Surface::Fascia});
            }
            p0 = p1;
            z0 = z1;
        }
    }
}

} // namespace hewn
