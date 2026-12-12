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

} // namespace hewn
