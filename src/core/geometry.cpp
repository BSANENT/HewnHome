#include "geometry.h"

#include <algorithm>

namespace hewn {

Vec2 Vec2::normalized() const
{
    const double len = length();
    return len > 0.0 ? Vec2{x / len, y / len} : Vec2{};
}

double distance(Vec2 a, Vec2 b) { return (a - b).length(); }
double dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }

Vec2 closestPointOnSegment(Vec2 p, Vec2 a, Vec2 b)
{
    const Vec2 ab = b - a;
    const double len2 = dot(ab, ab);
    if (len2 <= 0.0)
        return a;
    const double t = std::clamp(dot(p - a, ab) / len2, 0.0, 1.0);
    return a + ab * t;
}

double signedArea(const Polygon &poly)
{
    if (poly.size() < 3)
        return 0.0;
    double sum = 0.0;
    for (size_t i = 0; i < poly.size(); ++i) {
        const Vec2 &p = poly[i];
        const Vec2 &q = poly[(i + 1) % poly.size()];
        sum += p.x * q.y - q.x * p.y;
    }
    return sum / 2.0;
}

double area(const Polygon &poly) { return std::abs(signedArea(poly)); }

Vec2 centroid(const Polygon &poly)
{
    const double a = signedArea(poly);
    if (poly.empty())
        return {};
    if (std::abs(a) < 1e-9) {
        Vec2 sum;
        for (const auto &p : poly)
            sum = sum + p;
        return sum * (1.0 / poly.size());
    }
    double cx = 0.0, cy = 0.0;
    for (size_t i = 0; i < poly.size(); ++i) {
        const Vec2 &p = poly[i];
        const Vec2 &q = poly[(i + 1) % poly.size()];
        const double cross = p.x * q.y - q.x * p.y;
        cx += (p.x + q.x) * cross;
        cy += (p.y + q.y) * cross;
    }
    return {cx / (6.0 * a), cy / (6.0 * a)};
}

bool containsPoint(const Polygon &poly, Vec2 p)
{
    bool inside = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const Vec2 &a = poly[i];
        const Vec2 &b = poly[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)
            inside = !inside;
    }
    return inside;
}

namespace {
// Keeps the part of `poly` on the side of line a->b where side * cross(b-a, p-a) >= 0.
Polygon clipHalfPlane(const Polygon &poly, Vec2 a, Vec2 b, double side)
{
    Polygon out;
    const Vec2 d = b - a;
    auto f = [&](Vec2 p) { return side * (d.x * (p.y - a.y) - d.y * (p.x - a.x)); };
    for (size_t i = 0; i < poly.size(); ++i) {
        const Vec2 p = poly[i], q = poly[(i + 1) % poly.size()];
        const double fp = f(p), fq = f(q);
        if (fp >= 0)
            out.push_back(p);
        if ((fp >= 0) != (fq >= 0)) {
            const double t = fp / (fp - fq);
            out.push_back(p + (q - p) * t);
        }
    }
    return out;
}
} // namespace

std::vector<Polygon> subtractConvex(const Polygon &subject, const Polygon &cutter)
{
    if (subject.size() < 3 || cutter.size() < 3)
        return {subject};
    const double inside = signedArea(cutter) >= 0 ? 1.0 : -1.0;  // left of each edge is inside for CCW
    std::vector<Polygon> pieces;
    Polygon rest = subject;
    for (size_t i = 0; i < cutter.size() && rest.size() >= 3; ++i) {
        const Vec2 a = cutter[i], b = cutter[(i + 1) % cutter.size()];
        Polygon outside = clipHalfPlane(rest, a, b, -inside);
        if (outside.size() >= 3 && area(outside) > 1.0)
            pieces.push_back(std::move(outside));
        rest = clipHalfPlane(rest, a, b, inside);
    }
    if (rest.size() < 3 || area(rest) < 1.0)
        return {subject};  // no overlap: keep the subject whole rather than in fragments
    return pieces;
}

Vec2 labelPoint(const Polygon &poly)
{
    if (poly.size() < 3)
        return centroid(poly);
    auto edgeDist = [&](Vec2 p) {
        double best = 1e18;
        for (size_t i = 0; i < poly.size(); ++i) {
            const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
            best = std::min(best, distance(p, closestPointOnSegment(p, a, b)));
        }
        return best;
    };
    const Vec2 c = centroid(poly);
    double minX = poly[0].x, maxX = minX, minY = poly[0].y, maxY = minY;
    for (const Vec2 &v : poly) {
        minX = std::min(minX, v.x); maxX = std::max(maxX, v.x);
        minY = std::min(minY, v.y); maxY = std::max(maxY, v.y);
    }
    const double small = std::min(maxX - minX, maxY - minY);
    if (containsPoint(poly, c) && edgeDist(c) >= 0.25 * small)
        return c;
    Vec2 best = c;
    double bestD = containsPoint(poly, c) ? edgeDist(c) : -1.0;
    const int n = 40;
    for (int i = 0; i <= n; ++i) {
        for (int j = 0; j <= n; ++j) {
            const Vec2 p{minX + (maxX - minX) * i / n, minY + (maxY - minY) * j / n};
            if (!containsPoint(poly, p))
                continue;
            const double d = edgeDist(p);
            if (d > bestD + 1e-9) { bestD = d; best = p; }
        }
    }
    return best;
}

} // namespace hewn
