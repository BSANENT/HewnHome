#include "interior.h"

#include "builtins.h"

#include "cabinets.h"
#include "ceiling.h"
#include "finishes.h"
#include "fixtures.h"
#include "units.h"

#include <QStringList>
#include <algorithm>
#include <cmath>
#include <map>

namespace hewn {

namespace {

double in(double inches) { return units::inches(inches); }
double cross(Vec2 u, Vec2 v) { return u.x * v.y - u.y * v.x; }

using K = FixtureKind;

bool isCeilingMounted(K k)
{
    return k == K::CeilingLight || k == K::RecessedLight || k == K::CeilingFan || k == K::SmokeAlarm || k == K::ExhaustFan;
}

// Cabinets, appliances and plumbing: what makes a wall worth an elevation.
bool worthDrawing(K k) { return !isFurniture(k) && !isElectrical(k) && k != K::Island; }

QString compass(Vec2 outward)
{
    if (std::abs(outward.y) >= std::abs(outward.x))
        return outward.y > 0 ? QStringLiteral("north") : QStringLiteral("south");
    return outward.x > 0 ? QStringLiteral("east") : QStringLiteral("west");
}

struct Draw {
    InteriorElevation &e;
    void rect(ElevPart part, double x0, double y0, double x1, double y1)
    {
        if (x1 - x0 > 0.5 && y1 - y0 > 0.5)
            e.shapes.push_back({part, {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}});
    }
    void poly(ElevPart part, Polygon p) { e.shapes.push_back({part, std::move(p)}); }
    void line(double x0, double y0, double x1, double y1) { e.lines.push_back({{x0, y0}, {x1, y1}}); }
    void circle(double x, double y, double r) { e.circles.push_back({{x, y}, r}); }
    void text(double x, double y, const QString &t, double h = in(3.5)) { e.texts.push_back({{x, y}, t, h}); }

    // Doors (and a drawer band) on a cabinet face between y0 and y1.
    void cabinetFace(double x0, double x1, double y0, double y1, bool drawer, bool handlesLow)
    {
        double doorTop = y1;
        if (drawer && y1 - y0 > in(20)) {
            doorTop = y1 - in(6);
            line(x0, doorTop, x1, doorTop);
            const double c = (x0 + x1) / 2;
            line(c - in(2), y1 - in(3), c + in(2), y1 - in(3));
        }
        const int doors = x1 - x0 > in(24) ? 2 : 1;
        const double w = (x1 - x0) / doors;
        for (int i = 1; i < doors; ++i)
            line(x0 + w * i, y0, x0 + w * i, doorTop);
        for (int i = 0; i < doors; ++i) {
            // Handles at the opening edge.
            const double hx = doors == 2 ? (i == 0 ? x0 + w - in(2) : x0 + w + in(2)) : x1 - in(2);
            const double hy = handlesLow ? y0 + in(3) : doorTop - in(3);
            line(hx, hy - in(1.5) * (handlesLow ? 0 : 2), hx, hy + in(1.5) * (handlesLow ? 2 : 0));
        }
    }
    void faucet(double c, double counter)
    {
        line(c, counter, c, counter + in(12));
        line(c, counter + in(12), c + in(5), counter + in(9));
    }
};

// A cabinet from its shape: the box, toe kick, counter and backsplash, and the
// doors and drawers on the faces turned toward the viewer. `xOf` maps a plan
// point to the elevation's x; `toward` points from the wall at the viewer.
template <typename XOf>
void drawCabinet(Draw &dr, const Project &p, const Fixture &f, XOf xOf, Vec2 toward)
{
    const CabinetShape s = cabinetShape(f);
    const CabinetSides sides = cabinetSides(p, f);
    const double E = f.elevation;
    double xl = 1e18, xr = -1e18;
    for (Vec2 p : s.outline) {
        const double x = xOf(cabinetToPlan(f, p));
        xl = std::min(xl, x);
        xr = std::max(xr, x);
    }
    dr.rect(s.appliance ? ElevPart::Appliance : ElevPart::Cabinet, xl, E, xr, E + s.bodyTop);
    if (s.toe > 0)
        dr.line(xl, E + s.toe, xr, E + s.toe);
    // Which way the cabinet's own left to right runs in this drawing.
    const bool flipped = xOf(cabinetToPlan(f, {f.width, 0})) < xOf(cabinetToPlan(f, {0, 0}));
    const int leftSide = flipped ? 1 : 0;  // the cabinet side drawn at xl
    const double in75 = in(0.75);
    if (sides.panel[leftSide])
        dr.rect(ElevPart::Cabinet, xl - in75, E, xl, E + s.bodyTop);
    if (sides.panel[1 - leftSide])
        dr.rect(ElevPart::Cabinet, xr, E, xr + in75, E + s.bodyTop);
    if (!s.counter.empty()) {
        dr.rect(ElevPart::Counter, xl, E + s.bodyTop, xr, E + f.height);
        if (f.backsplash == Backsplash::Short)
            dr.rect(ElevPart::Backsplash, xl, E + f.height, xr, E + f.height + in(4));
        else if (f.backsplash == Backsplash::FullHeight)
            dr.rect(ElevPart::Tile, xl, E + f.height, xr, backsplashTop(p, f));
    }
    if (f.crown && takesCrown(f.kind)) {
        const double l = sides.exposed[leftSide] ? in(2.5) : 0, r = sides.exposed[1 - leftSide] ? in(2.5) : 0;
        dr.rect(ElevPart::Cabinet, xl - l * 0.4, E + s.bodyTop, xr + r * 0.4, E + s.bodyTop + in(1.5));
        dr.rect(ElevPart::Cabinet, xl - l, E + s.bodyTop + in(1.5), xr + r, E + s.bodyTop + in(3.5));
    }
    if (f.lightRail && isWallHung(f.kind) && isCabinet(f.kind))
        dr.rect(ElevPart::Cabinet, xl, E - in(1.5), xr, E);
    auto box = [&](double x0, double z0, double x1, double z1) {
        dr.line(x0, z0, x1, z0);
        dr.line(x1, z0, x1, z1);
        dr.line(x1, z1, x0, z1);
        dr.line(x0, z1, x0, z0);
    };
    for (const CabinetFace &face : s.faces) {
        if (dot(cabinetDirToPlan(f, face.normal), toward) < 0.6)
            continue;
        const double pa = xOf(cabinetToPlan(f, face.a)), pb = xOf(cabinetToPlan(f, face.b));
        const double len = face.length(), dir = pb >= pa ? 1.0 : -1.0;
        for (const CabinetFront &c : face.fronts) {
            const double g = in(1.0 / 16);
            const double xa = pa + (pb - pa) * c.x0 / len, xb = pa + (pb - pa) * c.x1 / len;
            const double x0 = std::min(xa, xb) + g, x1 = std::max(xa, xb) - g, z0 = E + c.z0 + g, z1 = E + c.z1 - g;
            const double w = x1 - x0, h = z1 - z0;
            if (c.part == FrontPart::Oven || c.part == FrontPart::Microwave) {
                dr.rect(ElevPart::Appliance, x0, z0, x1, z1);
                const double m = in(2.5);
                if (c.part == FrontPart::Oven) {
                    dr.rect(ElevPart::Glass, x0 + m, z0 + m, x1 - m, z1 - in(6));
                    dr.line(x0 + in(3), z1 - in(3.5), x1 - in(3), z1 - in(3.5));
                    dr.text((x0 + x1) / 2, z0 + in(4), QStringLiteral("OVEN"), in(2.5));
                } else {
                    dr.rect(ElevPart::Glass, dir > 0 ? x0 + m : x0 + w * 0.3, z0 + m, dir > 0 ? x0 + w * 0.7 : x1 - m, z1 - m);
                    dr.text((x0 + x1) / 2, z1 + in(2), QStringLiteral("MICROWAVE"), in(2.5));
                }
                continue;
            }
            box(x0, z0, x1, z1);
            if (c.part == FrontPart::Blind || c.part == FrontPart::Panel)
                continue;
            const CabinetStyle style = c.part != FrontPart::Door && f.cabinetStyle == CabinetStyle::Glass ? CabinetStyle::Shaker : f.cabinetStyle;
            const double rail = std::min({in(2.25), w / 4, h / 4});
            if (style == CabinetStyle::Glass)
                dr.rect(ElevPart::Glass, x0 + rail, z0 + rail, x1 - rail, z1 - rail);
            if (style != CabinetStyle::Slab)
                box(x0 + rail, z0 + rail, x1 - rail, z1 - rail);
            if (style == CabinetStyle::RaisedPanel && w > 4 * rail && h > 4 * rail)
                box(x0 + rail + in(0.75), z0 + rail + in(0.75), x1 - rail - in(0.75), z1 - rail - in(0.75));
            if (c.part == FrontPart::Drawer) {
                const double l = std::clamp(w / 3, in(3), in(8)), zc = h <= in(8) ? (z0 + z1) / 2 : z1 - in(2.5);
                dr.line((x0 + x1) / 2 - l / 2, zc, (x0 + x1) / 2 + l / 2, zc);
            } else if (c.part == FrontPart::Door) {
                const bool hingeRight = c.hinge * dir > 0;
                const double hx = hingeRight ? x0 + in(1.75) : x1 - in(1.75);
                const double l = std::min(in(4), h / 3);
                const double zA = (z0 + z1) / 2 > in(48) ? z0 + in(2) : z1 - in(2) - l;
                dr.line(hx, zA, hx, zA + l);
            }
        }
    }
}

} // namespace

std::vector<InteriorElevation> interiorElevations(const Project &p)
{
    if (p.hasDemolition())
        return interiorElevations(asBuilt(p));
    std::vector<InteriorElevation> out;
    const Defaults &df = p.defaults;
    for (const Level &level : p.levels()) {
        for (const Room &room : p.rooms()) {
            if (room.level != level.id || room.boundary.size() < 3)
                continue;
            // Every room inside the house gets its walls drawn; a porch is outside, and a
            // closet too small to stand in is left to the plan.
            const RoomType type = roomTypeOf(room);
            if (type == RoomType::Porch || (type == RoomType::Closet && room.area() < units::feet(5) * units::feet(5)))
                continue;
            std::vector<const Fixture *> inside;
            for (const Fixture &f : p.fixtures())
                if (f.level == level.id && containsPoint(room.boundary, f.position) && !isCeilingMounted(f.kind) && !isFurniture(f.kind) &&
                    f.kind != K::Island)
                    inside.push_back(&f);
            const CeilingShape ceiling = roomCeiling(p, room);
            const QString ceilingText = ceilingNote(p, room);
            Polygon b = room.boundary;
            if (signedArea(b) < 0)
                std::reverse(b.begin(), b.end());
            std::map<QString, int> seen;
            for (size_t i = 0; i < b.size(); ++i) {
                const Vec2 a = b[i], q = b[(i + 1) % b.size()];
                const double len = distance(a, q);
                if (len < units::feet(2))
                    continue;
                const Vec2 d = (q - a) * (1.0 / len), inward = d.perpendicular();
                // A side open to the next room (no wall along it) has nothing to draw.
                {
                    std::vector<std::pair<double, double>> spans;
                    for (const Wall &w : p.walls()) {
                        if (w.level != level.id)
                            continue;
                        const Vec2 wd = (w.end - w.start).normalized();
                        if (std::abs(cross(wd, d)) > 0.05 || std::abs(dot(w.start - a, inward)) > w.thickness)
                            continue;
                        double s0 = dot(w.start - a, d), s1 = dot(w.end - a, d);
                        if (s0 > s1)
                            std::swap(s0, s1);
                        s0 = std::max(s0, 0.0), s1 = std::min(s1, len);
                        if (s1 > s0)
                            spans.push_back({s0, s1});
                    }
                    std::sort(spans.begin(), spans.end());
                    double covered = 0, reach = 0;
                    for (const auto &[s0, s1] : spans) {
                        covered += std::max(0.0, s1 - std::max(s0, reach));
                        reach = std::max(reach, s1);
                    }
                    if (covered < len * 0.5)
                        continue;
                }
                auto xOf = [&](Vec2 pt) { return len - dot(pt - a, d); };  // seen from inside, left to right

                // What stands against this wall.
                std::vector<const Fixture *> on;
                for (const Fixture *f : inside) {
                    if (dot(f->facing, inward) < 0.9)
                        continue;
                    const Vec2 back = f->position - f->facing * (f->depth / 2);
                    const double off = dot(back - a, inward);
                    const double s = dot(f->position - a, d);
                    if (off < -in(2) || off > df.exteriorWallThickness / 2 + in(8) || s < -f->width / 2 || s > len + f->width / 2)
                        continue;
                    on.push_back(f);
                }
                if (len < units::feet(3) && on.empty())
                    continue;  // a sliver of wall at a jog

                InteriorElevation e;
                e.room = room.id;
                e.length = len;
                e.height = df.wallHeight;
                const QString side = compass(inward * -1.0);
                const int n = ++seen[side];
                e.title = QStringLiteral("%1, %2 wall%3").arg(room.name.isEmpty() ? QStringLiteral("Room") : room.name, side,
                                                                n > 1 ? QStringLiteral(" (%1)").arg(n) : QString());
                Draw dr{e};
                dr.rect(ElevPart::Wall, 0, 0, len, e.height);

                // Doors and windows in the walls along this edge.
                const Vec2 mid = (a + q) * 0.5;
                QString wallNote;
                std::vector<std::pair<double, double>> baseGaps;  // no baseboard: doors, cabinets, tubs
                std::vector<double> windowHeights;                // sills and heads, dimensioned at the side
                for (const Wall &w : p.walls()) {
                    if (w.level != level.id)
                        continue;
                    const Vec2 wd = (w.end - w.start).normalized();
                    if (std::abs(cross(wd, d)) > 0.05)
                        continue;
                    if (std::abs(dot(mid - w.start, wd.perpendicular())) > w.thickness)
                        continue;
                    if (w.height > 0)
                        e.height = w.height;
                    const WallSide &face = w.sides[wallSideFacing(w, inward)];
                    if (!face.isDefault()) {
                        wallNote = wallSideNote(face, p.unitSystem);
                        if (face.finish != WallFinish::Paint && face.finishHeight > 0) {
                            dr.line(0, face.finishHeight, len, face.finishHeight);
                            dr.text(len / 2, face.finishHeight / 2, wallFinishName(face.finish).toUpper(), in(2.5));
                        } else if (face.finish != WallFinish::Paint) {
                            dr.text(len / 2, e.height - in(10), wallFinishName(face.finish).toUpper(), in(2.5));
                        }
                    }
                    for (const Opening &o : p.openings()) {
                        if (o.wallId != w.id)
                            continue;
                        const double x = xOf(w.start + wd * o.offset);
                        const double x0 = std::max(0.0, x - o.width / 2), x1 = std::min(len, x + o.width / 2);
                        if (x1 - x0 < in(2))
                            continue;
                        const double cs = in(3.5);  // casing
                        auto outline = [&](double l, double b, double r, double t) {
                            l = std::max(l, 0.0), r = std::min(r, len), t = std::min(t, e.height);
                            dr.line(l, b, l, t);
                            dr.line(l, t, r, t);
                            dr.line(r, t, r, b);
                        };
                        if (o.kind == OpeningKind::Window) {
                            dr.rect(ElevPart::Glass, x0, o.sill, x1, o.sill + o.height);
                            dr.line((x0 + x1) / 2, o.sill, (x0 + x1) / 2, o.sill + o.height);
                            outline(x0 - cs, o.sill, x1 + cs, o.sill + o.height + cs);
                            dr.rect(ElevPart::Cabinet, std::max(0.0, x0 - cs - in(1)), o.sill - in(1), std::min(len, x1 + cs + in(1)), o.sill);  // stool
                            dr.line(x0 - cs, o.sill - in(1) - in(3.5), x1 + cs, o.sill - in(1) - in(3.5));          // apron
                            dr.line(x0 - cs, o.sill - in(1), x0 - cs, o.sill - in(4.5));
                            dr.line(x1 + cs, o.sill - in(1), x1 + cs, o.sill - in(4.5));
                            windowHeights.push_back(o.sill);
                            windowHeights.push_back(o.sill + o.height);
                        } else if (isDoorless(o.doorStyle)) {
                            dr.rect(ElevPart::Opening, x0, o.sill, x1, o.sill + o.height);
                            if (o.doorStyle != DoorStyle::Niche)
                                outline(x0 - cs, o.sill, x1 + cs, o.sill + o.height + cs);
                            if (o.doorStyle != DoorStyle::Cased)
                                dr.text((x0 + x1) / 2, o.sill + o.height / 2,
                                        o.doorStyle == DoorStyle::Niche ? QStringLiteral("NICHE") : QStringLiteral("PASS-THROUGH"), in(2.5));
                            else
                                baseGaps.push_back({x0 - cs, x1 + cs});
                        } else {
                            dr.rect(ElevPart::Opening, x0, 0, x1, o.height);
                            if (o.doorStyle != DoorStyle::Garage)
                                outline(x0 - cs, 0, x1 + cs, o.height + cs);
                            if (isSwingDoor(o.doorStyle) && o.doorStyle != DoorStyle::EntrySidelights)
                                dr.circle(x1 - in(3), in(36), in(1.2));
                            if (o.doorStyle == DoorStyle::Dutch)
                                dr.line(x0, std::min(in(42), o.height / 2 + in(4)), x1, std::min(in(42), o.height / 2 + in(4)));
                            if (o.doorStyle == DoorStyle::EntrySidelights) {
                                const double sl = sidelightWidth(o);
                                dr.line(x0 + sl, 0, x0 + sl, o.height);
                                dr.line(x1 - sl, 0, x1 - sl, o.height);
                            }
                            if (isBarnDoor(o.doorStyle)) {
                                // The leaf over the opening and its track above.
                                dr.line(x0 - in(2), o.height + in(2), x1 + in(2), o.height + in(2));
                                dr.line(x0 - in(2), 0, x0 - in(2), o.height + in(2));
                                dr.line(x1 + in(2), 0, x1 + in(2), o.height + in(2));
                                const double w = x1 - x0 + in(4);
                                const double t0 = std::max(0.0, o.doorStyle == DoorStyle::DoubleBarn ? x0 - in(2) - w / 2 : x0 - in(2) - w);
                                dr.line(t0, o.height + in(4.5), std::min(len, x1 + in(2) + (o.doorStyle == DoorStyle::DoubleBarn ? w / 2 : 0.0)),
                                        o.height + in(4.5));
                            }
                            baseGaps.push_back({x0 - cs, x1 + cs});
                            windowHeights.push_back(o.height);
                        }
                    }
                }
                // The ceiling along this wall: level, or sloped and peaked under a vault.
                {
                    Polygon wall{{0, 0}, {len, 0}};
                    double top = e.height;
                    const int samples = 24;
                    const bool sloped = room.ceiling == CeilingKind::Vaulted && !ceiling.triangles.empty();
                    for (int k = samples; k >= 0; --k) {
                        const double t = len * k / samples;
                        double h = -1;
                        if (sloped) {
                            const Vec2 at = a + d * (len - t) + inward * in(1);
                            for (const auto &tri : ceiling.triangles) {
                                const Vec2 p0{tri[0].x, tri[0].y}, p1{tri[1].x, tri[1].y}, p2{tri[2].x, tri[2].y};
                                const double den = cross(p1 - p0, p2 - p0);
                                if (std::abs(den) < 1e-6)
                                    continue;
                                const double u = cross(at - p0, p2 - p0) / den, v = cross(p1 - p0, at - p0) / den;
                                if (u < -1e-6 || v < -1e-6 || u + v > 1 + 1e-6)
                                    continue;
                                h = std::max(h, tri[0].z + (tri[1].z - tri[0].z) * u + (tri[2].z - tri[0].z) * v - level.elevation);
                            }
                        }
                        if (h < in(60))
                            h = e.height;
                        top = std::max(top, h);
                        wall.push_back({t, h});
                    }
                    // Keep the outline simple where the ceiling is level.
                    Polygon simple;
                    for (size_t k = 0; k < wall.size(); ++k) {
                        if (k >= 3 && k + 1 < wall.size()) {
                            const Vec2 prev = simple.back(), next = wall[k + 1];
                            if (std::abs(cross(wall[k] - prev, next - wall[k])) < 1.0)
                                continue;
                        }
                        simple.push_back(wall[k]);
                    }
                    e.shapes.front().shape = simple;
                    if (room.ceiling == CeilingKind::Flat && ceiling.low > in(60))
                        e.height = ceiling.low;
                    e.top = top;
                }
                if (room.ceiling == CeilingKind::Flat && std::abs(e.top - e.height) > 1.0) {
                    e.shapes.front().shape = {{0, 0}, {len, 0}, {len, e.height}, {0, e.height}};
                    e.top = e.height;
                }

                // Wall cabinet spans, to know whether a range has cabinets over it.
                auto upperOver = [&](double x0, double x1) {
                    double bottom = -1;
                    for (const Fixture *f : on)
                        if (f->kind == K::WallCabinet || f->kind == K::WallOverFridge || f->kind == K::WallBlindCorner ||
                            f->kind == K::RangeHood || f->kind == K::Microwave) {
                            const double c = xOf(f->position);
                            if (c + f->width / 2 > x0 + in(1) && c - f->width / 2 < x1 - in(1))
                                bottom = f->elevation;
                        }
                    return bottom;
                };

                bool anyBase = false, anyUpper = false;
                double upperBottom = 0, upperTop = 0;
                std::vector<double> breaks{0, len};
                for (const Fixture *f : on) {
                    const double c = xOf(f->position);
                    const double x0 = std::max(0.0, c - f->width / 2), x1 = std::min(len, c + f->width / 2);
                    const double H = f->height, E = f->elevation;
                    if (E < in(1) && worthDrawing(f->kind)) {
                        breaks.push_back(x0);
                        breaks.push_back(x1);
                    }
                    switch (f->kind) {
                    case K::BaseCabinet:
                    case K::SinkBase:
                    case K::Vanity:
                    case K::DoubleVanity:
                    case K::DrawerBase:
                    case K::BlindCornerBase:
                    case K::LazySusanBase:
                    case K::VanityDrawers:
                    case K::BaseFiller: {
                        const double top = H;
                        anyBase = true;
                        drawCabinet(dr, p, *f, xOf, inward);
                        const bool sink = f->kind == K::SinkBase || f->kind == K::Vanity || f->kind == K::DoubleVanity;
                        if (f->kind == K::DoubleVanity) {
                            dr.faucet(x0 + (x1 - x0) / 4, top);
                            dr.faucet(x1 - (x1 - x0) / 4, top);
                        } else if (sink) {
                            dr.faucet((x0 + x1) / 2, top);
                        }
                        if (f->kind == K::Vanity || f->kind == K::DoubleVanity) {
                            const double mTop = std::min(top + in(44), e.height - in(10));
                            dr.rect(ElevPart::Mirror, x0 + in(2), top + in(8), x1 - in(2), mTop);
                            dr.text((x0 + x1) / 2, (top + in(8) + mTop) / 2, QStringLiteral("MIRROR"));
                            dr.circle((x0 + x1) / 2, mTop + in(5), in(2.5));  // light over the mirror
                        }
                        break;
                    }
                    case K::WallCabinet:
                    case K::WallBlindCorner:
                    case K::WallCorner:
                    case K::WallOverFridge:
                    case K::WallFiller:
                        anyUpper = true;
                        upperBottom = E;
                        upperTop = std::max(upperTop, E + H);
                        drawCabinet(dr, p, *f, xOf, inward);
                        break;
                    case K::TallCabinet:
                    case K::OvenCabinet:
                    case K::LinenCabinet:
                    case K::TallFiller:
                        drawCabinet(dr, p, *f, xOf, inward);
                        break;
                    case K::RangeHood:
                    case K::Microwave:
                        drawCabinet(dr, p, *f, xOf, inward);
                        if (f->kind == K::RangeHood)
                            dr.text((x0 + x1) / 2, E + H / 2 - in(1.2), QStringLiteral("HOOD"), in(2.5));
                        break;
                    case K::Refrigerator: {
                        dr.rect(ElevPart::Appliance, x0 + in(0.5), 0, x1 - in(0.5), H);
                        const double c2 = (x0 + x1) / 2;
                        dr.line(x0 + in(0.5), H * 0.33, x1 - in(0.5), H * 0.33);
                        dr.line(c2, H * 0.33, c2, H);
                        dr.line(c2 - in(1.5), H * 0.45, c2 - in(1.5), H * 0.85);
                        dr.line(c2 + in(1.5), H * 0.45, c2 + in(1.5), H * 0.85);
                        dr.line(c2 - in(6), H * 0.30, c2 + in(6), H * 0.30);
                        dr.text(c2, H * 0.17, QStringLiteral("REF"));
                        break;
                    }
                    case K::Range: {
                        dr.rect(ElevPart::Appliance, x0, 0, x1, in(36));
                        dr.rect(ElevPart::Appliance, x0, in(36), x1, in(40));
                        dr.line(x0, in(28), x1, in(28));
                        dr.rect(ElevPart::Glass, x0 + in(4), in(10), x1 - in(4), in(22));
                        dr.line(x0 + in(4), in(25), x1 - in(4), in(25));
                        for (int k = 0; k < 5; ++k)
                            dr.circle(x0 + (x1 - x0) * (k + 1) / 6, in(32), in(0.9));
                        dr.text((x0 + x1) / 2, in(5), QStringLiteral("RANGE"));
                        const double over = upperOver(x0, x1);
                        bool vented = false;  // a hood or microwave of its own is drawn already
                        for (const Fixture *g : on)
                            if ((g->kind == K::RangeHood || g->kind == K::Microwave) && std::abs(xOf(g->position) - c) < in(6))
                                vented = true;
                        if (vented) {
                        } else if (over > 0) {
                            dr.rect(ElevPart::Hood, x0, over - in(6), x1, over);
                        } else {
                            const double c2 = (x0 + x1) / 2;
                            dr.poly(ElevPart::Hood, {{x0, in(62)}, {x1, in(62)}, {c2 + in(6), in(70)}, {c2 - in(6), in(70)}});
                            dr.rect(ElevPart::Hood, c2 - in(6), in(70), c2 + in(6), e.height);
                            dr.text(c2, in(58), QStringLiteral("HOOD, VENTED OUTSIDE"), in(2.5));
                        }
                        break;
                    }
                    case K::Dishwasher:
                        anyBase = true;
                        dr.rect(ElevPart::Appliance, x0, 0, x1, H);
                        dr.line(x0, H - in(4), x1, H - in(4));
                        dr.line(x0 + in(3), H - in(6), x1 - in(3), H - in(6));
                        dr.rect(ElevPart::Counter, x0, H, x1, in(36));
                        {
                            // The backsplash continues from the cabinet beside it.
                            Backsplash splash = Backsplash::Short;
                            double tileTop = in(54);
                            for (const Fixture *g : on)
                                if (hasCountertop(g->kind) && std::abs(std::abs(xOf(g->position) - c) - (g->width + f->width) / 2) < in(2)) {
                                    splash = g->backsplash;
                                    Fixture as = *g;
                                    as.position = f->position;
                                    as.width = f->width;
                                    tileTop = backsplashTop(p, as);
                                }
                            if (splash == Backsplash::Short)
                                dr.rect(ElevPart::Backsplash, x0, in(36), x1, in(40));
                            else if (splash == Backsplash::FullHeight)
                                dr.rect(ElevPart::Tile, x0, in(36), x1, tileTop);
                        }
                        dr.text((x0 + x1) / 2, H / 2, QStringLiteral("DW"));
                        break;
                    case K::Toilet: {
                        const double t = c;
                        dr.rect(ElevPart::Fixture, t - in(10), in(15), t + in(10), in(30));
                        dr.poly(ElevPart::Fixture, {{t - in(4), 0}, {t + in(4), 0}, {t + in(7.5), in(10)}, {t + in(8), in(15)},
                                                    {t - in(8), in(15)}, {t - in(7.5), in(10)}});
                        dr.line(t - in(9), in(16.5), t + in(9), in(16.5));
                        dr.line(t - in(8), in(27), t - in(5), in(27));  // flush lever
                        break;
                    }
                    case K::Bathtub:
                        dr.rect(ElevPart::Tile, x0, H, x1, in(72));
                        dr.rect(ElevPart::Fixture, x0, 0, x1, H);
                        dr.circle(x0 + in(14), in(32), in(2));
                        dr.line(x0 + in(14), in(76), x0 + in(14), in(80));
                        dr.line(x0 + in(14), in(76), x0 + in(18), in(74));
                        dr.text((x0 + x1) / 2, H / 2, QStringLiteral("TUB"));
                        dr.text((x0 + x1) / 2, in(60), QStringLiteral("TILE TO 6' 0\""), in(2.5));
                        break;
                    case K::Shower:
                        dr.rect(ElevPart::Tile, x0, in(4), x1, std::min(e.height, in(84)));
                        dr.rect(ElevPart::Fixture, x0, 0, x1, in(4));
                        dr.rect(ElevPart::Glass, x0 + in(1), in(4), x1 - in(1), in(76));
                        dr.line((x0 + x1) / 2, in(4), (x0 + x1) / 2, in(76));
                        dr.circle(x0 + in(10), in(42), in(2));
                        dr.line(x0 + in(10), in(76), x0 + in(10), in(80));
                        dr.text((x0 + x1) / 2, in(30), QStringLiteral("SHOWER"));
                        break;
                    case K::TubShower:
                        dr.rect(ElevPart::Tile, x0, H, x1, std::min(e.height, in(84)));
                        dr.rect(ElevPart::Fixture, x0, 0, x1, H);
                        dr.circle(x0 + in(14), in(32), in(2));
                        dr.line(x0 + in(14), in(72), x0 + in(14), in(76));
                        dr.line(x0 + in(14), in(72), x0 + in(18), in(70));
                        dr.line(x0, in(78), x1, in(78));  // curtain rod
                        dr.text((x0 + x1) / 2, H / 2, QStringLiteral("TUB/SHOWER"));
                        dr.text((x0 + x1) / 2, in(60), QStringLiteral("TILE TO 7' 0\""), in(2.5));
                        break;
                    case K::FreestandingTub:
                        dr.poly(ElevPart::Fixture, {{x0 + in(6), 0}, {x1 - in(6), 0}, {x1 - in(2), in(6)}, {x1, H}, {x0, H}, {x0 + in(2), in(6)}});
                        dr.line(x1 - in(10), H, x1 - in(10), H + in(14));  // floor-mount filler
                        dr.line(x1 - in(10), H + in(14), x1 - in(16), H + in(12));
                        dr.text((x0 + x1) / 2, H / 2, QStringLiteral("TUB"));
                        break;
                    case K::WalkInShower:
                    case K::NeoAngleShower:
                        dr.rect(ElevPart::Tile, x0, in(4), x1, std::min(e.height, in(84)));
                        dr.rect(ElevPart::Fixture, x0, 0, x1, in(3));
                        dr.rect(ElevPart::Glass, x0 + in(1), in(3), f->kind == K::WalkInShower ? x0 + (x1 - x0) * 0.6 : x1 - in(1), in(76));
                        dr.circle(x0 + in(10), in(42), in(2));
                        dr.line(x0 + in(10), in(76), x0 + in(10), in(80));
                        dr.text((x0 + x1) / 2, in(30), QStringLiteral("SHOWER"));
                        break;
                    case K::PedestalSink:
                        dr.poly(ElevPart::Fixture, {{c - in(4), 0}, {c + in(4), 0}, {c + in(3), H - in(6)}, {c - in(3), H - in(6)}});
                        dr.rect(ElevPart::Fixture, x0, H - in(6), x1, H);
                        dr.line(c, H, c, H + in(4));
                        dr.line(c, H + in(4), c + in(3), H + in(3));
                        break;
                    case K::WallSink:
                        dr.poly(ElevPart::Fixture, {{x0, H}, {x1, H}, {x1 - in(2), H - in(7)}, {x0 + in(2), H - in(7)}});
                        dr.line(c, H, c, H + in(4));
                        dr.line(c, H + in(4), c + in(3), H + in(3));
                        break;
                    case K::WallHungToilet:
                        dr.poly(ElevPart::Fixture, {{c - in(7), in(7)}, {c + in(7), in(7)}, {c + in(8), H}, {c - in(8), H}});
                        dr.line(c - in(8), H + in(1.5), c + in(8), H + in(1.5));
                        dr.rect(ElevPart::Device, c - in(4.5), in(38), c + in(4.5), in(45));  // flush plate
                        break;
                    case K::Bidet:
                        dr.poly(ElevPart::Fixture, {{c - in(4), 0}, {c + in(4), 0}, {c + in(7), in(8)}, {c + in(7.5), H}, {c - in(7.5), H}, {c - in(7), in(8)}});
                        break;
                    case K::MedicineCabinet:
                        dr.rect(ElevPart::Cabinet, x0, E, x1, E + H);
                        dr.rect(ElevPart::Glass, x0 + in(1), E + in(1), x1 - in(1), E + H - in(1));
                        break;
                    case K::TowelBar:
                    case K::GrabBar:
                        dr.rect(ElevPart::Device, x0, E + H / 2 - in(1), x0 + in(2), E + H / 2 + in(1));
                        dr.rect(ElevPart::Device, x1 - in(2), E + H / 2 - in(1), x1, E + H / 2 + in(1));
                        dr.line(x0 + in(2), E + H / 2, x1 - in(2), E + H / 2);
                        break;
                    case K::PaperHolder:
                        dr.rect(ElevPart::Device, x0, E, x1, E + H);
                        dr.circle(c, E + H / 2, in(2));
                        break;
                    case K::Washer:
                    case K::Dryer:
                        dr.rect(ElevPart::Appliance, x0 + in(0.5), 0, x1 - in(0.5), H);
                        dr.line(x0 + in(0.5), H - in(7), x1 - in(0.5), H - in(7));
                        dr.circle((x0 + x1) / 2, H * 0.42, (x1 - x0) * 0.3);
                        dr.text((x0 + x1) / 2, H - in(3.5), f->kind == K::Washer ? QStringLiteral("WASHER") : QStringLiteral("DRYER"), in(2.5));
                        break;
                    case K::WaterHeater:
                        dr.rect(ElevPart::Appliance, x0 + in(1), 0, x1 - in(1), H);
                        dr.text((x0 + x1) / 2, H / 2, QStringLiteral("WH"));
                        break;
                    case K::Outlet:
                    case K::GfciOutlet:
                    case K::Switch:
                    case K::ThreeWaySwitch:
                        dr.rect(ElevPart::Device, c - in(1.4), E, c + in(1.4), E + in(4.5));
                        break;
                    case K::WallLight:
                        dr.circle(c, E + in(4), in(4));
                        break;
                    case K::ClosetShelfRod:
                    case K::ClosetDoubleRod:
                    case K::ClosetShelves: {
                        const ClosetParts cp = closetParts(*f);
                        for (double z : cp.shelves)
                            dr.rect(ElevPart::Cabinet, x0, E + z - in(0.75), x1, E + z);
                        for (double z : cp.rods)
                            dr.line(x0 + in(1), E + z, x1 - in(1), E + z);
                        if (f->kind == K::ClosetShelves) {
                            dr.rect(ElevPart::Cabinet, x0, E, x0 + in(0.75), E + H);
                            dr.rect(ElevPart::Cabinet, x1 - in(0.75), E, x1, E + H);
                        } else {
                            dr.text((x0 + x1) / 2, E + cp.rods.front() - in(6),
                                    f->kind == K::ClosetDoubleRod ? QStringLiteral("DOUBLE HANG") : QStringLiteral("SHELF AND ROD"), in(2.5));
                        }
                        for (double z : cp.shelves)
                            e.heights.push_back(E + z);
                        break;
                    }
                    case K::BuiltInBookcase:
                        dr.rect(ElevPart::Cabinet, x0, E, x1, E + H);
                        dr.rect(ElevPart::Cabinet, x0 + in(1), E + in(4), (x0 + x1) / 2 - in(0.25), E + in(30));
                        dr.rect(ElevPart::Cabinet, (x0 + x1) / 2 + in(0.25), E + in(4), x1 - in(1), E + in(30));
                        for (double z = in(32); z < H - in(2); z += in(12))
                            dr.line(x0 + in(0.75), E + z, x1 - in(0.75), E + z);
                        break;
                    case K::BuiltInBench:
                        dr.rect(ElevPart::Cabinet, x0, E, x1, E + H);
                        dr.line(x0, E + H - in(1.5), x1, E + H - in(1.5));
                        dr.text((x0 + x1) / 2, E + H / 2, QStringLiteral("BENCH"), in(2.5));
                        break;
                    case K::Fireplace:
                    case K::FireplaceChase: {
                        const FireplaceParts fp = fireplaceShape(*f);
                        const double ox0 = c - fp.openingWidth / 2, ox1 = c + fp.openingWidth / 2;
                        dr.rect(ElevPart::Tile, x0, E, x1, E + fp.mantel - in(2));
                        dr.rect(ElevPart::Appliance, ox0, E + fp.openingBottom, ox1, E + fp.openingTop);
                        dr.rect(ElevPart::Glass, ox0 + in(1.5), E + fp.openingBottom + in(1.5), ox1 - in(1.5), E + fp.openingTop - in(1.5));
                        dr.rect(ElevPart::Cabinet, x0 - in(1), E + fp.mantel - in(2), x1 + in(1), E + fp.mantel);
                        dr.text(c, E + fp.mantel + in(6), QStringLiteral("FIREPLACE"), in(2.5));
                        e.heights.push_back(E + fp.mantel);
                        break;
                    }
                    default: break;
                    }
                }
                // Baseboard wherever the wall meets the floor uncovered.
                for (const Fixture *f : on)
                    if (f->elevation < in(1) && !isElectrical(f->kind)) {
                        const double c = xOf(f->position);
                        baseGaps.push_back({c - f->width / 2, c + f->width / 2});
                    }
                std::sort(baseGaps.begin(), baseGaps.end());
                {
                    double from = 0;
                    auto run = [&](double x0, double x1) {
                        if (x1 - x0 > in(2))
                            dr.line(x0, in(4.25), x1, in(4.25));
                    };
                    for (const auto &[g0, g1] : baseGaps) {
                        run(from, std::min(g0, len));
                        from = std::max(from, g1);
                    }
                    run(from, len);
                }
                if (windowHeights.size() && !anyBase && !anyUpper)
                    for (double h : windowHeights)
                        if (h < e.height - in(2))
                            e.heights.push_back(h);
                std::sort(breaks.begin(), breaks.end());
                for (double x : breaks)
                    if (x > -0.5 && x < len + 0.5 && (e.breaks.empty() || x - e.breaks.back() > in(0.5)))
                        e.breaks.push_back(x);
                if (anyBase)
                    e.heights.push_back(in(36));
                if (anyUpper) {
                    e.heights.push_back(upperBottom);
                    e.heights.push_back(upperTop);
                }
                e.heights.push_back(e.height);
                std::sort(e.heights.begin(), e.heights.end());
                e.heights.erase(std::unique(e.heights.begin(), e.heights.end(), [](double x, double y) { return std::abs(x - y) < 1.0; }),
                                e.heights.end());
                e.notes << QStringLiteral("Walls: %1").arg(wallNote.isEmpty() ? wallPaintName(room.wallColor) : wallNote);
                e.notes << QStringLiteral("Floor: %1").arg(floorFinishName(room.floor));
                if (!ceilingText.isEmpty())
                    e.notes << ceilingText;
                out.push_back(std::move(e));
            }
        }
    }
    return out;
}

} // namespace hewn
