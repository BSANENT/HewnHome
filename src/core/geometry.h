#pragma once
// Plain 2D geometry used by the model. All lengths are millimetres.
#include <cmath>
#include <vector>

namespace hewn {

struct Vec2 {
    double x = 0.0;
    double y = 0.0;

    Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(double s) const { return {x * s, y * s}; }
    bool operator==(const Vec2 &o) const = default;

    double length() const { return std::hypot(x, y); }
    Vec2 normalized() const;
    Vec2 perpendicular() const { return {-y, x}; }
};

double distance(Vec2 a, Vec2 b);
double dot(Vec2 a, Vec2 b);

// Closest point to p on segment ab.
Vec2 closestPointOnSegment(Vec2 p, Vec2 a, Vec2 b);

using Polygon = std::vector<Vec2>;

// Signed area (shoelace). Positive for counter-clockwise in a y-up system.
double signedArea(const Polygon &poly);
double area(const Polygon &poly);
Vec2 centroid(const Polygon &poly);
bool containsPoint(const Polygon &poly, Vec2 p);  // even-odd rule
// A point well inside the polygon for a label: the centroid when it is
// inside and clear of the edges, otherwise the sampled inside point farthest
// from every edge (keeps labels inside L- and T-shaped rooms).
Vec2 labelPoint(const Polygon &poly);

// The parts of convex polygon `subject` outside convex polygon `cutter`, as
// convex pieces (either winding). Returns {subject} when they do not overlap.
std::vector<Polygon> subtractConvex(const Polygon &subject, const Polygon &cutter);

} // namespace hewn
