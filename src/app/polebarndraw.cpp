#include "polebarndraw.h"
#include "theme.h"

#include <QFont>
#include <QObject>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>

#include <algorithm>
#include <cmath>
#include <functional>

using namespace hewn;
using namespace hewn::barn;
using units::feet;
using units::inches;

namespace barnview {

namespace {

QString len(double mm) { return units::formatLength(mm); }
QString ins(double mm) { return units::formatInches(mm); }
QColor rgb(unsigned c) { return QColor(QRgb(0xff000000u | c)); }

// Model millimetres -> paper points, y up.
struct Canvas {
    QPainter &p;
    const Style &st;
    double s;        // points per mm
    double ox, oy;   // paper point of model (0, 0)
    double dx = 0, dy = 0;  // model offset of the current sub-drawing

    QPointF m(double x, double y) const { return {ox + (x + dx) * s, oy - (y + dy) * s}; }
    QPen pen(double w, const QColor &c, Qt::PenStyle ps = Qt::SolidLine) const
    {
        QPen pen(c, w, ps, Qt::FlatCap, Qt::MiterJoin);
        return pen;
    }
    void line(double x1, double y1, double x2, double y2, const QPen &pen)
    {
        p.setPen(pen);
        p.drawLine(m(x1, y1), m(x2, y2));
    }
    void rect(double x, double y, double w, double h, const QPen &pen, const QBrush &brush = Qt::NoBrush)
    {
        p.setPen(pen);
        p.setBrush(brush);
        p.drawRect(QRectF(m(x, y + h), m(x + w, y)).normalized());
    }
    void poly(const std::vector<QPointF> &pts, const QPen &pen, const QBrush &brush = Qt::NoBrush)
    {
        QPolygonF q;
        for (const QPointF &pt : pts)
            q << m(pt.x(), pt.y());
        p.setPen(pen);
        p.setBrush(brush);
        p.drawPolygon(q);
    }
    void polyline(const std::vector<QPointF> &pts, const QPen &pen)
    {
        QPolygonF q;
        for (const QPointF &pt : pts)
            q << m(pt.x(), pt.y());
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(q);
    }
    // Text at a model point; `align` places the text around it. Size in points.
    void text(double x, double y, const QString &t, double pt, Qt::Alignment align, const QColor &c, bool bold = false,
              double angleDeg = 0)
    {
        QFont f = p.font();
        f.setPointSizeF(pt);
        f.setBold(bold);
        p.setFont(f);
        p.setPen(c);
        const QFontMetricsF fm(f);
        QRectF r(QPointF(0, 0), QSizeF(fm.horizontalAdvance(t) + 2, fm.height()));
        QPointF at(0, 0);
        if (align & Qt::AlignHCenter) at.rx() -= r.width() / 2;
        else if (align & Qt::AlignRight) at.rx() -= r.width();
        if (align & Qt::AlignVCenter) at.ry() -= r.height() / 2;
        else if (align & Qt::AlignBottom) at.ry() -= r.height();
        p.save();
        p.translate(m(x, y));
        p.rotate(-angleDeg);
        p.drawText(QRectF(at, r.size()), Qt::AlignCenter, t);
        p.restore();
    }
    // A dimension from a to b, its line `off` mm to the left of a->b (positive: left).
    void dim(double ax, double ay, double bx, double by, double off, const QString &label = {})
    {
        const double L = std::hypot(bx - ax, by - ay);
        if (L < 1)
            return;
        const double ux = (bx - ax) / L, uy = (by - ay) / L;
        const double nx = -uy, ny = ux;
        const double a2x = ax + nx * off, a2y = ay + ny * off, b2x = bx + nx * off, b2y = by + ny * off;
        const QPen thin = pen(0.5, st.dim);
        const double gap = inches(3) * (off > 0 ? 1 : -1), over = 4 / s * (off > 0 ? 1 : -1);
        line(ax + nx * gap, ay + ny * gap, a2x + nx * over, a2y + ny * over, thin);
        line(bx + nx * gap, by + ny * gap, b2x + nx * over, b2y + ny * over, thin);
        line(a2x, a2y, b2x, b2y, thin);
        // Architectural ticks
        const double t = 3 / s;
        for (auto [x, y] : {std::pair{a2x, a2y}, std::pair{b2x, b2y}})
            line(x - (ux + nx) * t, y - (uy + ny) * t, x + (ux + nx) * t, y + (uy + ny) * t, pen(1.0, st.dim));
        double ang = std::atan2(uy, ux) * 180 / M_PI;
        if (ang > 90.01 || ang < -89.99)
            ang += 180;
        const double tx = (a2x + b2x) / 2 + nx * 1.5 / s, ty = (a2y + b2y) / 2 + ny * 1.5 / s;
        // Put the text on the outer side of the line.
        const bool up = (ang > -90 && ang <= 90) == (ny * std::cos(ang * M_PI / 180) - nx * std::sin(ang * M_PI / 180) >= 0);
        if (L * s < 22 && label.isEmpty())
            return;
        text(tx, ty, label.isEmpty() ? len(L) : label, 6.5, Qt::AlignHCenter | (up ? Qt::AlignBottom : Qt::AlignTop), st.dim, false, ang);
    }
    // A string of dimensions through `pts` along a horizontal or vertical line.
    void dimString(const std::vector<double> &pts, bool horizontal, double at, double off)
    {
        for (size_t i = 0; i + 1 < pts.size(); ++i)
            if (pts[i + 1] - pts[i] > 1) {
                if (horizontal)
                    dim(pts[i], at, pts[i + 1], at, off);
                else
                    dim(at, pts[i], at, pts[i + 1], off);
            }
    }
    void title(double cx, double y, const QString &t, const QString &sub = {})
    {
        text(cx, y, t, 10, Qt::AlignHCenter | Qt::AlignTop, st.ink, true);
        const double w = QFontMetricsF([&] { QFont f = p.font(); f.setPointSizeF(10); f.setBold(true); return f; }()).horizontalAdvance(t) / s;
        line(cx - w / 2, y - 16 / s, cx + w / 2, y - 16 / s, pen(1.2, st.ink));
        if (!sub.isEmpty())
            text(cx, y - 19 / s, sub, 7, Qt::AlignHCenter | Qt::AlignTop, st.ink);
    }
};

const Wall kWalls[] = {Wall::Front, Wall::Back, Wall::Left, Wall::Right};

double alongOf(const PoleBarn &b, Wall w, Vec2 c)
{
    switch (w) {
    case Wall::Front: return c.x;
    case Wall::Back: return b.length - c.x;
    case Wall::Left: return b.width - c.y;
    case Wall::Right: return c.y;
    }
    return 0;
}
Vec2 inward(Wall w)
{
    switch (w) {
    case Wall::Front: return {0, 1};
    case Wall::Back: return {0, -1};
    case Wall::Left: return {1, 0};
    case Wall::Right: return {-1, 0};
    }
    return {};
}
double overhangAt(const PoleBarn &b, Wall w) { return isEndwall(w) ? b.gableOverhang : b.eaveOverhang; }
double sideOverhang(const PoleBarn &b, Wall w) { return isEndwall(w) ? b.eaveOverhang : b.gableOverhang; }  // past the wall's ends
double steelThickness(const PoleBarn &b) { return (b.girtMount == GirtMount::Flat ? inches(1.5) : 0) + inches(0.75); }
double openingBottom(const Opening &o) { return o.kind == OpeningKind::Window ? o.sill : 0.0; }
bool isDoorway(const Opening &o) { return o.kind == OpeningKind::Overhead || o.kind == OpeningKind::Sliding; }
QString openingTag(const Opening &o)
{
    const QString size = QStringLiteral("%1 x %2").arg(len(o.width), len(o.height));
    switch (o.kind) {
    case OpeningKind::Overhead: return QObject::tr("%1 OVERHEAD").arg(size);
    case OpeningKind::Sliding: return QObject::tr("%1 SLIDER").arg(size);
    case OpeningKind::WalkDoor: return QObject::tr("%1 WALK DOOR").arg(size);
    case OpeningKind::Window: return QObject::tr("%1 WINDOW").arg(size);
    }
    return {};
}
// Top of the roof steel at the wall line, and the roof's edge heights.
double roofTopAtWall(const PoleBarn &b, const BarnLayout &l) { return b.eaveHeight + l.heelHeight + purlinDepth(b) + inches(0.5); }
double slope(const PoleBarn &b) { return b.pitch / 12.0; }

// ---------------------------------------------------------------- Add-on helpers

Vec2 dirOf(const PoleBarn &b, Wall w) { return (wallPoint(b, w, wallLength(b, w)) - wallPoint(b, w, 0)).normalized(); }
// Where a plan point falls along a wall's elevation (from its left end seen from outside).
double uOn(const PoleBarn &b, Wall w, Vec2 p) { return dot(p - wallPoint(b, w, 0), dirOf(b, w)); }
// How far things reach out past a wall in plan: the roof overhang or an add-on.
double reachOut(const PoleBarn &b, Wall w) { return std::max(overhangAt(b, w), addOnReach(b, w)); }
// The main roof's run past a wall's two ends, as seen in that wall's elevation.
double runAtStart(const PoleBarn &b, Wall w)
{
    if (isEndwall(w))
        return b.eaveOverhang;
    return wallPoint(b, w, 0).x < 1 ? roofRunLeft(b) : roofRunRight(b);
}
double runAtEnd(const PoleBarn &b, Wall w)
{
    if (isEndwall(w))
        return b.eaveOverhang;
    return wallPoint(b, w, wallLength(b, w)).x < 1 ? roofRunLeft(b) : roofRunRight(b);
}
// Lean-to roof: rafter underside `d` out from the wall, and the depth from there to the top of the steel.
double leanUnder(const AddOnGeometry &g, double d) { return g.high - d * g.pitch / 12.0; }
double leanTop(const AddOnGeometry &g) { return g.rafterDepth / std::cos(std::atan(g.pitch / 12.0)) + inches(2); }
double leanReach(const AddOnGeometry &g) { return g.depth + g.overhang; }
bool isAdjacent(Wall a, Wall b) { return isEndwall(a) != isEndwall(b); }
// Elevation extents past a wall's ends: roof runs, and add-ons seen side-on.
void elevationReach(const PoleBarn &b, Wall w, double *left, double *right)
{
    const double wl = wallLength(b, w);
    *left = runAtStart(b, w);
    *right = runAtEnd(b, w);
    const Vec2 dir = dirOf(b, w);
    for (const AddOnGeometry &g : addOnGeometry(b)) {
        if (!isAdjacent(g.wall, w))
            continue;
        const double u = uOn(b, w, g.a) + dot(g.out, dir) * leanReach(g);
        *left = std::max(*left, -u);
        *right = std::max(*right, u - wl);
    }
}
std::vector<double> porchTrusses(const PoleBarn &b)
{
    std::vector<double> xs;
    for (const AddOnGeometry &g : addOnGeometry(b))
        if (g.kind == AddOnKind::GablePorch && isEndwall(g.wall))
            for (int i = 1; i <= g.rafters; ++i) {
                const double d = std::min(i * g.depth / g.rafters, g.depth - inches(0.75));
                xs.push_back(g.wall == Wall::Left ? -d : b.length + d);
            }
    return xs;
}
QString addOnTitle(const AddOnGeometry &g)
{
    return QObject::tr("%1 x %2 %3").arg(len(g.depth), len(g.length), addOnKindName(g.kind).toUpper());
}

// ---------------------------------------------------------------- Plan

void drawAddOnsPlan(Canvas &c, const PoleBarn &b)
{
    const Style &st = c.st;
    const double t = steelThickness(b);
    const double pw = postWidth(b.postSize), pd = postDepth(b.postSize);
    for (const AddOnGeometry &g : addOnGeometry(b)) {
        if (g.kind == AddOnKind::GablePorch && !isEndwall(g.wall))
            continue;
        const Vec2 dir = (g.b - g.a).normalized();
        auto Q = [&](double u, double d) {
            const Vec2 v = g.a + dir * u + g.out * d;
            return QPointF(v.x, v.y);
        };
        if (g.slab && b.slab)
            c.poly({Q(0, 0), Q(g.length, 0), Q(g.length, g.depth), Q(0, g.depth)}, Qt::NoPen,
                   QColor(st.faint.red(), st.faint.green(), st.faint.blue(), 28));
        const bool along = std::abs(dir.x) > 0.5;  // the add-on runs along x
        if (g.kind == AddOnKind::LeanTo) {
            const double reach = leanReach(g);
            c.polyline({Q(0, 0), Q(0, reach), Q(g.length, reach), Q(g.length, 0)}, c.pen(0.6, st.faint, Qt::DashLine));
            c.polyline({Q(0, g.depth - pd / 2), Q(g.length, g.depth - pd / 2)}, c.pen(0.5, st.faint, Qt::DashDotLine));
            if (g.enclosed) {
                auto band = [&](QPointF a, QPointF z, Vec2 outward) {
                    const QPointF o(outward.x * t, outward.y * t);
                    c.poly({a, z, z + o, a + o}, c.pen(0.8, st.ink), st.ink);
                };
                const Vec2 back = dir * -1.0;
                band(Q(-t, g.depth), Q(g.length + t, g.depth), g.out);
                band(Q(0, 0), Q(0, g.depth), back);
                band(Q(g.length, 0), Q(g.length, g.depth), dir);
            }
        }
        for (Vec2 p : g.posts) {
            const bool alongX = g.kind == AddOnKind::GablePorch ? true : along;
            const double sx = alongX ? pw : pd, sy = alongX ? pd : pw;
            c.rect(p.x - sx / 2, p.y - sy / 2, sx, sy, c.pen(0.6, st.ink), st.ink);
            const double r = (b.mount == PostMount::Embedded ? b.holeDiameter : b.pierDiameter) / 2;
            c.p.setPen(c.pen(0.4, st.faint, Qt::DashLine));
            c.p.setBrush(Qt::NoBrush);
            c.p.drawEllipse(c.m(p.x, p.y), r * c.s, r * c.s);
        }
        // Label and depth
        const QPointF mid = Q(g.length / 2, g.depth / 2);
        const double ang = isEndwall(g.wall) ? 90 : 0;
        const QPointF off = ang == 0 ? QPointF(0, inches(9)) : QPointF(-inches(9), 0);
        c.text(mid.x() + off.x(), mid.y() + off.y(), addOnTitle(g), 6.5, Qt::AlignCenter, st.ink, true, ang);
        const QString sub = g.kind == AddOnKind::LeanTo
                                ? QObject::tr("%1/12 shed roof, %2").arg(g.pitch, 0, 'g', 3).arg(g.enclosed ? QObject::tr("enclosed") : QObject::tr("open"))
                                : QObject::tr("main roof carried out on posts");
        c.text(mid.x() - off.x(), mid.y() - off.y(), sub, 6, Qt::AlignCenter, st.ink, false, ang);
        // Depth, beside the far end of the add-on
        const QPointF a = Q(g.length, 0), z = Q(g.length, g.depth);
        const Vec2 n{-(z.y() - a.y()), z.x() - a.x()};
        const double side = dot(n, dir) > 0 ? 1 : -1;
        c.dim(a.x(), a.y(), z.x(), z.y(), side * feet(1.5), len(g.depth));
    }
}

// Inside walls: both faces with the studs between hatched, a gap and a swing at a door.
void drawPartitionsPlan(Canvas &c, const PoleBarn &b)
{
    const Style &st = c.st;
    for (const Partition &p : b.partitions) {
        const double L = distance(p.a, p.b);
        if (L < 1)
            continue;
        const Vec2 d = (p.b - p.a).normalized(), n = d.perpendicular();
        const double h = partitionThickness(p) / 2;
        auto band = [&](double u0, double u1) {
            if (u1 - u0 < 1)
                return;
            const Vec2 a0 = p.a + d * u0 + n * h, a1 = p.a + d * u1 + n * h, b1 = p.a + d * u1 - n * h, b0 = p.a + d * u0 - n * h;
            c.poly({{a0.x, a0.y}, {a1.x, a1.y}, {b1.x, b1.y}, {b0.x, b0.y}}, c.pen(0.7, st.ink),
                   QBrush(st.ink, Qt::BDiagPattern));
        };
        const bool door = p.doorWidth > inches(12);
        const double da = std::clamp(p.doorAt, 0.0, L), dz = std::clamp(p.doorAt + p.doorWidth, da, L);
        if (door) {
            band(0, da);
            band(dz, L);
            // Leaf hinged at the far jamb, swung 90 degrees to the left side of a->b.
            const Vec2 hinge = p.a + d * dz, tip = hinge + n * (dz - da);
            c.line(hinge.x, hinge.y, tip.x, tip.y, c.pen(1.0, st.ink));
            QPainterPath arc;
            const QPointF hc = c.m(hinge.x, hinge.y);
            const double r = (dz - da) * c.s;
            const Vec2 closed = p.a + d * da;
            const double a0 = std::atan2(-(tip.y - hinge.y), tip.x - hinge.x) * 180 / M_PI;
            const double a1 = std::atan2(-(closed.y - hinge.y), closed.x - hinge.x) * 180 / M_PI;
            double sweep = a1 - a0;
            while (sweep > 180) sweep -= 360;
            while (sweep < -180) sweep += 360;
            arc.arcMoveTo(QRectF(hc.x() - r, hc.y() - r, 2 * r, 2 * r), -a0);
            arc.arcTo(QRectF(hc.x() - r, hc.y() - r, 2 * r, 2 * r), -a0, -sweep);
            c.p.setPen(c.pen(0.5, st.ink));
            c.p.setBrush(Qt::NoBrush);
            c.p.drawPath(arc);
        } else {
            band(0, L);
        }
    }
}

void drawPlan(Canvas &c, const PoleBarn &b, const BarnLayout &l)
{
    const double W = b.width, L = b.length, t = steelThickness(b);
    const Style &st = c.st;
    // Roof overhang and ridge
    const double runL = roofRunLeft(b), runR = roofRunRight(b);
    c.rect(-runL, -b.eaveOverhang, L + runL + runR, W + 2 * b.eaveOverhang, c.pen(0.6, st.faint, Qt::DashLine));
    c.line(-runL, W / 2, L + runR, W / 2, c.pen(0.6, st.faint, Qt::DashDotLine));
    c.text(std::min(L * 0.12, feet(6)), W / 2 + inches(4), QObject::tr("RIDGE ABOVE"), 6, Qt::AlignLeft | Qt::AlignBottom, st.faint);
    if (b.slab)
        c.rect(0, 0, L, W, Qt::NoPen, QColor(st.faint.red(), st.faint.green(), st.faint.blue(), 28));
    drawAddOnsPlan(c, b);

    // Walls: the girt and steel band, broken at doors.
    for (Wall w : kWalls) {
        const double wl = wallLength(b, w);
        std::vector<std::pair<double, double>> gaps;
        for (const Opening &o : b.openings)
            if (o.wall == w && o.kind != OpeningKind::Window)
                gaps.push_back({o.offset, o.offset + o.width});
        std::sort(gaps.begin(), gaps.end());
        const Vec2 in = inward(w);
        auto band = [&](double a, double z) {
            const Vec2 p0 = wallPoint(b, w, a), p1 = wallPoint(b, w, z);
            const Vec2 o0 = p0 - in * t, o1 = p1 - in * t;
            c.poly({{p0.x, p0.y}, {p1.x, p1.y}, {o1.x, o1.y}, {o0.x, o0.y}}, c.pen(0.8, st.ink), st.ink);
        };
        double at = -t;
        for (auto [a, z] : gaps) {
            if (a > at)
                band(std::max(at, -t), a);
            at = std::max(at, z);
        }
        if (wl + t > at)
            band(at, wl + t);
        // Openings
        for (const Opening &o : b.openings) {
            if (o.wall != w)
                continue;
            const Vec2 a = wallPoint(b, w, o.offset), z = wallPoint(b, w, o.offset + o.width);
            const Vec2 dir = (z - a).normalized();
            const Vec2 mid = (a + z) * 0.5;
            switch (o.kind) {
            case OpeningKind::Window: {
                const Vec2 a2 = a - in * t, z2 = z - in * t;
                c.poly({{a.x, a.y}, {z.x, z.y}, {z2.x, z2.y}, {a2.x, a2.y}}, c.pen(0.6, st.ink), st.paper);
                const Vec2 m0 = a - in * (t / 2), m1 = z - in * (t / 2);
                c.line(m0.x, m0.y, m1.x, m1.y, c.pen(0.6, st.ink));
                break;
            }
            case OpeningKind::Overhead: {
                const Vec2 a2 = a + in * inches(10), z2 = z + in * inches(10);
                c.line(a2.x, a2.y, z2.x, z2.y, c.pen(0.8, st.ink, Qt::DashLine));
                for (Vec2 e : {a, z}) {
                    const Vec2 e2 = e + in * inches(10);
                    c.line(e.x, e.y, e2.x, e2.y, c.pen(0.6, st.ink, Qt::DashLine));
                }
                break;
            }
            case OpeningKind::Sliding: {
                const double o2 = t + inches(3);
                const Vec2 ta = a - dir * (o.width / 2) - in * o2, tz = z + dir * (o.width / 2) - in * o2;
                c.line(ta.x, ta.y, tz.x, tz.y, c.pen(0.6, st.ink, Qt::DashLine));
                const Vec2 l0 = a - in * (o2 - inches(1)), l1 = mid - in * (o2 - inches(1));
                const Vec2 r0 = mid - in * (o2 + inches(1)), r1 = z - in * (o2 + inches(1));
                c.line(l0.x, l0.y, l1.x, l1.y, c.pen(2.0, st.ink));
                c.line(r0.x, r0.y, r1.x, r1.y, c.pen(2.0, st.ink));
                break;
            }
            case OpeningKind::WalkDoor: {
                // Hinged on the right as seen from outside, swinging in.
                const Vec2 hinge = z, tip = z + in * o.width;
                c.line(hinge.x, hinge.y, tip.x, tip.y, c.pen(1.2, st.ink));
                QPainterPath arc;
                const QPointF hc = c.m(hinge.x, hinge.y);
                const double r = o.width * c.s;
                const double a0 = std::atan2(-(tip.y - hinge.y), tip.x - hinge.x) * 180 / M_PI;
                const double a1 = std::atan2(-(a.y - hinge.y), a.x - hinge.x) * 180 / M_PI;
                double sweep = a1 - a0;
                while (sweep > 180) sweep -= 360;
                while (sweep < -180) sweep += 360;
                arc.arcMoveTo(QRectF(hc.x() - r, hc.y() - r, 2 * r, 2 * r), -a0);
                arc.arcTo(QRectF(hc.x() - r, hc.y() - r, 2 * r, 2 * r), -a0, -sweep);
                c.p.setPen(c.pen(0.5, st.ink));
                c.p.setBrush(Qt::NoBrush);
                c.p.drawPath(arc);
                break;
            }
            }
            // Tag inside the building
            const Vec2 tagAt = mid + in * (o.kind == OpeningKind::WalkDoor ? o.width + inches(14) : inches(24));
            const double ang = isEndwall(w) ? 90 : 0;
            c.text(tagAt.x, tagAt.y, openingTag(o), 6, Qt::AlignCenter, st.ink, false, ang);
        }
    }

    drawPartitionsPlan(c, b);

    // Posts
    const double pw = postWidth(b.postSize), pd = postDepth(b.postSize);
    for (const Post &p : l.posts) {
        const bool end = isEndwall(p.wall);
        const double sx = end ? pd : pw, sy = end ? pw : pd;
        c.rect(p.center.x - sx / 2, p.center.y - sy / 2, sx, sy, c.pen(0.6, st.ink), st.ink);
        if (b.mount == PostMount::Embedded || b.mount == PostMount::BracketOnPier) {
            const double r = (b.mount == PostMount::Embedded ? b.holeDiameter : b.pierDiameter) / 2;
            const QPointF ctr = c.m(p.center.x, p.center.y);
            c.p.setPen(c.pen(0.4, st.faint, Qt::DashLine));
            c.p.setBrush(Qt::NoBrush);
            c.p.drawEllipse(ctr, r * c.s, r * c.s);
        }
    }

    // Dimension strings
    auto d1 = [&](Wall w) { return reachOut(b, w) + feet(2.5); };
    auto d2 = [&](Wall w) { return reachOut(b, w) + feet(5); };
    for (Wall w : kWalls) {
        std::vector<double> pts{0, wallLength(b, w)};
        for (const Post &p : l.posts)
            if (p.wall == w && !p.corner && !p.jamb)
                pts.push_back(alongOf(b, w, p.center));
        for (const Opening &o : b.openings)
            if (o.wall == w && isDoorway(o)) {
                pts.push_back(o.offset);
                pts.push_back(o.offset + o.width);
            }
        std::sort(pts.begin(), pts.end());
        pts.erase(std::unique(pts.begin(), pts.end(), [](double x, double y) { return std::abs(x - y) < 1; }), pts.end());
        std::vector<double> plan;
        for (double a : pts) {
            const Vec2 v = wallPoint(b, w, a);
            plan.push_back(isEndwall(w) ? v.y : v.x);
        }
        std::sort(plan.begin(), plan.end());
        switch (w) {
        case Wall::Front: c.dimString(plan, true, 0, -d1(w)); break;
        case Wall::Back: c.dimString(plan, true, W, d1(w)); break;
        case Wall::Left: c.dimString(plan, false, 0, d1(w)); break;
        case Wall::Right: c.dimString(plan, false, L, -d1(w)); break;
        }
    }
    c.dim(0, 0, L, 0, -d2(Wall::Front));
    c.dim(0, 0, 0, W, d2(Wall::Left));
    c.dim(L, 0, L, W, -d2(Wall::Right));
    // Labels
    const double area = W * L / std::pow(units::kMmPerFoot, 2);
    c.text(L / 2, W / 2 + feet(2), QObject::tr("%1 x %2 POST-FRAME BUILDING").arg(len(W), len(L)), 9, Qt::AlignCenter, st.ink, true);
    c.text(L / 2, W / 2 - feet(0.5), QObject::tr("%1 sq ft").arg(int(std::round(area))), 7.5, Qt::AlignCenter, st.ink);
    c.text(L / 2, W / 2 - feet(2.5),
           b.slab ? QObject::tr("%1 concrete slab").arg(ins(b.slabThickness)) : QObject::tr("Gravel floor"), 7, Qt::AlignCenter, st.ink);
    c.text(L / 2, W / 2 - feet(4.3),
           QObject::tr("%1 posts @ %2 o.c.").arg(postSizeName(b.postSize), len(l.sidewallPostSpacing)), 7, Qt::AlignCenter, st.ink);
    // Wall names outside each wall
    c.text(L / 2, -reachOut(b, Wall::Front) - feet(7.2), wallName(Wall::Front).toUpper(), 6.5, Qt::AlignCenter, st.faint);
    c.text(L / 2, W + reachOut(b, Wall::Back) + feet(7.2), wallName(Wall::Back).toUpper(), 6.5, Qt::AlignCenter, st.faint);
    c.text(-reachOut(b, Wall::Left) - feet(7.2), W / 2, wallName(Wall::Left).toUpper(), 6.5, Qt::AlignCenter, st.faint, false, 90);
    c.text(L + reachOut(b, Wall::Right) + feet(7.2), W / 2, wallName(Wall::Right).toUpper(), 6.5, Qt::AlignCenter, st.faint, false, -90);
}

// ---------------------------------------------------------------- Elevations

struct WallFrame {
    Wall w;
    double ox, oy;  // model offset of the sub-drawing
};

// Elevations and wall framing share this arrangement: two rows, sidewalls left.
std::vector<WallFrame> wallArrangement(const PoleBarn &b, bool framing, QSizeF *extent)
{
    const BarnLayout l = layout(b);
    const double sideW = b.length + 2 * b.gableOverhang, endW = b.width + 2 * b.eaveOverhang;
    const double margin = framing ? feet(6) : feet(4);
    const double below = framing ? b.holeDepth + feet(5) : feet(5);
    const double rowH = l.ridgeHeight + below + feet(3);
    const double colGap = feet(8) + margin;
    // Elevations grow for roof runs and add-ons seen side-on; framing shows the main walls only.
    double left[4], right[4];
    for (Wall w : kWalls) {
        const int i = int(w);
        if (framing) {
            left[i] = sideOverhang(b, w);
            right[i] = sideOverhang(b, w);
        } else {
            elevationReach(b, w, &left[i], &right[i]);
        }
    }
    auto L_ = [&](Wall w) { return left[int(w)]; };
    auto R_ = [&](Wall w) { return right[int(w)]; };
    const double sideCol = std::max(L_(Wall::Front) + R_(Wall::Front), L_(Wall::Back) + R_(Wall::Back)) + b.length;
    const double endCol = std::max(L_(Wall::Left) + R_(Wall::Left), L_(Wall::Right) + R_(Wall::Right)) + b.width;
    Q_UNUSED(sideW);
    Q_UNUSED(endW);
    const double endX = margin + sideCol + colGap;
    std::vector<WallFrame> out{{Wall::Front, margin + L_(Wall::Front), below + rowH},
                               {Wall::Right, endX + L_(Wall::Right), below + rowH},
                               {Wall::Back, margin + L_(Wall::Back), below},
                               {Wall::Left, endX + L_(Wall::Left), below}};
    if (extent)
        *extent = QSizeF(endX + endCol + feet(3), 2 * rowH);
    return out;
}

void drawSteelWall(Canvas &c, const PoleBarn &b, const BarnLayout &l, Wall w);
// Lean-tos and porches in an elevation: facing the viewer, or seen side-on past a corner.
void drawAddOnsElevation(Canvas &c, const PoleBarn &b, const BarnLayout &l, Wall w)
{
    Q_UNUSED(l);
    const Style &st = c.st;
    const QColor wallC = st.colorFills ? rgb(b.colors.walls) : st.paper;
    const QColor trimC = st.colorFills ? rgb(b.colors.trim) : st.paper;
    const QColor wainC = st.colorFills ? rgb(b.colors.wainscot) : st.paper;
    const QColor roofC = st.colorFills ? rgb(b.colors.roof) : st.paper;
    const QColor ribC = st.colorFills ? QColor(0, 0, 0, 45) : st.faint;
    const QPen outline = c.pen(0.9, st.ink);
    const double pw = postWidth(b.postSize), pd = postDepth(b.postSize);
    const Vec2 dirW = dirOf(b, w);
    const double hd = inches(9.25);
    for (const AddOnGeometry &g : addOnGeometry(b)) {
        if (g.kind == AddOnKind::GablePorch && !isEndwall(g.wall))
            continue;
        const bool facing = g.wall == w;
        if (!facing && !isAdjacent(g.wall, w))
            continue;
        if (g.kind == AddOnKind::GablePorch) {
            // Posts and the eave beams they carry
            std::vector<double> us;
            for (Vec2 p : g.posts)
                us.push_back(uOn(b, w, p));
            std::sort(us.begin(), us.end());
            us.erase(std::unique(us.begin(), us.end(), [](double x, double y) { return std::abs(x - y) < 1; }), us.end());
            for (double u : us)
                c.rect(u - pw / 2, 0, pw, g.postHeight, c.pen(0.6, st.ink), trimC);
            if (!facing) {
                const double u0 = uOn(b, w, g.a), u1 = u0 + dot(g.out, dirW) * g.depth;
                c.rect(std::min(u0, u1), b.eaveHeight - inches(11.25), std::abs(u1 - u0), inches(11.25), c.pen(0.6, st.ink), trimC);
            }
            continue;
        }
        const double top = leanTop(g), reach = leanReach(g);
        const double eTop = leanUnder(g, reach) + top, wTop = leanUnder(g, 0) + top;
        if (facing) {
            const double a = g.from, z = g.to;
            if (g.enclosed) {
                c.rect(a, 0, z - a, g.low, outline, wallC);
                for (double u = a + inches(9); u < z - 1; u += inches(9))
                    c.line(u, b.wainscotHeight, u, g.low, c.pen(0.3, ribC));
                if (b.wainscotHeight > 0)
                    c.rect(a, 0, z - a, std::min(b.wainscotHeight, g.low), c.pen(0.6, st.ink), wainC);
                c.rect(a, 0, inches(4), g.low, c.pen(0.4, st.ink), trimC);
                c.rect(z - inches(4), 0, inches(4), g.low, c.pen(0.4, st.ink), trimC);
            } else {
                for (Vec2 p : g.posts) {
                    const double u = uOn(b, w, p);
                    c.rect(u - pw / 2, 0, pw, g.low, c.pen(0.6, st.ink), trimC);
                }
                c.rect(a, g.low - hd, z - a, hd, c.pen(0.6, st.ink), trimC);
            }
            // Roof seen from the low side: steel up to the wall, the fascia in front
            c.rect(a - inches(2), eTop, z - a + inches(4), wTop - eTop, outline, roofC);
            for (double u = a + inches(9); u < z - 1; u += inches(9))
                c.line(u, eTop, u, wTop, c.pen(0.3, ribC));
            c.rect(a - inches(3), leanUnder(g, reach) - inches(1), z - a + inches(6), top + inches(2), c.pen(0.6, st.ink), trimC);
        } else {
            // Side-on: the lean-to's profile past the corner
            const double s = dot(g.out, dirW) >= 0 ? 1.0 : -1.0;
            const double u0 = uOn(b, w, g.a);
            auto U = [&](double d) { return u0 + s * d; };
            if (g.enclosed) {
                c.poly({{U(0), 0}, {U(g.depth), 0}, {U(g.depth), g.low}, {U(0), g.high}}, outline, wallC);
                if (b.wainscotHeight > 0)
                    c.poly({{U(0), 0}, {U(g.depth), 0}, {U(g.depth), std::min(b.wainscotHeight, g.low)}, {U(0), std::min(b.wainscotHeight, g.low)}},
                           c.pen(0.6, st.ink), wainC);
                for (double d = inches(9); d < g.depth - 1; d += inches(9))
                    c.line(U(d), std::max(b.wainscotHeight, 0.0), U(d), leanUnder(g, d), c.pen(0.3, ribC));
                c.rect(std::min(U(g.depth), U(g.depth - inches(4))), 0, inches(4), g.low, c.pen(0.4, st.ink), trimC);
            } else {
                c.rect(std::min(U(g.depth - pd), U(g.depth)), 0, pd, g.low, c.pen(0.6, st.ink), trimC);
                c.rect(std::min(U(g.depth - pd), U(g.depth)), g.low - hd, pd, hd, c.pen(0.6, st.ink), trimC);
            }
            c.poly({{U(0), leanUnder(g, 0)}, {U(reach), leanUnder(g, reach)}, {U(reach), leanUnder(g, reach) + top}, {U(0), wTop}}, outline, roofC);
            c.rect(std::min(U(reach), U(reach + inches(1))), leanUnder(g, reach) - inches(1), inches(1), top + inches(2), c.pen(0.6, st.ink), trimC);
        }
    }
}

void drawSteelWall(Canvas &c, const PoleBarn &b, const BarnLayout &l, Wall w)
{
    const Style &st = c.st;
    const double wl = wallLength(b, w);
    const double base = b.eaveHeight + l.heelHeight;  // wall steel runs up under the trim
    auto topAt = [&](double u) {
        return isEndwall(w) ? base + std::min(std::clamp(u, 0.0, wl), wl - std::clamp(u, 0.0, wl)) * slope(b) : base;
    };
    const QColor wallC = st.colorFills ? rgb(b.colors.walls) : st.paper;
    const QColor trimC = st.colorFills ? rgb(b.colors.trim) : st.paper;
    const QColor wainC = st.colorFills ? rgb(b.colors.wainscot) : st.paper;
    const QColor roofC = st.colorFills ? rgb(b.colors.roof) : st.paper;
    const QPen outline = c.pen(0.9, st.ink);
    // Wall body
    std::vector<QPointF> body{{0, 0}, {wl, 0}, {wl, base}};
    if (isEndwall(w))
        body.push_back({wl / 2, base + wl / 2 * slope(b)});
    body.push_back({0, base});
    c.poly(body, outline, wallC);
    if (b.wainscotHeight > 0)
        c.rect(0, 0, wl, b.wainscotHeight, c.pen(0.6, st.ink), wainC);
    // Ribs every 9"
    const QColor ribC = st.colorFills ? QColor(0, 0, 0, 45) : st.faint;
    for (double u = inches(9); u < wl - 1; u += inches(9))
        c.line(u, b.wainscotHeight > 0 ? b.wainscotHeight : 0, u, topAt(u), c.pen(0.3, ribC));
    for (double u = inches(9); u < wl - 1 && b.wainscotHeight > 0; u += inches(9))
        c.line(u, 0, u, b.wainscotHeight, c.pen(0.3, st.colorFills ? QColor(255, 255, 255, 40) : st.faint));
    // Corner trim
    c.rect(0, 0, inches(4), base, c.pen(0.4, st.ink), trimC);
    c.rect(wl - inches(4), 0, inches(4), base, c.pen(0.4, st.ink), trimC);

    // Roof
    const double rt = roofTopAtWall(b, l);
    const double oh = overhangAt(b, w), side = sideOverhang(b, w);
    if (!isEndwall(w)) {
        const double edge = rt - oh * slope(b);
        const double ridge = l.ridgeHeight;
        const double s0 = runAtStart(b, w), s1 = runAtEnd(b, w);
        c.rect(-s0, edge, wl + s0 + s1, ridge - edge, outline, roofC);
        for (double u = -s0 + inches(9); u < wl + s1 - 1; u += inches(9))
            c.line(u, edge, u, ridge, c.pen(0.3, ribC));
        c.rect(-s0, edge - inches(6), wl + s0 + s1, inches(6), c.pen(0.6, st.ink), trimC);  // eave trim
        c.rect(-s0, ridge - inches(3), wl + s0 + s1, inches(5), c.pen(0.6, st.ink), trimC); // ridge cap
        c.rect(-s0, edge - inches(6), inches(4), ridge - edge + inches(6), c.pen(0.4, st.ink), trimC);
        c.rect(wl + s1 - inches(4), edge - inches(6), inches(4), ridge - edge + inches(6), c.pen(0.4, st.ink), trimC);
    } else {
        // The roof edge-on: rake trim along the gable with the overhang.
        const double edgeL = rt - side * slope(b);
        const double peak = l.ridgeHeight;
        const double tt = inches(7);
        c.poly({{-side, edgeL}, {wl / 2, peak}, {wl + side, edgeL}, {wl + side, edgeL - tt}, {wl / 2, peak - tt}, {-side, edgeL - tt}},
               outline, trimC);
        // Ridge cap end-on: two flanges down the slopes from a raised crown
        const double run = inches(6.5), cx = wl / 2;
        c.poly({{cx - run, peak - run * slope(b) + inches(0.75)}, {cx, peak + inches(1.75)}, {cx + run, peak - run * slope(b) + inches(0.75)},
                {cx + run, peak - run * slope(b)}, {cx, peak + inches(1)}, {cx - run, peak - run * slope(b)}},
               c.pen(0.5, st.ink), trimC);
    }

    // Openings
    for (const Opening &o : b.openings) {
        if (o.wall != w)
            continue;
        const double a = o.offset, y0 = openingBottom(o);
        switch (o.kind) {
        case OpeningKind::Overhead: {
            c.rect(a, 0, o.width, o.height, outline, st.colorFills ? QColor("#f3f1ec") : st.paper);
            const int panels = std::max(3, int(std::round(o.height / inches(21))));
            for (int i = 1; i < panels; ++i)
                c.line(a, o.height * i / panels, a + o.width, o.height * i / panels, c.pen(0.5, st.ink));
            c.rect(a - inches(4), 0, inches(4), o.height + inches(4), c.pen(0.4, st.ink), trimC);
            c.rect(a + o.width, 0, inches(4), o.height + inches(4), c.pen(0.4, st.ink), trimC);
            c.rect(a - inches(4), o.height, o.width + inches(8), inches(4), c.pen(0.4, st.ink), trimC);
            break;
        }
        case OpeningKind::Sliding: {
            const double hw = o.width / 2;
            for (double s0 : {a, a + hw}) {
                c.rect(s0, 0, hw, o.height + inches(2), outline, wallC);
                for (double u = s0 + inches(9); u < s0 + hw - 1; u += inches(9))
                    c.line(u, 0, u, o.height + inches(2), c.pen(0.3, ribC));
                c.line(s0, 0, s0 + hw, o.height, c.pen(0.6, st.ink));
                c.line(s0, o.height, s0 + hw, 0, c.pen(0.6, st.ink));
                c.rect(s0, 0, hw, o.height + inches(2), c.pen(0.8, st.ink));
            }
            c.rect(a - hw, o.height + inches(2), o.width * 2, inches(6), c.pen(0.5, st.ink), trimC);  // track hood
            break;
        }
        case OpeningKind::WalkDoor: {
            // 4" trim up the jambs and across the head, as on the overhead doors
            c.rect(a - inches(4), 0, inches(4), o.height + inches(4), c.pen(0.4, st.ink), trimC);
            c.rect(a + o.width, 0, inches(4), o.height + inches(4), c.pen(0.4, st.ink), trimC);
            c.rect(a - inches(4), o.height, o.width + inches(8), inches(4), c.pen(0.4, st.ink), trimC);
            c.rect(a, 0, o.width, o.height, outline, st.colorFills ? QColor("#f3f1ec") : st.paper);
            c.rect(a + inches(4), inches(4), o.width - inches(8), o.height - inches(8), c.pen(0.4, st.ink));
            const QPointF k = c.m(a + inches(4.5), inches(36));
            c.p.setBrush(st.ink);
            c.p.drawEllipse(k, std::max(1.0, inches(1.5) * c.s), std::max(1.0, inches(1.5) * c.s));
            break;
        }
        case OpeningKind::Window: {
            // 4" trim all round (jambs past the sill trim) and a drip cap over the head
            c.rect(a - inches(4), y0 - inches(4), o.width + inches(8), o.height + inches(8), c.pen(0.4, st.ink), trimC);
            c.rect(a - inches(4), y0 + o.height + inches(4), o.width + inches(8), inches(0.75), c.pen(0.4, st.ink), trimC);
            c.rect(a, y0, o.width, o.height, outline, st.colorFills ? QColor("#b9cfdc") : st.paper);
            c.line(a + o.width / 2, y0, a + o.width / 2, y0 + o.height, c.pen(0.6, st.ink));
            break;
        }
        }
    }
    drawAddOnsElevation(c, b, l, w);
    double gl = side, gr = side;
    elevationReach(b, w, &gl, &gr);
    c.line(-gl - feet(2), 0, wl + gr + feet(2), 0, c.pen(1.6, st.ink));  // grade
}

void drawElevations(Canvas &c, const PoleBarn &b, const BarnLayout &l)
{
    for (const WallFrame &f : wallArrangement(b, false, nullptr)) {
        c.dx = f.ox;
        c.dy = f.oy;
        drawSteelWall(c, b, l, f.w);
        const double wl = wallLength(b, f.w);
        // Heights at the left
        double el = 0, er = 0;
        elevationReach(b, f.w, &el, &er);
        c.dim(-el - feet(1.5), 0, -el - feet(1.5), b.eaveHeight, feet(0), QObject::tr("%1 EAVE").arg(len(b.eaveHeight)));
        if (isEndwall(f.w))
            c.dim(wl + er + feet(1.5), 0, wl + er + feet(1.5), l.ridgeHeight, 0, QObject::tr("%1 PEAK").arg(len(l.ridgeHeight)));
        c.title(wl / 2, -feet(1.2), QObject::tr("%1 ELEVATION").arg(wallName(f.w).section(QLatin1Char(' '), 0, 0).toUpper()),
                isEndwall(f.w) ? QObject::tr("endwall") : QObject::tr("sidewall"));
    }
    c.dx = c.dy = 0;
}

// ---------------------------------------------------------------- Wall framing

void drawWallFraming(Canvas &c, const PoleBarn &b, const BarnLayout &l, Wall w)
{
    const Style &st = c.st;
    const double wl = wallLength(b, w);
    const double pw = postWidth(b.postSize), pd = postDepth(b.postSize);
    const QColor wood = st.colorFills ? QColor("#e9d7b5") : st.paper;
    const QColor treated = st.colorFills ? QColor("#b9c99a") : st.paper;
    const QColor concrete = st.colorFills ? QColor("#d4d2cd") : st.paper;
    const QPen ln = c.pen(0.6, st.ink);
    const double embed = b.mount == PostMount::Embedded ? b.holeDepth - (b.footing == Footing::PrecastPad ? inches(4) : b.footingThickness) : 0;

    // Posts in this wall, with the sidewalls' corner posts seen end-on in an endwall.
    struct P { double u, w, h; };
    std::vector<P> posts;
    for (const Post &p : l.posts)
        if (p.wall == w)
            posts.push_back({alongOf(b, w, p.center), pw, p.height});
    if (isEndwall(w)) {
        const double h = b.bearing == TrussBearing::AtPosts ? b.eaveHeight + l.heelHeight : b.eaveHeight;
        posts.push_back({pd / 2, pd, h});
        posts.push_back({wl - pd / 2, pd, h});
    }
    // Footings below grade
    for (const P &p : posts) {
        if (b.mount == PostMount::Embedded) {
            const double r = b.holeDiameter / 2;
            c.rect(p.u - r, -b.holeDepth, 2 * r, b.holeDepth, c.pen(0.4, st.faint, Qt::DashLine));
            const double ft = b.footing == Footing::PrecastPad ? inches(4) : b.footingThickness;
            c.rect(p.u - r, -b.holeDepth, 2 * r, ft, c.pen(0.5, st.ink), concrete);
            if (b.collarHeight > 0)
                c.rect(p.u - r, -b.holeDepth + ft, 2 * r, b.collarHeight, c.pen(0.4, st.ink), concrete);
            c.rect(p.u - p.w / 2, -embed, p.w, embed, c.pen(0.5, st.ink, Qt::DashLine), treated);
        } else {
            const double r = b.pierDiameter / 2;
            c.rect(p.u - r, -b.holeDepth, 2 * r, b.holeDepth, c.pen(0.5, st.ink), concrete);
        }
    }
    // Splash board(s)
    std::vector<std::pair<double, double>> doors;
    for (const Opening &o : b.openings)
        if (o.wall == w && o.kind != OpeningKind::Window)
            doors.push_back({o.offset, o.offset + o.width});
    std::sort(doors.begin(), doors.end());
    for (int row = 0; row < (b.doubleSplash ? 2 : 1); ++row) {
        double at = 0;
        auto board = [&](double a, double z) { if (z > a) c.rect(a, row * inches(7.25), z - a, inches(7.25), ln, treated); };
        for (auto [a, z] : doors) {
            board(at, a);
            at = std::max(at, z);
        }
        board(at, wl);
    }
    // Posts
    for (const P &p : posts)
        c.rect(p.u - p.w / 2, 0, p.w, p.h, c.pen(0.7, st.ink), wood);
    // Girts
    for (const Girt &g : l.girts)
        if (g.wall == w) {
            const double face = b.girtMount == GirtMount::Bookshelf ? inches(1.5)
                                : b.girtSize == GirtSize::TwoByFour ? inches(3.5) : inches(5.5);
            c.rect(g.from, g.height, g.to - g.from, face, ln, wood);
        }
    // Headers
    for (const Header &h : l.headers)
        if (h.wall == w) {
            const double depth = h.size.contains(QLatin1String("LVL")) ? inches(14) : h.size.contains(QLatin1String("2x12")) ? inches(11.25)
                                 : h.size.contains(QLatin1String("2x10")) ? inches(9.25) : inches(7.25);
            c.rect(h.from - pw, h.height, h.to - h.from + 2 * pw, depth, c.pen(0.8, st.ink), wood);
            c.line(h.from - pw, h.height, h.to + pw, h.height + depth, c.pen(0.4, st.ink));
            c.text((h.from + h.to) / 2, h.height + depth + inches(2), QObject::tr("%1 HEADER").arg(h.size.toUpper()), 6, Qt::AlignHCenter | Qt::AlignBottom, st.ink);
        }
    // Headers, sills and jambs around windows and walk doors between the posts
    for (const OpeningFrame &f : l.openingFrames)
        if (f.wall == w)
            c.rect(f.from, f.bottom, f.to - f.from, f.top - f.bottom, c.pen(0.6, st.ink), wood);
    // Openings dashed
    for (const Opening &o : b.openings)
        if (o.wall == w) {
            c.rect(o.offset, openingBottom(o), o.width, o.height, c.pen(0.6, st.accent, Qt::DashLine));
            c.text(o.offset + o.width / 2, openingBottom(o) + o.height / 2, openingTag(o), 6, Qt::AlignCenter, st.accent);
        }
    // Top: carrier and truss heels, or the end truss.
    if (!isEndwall(w)) {
        if (!l.carrierSize.isEmpty()) {
            const double depth = l.carrierSize.contains(QLatin1String("2x10")) ? inches(9.25) : inches(11.25);
            c.rect(0, b.eaveHeight - depth, wl, depth, c.pen(0.8, st.ink), wood);
            c.text(wl / 2, b.eaveHeight - depth / 2, QObject::tr("%1 TRUSS CARRIER").arg(l.carrierSize.toUpper()), 6, Qt::AlignCenter, st.ink);
        }
        for (double x : l.trusses) {
            const double u = w == Wall::Front ? x : b.length - x;
            c.rect(u - inches(0.75), b.eaveHeight, inches(1.5), l.heelHeight, c.pen(0.5, st.ink), wood);
        }
        c.line(-b.gableOverhang, b.eaveHeight + l.heelHeight, wl + b.gableOverhang, b.eaveHeight + l.heelHeight, c.pen(0.6, st.ink));
        // purlin ends above the trusses
        const double pDepth = purlinDepth(b);
        c.rect(-b.gableOverhang, b.eaveHeight + l.heelHeight, wl + 2 * b.gableOverhang, pDepth, c.pen(0.4, st.ink), wood);
    } else {
        const double heel = l.heelHeight, rise = roofRise(b);
        const double e = b.eaveHeight;
        // Bottom chord
        c.rect(0, e, wl, inches(3.5), c.pen(0.7, st.ink), wood);
        // Top chords, overhang included
        const double oh = b.eaveOverhang;
        const double tcPlumb = inches(5.5) / std::cos(std::atan(slope(b)));  // plumb-cut tails
        c.poly({{-oh, e + heel - oh * slope(b) - tcPlumb}, {wl / 2, e + heel + rise - tcPlumb},
                {wl + oh, e + heel - oh * slope(b) - tcPlumb}, {wl + oh, e + heel - oh * slope(b)}, {wl / 2, e + heel + rise},
                {-oh, e + heel - oh * slope(b)}},
               c.pen(0.7, st.ink), wood);
        // Girt verticals at 24"
        for (double u = inches(24); u < wl - 1; u += inches(24)) {
            const double top = e + std::min(u, wl - u) * slope(b) + heel - inches(5.5) / std::cos(std::atan(slope(b)));
            if (top > e + inches(6))
                c.rect(u - inches(0.75), e + inches(3.5), inches(1.5), top - e - inches(3.5), c.pen(0.4, st.ink), wood);
        }
        // Redraw gable girts over the verticals
        for (const Girt &g : l.girts)
            if (g.wall == w && g.height > e)
                c.rect(g.from, g.height, g.to - g.from, b.girtMount == GirtMount::Bookshelf ? inches(1.5) : b.girtSize == GirtSize::TwoByFour ? inches(3.5) : inches(5.5),
                       ln, wood);
        c.text(wl / 2, e + rise / 3, QObject::tr("GABLE END TRUSS"), 6, Qt::AlignCenter, st.ink);
    }
    c.line(-feet(3), 0, wl + feet(3), 0, c.pen(1.6, st.ink));  // grade
    c.text(-feet(0.5), inches(2), QObject::tr("GRADE"), 5.5, Qt::AlignRight | Qt::AlignBottom, st.faint);

    // Post spacing along the bottom
    std::vector<double> pts{0, wl};
    for (const P &p : posts)
        if (p.u > pd && p.u < wl - pd)
            pts.push_back(p.u);
    std::sort(pts.begin(), pts.end());
    c.dimString(pts, true, -b.holeDepth, -feet(1.5));
    // Girt heights up the left
    std::vector<double> hs{0};
    for (const Girt &g : l.girts)
        if (g.wall == w && g.from < 1 && g.height < b.eaveHeight)
            hs.push_back(g.height);
    hs.push_back(b.eaveHeight);
    std::sort(hs.begin(), hs.end());
    hs.erase(std::unique(hs.begin(), hs.end(), [](double x, double y) { return std::abs(x - y) < 1; }), hs.end());
    c.dimString(hs, false, 0, feet(2.5));
    if (b.mount == PostMount::Embedded)
        c.dim(-feet(2.5), -b.holeDepth, -feet(2.5), 0, 0, len(b.holeDepth));
}

void drawWallFramingSheet(Canvas &c, const PoleBarn &b, const BarnLayout &l)
{
    const QString girts = QObject::tr("%1 girts %2 @ %3 o.c.")
                              .arg(b.girtSize == GirtSize::TwoByFour ? QStringLiteral("2x4") : QStringLiteral("2x6"),
                                   b.girtMount == GirtMount::Flat ? QObject::tr("flat") : QObject::tr("bookshelf"), ins(b.girtSpacing));
    for (const WallFrame &f : wallArrangement(b, true, nullptr)) {
        c.dx = f.ox;
        c.dy = f.oy;
        drawWallFraming(c, b, l, f.w);
        const double wl = wallLength(b, f.w);
        c.title(wl / 2, -b.holeDepth - feet(3.4), QObject::tr("%1 FRAMING").arg(wallName(f.w).toUpper()),
                QStringLiteral("%1 posts · %2 · %3 treated splash").arg(postSizeName(b.postSize), girts, b.doubleSplash ? QObject::tr("two 2x8") : QStringLiteral("2x8")));
    }
    c.dx = c.dy = 0;
}

// ---------------------------------------------------------------- Roof framing plan

void drawAddOnsRoofFraming(Canvas &c, const PoleBarn &b)
{
    const Style &st = c.st;
    const QColor wood = st.colorFills ? QColor("#e9d7b5") : st.paper;
    const double pw = postWidth(b.postSize), pd = postDepth(b.postSize);
    for (const AddOnGeometry &g : addOnGeometry(b)) {
        if (g.kind == AddOnKind::GablePorch) {
            for (Vec2 p : g.posts)
                c.rect(p.x - pw / 2, p.y - pd / 2, pw, pd, c.pen(0.4, st.faint), st.faint);
            continue;
        }
        const Vec2 dir = (g.b - g.a).normalized();
        auto Q = [&](double u, double d) {
            const Vec2 v = g.a + dir * u + g.out * d;
            return QPointF(v.x, v.y);
        };
        const double reach = leanReach(g);
        c.poly({Q(0, 0), Q(g.length, 0), Q(g.length, reach), Q(0, reach)}, c.pen(0.8, st.ink));
        for (Vec2 p : g.posts) {
            const bool along = std::abs(dir.x) > 0.5;
            const double sx = along ? pw : pd, sy = along ? pd : pw;
            c.rect(p.x - sx / 2, p.y - sy / 2, sx, sy, c.pen(0.4, st.faint), st.faint);
        }
        // Ledger on the wall, header on the outer posts
        c.poly({Q(0, -inches(1.5)), Q(g.length, -inches(1.5)), Q(g.length, 0), Q(0, 0)}, c.pen(0.6, st.ink), wood);
        c.poly({Q(0, g.depth - pd), Q(g.length, g.depth - pd), Q(g.length, g.depth), Q(0, g.depth)}, c.pen(0.6, st.ink), wood);
        // Purlins across the rafters
        const double cosL = std::cos(std::atan(g.pitch / 12.0));
        for (int i = 0; i < g.purlinRows; ++i) {
            const double d = std::min(inches(6) + i * inches(24) * cosL, reach - inches(2));
            const QPointF a = Q(0, d), z = Q(g.length, d);
            c.line(a.x(), a.y(), z.x(), z.y(), c.pen(0.5, st.dim));
        }
        // Rafters
        for (int i = 0; i < g.rafters; ++i) {
            const double u = std::clamp(i * g.length / std::max(1, g.rafters - 1), inches(0.75), g.length - inches(0.75));
            const QPointF a = Q(u, 0), z = Q(u, reach);
            c.line(a.x(), a.y(), z.x(), z.y(), c.pen(1.4, st.ink));
        }
        const QPointF mid = Q(g.length / 2, g.depth / 2);
        const QString t = QObject::tr("%1 RAFTERS @ %2 O.C., %3/12").arg(g.rafterSize.toUpper(), len(g.length / std::max(1, g.rafters - 1))).arg(g.pitch, 0, 'g', 3);
        const double ang = isEndwall(g.wall) ? 90 : 0;
        const QRectF r = QFontMetricsF([&] { QFont f = c.p.font(); f.setPointSizeF(6.5); return f; }()).boundingRect(t);
        c.p.save();
        c.p.translate(c.m(mid.x(), mid.y()));
        c.p.rotate(-ang);
        c.p.fillRect(QRectF(-r.width() / 2 - 3, -r.height() / 2 - 1, r.width() + 6, r.height() + 2), st.paper);
        c.p.restore();
        c.text(mid.x(), mid.y(), t, 6.5, Qt::AlignCenter, st.ink, false, ang);
    }
}

void drawRoofFraming(Canvas &c, const PoleBarn &b, const BarnLayout &l)
{
    const Style &st = c.st;
    const double W = b.width, L = b.length;
    const double pw = postWidth(b.postSize), pd = postDepth(b.postSize);
    const QColor wood = st.colorFills ? QColor("#e9d7b5") : st.paper;
    const double runL = roofRunLeft(b), runR = roofRunRight(b);
    c.rect(-runL, -b.eaveOverhang, L + runL + runR, W + 2 * b.eaveOverhang, c.pen(0.8, st.ink));
    c.rect(0, 0, L, W, c.pen(0.5, st.faint, Qt::DashLine));
    drawAddOnsRoofFraming(c, b);
    // Posts
    for (const Post &p : l.posts) {
        const bool end = isEndwall(p.wall);
        const double sx = end ? pd : pw, sy = end ? pw : pd;
        c.rect(p.center.x - sx / 2, p.center.y - sy / 2, sx, sy, c.pen(0.4, st.faint), st.faint);
    }
    // Carriers
    if (!l.carrierSize.isEmpty())
        for (double y : {0.0, W - pd})
            for (double yy : {y - inches(1.5), y + pd})
                c.rect(-(runL - b.gableOverhang), yy, L + (runL - b.gableOverhang) + (runR - b.gableOverhang), inches(1.5), c.pen(0.6, st.ink), wood);
    // Purlins
    const double cosT = std::cos(std::atan(slope(b)));
    const double sp = b.purlinSpacing * cosT;
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < l.purlinRows; ++i) {
            double off = -b.eaveOverhang + inches(1) + i * sp;
            if (off > W / 2 - inches(3))
                off = W / 2 - inches(3);
            const double y = side == 0 ? off : W - off;
            c.line(-runL, y, L + runR, y, c.pen(0.5, st.dim));
        }
    // Trusses
    for (size_t i = 0; i < l.trusses.size(); ++i) {
        const double x = l.trusses[i];
        const bool gable = i == 0 || i + 1 == l.trusses.size();
        c.line(x, -b.eaveOverhang, x, W + b.eaveOverhang, c.pen(gable ? 2.2 : 1.6, st.ink));
    }
    for (double x : porchTrusses(b))
        c.line(x, -b.eaveOverhang, x, W + b.eaveOverhang, c.pen(1.6, st.ink));
    c.line(-runL, W / 2, L + runR, W / 2, c.pen(0.8, st.ink, Qt::DashDotLine));
    // Labels
    const QString purl = QObject::tr("%1 PURLINS %2 @ %3 O.C.")
                             .arg(l.purlinSize.toUpper(), b.purlinMount == PurlinMount::Flat ? QObject::tr("FLAT") : QObject::tr("ON EDGE"), ins(b.purlinSpacing));
    const double lx = l.trusses.size() > 2 ? (l.trusses[1] + l.trusses[2]) / 2 : L / 2;
    auto label = [&](double x, double y, const QString &t) {
        const QRectF r = QFontMetricsF([&] { QFont f = c.p.font(); f.setPointSizeF(6.5); return f; }()).boundingRect(t);
        const QPointF at = c.m(x, y);
        c.p.fillRect(QRectF(at.x() - r.width() / 2 - 3, at.y() - r.height() / 2 - 1, r.width() + 6, r.height() + 2), st.paper);
        c.text(x, y, t, 6.5, Qt::AlignCenter, st.ink);
    };
    label(L / 2, W * 0.75, QObject::tr("%1 SPAN TRUSSES @ %2 O.C., %3/12").arg(len(W), len(l.trussSpacing)).arg(b.pitch, 0, 'g', 3));
    label(lx, W * 0.25, purl);
    label(L / 2, W / 2 + inches(10), QObject::tr("RIDGE"));
    if (!l.carrierSize.isEmpty())
        label(L / 2, inches(18), QObject::tr("%1 TRUSS CARRIER, EACH SIDE OF POST").arg(l.carrierSize.toUpper()));
    label(l.trusses.front() + feet(1.2), W * 0.6, QObject::tr("GABLE END TRUSS"));
    // Truss spacing along the back
    std::vector<double> xs{0, L};
    for (double x : l.trusses)
        if (x > 1 && x < L - 1)
            xs.push_back(x);
    std::sort(xs.begin(), xs.end());
    c.dimString(xs, true, W + reachOut(b, Wall::Back), feet(2));
    c.dim(-runL, -reachOut(b, Wall::Front), L + runR, -reachOut(b, Wall::Front), -feet(2.5));
    c.dim(-reachOut(b, Wall::Left), -b.eaveOverhang, -reachOut(b, Wall::Left), W + b.eaveOverhang, feet(2.5));
    for (const AddOnGeometry &g : addOnGeometry(b))
        if (g.kind == AddOnKind::GablePorch && isEndwall(g.wall)) {
            const double x = g.wall == Wall::Left ? -g.depth / 2 : L + g.depth / 2;
            label(x, W * 0.25, QObject::tr("PORCH"));
        }
}

// ---------------------------------------------------------------- Section

void drawSection(Canvas &c, const PoleBarn &b, const BarnLayout &l)
{
    const Style &st = c.st;
    const double W = b.width, pd = postDepth(b.postSize), e = b.eaveHeight;
    const double heel = l.heelHeight, rise = roofRise(b), k = slope(b);
    const double cosT = std::cos(std::atan(k));
    const QColor wood = st.colorFills ? QColor("#e9d7b5") : st.paper;
    const QColor treated = st.colorFills ? QColor("#b9c99a") : st.paper;
    const QColor concrete = st.colorFills ? QColor("#d4d2cd") : st.paper;
    const QColor steel = st.colorFills ? rgb(b.colors.roof) : st.ink;
    const QPen ln = c.pen(0.7, st.ink);
    const double oh = b.eaveOverhang;
    const double embed = b.mount == PostMount::Embedded ? b.holeDepth - (b.footing == Footing::PrecastPad ? inches(4) : b.footingThickness) : 0;
    const double faceT = b.girtMount == GirtMount::Flat ? inches(1.5) : 0;

    // Ground, slab, gravel
    c.line(-oh - feet(4), 0, W + oh + feet(4), 0, c.pen(1.6, st.ink));
    if (b.slab) {
        c.rect(0, -b.slabThickness, W, b.slabThickness, ln, concrete);
        c.rect(0, -b.slabThickness - inches(4), W, inches(4), c.pen(0.4, st.faint, Qt::DashLine));
    }
    // Posts both sides, holes and footings
    double carrierDepth = 0;
    if (!l.carrierSize.isEmpty())
        carrierDepth = l.carrierSize.contains(QLatin1String("2x10")) ? inches(9.25) : inches(11.25);
    const double postTop = b.bearing == TrussBearing::AtPosts ? e + heel : e;
    for (double u0 : {0.0, W - pd}) {
        const double cx = u0 + pd / 2;
        if (b.mount == PostMount::Embedded) {
            const double r = b.holeDiameter / 2;
            c.rect(cx - r, -b.holeDepth, 2 * r, b.holeDepth, c.pen(0.5, st.faint, Qt::DashLine));
            const double ft = b.footing == Footing::PrecastPad ? inches(4) : b.footingThickness;
            c.rect(cx - r, -b.holeDepth, 2 * r, ft, ln, concrete);
            if (b.collarHeight > 0)
                c.rect(cx - r, -b.holeDepth + ft, 2 * r, b.collarHeight, ln, concrete);
            c.rect(u0, -embed, pd, embed + postTop, c.pen(0.8, st.ink), wood);
            c.rect(u0, -embed, pd, embed, c.pen(0.8, st.ink), treated);
        } else {
            const double r = b.pierDiameter / 2;
            c.rect(cx - r, -b.holeDepth, 2 * r, b.holeDepth, ln, concrete);
            c.rect(u0, inches(1), pd, postTop - inches(1), c.pen(0.8, st.ink), wood);
            c.rect(u0 - inches(0.25), 0, pd + inches(0.5), inches(6), c.pen(0.6, st.ink));  // bracket
        }
        // Carrier plies
        if (carrierDepth > 0) {
            c.rect(u0 - inches(1.5), e - carrierDepth, inches(1.5), carrierDepth, ln, wood);
            c.rect(u0 + pd, e - carrierDepth, inches(1.5), carrierDepth, ln, wood);
        }
    }
    // Splash and girts, outside faces; steel
    for (int side = 0; side < 2; ++side) {
        const double outer = side == 0 ? 0.0 : W;
        const double dir = side == 0 ? -1 : 1;
        auto box = [&](double h, double thick, double height, const QColor &fill) {
            const double a = side == 0 ? outer - thick : outer;
            c.rect(a, h, thick, height, ln, fill);
        };
        for (int r = 0; r < (b.doubleSplash ? 2 : 1); ++r)
            box(r * inches(7.25), inches(1.5), inches(7.25), treated);
        const Wall wall = side == 0 ? Wall::Front : Wall::Back;
        for (const Girt &g : l.girts)
            if (g.wall == wall && g.from < 1) {
                if (b.girtMount == GirtMount::Flat)
                    box(g.height, inches(1.5), b.girtSize == GirtSize::TwoByFour ? inches(3.5) : inches(5.5), wood);
                else {
                    const double d = b.girtSize == GirtSize::TwoByFour ? inches(3.5) : inches(5.5);
                    c.rect(side == 0 ? outer : outer - d, g.height, d, inches(1.5), ln, wood);
                }
            }
        const double su = outer + dir * (std::max(faceT, inches(1.5)) + inches(0.4));
        c.line(su, 0, su, e + heel - inches(2), c.pen(1.4, st.colorFills ? rgb(b.colors.walls).darker(160) : st.ink));
    }
    // Truss: bottom chord, top chords with tails, Fink webs
    const double tcD = inches(5.5) / cosT;
    c.rect(0, e, W, inches(3.5), ln, wood);
    c.poly({{-oh, e + heel - oh * k - tcD}, {W / 2, e + heel + rise - tcD}, {W + oh, e + heel - oh * k - tcD},
            {W + oh, e + heel - oh * k}, {W / 2, e + heel + rise}, {-oh, e + heel - oh * k}},
           ln, wood);
    const QPen web = c.pen(1.8, st.ink);
    auto topY = [&](double u) { return e + heel - tcD / 2 + std::min(u, W - u) * k; };
    c.line(W / 3, e + inches(3.5), W / 4, topY(W / 4), web);
    c.line(W / 3, e + inches(3.5), W / 2, topY(W / 2) - tcD / 2, web);
    c.line(2 * W / 3, e + inches(3.5), W / 2, topY(W / 2) - tcD / 2, web);
    c.line(2 * W / 3, e + inches(3.5), 3 * W / 4, topY(3 * W / 4), web);
    // Purlins on the top chord, then the roof steel
    const double pDepth = purlinDepth(b);
    const double pWide = b.purlinMount == PurlinMount::Flat ? inches(3.5) : inches(1.5);
    const double ang = std::atan(k);
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < l.purlinRows; ++i) {
            double h = -oh + inches(1) + i * b.purlinSpacing * cosT;  // horizontal from the wall line
            if (h > W / 2 - inches(3))
                h = W / 2 - inches(3);
            const double u = side == 0 ? h : W - h;
            const double base = e + heel + h * k;
            // A small rotated box on the slope
            const double sx = std::cos(ang) * (side == 0 ? 1 : -1), sy = std::sin(ang);
            const double nx = -sy * (side == 0 ? 1 : -1) * (side == 0 ? 1 : -1), ny = std::cos(ang);
            const double hw = pWide / 2;
            const double nX = side == 0 ? -sy : sy;
            Q_UNUSED(nx);
            c.poly({{u - sx * hw, base - sy * hw}, {u + sx * hw, base + sy * hw}, {u + sx * hw + nX * pDepth, base + sy * hw + ny * pDepth},
                    {u - sx * hw + nX * pDepth, base - sy * hw + ny * pDepth}},
                   c.pen(0.5, st.ink), wood);
        }
    const double steelOff = pDepth / cosT + inches(0.5);
    c.polyline({{-oh, e + heel - oh * k + steelOff}, {W / 2, e + heel + rise + steelOff}, {W + oh, e + heel - oh * k + steelOff}},
               c.pen(2.0, steel));
    // Eave trim
    for (double u : {-oh, W + oh})
        c.rect(u - (u < 0 ? inches(1) : 0), e + heel - u * 0 - oh * k - tcD - inches(1), inches(1), tcD + steelOff + inches(1), c.pen(0.6, st.ink),
               st.colorFills ? rgb(b.colors.trim) : st.paper);
    if (oh > 0)
        for (int side = 0; side < 2; ++side) {
            const double a = side == 0 ? -oh : W;
            c.line(a, e + heel - oh * k - tcD, a + oh, e + heel - oh * k - tcD, c.pen(0.8, st.ink));
        }

    // Insulation and liner
    const QColor insul = st.colorFills ? QColor(240, 200, 120, 150) : QColor(0, 0, 0, 0);
    if (b.ceilingInsulation != CeilingInsulation::None) {
        const double depth = b.ceilingInsulation == CeilingInsulation::BlownOnLiner ? inches(15) : inches(9.5);
        const double z0 = e + inches(3.5), z1 = z0 + depth;
        std::vector<QPointF> pts{{0, z0}};
        for (int i = 0; i <= 60; ++i) {
            const double u = W * i / 60.0;
            pts.push_back({u, std::min(z1, e + heel - tcD + std::min(u, W - u) * k)});
        }
        pts.push_back({W, z0});
        QBrush hatch(st.colorFills ? QColor(200, 150, 60) : st.faint, Qt::BDiagPattern);
        c.poly(pts, Qt::NoPen, insul);
        c.poly(pts, c.pen(0.4, st.faint), hatch);
        c.line(0, e - inches(0.5), W, e - inches(0.5), c.pen(1.2, st.ink));  // ceiling liner
    }
    if (b.wallInsulation != WallInsulation::None) {
        QBrush hatch(st.colorFills ? QColor(200, 150, 60) : st.faint, Qt::FDiagPattern);
        const double top = e - carrierDepth;
        for (int side = 0; side < 2; ++side) {
            double a = 0, w = 0;
            if (b.wallInsulation == WallInsulation::SprayFoam) {
                // Foam on the back of the steel, between the girts
                w = inches(2);
                a = side == 0 ? 0.0 : W - w;
            } else {
                // Batts filling the post depth behind the liner
                w = pd;
                a = side == 0 ? 0.0 : W - pd;
            }
            c.rect(a, 0, w, top, Qt::NoPen, insul);
            c.rect(a, 0, w, top, c.pen(0.3, st.faint), hatch);
        }
    }
    if (b.wallLiner) {
        const double h = b.linerHeight > 0 ? std::min(b.linerHeight, e) : e;
        c.line(pd + inches(0.5), 0, pd + inches(0.5), h, c.pen(1.2, st.ink));
        c.line(W - pd - inches(0.5), 0, W - pd - inches(0.5), h, c.pen(1.2, st.ink));
    }

    // Lean-tos on the sidewalls, cut through
    for (const AddOnGeometry &g : addOnGeometry(b)) {
        if (g.kind != AddOnKind::LeanTo || isEndwall(g.wall))
            continue;
        const double sgn = g.wall == Wall::Front ? -1.0 : 1.0;
        const double base = g.wall == Wall::Front ? 0.0 : W;
        auto U = [&](double d) { return base + sgn * d; };
        const double reach = leanReach(g), top = leanTop(g);
        const double rdP = g.rafterDepth / std::cos(std::atan(g.pitch / 12.0));
        if (g.slab && b.slab)
            c.rect(std::min(U(0), U(g.depth)), -b.slabThickness, g.depth, b.slabThickness, ln, concrete);
        // Outer post, its hole or pier, and the header
        const double pa = std::min(U(g.depth - pd), U(g.depth));
        const double pc = pa + pd / 2;
        if (b.mount == PostMount::Embedded) {
            const double r = b.holeDiameter / 2, ft = b.footing == Footing::PrecastPad ? inches(4) : b.footingThickness;
            c.rect(pc - r, -b.holeDepth, 2 * r, b.holeDepth, c.pen(0.5, st.faint, Qt::DashLine));
            c.rect(pc - r, -b.holeDepth, 2 * r, ft, ln, concrete);
            c.rect(pa, -embed, pd, embed + g.low, c.pen(0.8, st.ink), wood);
            c.rect(pa, -embed, pd, embed, c.pen(0.8, st.ink), treated);
        } else {
            const double r = b.pierDiameter / 2;
            c.rect(pc - r, -b.holeDepth, 2 * r, b.holeDepth, ln, concrete);
            c.rect(pa, inches(1), pd, g.low - inches(1), c.pen(0.8, st.ink), wood);
        }
        c.rect(pa - inches(1.5), g.low - inches(9.25), inches(1.5), inches(9.25), ln, wood);
        c.rect(pa + pd, g.low - inches(9.25), inches(1.5), inches(9.25), ln, wood);
        // Ledger on the main posts, then the rafter and the steel
        const double la = g.wall == Wall::Front ? -faceT - inches(1.5) : W + faceT;
        c.rect(la, g.high - inches(1), inches(1.5), inches(11.25), ln, wood);
        c.poly({{U(0), leanUnder(g, 0)}, {U(reach), leanUnder(g, reach)}, {U(reach), leanUnder(g, reach) + rdP}, {U(0), leanUnder(g, 0) + rdP}}, ln, wood);
        c.polyline({{U(0), leanUnder(g, 0) + top}, {U(reach), leanUnder(g, reach) + top}}, c.pen(2.0, steel));
        c.rect(std::min(U(reach), U(reach + inches(1))), leanUnder(g, reach) - inches(1), inches(1), top + inches(1), c.pen(0.6, st.ink),
               st.colorFills ? rgb(b.colors.trim) : st.paper);
        if (g.enclosed) {
            const double su = U(g.depth + inches(0.75));
            c.line(su, 0, su, g.low, c.pen(1.4, st.colorFills ? rgb(b.colors.walls).darker(160) : st.ink));
        }
        // Lean-to sizes
        c.dim(U(0), -b.holeDepth - feet(1), U(g.depth), -b.holeDepth - feet(1), sgn > 0 ? -feet(1.2) : feet(1.2), len(g.depth));
        if (sgn > 0)
            c.dim(U(reach) + feet(1.5), 0, U(reach) + feet(1.5), g.low, 0, QObject::tr("%1 LOW").arg(len(g.low)));
        else
            c.dim(U(g.depth) + feet(1.5), 0, U(g.depth) + feet(1.5), g.low, 0, QObject::tr("%1 LOW").arg(len(g.low)));
        c.text((U(0) + U(g.depth)) / 2, leanUnder(g, g.depth / 2) - feet(0.8), QObject::tr("LEAN-TO, %1/12").arg(g.pitch, 0, 'g', 3),
               6, Qt::AlignHCenter | Qt::AlignTop, st.ink);
    }

    // Dimensions
    c.dim(0, -b.holeDepth - feet(1), W, -b.holeDepth - feet(1), -feet(1.2), QObject::tr("%1 SPAN").arg(len(W)));
    const double dl = std::max(oh, reachOut(b, Wall::Front));
    c.dim(-dl - feet(2.5), 0, -dl - feet(2.5), e, 0, QObject::tr("%1 EAVE").arg(len(e)));
    c.dim(-dl - feet(2.5), -b.holeDepth, -dl - feet(2.5), 0, 0, len(b.holeDepth));
    c.dim(-dl - feet(5), 0, -dl - feet(5), l.ridgeHeight, 0, QObject::tr("%1 TO PEAK").arg(len(l.ridgeHeight)));
    if (oh > 0)
        c.dim(W, e + heel + feet(2.5), W + oh, e + heel + feet(2.5), 0, len(oh));
    // Pitch triangle
    const double tx = W * 0.2, ty = e + heel + tx * k + steelOff + feet(1.2);
    c.line(tx, ty, tx + feet(2), ty, c.pen(0.6, st.ink));
    c.line(tx + feet(2), ty, tx + feet(2), ty + feet(2) * k, c.pen(0.6, st.ink));
    c.text(tx + feet(1), ty - inches(1), QStringLiteral("12"), 6.5, Qt::AlignHCenter | Qt::AlignTop, st.ink);
    c.text(tx + feet(2) + inches(2), ty + feet(1) * k, QString::number(b.pitch, 'g', 3), 6.5, Qt::AlignLeft | Qt::AlignVCenter, st.ink);

    // Callouts on the right, with leaders to the right-hand side of the section
    const double cx = W + std::max(oh, reachOut(b, Wall::Back)) + feet(4);
    struct Callout { double y; QString text; double tx, ty; };
    const QString purl = QObject::tr("%1 purlins %2 @ %3 o.c.").arg(l.purlinSize, b.purlinMount == PurlinMount::Flat ? QObject::tr("flat") : QObject::tr("on edge"), ins(b.purlinSpacing));
    const double pu = W - W / 4;
    std::vector<Callout> calls{
        {e + heel + rise + feet(1), QObject::tr("29 ga steel roofing%1").arg(b.condensation == Condensation::DripStop ? QObject::tr(" with drip stop")
                                                                           : b.condensation == Condensation::Blanket ? QObject::tr(" over faced blanket") : QString()),
         pu, e + heel + (W - pu) * k + steelOff},
        {e + heel + rise * 0.6, purl, pu + feet(2), e + heel + (W - pu - feet(2)) * k + pDepth / 2},
        {e + heel + rise * 0.2, QObject::tr("Trusses @ %1 o.c., %2/12").arg(len(l.trussSpacing)).arg(b.pitch, 0, 'g', 3), W - W / 3, e + inches(2)},
    };
    if (carrierDepth > 0)
        calls.push_back({e - feet(0.5), QObject::tr("%1 truss carrier each side of post").arg(l.carrierSize), W + inches(0.75), e - carrierDepth / 2});
    calls.push_back({e - feet(3), QObject::tr("%1 %2 girts @ %3 o.c.").arg(b.girtSize == GirtSize::TwoByFour ? QStringLiteral("2x4") : QStringLiteral("2x6"),
                                                                       b.girtMount == GirtMount::Flat ? QObject::tr("flat") : QObject::tr("bookshelf"), ins(b.girtSpacing)),
                     W + inches(0.75), e - feet(3)});
    calls.push_back({e - feet(5), QObject::tr("29 ga steel siding"), W + inches(2), e - feet(5)});
    calls.push_back({e - feet(7), QObject::tr("%1 post").arg(postSizeName(b.postSize)), W - pd / 2, e - feet(7)});
    calls.push_back({feet(2), QObject::tr("2x8 treated splash board%1").arg(b.doubleSplash ? QObject::tr(", two rows") : QString()), W + inches(0.75), inches(4)});
    if (b.slab)
        calls.push_back({-inches(2), QObject::tr("%1 concrete slab on 4\" gravel").arg(ins(b.slabThickness)), W - feet(2), -b.slabThickness / 2});
    if (b.mount == PostMount::Embedded) {
        const double ft = b.footing == Footing::PrecastPad ? inches(4) : b.footingThickness;
        if (b.collarHeight > 0)
            calls.push_back({-b.holeDepth + ft + feet(1.5), QObject::tr("%1 concrete collar").arg(ins(b.collarHeight)), W - pd / 2 + b.holeDiameter / 2 - inches(1),
                             -b.holeDepth + ft + b.collarHeight / 2});
        calls.push_back({-b.holeDepth - inches(6), b.footing == Footing::PrecastPad ? QObject::tr("Precast footing pad, %1").arg(ins(b.holeDiameter))
                                                                                  : QObject::tr("%1 x %2 poured footing").arg(ins(b.holeDiameter), ins(b.footingThickness)),
                         W - pd / 2 + b.holeDiameter / 2 - inches(1), -b.holeDepth + ft / 2});
    } else {
        calls.push_back({-feet(2), QObject::tr("Wet-set bracket on %1 pier").arg(ins(b.pierDiameter)), W - pd / 2 + b.pierDiameter / 2, -feet(1)});
    }
    switch (b.ceilingInsulation) {
    case CeilingInsulation::None: break;
    case CeilingInsulation::BlownOnLiner:
        calls.push_back({e + heel + rise * 0.4, QObject::tr("R-38 blown fiberglass on steel ceiling liner"), W - W / 5, e + inches(9)});
        break;
    case CeilingInsulation::BattsOnLiner:
        calls.push_back({e + heel + rise * 0.4, QObject::tr("R-30 batts on steel ceiling liner"), W - W / 5, e + inches(7)});
        break;
    }
    if (b.wallInsulation != WallInsulation::None)
        calls.push_back({e - feet(4), b.wallInsulation == WallInsulation::Batts ? QObject::tr("Faced batts and 6 mil vapor retarder")
                                                                               : QObject::tr("2\" closed-cell foam on the wall steel"),
                         W - pd / 2, e - feet(4)});
    if (b.wallLiner)
        calls.push_back({e - feet(6), b.linerHeight > 0 ? QObject::tr("Steel liner to %1").arg(len(std::min(b.linerHeight, e))) : QObject::tr("Steel liner, full height"),
                         W - pd - inches(0.5), std::min(b.linerHeight > 0 ? b.linerHeight : e, e) * 0.6});
    // Keep the callouts apart: top to bottom, at least a line apart.
    const double gap = 10 / c.s;
    std::sort(calls.begin(), calls.end(), [](const Callout &a, const Callout &z) { return a.y > z.y; });
    for (size_t i = 1; i < calls.size(); ++i)
        calls[i].y = std::min(calls[i].y, calls[i - 1].y - gap);
    for (const Callout &co : calls) {
        c.line(co.tx, co.ty, cx - inches(4), co.y, c.pen(0.4, st.dim));
        const QPointF tip = c.m(co.tx, co.ty);
        c.p.setBrush(st.dim);
        c.p.setPen(Qt::NoPen);
        c.p.drawEllipse(tip, 1.4, 1.4);
        c.text(cx, co.y, co.text, 6.5, Qt::AlignLeft | Qt::AlignVCenter, st.ink);
    }
}

// ---------------------------------------------------------------- Selection

void grip(Canvas &c, double x, double y)
{
    const QPointF at = c.m(x, y);
    c.p.setBrush(c.st.accent);
    c.p.setPen(QPen(c.st.paper, 1.2));
    c.p.drawEllipse(at, 4.5, 4.5);
}

void drawSelection(Canvas &c, Drawing d, const PoleBarn &b, const Opening &o)
{
    const QPen pen = c.pen(2.0, c.st.accent);
    if (d == Drawing::Plan) {
        const Vec2 in = inward(o.wall);
        const Vec2 a = wallPoint(b, o.wall, o.offset), z = wallPoint(b, o.wall, o.offset + o.width);
        const double out = feet(1), inn = feet(1.2);
        const Vec2 p0 = a - in * out, p1 = z - in * out, p2 = z + in * inn, p3 = a + in * inn;
        c.poly({{p0.x, p0.y}, {p1.x, p1.y}, {p2.x, p2.y}, {p3.x, p3.y}}, pen);
        for (Vec2 g : {a, z})
            grip(c, g.x, g.y);
        return;
    }
    if (d != Drawing::Elevations && d != Drawing::WallFraming)
        return;
    for (const WallFrame &f : wallArrangement(b, d == Drawing::WallFraming, nullptr))
        if (f.w == o.wall) {
            c.dx = f.ox;
            c.dy = f.oy;
            c.rect(o.offset - inches(4), openingBottom(o) - inches(4), o.width + inches(8), o.height + inches(8), pen);
            for (double u : {o.offset, o.offset + o.width})
                grip(c, u, openingBottom(o) + o.height / 2);
            grip(c, o.offset + o.width / 2, openingBottom(o) + o.height);
            c.dx = c.dy = 0;
        }
}

void drawHighlight(Canvas &c, Drawing d, const PoleBarn &b, Selection sel)
{
    const QPen pen = c.pen(2.0, c.st.accent);
    const bool plan = d == Drawing::Plan;
    switch (sel.part) {
    case Part::Opening:
        if (sel.index >= 0 && sel.index < int(b.openings.size()))
            drawSelection(c, d, b, b.openings[size_t(sel.index)]);
        return;
    case Part::AddOn: {
        const auto gs = addOnGeometry(b);
        if (!plan || sel.index < 0 || sel.index >= int(gs.size()))
            return;
        const AddOnGeometry &g = gs[size_t(sel.index)];
        const Vec2 dir = (g.b - g.a).normalized();
        auto Q = [&](double u, double dd) {
            const Vec2 v = g.a + dir * u + g.out * dd;
            return QPointF(v.x, v.y);
        };
        c.poly({Q(0, 0), Q(g.length, 0), Q(g.length, g.depth), Q(0, g.depth)}, pen);
        const QPointF outer = Q(g.length / 2, g.depth);
        grip(c, outer.x(), outer.y());
        if (g.kind == AddOnKind::LeanTo)
            for (double u : {0.0, g.length}) {
                const QPointF e = Q(u, g.depth / 2);
                grip(c, e.x(), e.y());
            }
        return;
    }
    case Part::Partition: {
        if (!plan || sel.index < 0 || sel.index >= int(b.partitions.size()))
            return;
        const Partition &p = b.partitions[size_t(sel.index)];
        const Vec2 dd = (p.b - p.a).normalized(), n = dd.perpendicular() * (partitionThickness(p) / 2 + inches(3));
        const Vec2 a0 = p.a + n, a1 = p.b + n, b1 = p.b - n, b0 = p.a - n;
        c.poly({{a0.x, a0.y}, {a1.x, a1.y}, {b1.x, b1.y}, {b0.x, b0.y}}, pen);
        grip(c, p.a.x, p.a.y);
        grip(c, p.b.x, p.b.y);
        return;
    }
    case Part::Wall: {
        const Wall w = Wall(std::clamp(sel.index, 0, 3));
        const double wl = wallLength(b, w);
        if (plan) {
            const Vec2 a = wallPoint(b, w, 0), z = wallPoint(b, w, wl), m = wallPoint(b, w, wl / 2);
            const Vec2 o = inward(w) * -feet(0.6);
            c.line(a.x + o.x, a.y + o.y, z.x + o.x, z.y + o.y, c.pen(3.0, c.st.accent));
            grip(c, m.x + o.x, m.y + o.y);
            return;
        }
        if (d != Drawing::Elevations && d != Drawing::WallFraming)
            return;
        for (const WallFrame &f : wallArrangement(b, d == Drawing::WallFraming, nullptr))
            if (f.w == w) {
                c.dx = f.ox;
                c.dy = f.oy;
                std::vector<QPointF> pts{{0, 0}, {wl, 0}, {wl, b.eaveHeight}};
                if (isEndwall(w))
                    pts.push_back({wl / 2, wallTop(b, w, wl / 2)});
                pts.push_back({0, b.eaveHeight});
                c.poly(pts, pen);
                c.dx = c.dy = 0;
            }
        return;
    }
    case Part::Roof: {
        if (!plan && d != Drawing::RoofFraming)
            return;
        const double runL = roofRunLeft(b), runR = roofRunRight(b), W = b.width, L = b.length;
        c.rect(-runL, -b.eaveOverhang, L + runL + runR, W + 2 * b.eaveOverhang, pen);
        grip(c, L / 2, -b.eaveOverhang);
        grip(c, L / 2, W + b.eaveOverhang);
        grip(c, -runL, W / 2);
        grip(c, L + runR, W / 2);
        return;
    }
    default: return;
    }
}

// ---------------------------------------------------------------- Extents

struct Frame {
    double x0, y0, x1, y1;  // model bounds
};
Frame frameOf(Drawing d, const PoleBarn &b)
{
    const BarnLayout l = layout(b);
    switch (d) {
    case Drawing::Plan:
    case Drawing::RoofFraming:
        return {-reachOut(b, Wall::Left) - feet(9), -reachOut(b, Wall::Front) - feet(9), b.length + reachOut(b, Wall::Right) + feet(9),
                b.width + reachOut(b, Wall::Back) + feet(9)};
    case Drawing::Elevations:
    case Drawing::WallFraming: {
        QSizeF ext;
        wallArrangement(b, d == Drawing::WallFraming, &ext);
        return {0, 0, ext.width(), ext.height()};
    }
    case Drawing::Section:
        return {-reachOut(b, Wall::Front) - feet(7), -b.holeDepth - feet(4), b.width + reachOut(b, Wall::Back) + feet(4) + std::max(feet(21), b.width * 0.6),
                l.ridgeHeight + feet(4)};
    }
    return {0, 0, 1, 1};
}

} // namespace

QString drawingTitle(Drawing d)
{
    switch (d) {
    case Drawing::Plan: return QObject::tr("Floor plan");
    case Drawing::Elevations: return QObject::tr("Elevations");
    case Drawing::WallFraming: return QObject::tr("Wall framing");
    case Drawing::RoofFraming: return QObject::tr("Roof framing");
    case Drawing::Section: return QObject::tr("Section");
    }
    return {};
}

Style Style::screen()
{
    const Theme &t = theme();
    Style s;
    s.paper = t.paper;
    s.ink = t.ink;
    s.faint = t.faintInk;
    s.dim = t.dimension;
    s.accent = t.selection;
    s.colorFills = true;
    return s;
}
Style Style::print()
{
    Style s;
    s.paper = Qt::white;
    s.ink = QColor("#1c1917");
    s.faint = QColor("#8a8178");
    s.dim = QColor("#3b3631");
    s.accent = QColor("#b4561c");
    s.colorFills = true;
    return s;
}

QSizeF drawingExtent(Drawing d, const PoleBarn &b)
{
    const Frame f = frameOf(d, b);
    return {f.x1 - f.x0, f.y1 - f.y0};
}

Mapping paintDrawing(QPainter &p, const QRectF &area, Drawing d, const PoleBarn &b, const Style &style, double ptPerMm, Selection selected)
{
    const Frame f = frameOf(d, b);
    const double fw = f.x1 - f.x0, fh = f.y1 - f.y0;
    const double s = ptPerMm > 0 ? ptPerMm : std::min(area.width() / fw, area.height() / fh);
    const double ox = area.center().x() - (f.x0 + fw / 2) * s;
    const double oy = area.center().y() + (f.y0 + fh / 2) * s;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    Canvas c{p, style, s, ox, oy};
    const BarnLayout l = layout(b);
    switch (d) {
    case Drawing::Plan: drawPlan(c, b, l); break;
    case Drawing::Elevations: drawElevations(c, b, l); break;
    case Drawing::WallFraming: drawWallFramingSheet(c, b, l); break;
    case Drawing::RoofFraming: drawRoofFraming(c, b, l); break;
    case Drawing::Section: drawSection(c, b, l); break;
    }
    drawHighlight(c, d, b, selected);
    p.restore();
    return {s, ox, oy};
}

bool isEditable(Drawing d) { return d == Drawing::Plan || d == Drawing::Elevations || d == Drawing::WallFraming || d == Drawing::RoofFraming; }

WallSpot wallSpotAt(Drawing d, const PoleBarn &b, QPointF m)
{
    WallSpot best;
    if (d == Drawing::Plan || d == Drawing::RoofFraming) {
        best.distance = 1e18;
        for (Wall w : kWalls) {
            const double wl = wallLength(b, w);
            const Vec2 a = wallPoint(b, w, 0), z = wallPoint(b, w, wl);
            const Vec2 p{m.x(), m.y()};
            const Vec2 dir = (z - a).normalized();
            const double along = std::clamp(dot(p - a, dir), 0.0, wl);
            const double dist = distance(p, a + dir * along);
            if (dist < best.distance)
                best = {true, w, along, 0, dist};
        }
        return best;
    }
    if (d != Drawing::Elevations && d != Drawing::WallFraming)
        return best;
    const BarnLayout l = layout(b);
    for (const WallFrame &f : wallArrangement(b, d == Drawing::WallFraming, nullptr)) {
        const double wl = wallLength(b, f.w), side = sideOverhang(b, f.w);
        const double u = m.x() - f.ox, v = m.y() - f.oy;
        if (u > -side - feet(2) && u < wl + side + feet(2) && v > -feet(3) && v < l.ridgeHeight + feet(2))
            return {true, f.w, std::clamp(u, 0.0, wl), v, 0};
    }
    return best;
}

OpeningHit openingAt(Drawing d, const PoleBarn &b, QPointF m, double tol)
{
    const WallSpot spot = wallSpotAt(d, b, m);
    if (!spot.valid)
        return {};
    const bool plan = d == Drawing::Plan;
    if (plan && spot.distance > std::max(tol, feet(1.5)))
        return {};
    // Prefer the smallest opening under the point (a window inside a big door's reach).
    OpeningHit best;
    double bestW = 1e18;
    for (int i = 0; i < int(b.openings.size()); ++i) {
        const Opening &o = b.openings[size_t(i)];
        if (o.wall != spot.wall)
            continue;
        if (spot.along < o.offset - tol || spot.along > o.offset + o.width + tol)
            continue;
        if (!plan && (spot.height < openingBottom(o) - tol || spot.height > openingBottom(o) + o.height + tol))
            continue;
        if (o.width >= bestW)
            continue;
        bestW = o.width;
        best.index = i;
        const double edge = std::min(tol, o.width / 4);
        best.grip = std::abs(spot.along - o.offset) < edge ? Grip::Left
                    : std::abs(spot.along - (o.offset + o.width)) < edge ? Grip::Right : Grip::Body;
        // Elevations: the head of a door or window drags its height.
        if (!plan && best.grip == Grip::Body && std::abs(spot.height - (openingBottom(o) + o.height)) < std::min(tol, o.height / 4))
            best.grip = Grip::Outer;
    }
    return best;
}

QPointF wallOrigin(Drawing d, const PoleBarn &b, Wall w)
{
    if (d != Drawing::Elevations && d != Drawing::WallFraming)
        return {};
    for (const WallFrame &f : wallArrangement(b, d == Drawing::WallFraming, nullptr))
        if (f.w == w)
            return {f.ox, f.oy};
    return {};
}

PartHit partAt(Drawing d, const PoleBarn &b, QPointF m, double tol)
{
    PartHit hit;
    const Vec2 p{m.x(), m.y()};
    const double W = b.width, L = b.length;
    if (d == Drawing::Plan || d == Drawing::Elevations || d == Drawing::WallFraming) {
        const OpeningHit o = openingAt(d, b, m, tol);
        if (o.index >= 0) {
            hit.part = Part::Opening;
            hit.index = o.index;
            hit.grip = o.grip;
            return hit;
        }
    }
    if (d == Drawing::Plan) {
        // Inside walls: their ends, then along them.
        for (int i = int(b.partitions.size()) - 1; i >= 0; --i) {
            const Partition &q = b.partitions[size_t(i)];
            if (distance(p, q.a) <= tol * 1.3)
                return {Part::Partition, i, Grip::EndA};
            if (distance(p, q.b) <= tol * 1.3)
                return {Part::Partition, i, Grip::EndB};
        }
        for (int i = int(b.partitions.size()) - 1; i >= 0; --i) {
            const Partition &q = b.partitions[size_t(i)];
            if (distance(p, closestPointOnSegment(p, q.a, q.b)) <= tol + partitionThickness(q) / 2)
                return {Part::Partition, i, Grip::Body};
        }
        // Sidewall posts between the corners: drag one to change the bay spacing.
        const BarnLayout l = layout(b);
        const double pw = postWidth(b.postSize), pd = postDepth(b.postSize);
        for (int i = 0; i < int(l.posts.size()); ++i) {
            const Post &q = l.posts[size_t(i)];
            if (isEndwall(q.wall) || q.corner || q.jamb)
                continue;
            if (std::abs(p.x - q.center.x) <= pw / 2 + tol && std::abs(p.y - q.center.y) <= pd / 2 + tol)
                return {Part::Post, i, Grip::Body};
        }
        // The walls themselves: drag one in or out.
        const double t = steelThickness(b);
        for (Wall w : kWalls) {
            const double wl = wallLength(b, w);
            const Vec2 a = wallPoint(b, w, 0), z = wallPoint(b, w, wl);
            const Vec2 c = closestPointOnSegment(p, a, z);
            const Vec2 mid = c - inward(w) * (t / 2);
            if (distance(p, mid) <= tol + t / 2)
                return {Part::Wall, int(w), Grip::Body};
        }
        // Lean-tos and porches: the outer edge, the ends, or anywhere on them.
        const auto gs = addOnGeometry(b);
        for (int i = int(gs.size()) - 1; i >= 0; --i) {
            const AddOnGeometry &g = gs[size_t(i)];
            const Vec2 dir = (g.b - g.a).normalized();
            const double u = dot(p - g.a, dir), v = dot(p - g.a, g.out);
            if (u < -tol || u > g.length + tol || v < -tol || v > g.depth + tol)
                continue;
            if (std::abs(v - g.depth) <= tol)
                return {Part::AddOn, i, Grip::Outer};
            if (g.kind == AddOnKind::LeanTo && std::abs(u) <= tol)
                return {Part::AddOn, i, Grip::Left};
            if (g.kind == AddOnKind::LeanTo && std::abs(u - g.length) <= tol)
                return {Part::AddOn, i, Grip::Right};
            return {Part::AddOn, i, Grip::Body};
        }
        // The roof edge: eaves along the sidewalls, rakes past the endwalls.
        const double runL = roofRunLeft(b), runR = roofRunRight(b);
        const bool alongX = p.x >= -runL - tol && p.x <= L + runR + tol;
        const bool alongY = p.y >= -b.eaveOverhang - tol && p.y <= W + b.eaveOverhang + tol;
        if (alongX && std::abs(p.y + b.eaveOverhang) <= tol)
            return {Part::Roof, int(Wall::Front), Grip::Outer};
        if (alongX && std::abs(p.y - W - b.eaveOverhang) <= tol)
            return {Part::Roof, int(Wall::Back), Grip::Outer};
        if (alongY && std::abs(p.x + runL) <= tol)
            return {Part::Roof, int(Wall::Left), Grip::Outer};
        if (alongY && std::abs(p.x - L - runR) <= tol)
            return {Part::Roof, int(Wall::Right), Grip::Outer};
        if (p.x > 0 && p.x < L && p.y > 0 && p.y < W)
            return {};  // the floor: nothing to pick
        if (alongX && alongY)
            return {Part::Roof, -1, Grip::Body};
        return {};
    }
    if (d == Drawing::RoofFraming) {
        const BarnLayout l = layout(b);
        if (p.y >= -b.eaveOverhang - tol && p.y <= W + b.eaveOverhang + tol)
            for (int i = 1; i + 1 < int(l.trusses.size()); ++i)
                if (std::abs(p.x - l.trusses[size_t(i)]) <= tol)
                    return {Part::Truss, i, Grip::Body};
        const double cosT = std::cos(std::atan(slope(b)));
        const double sp = b.purlinSpacing * cosT;
        if (p.x >= -roofRunLeft(b) && p.x <= L + roofRunRight(b))
            for (int side = 0; side < 2; ++side)
                for (int i = 1; i < l.purlinRows; ++i) {
                    const double off = -b.eaveOverhang + inches(1) + i * sp;
                    if (off > W / 2 - inches(3))
                        break;
                    const double y = side == 0 ? off : W - off;
                    if (std::abs(p.y - y) <= tol)
                        return {Part::Purlin, i, Grip::Body};
                }
        if (p.x >= -roofRunLeft(b) && p.x <= L + roofRunRight(b) && p.y >= -b.eaveOverhang && p.y <= W + b.eaveOverhang)
            return {Part::Roof, -1, Grip::Body};
        return {};
    }
    if (d != Drawing::Elevations && d != Drawing::WallFraming)
        return {};
    const WallSpot spot = wallSpotAt(d, b, m);
    if (!spot.valid)
        return {};
    const Wall w = spot.wall;
    const double wl = wallLength(b, w);
    const QPointF o = wallOrigin(d, b, w);
    const double u = m.x() - o.x(), v = m.y() - o.y();
    hit.index = int(w);
    hit.along = std::clamp(u, 0.0, wl);
    hit.height = v;
    hit.grip = Grip::Body;
    if (u < -tol || u > wl + tol)
        return {};
    if (isEndwall(w) && std::abs(u - wl / 2) <= std::max(tol, wl * 0.08) && std::abs(v - wallTop(b, w, wl / 2)) <= tol * 1.5) {
        hit.part = Part::Ridge;
        return hit;
    }
    const bool atEave = std::abs(v - b.eaveHeight) <= tol && (!isEndwall(w) || u <= tol * 2 || u >= wl - tol * 2);
    if (atEave) {
        hit.part = Part::Eave;
        return hit;
    }
    if (d == Drawing::WallFraming) {
        // Girt rows below the eave; the top girt stays under the eave.
        const BarnLayout l = layout(b);
        std::vector<double> rows;
        for (const Girt &g : l.girts)
            if (g.wall == w && g.height < b.eaveHeight - inches(8))
                rows.push_back(g.height);
        std::sort(rows.begin(), rows.end());
        rows.erase(std::unique(rows.begin(), rows.end(), [](double x, double y) { return std::abs(x - y) < 1; }), rows.end());
        const double depth = b.girtSize == GirtSize::TwoByFour ? inches(3.5) : inches(5.5);
        auto spans = [&](double h) {
            return std::any_of(l.girts.begin(), l.girts.end(),
                               [&](const Girt &g) { return g.wall == w && std::abs(g.height - h) < 1 && u >= g.from && u <= g.to; });
        };
        for (size_t i = 1; i < rows.size(); ++i)
            if (v >= rows[i] - tol && v <= rows[i] + depth + tol && spans(rows[i])) {
                hit.part = Part::Girt;
                hit.index = int(i);
                hit.height = rows[0];  // the first row, which the spacing is counted from
                return hit;
            }
    }
    if (d == Drawing::Elevations && b.wainscotHeight > 0 && std::abs(v - b.wainscotHeight) <= tol) {
        hit.part = Part::Wainscot;
        return hit;
    }
    if (v >= -tol && v <= wallTop(b, w, hit.along) + tol) {
        hit.part = Part::Wall;
        return hit;
    }
    return {};
}

QStringList generalNotes(const PoleBarn &b)
{
    QStringList n;
    n << QObject::tr("DESIGN LOADS: ground snow %1, wind %2, exposure %3, soil bearing %4, frost depth %5.")
             .arg(b.groundSnow, b.windSpeed, b.exposure, b.soilBearing, len(b.frostDepth));
    n << QObject::tr("Post-frame buildings usually need an engineer's seal (IRC R301.1.3, IBC 2306.1, ASABE EP 484/486/559). "
                     "Member sizes shown are typical starting points; confirm with the engineer and truss supplier.");
    n << QObject::tr("Trusses designed and stamped by the truss supplier; install bracing per the truss drawings.");
    if (b.mount == PostMount::Embedded)
        n << QObject::tr("Embedded posts are ground-contact treated (UC4B) below grade, set on a footing with an uplift collar or cleats.");
    else
        n << QObject::tr("Posts on wet-set brackets cast into concrete piers.");
    n << QObject::tr("Building dimensions are to the outside face of the posts.");
    return n;
}

} // namespace barnview
