#include "mesh.h"

#include "builtins.h"
#include "landscape.h"
#include "beams.h"
#include "bonusroom.h"

#include "cabinets.h"
#include "ceiling.h"
#include "porch.h"

#include "decks.h"
#include "finishes.h"
#include "framing.h"
#include "foundation.h"
#include "roof.h"
#include "stairs.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace hewn {

Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

Vec3 normalize(Vec3 v)
{
    const double len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return len > 0 ? v * (1.0 / len) : v;
}

namespace {

void addQuad(Mesh &m, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Surface s)
{
    const Vec3 n = normalize(cross(b - a, c - a));
    m.triangles.push_back({{a, b, c}, n, s});
    m.triangles.push_back({{a, c, d}, n, s});
}

// A box along a wall: from `along0` to `along1` on the centre line, between
// heights z0 and z1, `half` thick each side.
void addWallBox(Mesh &m, Vec2 origin, Vec2 dir, double half, double along0, double along1, double z0, double z1,
                Surface s = Surface::Wall)
{
    if (along1 - along0 < 0.5 || z1 - z0 < 0.5)
        return;
    const Vec2 n = dir.perpendicular() * half;
    auto at = [&](double t, double side, double z) {
        const Vec2 p = origin + dir * t + n * side;
        return Vec3{p.x, p.y, z};
    };
    // Corners: L = left face (+n), R = right face (-n); 0/1 = along0/along1.
    const Vec3 L0b = at(along0, 1, z0), L1b = at(along1, 1, z0), L1t = at(along1, 1, z1), L0t = at(along0, 1, z1);
    const Vec3 R0b = at(along0, -1, z0), R1b = at(along1, -1, z0), R1t = at(along1, -1, z1), R0t = at(along0, -1, z1);
    addQuad(m, R0b, R1b, R1t, R0t, s);  // right face
    addQuad(m, L1b, L0b, L0t, L1t, s);  // left face
    addQuad(m, R0t, R1t, L1t, L0t, s);  // top
    addQuad(m, L0b, L1b, R1b, R0b, s);  // bottom
    addQuad(m, L0b, R0b, R0t, L0t, s);  // start end
    addQuad(m, R1b, L1b, L1t, R1t, s);  // far end
}

// A box from a to b (any slope), `halfWidth` either side across, hanging `depth` below the line.
void addSlopedBeam(Mesh &m, Vec3 a, Vec3 b, double halfWidth, double depth, Surface s)
{
    const Vec2 plan{b.x - a.x, b.y - a.y};
    if (plan.length() < 1.0 && std::abs(b.z - a.z) < 1.0)
        return;
    const Vec2 side = plan.length() > 1e-6 ? plan.normalized().perpendicular() * halfWidth : Vec2{halfWidth, 0};
    auto at = [&](Vec3 p, double sx, double dz) { return Vec3{p.x + side.x * sx, p.y + side.y * sx, p.z + dz}; };
    const Vec3 aL = at(a, 1, 0), aR = at(a, -1, 0), bL = at(b, 1, 0), bR = at(b, -1, 0);
    const Vec3 aLd = at(a, 1, -depth), aRd = at(a, -1, -depth), bLd = at(b, 1, -depth), bRd = at(b, -1, -depth);
    addQuad(m, aR, bR, bL, aL, s);      // top
    addQuad(m, aLd, bLd, bRd, aRd, s);  // bottom
    addQuad(m, aRd, bRd, bR, aR, s);    // side
    addQuad(m, bLd, aLd, aL, bL, s);    // side
    addQuad(m, aLd, aRd, aR, aL, s);    // end
    addQuad(m, bRd, bLd, bL, bR, s);    // end
}

// A board from a to b (centres of its top face) lying in a sloped plane: its
// top face in the plane, `halfWidth` either side across it and `depth` down
// along the plane's normal `n` (pointing up), like a lookout on a pitched roof.
void addPlaneBeam(Mesh &m, Vec3 a, Vec3 b, Vec3 n, double halfWidth, double depth, Surface s)
{
    const Vec3 axis = b - a;
    if (std::abs(axis.x) + std::abs(axis.y) + std::abs(axis.z) < 1.0)
        return;
    const Vec3 side = normalize(cross(n, axis)) * halfWidth, down = n * -depth;
    const Vec3 aL = a + side, aR = a - side, bL = b + side, bR = b - side;
    const Vec3 aLd = aL + down, aRd = aR + down, bLd = bL + down, bRd = bR + down;
    addQuad(m, aR, bR, bL, aL, s);
    addQuad(m, aLd, bLd, bRd, aRd, s);
    addQuad(m, aRd, bRd, bR, aR, s);
    addQuad(m, bLd, aLd, aL, bL, s);
    addQuad(m, aLd, aRd, aR, aL, s);
    addQuad(m, bRd, bLd, bL, bR, s);
}

// Studs, plates, headers, jacks, kings, cripples and rough sills for one wall,
// from z = 0 (its bottom) to `height`.
// What fills a door or window opening, shut: jambs, the door slabs or sashes,
// glass, and knobs. Measured along the wall from its start, like the wall boxes.
void addOpeningUnit(Mesh &mesh, const Wall &w, const Opening &o, bool open = false)
{
    const Vec2 dir = (w.end - w.start).normalized();
    const Vec2 n = dir.perpendicular();
    const double half = w.thickness / 2;
    const double in = units::inches(1);
    const double a = o.offset - o.width / 2, b = o.offset + o.width / 2;
    const double bottom = openingBottom(o);
    const double top = o.sill + o.height;
    auto box = [&](double a0, double a1, double z0, double z1, double depth, double halfDepth, Surface s, unsigned color = 0) {
        const size_t from = mesh.triangles.size();
        addWallBox(mesh, w.start + n * depth, dir, halfDepth, a0, a1, z0, z1, s);
        if (color)
            for (size_t i = from; i < mesh.triangles.size(); ++i)
                mesh.triangles[i].color = color;
    };
    // A frame of four rails around a rectangle.
    auto frame = [&](double a0, double a1, double z0, double z1, double depth, double halfDepth, double rail, Surface s,
                     unsigned color = 0) {
        box(a0, a0 + rail, z0, z1, depth, halfDepth, s, color);
        box(a1 - rail, a1, z0, z1, depth, halfDepth, s, color);
        box(a0 + rail, a1 - rail, z0, z0 + rail, depth, halfDepth, s, color);
        box(a0 + rail, a1 - rail, z1 - rail, z1, depth, halfDepth, s, color);
    };
    if (o.kind == OpeningKind::Door && o.doorStyle == DoorStyle::Niche) {
        // A recess into one face: drywall returns on its sides and head, and a painted shelf for a sill.
        const double depth = nicheDepth(w), s = o.swingFlipped ? -1.0 : 1.0, at = s * (half - depth / 2);
        box(a, b, bottom, bottom + 0.75 * in, s * (half - depth / 2 + 0.5 * in), depth / 2 + 0.5 * in, Surface::Trim);
        box(a, a + 0.5 * in, bottom, top, at, depth / 2, Surface::Wall);
        box(b - 0.5 * in, b, bottom, top, at, depth / 2, Surface::Wall);
        box(a, b, top - 0.5 * in, top, at, depth / 2, Surface::Wall);
        return;
    }
    // Jambs line the opening, wall face to wall face.
    const double jamb = 0.75 * in;
    box(a, a + jamb, bottom, top, 0, half, Surface::Trim);
    box(b - jamb, b, bottom, top, 0, half, Surface::Trim);
    box(a + jamb, b - jamb, top - jamb, top, 0, half, Surface::Trim);
    const double a0 = a + jamb, a1 = b - jamb, zTop = top - jamb;

    if (o.kind == OpeningKind::Window) {
        box(a + jamb, b - jamb, bottom, bottom + jamb, 0, half, Surface::Trim);  // sill
        const double z0 = bottom + jamb, sashDepth = 0.75 * in, rail = 2.25 * in;
        const double glassAt = 0;
        switch (o.windowStyle) {
        case WindowStyle::Fixed:
        case WindowStyle::Casement:
            frame(a0, a1, z0, zTop, 0, sashDepth, o.windowStyle == WindowStyle::Fixed ? 1.5 * in : rail, Surface::Trim);
            break;
        case WindowStyle::DoubleHung: {
            const double mid = (z0 + zTop) / 2;
            frame(a0, a1, mid - 0.75 * in, zTop, sashDepth, sashDepth, rail, Surface::Trim);   // upper sash, outside
            frame(a0, a1, z0, mid + 0.75 * in, -sashDepth, sashDepth, rail, Surface::Trim);    // lower sash, inside
            break;
        }
        case WindowStyle::Sliding: {
            const double mid = (a0 + a1) / 2;
            frame(a0, mid + 0.75 * in, z0, zTop, sashDepth, sashDepth, rail, Surface::Trim);
            frame(mid - 0.75 * in, a1, z0, zTop, -sashDepth, sashDepth, rail, Surface::Trim);
            break;
        }
        }
        if (o.grids) {
            // Grilles: thin bars dividing each sash into lites about 12" wide.
            const double rail = 2.25 * in, bar = 0.375 * in;
            auto lites = [&](double p0, double p1, double q0, double q1, int rows) {
                const int cols = std::clamp(int(std::lround((p1 - p0) / (12 * in))), 2, 4);
                for (int c = 1; c < cols; ++c) {
                    const double at = p0 + (p1 - p0) * c / cols;
                    box(at - bar, at + bar, q0, q1, glassAt, 0.5 * in, Surface::Trim);
                }
                for (int r = 1; r < rows; ++r) {
                    const double at = q0 + (q1 - q0) * r / rows;
                    box(p0, p1, at - bar, at + bar, glassAt, 0.5 * in, Surface::Trim);
                }
            };
            const double x0 = a0 + rail, x1 = a1 - rail, y0 = z0 + rail, y1 = zTop - rail;
            if (o.windowStyle == WindowStyle::DoubleHung) {
                const double mid = (z0 + zTop) / 2;
                lites(x0, x1, mid + rail, y1, 2);
                lites(x0, x1, y0, mid - rail, 2);
            } else if (o.windowStyle == WindowStyle::Sliding) {
                const double mid = (a0 + a1) / 2;
                lites(x0, mid - rail, y0, y1, 2);
                lites(mid + rail, x1, y0, y1, 2);
            } else {
                lites(x0, x1, y0, y1, std::clamp(int(std::lround((y1 - y0) / (14 * in))), 2, 5));
            }
        }
        box(a0, a1, z0, zTop, glassAt, 3.0, Surface::Glass);
        return;
    }

    if (o.kind == OpeningKind::Door && isDoorless(o.doorStyle)) {
        // Cased openings: just the jambs and head. A pass-through adds a stool to set things on.
        if (o.doorStyle == DoorStyle::PassThrough)
            box(a - 2 * in, b + 2 * in, bottom - 1.25 * in, bottom, 0, half + 1.5 * in, Surface::Trim);
        return;
    }
    // Doors sit against the stop on the side they swing to.
    const double slabHalf = 0.875 * in;
    const double side = o.swingFlipped ? -1.0 : 1.0;
    const double stopDepth = side * std::max(0.0, half - slabHalf - 0.5 * in);
    const unsigned slabColor = w.kind == WallKind::Exterior ? 0x6e4a2f : 0xf3f1eb;  // stained wood out, painted white in
    const double z0 = bottom + 0.5 * in;
    auto knobAt = [&](double along) {
        const double k = 1.25 * in;
        box(along - k, along + k, units::inches(36) - k, units::inches(36) + k, stopDepth, slabHalf + 2.25 * in, Surface::Appliance,
            0xb9b4a8);
    };
    // A five-panel look: shallow panels standing just proud on both faces.
    auto panels = [&](double s0, double s1, double depth, unsigned color) {
        const double stile = 4.5 * in, proud = 0.25 * in;
        const double h0 = z0 + 9 * in, h1 = zTop - 5 * in;
        if (s1 - s0 < 2 * stile + 4 * in || h1 - h0 < 20 * in)
            return;
        const int count = 3;
        const double gap = 4 * in, each = (h1 - h0 - gap * (count - 1)) / count;
        for (int i = 0; i < count; ++i) {
            const double p0 = h0 + i * (each + gap);
            for (double f : {-1.0, 1.0})
                box(s0 + stile, s1 - stile, p0, p0 + each, depth + f * (slabHalf + proud / 2), proud / 2, Surface::Trim, color);
        }
    };
    // An open leaf: swung back square to the wall about its hinge, into the side it swings to.
    auto openLeaf = [&](double hinge, double width, bool hingeAtEnd) {
        const Vec2 out = n * side;
        const double at = hinge + (hingeAtEnd ? -slabHalf : slabHalf);
        const size_t from = mesh.triangles.size();
        addWallBox(mesh, w.start + dir * at + n * stopDepth, out, slabHalf, slabHalf, width, z0, zTop - 0.125 * in, Surface::Trim);
        // Its knob, on the far edge, both faces.
        const double k = 1.25 * in;
        addWallBox(mesh, w.start + dir * at + n * stopDepth, out, slabHalf + 2.25 * in, width - 2.5 * in - k, width - 2.5 * in + k,
                   units::inches(36) - k, units::inches(36) + k, Surface::Appliance);
        for (size_t i = from; i < mesh.triangles.size(); ++i)
            mesh.triangles[i].color = mesh.triangles[i].surface == Surface::Appliance ? 0xb9b4a8 : slabColor;
    };
    if (open) {
        switch (o.doorStyle) {
        case DoorStyle::Hinged:
            openLeaf(o.hingeAtEnd ? a1 : a0, a1 - a0, o.hingeAtEnd);
            return;
        case DoorStyle::Double:
            openLeaf(a0, (a1 - a0) / 2, false);
            openLeaf(a1, (a1 - a0) / 2, true);
            return;
        case DoorStyle::Pocket:  // slid into the wall
        case DoorStyle::Garage:  // rolled up out of sight
            return;
        case DoorStyle::Bifold: {
            // Folded flat against the jambs: a stack of leaves at each side, standing out from the wall.
            const int leaves = o.width > units::inches(48) ? 4 : 2;
            const double each = (a1 - a0) / leaves, stack = 1.2 * in * (leaves / 2);
            const double depth = side * (each / 2);
            box(a0, a0 + stack, z0, zTop - 0.125 * in, depth, each / 2, Surface::Trim, 0xf3f1eb);
            if (leaves > 2 || o.width > units::inches(36))
                box(a1 - stack, a1, z0, zTop - 0.125 * in, depth, each / 2, Surface::Trim, 0xf3f1eb);
            return;
        }
        case DoorStyle::Sliding: {
            // The inside panel slid across behind the fixed one.
            const double mid = (a0 + a1) / 2, rail = 3.5 * in, d = 1.0 * in;
            frame(a0, mid + 1.5 * in, bottom, zTop, d, d, rail, Surface::Trim, 0xf3f1eb);
            frame(a0 + 2 * in, mid + 3.5 * in, bottom, zTop, -d, d, rail, Surface::Trim, 0xf3f1eb);
            box(a0 + rail, mid + 1.5 * in - rail, bottom + rail, zTop - rail, d, 3.0, Surface::Glass);
            box(a0 + 2 * in + rail, mid + 3.5 * in - rail, bottom + rail, zTop - rail, -d, 3.0, Surface::Glass);
            return;
        }
        default:
            break;
        }
    }
    switch (o.doorStyle) {
    case DoorStyle::Cased:
    case DoorStyle::PassThrough:
    case DoorStyle::Niche:
        break;
    case DoorStyle::Hinged: {
        box(a0, a1, z0, zTop - 0.125 * in, stopDepth, slabHalf, Surface::Trim, slabColor);
        panels(a0, a1, stopDepth, slabColor);
        knobAt(o.hingeAtEnd ? a0 + 2.5 * in : a1 - 2.5 * in);
        break;
    }
    case DoorStyle::Double: {
        const double mid = (a0 + a1) / 2;
        box(a0, mid - 0.0625 * in, z0, zTop - 0.125 * in, stopDepth, slabHalf, Surface::Trim, slabColor);
        box(mid + 0.0625 * in, a1, z0, zTop - 0.125 * in, stopDepth, slabHalf, Surface::Trim, slabColor);
        panels(a0, mid, stopDepth, slabColor);
        panels(mid, a1, stopDepth, slabColor);
        knobAt(mid - 2.5 * in);
        knobAt(mid + 2.5 * in);
        break;
    }
    case DoorStyle::Pocket:
        box(a0, a1, z0, zTop - 0.125 * in, 0, slabHalf, Surface::Trim, 0xf3f1eb);
        panels(a0, a1, 0, 0xf3f1eb);
        break;
    case DoorStyle::Bifold: {
        const int leaves = o.width > units::inches(48) ? 4 : 2;
        const double each = (a1 - a0) / leaves;
        for (int i = 0; i < leaves; ++i)
            box(a0 + i * each + 0.0625 * in, a0 + (i + 1) * each - 0.0625 * in, z0, zTop - 0.125 * in, 0, 0.6 * in, Surface::Trim,
                0xf3f1eb);
        break;
    }
    case DoorStyle::Sliding: {
        // Patio door: two glass panels in white frames, one in front of the other.
        const double mid = (a0 + a1) / 2, rail = 3.5 * in, d = 1.0 * in;
        frame(a0, mid + 1.5 * in, bottom, zTop, d, d, rail, Surface::Trim, 0xf3f1eb);
        frame(mid - 1.5 * in, a1, bottom, zTop, -d, d, rail, Surface::Trim, 0xf3f1eb);
        box(a0 + rail, mid + 1.5 * in - rail, bottom + rail, zTop - rail, d, 3.0, Surface::Glass);
        box(mid - 1.5 * in + rail, a1 - rail, bottom + rail, zTop - rail, -d, 3.0, Surface::Glass);
        break;
    }
    case DoorStyle::Garage: {
        // Sectional door: four panels with a shallow groove between them, on the inside face.
        const double depth = -side * std::max(0.0, half - in);
        const double sections = 4, each = (zTop - bottom) / sections;
        for (int i = 0; i < int(sections); ++i)
            box(a0, a1, bottom + i * each + (i ? 0.25 * in : 0.0), bottom + (i + 1) * each, depth, in, Surface::Trim, 0xeeede8);
        break;
    }
    }
}

void addWallFraming(const Project &p, const Wall &w, const std::vector<Opening> &openings, double height, Mesh &mesh)
{
    const WallFraming f = wallFraming(p, w);
    const Vec2 dir = (w.end - w.start).normalized();
    const double half = f.studDepth / 2;
    for (const FramePiece &pc : wallFramePieces(p, w, openings, height))
        addWallBox(mesh, w.start, dir, half, pc.from, pc.to, pc.z0, pc.z1, Surface::Lumber);
}

// Rafters or trusses down each roof face, ridge and hip boards, and studs in the gable walls.
void addRoofFramingToMesh(const Project &p, const RoofModel &roof, Mesh &mesh)
{
    if (!roof.valid())
        return;
    const bool rafters = p.roof.framing == RoofFraming::Rafters;
    const double t = kStudThickness;
    const Surface L = Surface::Lumber;
    const double sheathing = units::inches(0.5);
    auto topAt = [&](Vec2 v) {
        double z = 0;
        return roofHeightAt(roof, v, z) ? z - sheathing : roof.wallTop;
    };
    const std::vector<RoofMember> members = roofMembers(roof, p.roof.framing);
    // Sized with the roof, so the heel it left above the plate fits: rafters
    // sit on the plate at a birdsmouth, trusses on their bottom chord.
    const double depth = roof.memberDepth > 0 ? roof.memberDepth : units::inches(rafters ? 7.25 : 3.5);
    const double chordH = units::inches(3.5);
    const std::vector<RoofRake> rakes = roofRakes(roof), stepRakes = roofStepRakes(roof);
    const double flat = units::inches(1.5);  // a lookout laid flat
    // The end member of a gable: in line with the wall face under a rake (or
    // a step's overhang over a lower roof) and running along it, even where
    // that wall is under a lower roof and has no overhang beside it.
    auto onGable = [&](const RoofMember &mb) {
        const Vec2 u = (mb.a - mb.b).normalized();
        const double m0 = std::min(dot(mb.a, u), dot(mb.b, u)), m1 = std::max(dot(mb.a, u), dot(mb.b, u));
        for (const std::vector<RoofRake> *list : {&rakes, &stepRakes})
            for (const RoofRake &r : *list) {
                const Vec2 n = u.perpendicular();
                if (std::abs(dot(r.lowIn - mb.a, n)) > units::inches(2) || std::abs(dot(r.highIn - mb.a, n)) > units::inches(2))
                    continue;
                const double r0 = std::min(dot(r.lowIn, u), dot(r.highIn, u)), r1 = std::max(dot(r.lowIn, u), dot(r.highIn, u));
                if (std::max(m0, r0) - std::min(m1, r1) < units::inches(2))
                    return true;
            }
        return false;
    };
    // The roof over a member, from its own face: over a step the highest
    // roof is the higher block's overhang, above a lower block's truss.
    auto zOn = [&](const RoofMember &mb, Vec2 v) { return mb.zAt(v) - sheathing; };
    // A bonus room: room-in-attic trusses over its length.
    const BonusRoomLayout bonus = !rafters && bonusRoomLevel(p) ? bonusRoomLayout(p) : BonusRoomLayout{};
    std::vector<const RoofMember *> common;  // trusses to web below
    std::vector<const RoofMember *> gables;  // gable-end trusses
    for (const RoofMember &mb : members) {
        const Vec2 d = (mb.b - mb.a).normalized();
        const Vec2 a = mb.a + d * 1.0, b = mb.b - d * 1.0;
        // Trusses: the gable-end truss is dropped so lookouts run over it.
        const bool gable = onGable(mb);
        const double drop = !rafters && gable ? flat : 0.0;
        addSlopedBeam(mesh, {a.x, a.y, zOn(mb, a) - drop}, {b.x, b.y, zOn(mb, b) - drop}, t / 2, depth, L);
        if (gable)
            gables.push_back(&mb);
        if (rafters)
            continue;
        const double alongAt = dot(mb.a, bonus.along);
        if (bonus.valid && drop == 0.0 && alongAt > bonus.from - 1 && alongAt < bonus.to + 1 &&
            std::abs(dot(mb.a, bonus.across) - bonus.centre) < units::inches(6)) {
            // Room-in-attic truss (half): a deep bottom chord as the floor joist, a post at
            // the knee wall, a collar tie under the flat ceiling, webs only outside the room.
            const Vec2 S = mb.b + (mb.a - mb.b).normalized() * std::min(roof.overhang, distance(mb.a, mb.b));
            const double chordTop = roof.wallTop + kAtticChordDepth;
            addSlopedBeam(mesh, {S.x, S.y, chordTop}, {a.x, a.y, chordTop}, t / 2, kAtticChordDepth, L);
            const double offB = std::abs(dot(b, bonus.across) - bonus.centre), offA = std::abs(dot(a, bonus.across) - bonus.centre);
            auto pointAtOffset = [&](double off) { return a + (b - a) * ((off - offA) / std::max(1.0, offB - offA)); };
            const Vec2 knee = pointAtOffset(bonus.width / 2 + kKneeWallThickness / 2);
            const double kneeTop = zOn(mb, knee) - depth;
            if (kneeTop > chordTop + 10)
                addBeam(mesh, knee - d * (t / 2), knee + d * (t / 2), t / 2, chordTop, kneeTop, L);
            const double collar = bonus.floorZ + bonus.ceiling;
            const double za = zOn(mb, a) - depth, zb = zOn(mb, b) - depth;
            if (za > collar + chordH && za > zb) {
                const Vec2 end = a + (b - a) * std::clamp((za - collar - chordH) / (za - zb), 0.0, 1.0);
                addSlopedBeam(mesh, {a.x, a.y, collar + chordH}, {end.x, end.y, collar + chordH}, t / 2, chordH, L);
            }
            // A web from the knee post's foot out to the top chord, beyond the room.
            const Vec2 outer = pointAtOffset(bonus.width / 2 + units::feet(2.5));
            const double outerTop = zOn(mb, outer) - depth;
            if (outerTop > chordTop + chordH && distance(outer, S) > units::inches(12))
                addSlopedBeam(mesh, {knee.x, knee.y, chordTop + chordH}, {outer.x, outer.y, outerTop}, t / 2, chordH, L);
            continue;
        }
        if (drop == 0.0)
            common.push_back(&mb);
    }
    // Trusses: pair the two halves that meet at a ridge into one common truss
    // (one bottom chord wall to wall, Fink webs, no post at the peak); a half
    // with no partner is a mono truss with a post at its high end.
    std::vector<bool> used(common.size(), false);
    auto seat = [&](const RoofMember &mb) {
        return mb.b + (mb.a - mb.b).normalized() * std::min(roof.overhang, distance(mb.a, mb.b));
    };
    auto web = [&](const RoofMember &chord, Vec2 from, Vec2 to) {
        const double zBot = roof.wallTop + chordH, zTop = zOn(chord, to) - depth;
        if (zTop > zBot + chordH)
            addSlopedBeam(mesh, {from.x, from.y, zBot + chordH / 2}, {to.x, to.y, zTop + chordH / 2}, t / 2, chordH, L);
    };
    for (size_t i = 0; i < common.size(); ++i) {
        if (used[i])
            continue;
        const RoofMember &m1 = *common[i];
        const Vec2 d1 = (m1.b - m1.a).normalized();
        size_t partner = common.size();
        for (size_t j = i + 1; j < common.size() && partner == common.size(); ++j) {
            const RoofMember &m2 = *common[j];
            if (!used[j] && distance(m1.a, m2.a) < 30.0 && dot(d1, (m2.b - m2.a).normalized()) < -0.99)
                partner = j;
        }
        const double chord = roof.wallTop;
        if (partner < common.size()) {
            used[partner] = true;
            const RoofMember &m2 = *common[partner];
            const Vec2 S1 = seat(m1), S2 = seat(m2), apex = (m1.a + m2.a) * 0.5;
            addSlopedBeam(mesh, {S1.x, S1.y, chord + chordH}, {S2.x, S2.y, chord + chordH}, t / 2, chordH, L);
            const double rise = zOn(m1, apex) - depth - (chord + chordH);
            if (rise < units::inches(12))
                continue;
            const double span = distance(S1, S2);
            if (span < units::feet(8)) {  // a king post truss
                addBeam(mesh, apex - d1 * (t / 2), apex + d1 * (t / 2), t / 2, chord + chordH, zOn(m1, apex) - depth, L);
                continue;
            }
            // Fink: from the bottom chord's third points to the peak and to the
            // middle of each top chord.
            const Vec2 p1 = S1 + (S2 - S1) * (1.0 / 3.0), p2 = S1 + (S2 - S1) * (2.0 / 3.0);
            web(m1, p1, (S1 + apex) * 0.5);
            web(m1, p1, apex - (apex - S1).normalized() * t);
            web(m2, p2, apex - (apex - S2).normalized() * t);
            web(m2, p2, (S2 + apex) * 0.5);
            continue;
        }
        // A mono (half) truss: bottom chord from the wall's outside face to the
        // high end, a post there, and webs between.
        const Vec2 S = seat(m1), a = m1.a + d1 * 1.0;
        addSlopedBeam(mesh, {S.x, S.y, chord + chordH}, {a.x, a.y, chord + chordH}, t / 2, chordH, L);
        const double rise = zOn(m1, a) - depth - (chord + chordH);
        if (rise > units::inches(6))
            addBeam(mesh, a - d1 * (t / 2), a + d1 * (t / 2), t / 2, chord + chordH, zOn(m1, a) - depth, L);
        if (rise > units::inches(18) && distance(S, a) > units::feet(4)) {
            const Vec2 p1 = S + (a - S) * (1.0 / 3.0), p2 = S + (a - S) * (2.0 / 3.0), tc = S + (a - S) * 0.5;
            web(m1, p1, tc);
            web(m1, p2, tc);
            web(m1, p2, a - (a - S).normalized() * t);
        }
    }
    // Gable ends, from the end members, the whole width of the block, also
    // where a lower block's roof runs up against it; the two halves that meet
    // at the ridge make one. With trusses, a gable-end truss stands on the
    // wall: a bottom chord on edge from wall face to wall face and flat
    // verticals at 24" up to its top chord. With rafters, a framed gable wall
    // on the wall below: bottom plate, studs at 16" and a raked top plate
    // under the end rafter.
    std::vector<bool> gableUsed(gables.size(), false);
    for (size_t i = 0; i < gables.size(); ++i) {
        if (gableUsed[i])
            continue;
        const RoofMember &g1 = *gables[i];
        const Vec2 d1 = (g1.b - g1.a).normalized();
        std::vector<const RoofMember *> halves{&g1};
        for (size_t j = i + 1; j < gables.size(); ++j)
            if (!gableUsed[j] && distance(g1.a, gables[j]->a) < 30.0 && dot(d1, (gables[j]->b - gables[j]->a).normalized()) < -0.99) {
                gableUsed[j] = true;
                halves.push_back(gables[j]);
                break;
            }
        const Vec2 S1 = seat(*halves.front()), S2 = halves.size() > 1 ? seat(*halves.back()) : g1.a;
        const Vec2 u = (S2 - S1).normalized();
        const double span = distance(S1, S2);
        auto overAt = [&](Vec2 at) -> const RoofMember & {
            return halves.size() > 1 && dot(at - g1.a, d1) < 0 ? *halves.back() : g1;
        };
        if (rafters) {
            // On the centre of the wall under the end rafter, as thick as its studs.
            Vec2 shift{0, 0};
            double half = units::inches(3.5) / 2;
            const Vec2 n = u.perpendicular();
            for (const Wall &w : p.walls()) {
                if (w.level != roof.level || std::abs(dot((w.end - w.start).normalized(), n)) > 0.01 ||
                    std::abs(dot(w.start - S1, n)) > w.thickness / 2 + units::inches(1))
                    continue;
                shift = n * dot(w.start - S1, n);
                half = std::max(half, (w.thickness >= units::inches(6) ? units::inches(5.5) : units::inches(3.5)) / 2);
            }
            const Vec2 A = S1 + shift, B = S2 + shift;
            addSlopedBeam(mesh, {A.x, A.y, roof.wallTop + t}, {B.x, B.y, roof.wallTop + t}, half, t, L);  // bottom plate
            for (double c = t / 2; c < span; c += kStudSpacing) {
                const Vec2 at = S1 + u * c;
                const double top = zOn(overAt(at), at) - depth - t;
                if (top > roof.wallTop + t + 10)
                    addBeam(mesh, at + shift - u * (t / 2), at + shift + u * (t / 2), half, roof.wallTop + t, top, L);
            }
            // The raked top plate, in pieces where the roof is above the wall.
            const double step = units::inches(8);
            for (double c = 0; c < span - 1; c += step) {
                const double c1 = std::min(span, c + step);
                const Vec2 a = S1 + u * c, b = S1 + u * c1;
                const double za = zOn(overAt(a), a) - depth, zb = zOn(overAt(b), b) - depth;
                if (std::min(za, zb) > roof.wallTop + 2 * t + 10)
                    addSlopedBeam(mesh, {a.x + shift.x, a.y + shift.y, za}, {b.x + shift.x, b.y + shift.y, zb}, half, t, L);
            }
            continue;
        }
        const double chordTop = roof.wallTop + chordH;
        addSlopedBeam(mesh, {S1.x, S1.y, chordTop}, {S2.x, S2.y, chordTop}, t / 2, chordH, L);
        const double vertical = units::inches(3.5);
        for (double c = units::inches(24); c < span - vertical / 2; c += units::inches(24)) {
            const Vec2 at = S1 + u * c;
            const double top = zOn(overAt(at), at) - flat - depth;
            if (top > chordTop + 10)
                addBeam(mesh, at - u * (vertical / 2), at + u * (vertical / 2), t / 2, chordTop, top, L);
        }
    }
    auto gableTrussOver = [&](const Wall &w) {
        const Vec2 u = (w.end - w.start).normalized(), n = u.perpendicular();
        const double w0 = std::min(dot(w.start, u), dot(w.end, u)), w1 = std::max(dot(w.start, u), dot(w.end, u));
        for (const RoofMember *g : gables) {
            if (std::abs(dot(g->a - w.start, n)) > w.thickness / 2 + units::inches(1) ||
                std::abs(dot(g->b - w.start, n)) > w.thickness / 2 + units::inches(1))
                continue;
            const double m0 = std::min(dot(g->a, u), dot(g->b, u)), m1 = std::max(dot(g->a, u), dot(g->b, u));
            if (std::min(m1, w1) - std::max(m0, w0) > units::inches(12))
                return true;
        }
        return false;
    };
    // Gable overhangs: a barge rafter along the rake carried on lookouts every
    // 24". With trusses the lookouts lie flat over the dropped gable truss
    // and run back to the next truss; with rafters they are blocks nailed to
    // the gable rafter.
    std::vector<RoofRake> allRakes = rakes;
    allRakes.insert(allRakes.end(), stepRakes.begin(), stepRakes.end());
    for (const RoofRake &r : allRakes) {
        const Vec2 along = (r.highOut - r.lowOut);
        const double len = along.length();
        if (len < 300)
            continue;
        const Vec2 u = along * (1.0 / len);
        const Vec2 out = (r.lowOut - r.lowIn).normalized();
        const double reach = distance(r.lowOut, r.lowIn);
        // Barge rafter (sub-fascia) just inside the rake edge.
        const Vec2 ba = r.lowOut - out * (t / 2) + u * 5.0, bb = r.highOut - out * (t / 2) - u * 5.0;
        addSlopedBeam(mesh, {ba.x, ba.y, topAt(ba)}, {bb.x, bb.y, topAt(bb)}, t / 2, depth, L);
        const double back = rafters ? t / 2 : roofMemberSpacing(RoofFraming::Trusses);
        for (double x = units::inches(12); x < len - units::inches(6); x += units::inches(24)) {
            const Vec2 c = r.lowIn + u * x;
            const Vec2 p0 = c - out * back, p1 = c + out * (reach - t);
            const Vec3 A{p0.x, p0.y, topAt(p0)}, B{p1.x, p1.y, topAt(p1)};
            if (rafters) {
                addSlopedBeam(mesh, A, B, t / 2, depth * 0.8, L);  // block, nearly as deep as the rafter
                continue;
            }
            // A flat 2x4 lying in the roof plane at the pitch, flush with the
            // top chords, from the first common truss out to the barge rafter.
            const Vec2 up = c + u * 100.0;
            const Vec3 U{u.x * 100.0, u.y * 100.0, topAt(up) - topAt(c)};
            Vec3 n = normalize(cross(Vec3{out.x, out.y, 0}, U));
            if (n.z < 0)
                n = n * -1.0;
            addPlaneBeam(mesh, A, B, n, units::inches(1.75), flat, L);
        }
    }
    // Eave returns at the foot of each rake. A bird box: the eave sub-fascia
    // carried out to the rake, level soffit nailers along the rake edge and the
    // gable wall with blocking between at 16", and an end block under the
    // barge rafter. A hip return: the same box run out past the rake, framed
    // as a little hip roof: sub-fascia round it, a ledger on the gable wall,
    // two hip rafters, a short ridge and jacks at 16".
    if (p.roof.eaveReturn != EaveReturn::Flush)
        for (const EaveReturnFrame &f : eaveReturnFraming(roof, p.roof.eaveReturn))
            for (const EaveReturnFrame::Piece &pc : f.pieces)
                addSlopedBeam(mesh, pc.a, pc.b, pc.halfWidth, pc.depth, L);
    if (rafters) {
        // Ridge, hip and valley boards, a size deeper than the rafters. A
        // level ridge stops at the walls (it does not run out over the rake,
        // nor over a step's overhang above a lower roof), and the edge of a
        // step is not a hip.
        const Polygon walls = roof.wallOutline;
        auto overStep = [&](Vec2 q) {
            for (const RoofRake &r : stepRakes) {
                const Vec2 u = (r.highOut - r.lowOut).normalized(), out = (r.lowOut - r.lowIn).normalized();
                const double s = dot(q - r.lowIn, out), al = dot(q - r.lowOut, u);
                if (s > 1.0 && s < distance(r.lowIn, r.lowOut) + 2.0 && al > -2.0 && al < distance(r.lowOut, r.highOut) + 2.0)
                    return true;
            }
            return false;
        };
        auto inside = [&](Vec2 q) { return containsPoint(walls, q) && !overStep(q); };
        for (auto [a, b] : roof.lines) {
            if (overStep((a + b) * 0.5))
                continue;
            const Vec2 dir = (b - a).normalized();
            const double za = topAt(a + dir * 5.0), zb = topAt(b - dir * 5.0);
            if (std::abs(za - zb) < 25.0 && walls.size() >= 3) {
                double t0 = 0, t1 = 1;
                const double len = distance(a, b);
                const int n = std::max(2, int(len / 25.0));
                while (t0 < 1 && !inside(a + (b - a) * t0))
                    t0 += 1.0 / n;
                while (t1 > t0 && !inside(a + (b - a) * t1))
                    t1 -= 1.0 / n;
                if (t1 <= t0)
                    continue;
                const Vec2 a2 = a + (b - a) * t0, b2 = a + (b - a) * t1;
                const double z = std::max(za, zb);
                addSlopedBeam(mesh, {a2.x, a2.y, z + units::inches(1)}, {b2.x, b2.y, z + units::inches(1)}, t / 2,
                              depth + units::inches(2), L);
                continue;
            }
            addSlopedBeam(mesh, {a.x, a.y, za + units::inches(1)}, {b.x, b.y, zb + units::inches(1)}, t / 2,
                          depth + units::inches(2), L);
        }
    }
    // Other walls the roof rises above, like a shed's high side: with trusses
    // a chord and verticals at 24", with rafters a framed wall as at a gable.
    for (const RoofModel::GableWall &g : roof.gableWalls) {
        const Wall *w = p.wall(g.wall);
        if (!w || gableTrussOver(*w))
            continue;
        const Vec2 dir = (w->end - w->start).normalized();
        const double len = w->length();
        if (!rafters) {
            const double chordTop = roof.wallTop + chordH;
            addWallBox(mesh, w->start, dir, t / 2, 0, len, roof.wallTop, chordTop, L);  // bottom chord
            const double vertical = units::inches(3.5);
            for (double c = units::inches(24); c < len - vertical; c += units::inches(24)) {
                const double top = topAt(w->start + dir * c) - flat - depth;
                if (top > chordTop + 10)
                    addWallBox(mesh, w->start, dir, t / 2, c - vertical / 2, c + vertical / 2, chordTop, top, L);
            }
            continue;
        }
        const double half = (w->thickness >= units::inches(6) ? units::inches(5.5) : units::inches(3.5)) / 2;
        addWallBox(mesh, w->start, dir, half, 0, len, roof.wallTop, roof.wallTop + t, L);  // bottom plate
        for (double c = t / 2; c < len; c += kStudSpacing) {
            const Vec2 at = w->start + dir * c;
            const double top = topAt(at) - depth - t;
            if (top > roof.wallTop + t + 10)
                addWallBox(mesh, w->start, dir, half, c - t / 2, c + t / 2, roof.wallTop + t, top, L);
        }
        // The raked top plate, in pieces where the roof is above the wall.
        const double step = units::inches(8);
        for (double c = 0; c < len - 1; c += step) {
            const double c1 = std::min(len, c + step);
            const Vec2 a = w->start + dir * c, b = w->start + dir * c1;
            const double za = topAt(a) - depth, zb = topAt(b) - depth;
            if (std::min(za, zb) > roof.wallTop + 2 * t + 10)
                addSlopedBeam(mesh, {a.x, a.y, za}, {b.x, b.y, zb}, half, t, L);
        }
    }
    // Dormers: doubled trimmer rafters each side of the opening, doubled
    // headers across its foot and head, and the front and cheek walls framed
    // in 2x4 at 16" with a header over the window.
    for (const RoofModel::DormerModel &d : roof.dormers) {
        const double half = d.width / 2, stud = units::inches(3.5) / 2;
        auto P = [&](double along, double side) { return d.front + d.up * along + d.across * side; };
        auto mainZ = [&](Vec2 v) { return d.mainPlane.at(v) - sheathing; };
        auto at = [&](Vec2 v, double z) { return Vec3{v.x, v.y, z}; };
        const double tEave = -(d.zBase - roof.eaveHeight) / std::max(1e-3, d.mainSlope);
        const double tTop = d.back + units::inches(12);
        for (double side : {-1.0, 1.0})
            for (double off : {-t / 2, t / 2}) {
                const Vec2 a = P(tEave, side * (half + off)), b = P(tTop, side * (half + off));
                addSlopedBeam(mesh, at(a, mainZ(a)), at(b, mainZ(b)), t / 2, depth, L);
            }
        for (double along : {-t / 2, t / 2, d.back - t / 2, d.back + t / 2}) {
            const Vec2 a = P(along, -half), b = P(along, half);
            addSlopedBeam(mesh, at(a, mainZ(a)), at(b, mainZ(b)), t / 2, depth, L);
        }
        // Front wall: plates, studs either side of the window, its header and sill.
        const double plateTop = d.zPlate;
        const Vec2 fl = P(stud, -half), fr = P(stud, half);
        addSlopedBeam(mesh, at(fl, d.zBase + t), at(fr, d.zBase + t), stud, t, L);
        addSlopedBeam(mesh, at(fl, plateTop), at(fr, plateTop), stud, 2 * t, L);
        const double hw = d.window ? d.windowWidth / 2 : -1;
        for (double s = -half + t / 2; s < half; s += kStudSpacing) {
            const double sc = std::min(s, half - t / 2);
            if (std::abs(sc) < hw + t)
                continue;
            const Vec2 c = P(stud, sc);
            addBeam(mesh, c - d.across * (t / 2), c + d.across * (t / 2), stud, d.zBase + t, plateTop - 2 * t, L);
        }
        if (d.window) {
            const double hdr = units::inches(7.25);
            for (double sgn : {-1.0, 1.0}) {  // king and jack studs
                const Vec2 k = P(stud, sgn * (hw + t * 1.5)), j = P(stud, sgn * (hw + t / 2));
                addBeam(mesh, k - d.across * (t / 2), k + d.across * (t / 2), stud, d.zBase + t, plateTop - 2 * t, L);
                addBeam(mesh, j - d.across * (t / 2), j + d.across * (t / 2), stud, d.zBase + t, d.head, L);
            }
            const Vec2 hl = P(stud, -hw - t), hr = P(stud, hw + t);
            addSlopedBeam(mesh, at(hl, d.head + hdr), at(hr, d.head + hdr), stud, hdr, L);
            const Vec2 sl = P(stud, -hw), sr = P(stud, hw);
            addSlopedBeam(mesh, at(sl, d.sill), at(sr, d.sill), stud, t, L);
        }
        // Cheek walls: a raked bottom plate on the trimmers, studs up to the top plates.
        const bool shed = d.kind == DormerKind::Shed;
        for (double side : {-1.0, 1.0}) {
            const double s = side * (half - stud);
            const Vec2 a = P(0, s), b = P(d.cheek, s);
            addSlopedBeam(mesh, at(a, mainZ(a) + t + sheathing), at(b, mainZ(b) + t + sheathing), stud, t, L);
            const double topAtFront = plateTop, rise = shed ? d.slope : 0.0;
            addSlopedBeam(mesh, at(a, topAtFront), at(b, topAtFront + rise * d.cheek), stud, 2 * t, L);
            for (double c = kStudSpacing; c < d.cheek - t; c += kStudSpacing) {
                const Vec2 q = P(c, s);
                const double z0 = mainZ(q) + sheathing + t, z1 = topAtFront + rise * c - 2 * t;
                if (z1 > z0 + 20)
                    addBeam(mesh, q - d.up * (t / 2), q + d.up * (t / 2), stud, z0, z1, L);
            }
        }
    }
}

// Floor joists under an upper storey, the way the framing plan shows them.
void addFloorJoists(const Project &p, Id below, const Level &level, Mesh &mesh)
{
    const Polygon outline = exteriorOutline(p, level.id);
    if (outline.size() < 3)
        return;
    const OverheadFraming over = overheadFraming(p, below);
    const bool joistsAlongY = std::abs(over.direction.y) > 0.5;
    const double top = level.elevation - units::inches(0.75), bottom = top - units::inches(9.25);
    double lo = 1e18, hi = -1e18;
    for (Vec2 v : outline) {
        lo = std::min(lo, joistsAlongY ? v.x : v.y);
        hi = std::max(hi, joistsAlongY ? v.x : v.y);
    }
    for (double c = lo + units::inches(16); c < hi - 20; c += units::inches(16))
        for (const Segment &s : polygonChords(outline, c, !joistsAlongY))
            addBeam(mesh, s.a, s.b, kStudThickness / 2, bottom, top, Surface::Lumber);
}

bool joinedAt(const Project &p, const Wall &w, Vec2 pt)
{
    return std::any_of(p.walls().begin(), p.walls().end(), [&](const Wall &o) {
        return o.id != w.id && o.level == w.level && (distance(o.start, pt) < 1.0 || distance(o.end, pt) < 1.0);
    });
}

double cross2(Vec2 a, Vec2 b, Vec2 c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }

bool insideTriangle(Vec2 p, Vec2 a, Vec2 b, Vec2 c)
{
    const double d1 = cross2(a, b, p), d2 = cross2(b, c, p), d3 = cross2(c, a, p);
    return d1 >= 0 && d2 >= 0 && d3 >= 0;
}

} // namespace

std::vector<std::array<int, 3>> triangulate(const Polygon &poly)
{
    std::vector<std::array<int, 3>> out;
    const int n = int(poly.size());
    if (n < 3)
        return out;
    std::vector<int> idx(n);
    for (int i = 0; i < n; ++i)
        idx[i] = i;
    if (signedArea(poly) < 0)
        std::reverse(idx.begin(), idx.end());  // work counter-clockwise

    int guard = 0;
    while (idx.size() > 3 && guard++ < 10000) {
        bool clipped = false;
        const int m = int(idx.size());
        for (int i = 0; i < m; ++i) {
            const int ia = idx[(i + m - 1) % m], ib = idx[i], ic = idx[(i + 1) % m];
            const Vec2 a = poly[ia], b = poly[ib], c = poly[ic];
            if (cross2(a, b, c) <= 1e-9)
                continue;  // reflex or flat corner
            bool contains = false;
            for (int j : idx)
                if (j != ia && j != ib && j != ic && insideTriangle(poly[j], a, b, c)) {
                    contains = true;
                    break;
                }
            if (contains)
                continue;
            out.push_back({ia, ib, ic});
            idx.erase(idx.begin() + i);
            clipped = true;
            break;
        }
        if (!clipped)
            break;  // not a simple polygon; return what we have
    }
    if (idx.size() == 3)
        out.push_back({idx[0], idx[1], idx[2]});
    return out;
}

namespace {
struct SurfaceInfo {
    Surface s;
    const char *key;
    const char *label;
    unsigned rgb;
};
const SurfaceInfo kSurfaces[] = {
    {Surface::Wall, "wall", QT_TRANSLATE_NOOP("Surface", "Walls"), 0xedebe3},
    {Surface::Floor, "floor", QT_TRANSLATE_NOOP("Surface", "Floor"), 0xc7a375},
    {Surface::Glass, "glass", QT_TRANSLATE_NOOP("Surface", "Window glass"), 0x8cb8d9},
    {Surface::Stair, "stair", QT_TRANSLATE_NOOP("Surface", "Stairs"), 0xb38c61},
    {Surface::Roof, "roof", QT_TRANSLATE_NOOP("Surface", "Roofing"), 0},
    {Surface::Fascia, "fascia", QT_TRANSLATE_NOOP("Surface", "Fascia and soffit"), 0},
    {Surface::Cabinet, "cabinet", QT_TRANSLATE_NOOP("Surface", "Cabinets"), 0x9e7852},
    {Surface::Counter, "counter", QT_TRANSLATE_NOOP("Surface", "Countertops"), 0xd1cfc7},
    {Surface::Appliance, "appliance", QT_TRANSLATE_NOOP("Surface", "Appliances"), 0xbdc2c7},
    {Surface::Porcelain, "porcelain", QT_TRANSLATE_NOOP("Surface", "Tubs, toilets and sinks"), 0xf7f7f5},
    {Surface::Deck, "deck", QT_TRANSLATE_NOOP("Surface", "Deck boards"), 0xa8805c},
    {Surface::Railing, "railing", QT_TRANSLATE_NOOP("Surface", "Railings"), 0xa9825a},
    {Surface::Siding, "siding", QT_TRANSLATE_NOOP("Surface", "Siding"), 0},
    {Surface::Trim, "trim", QT_TRANSLATE_NOOP("Surface", "Trim and casings"), 0},
    {Surface::Furniture, "furniture", QT_TRANSLATE_NOOP("Surface", "Furniture"), 0x8c6b4d},
    {Surface::Fabric, "fabric", QT_TRANSLATE_NOOP("Surface", "Upholstery and bedding"), 0x9ea3a8},
    {Surface::Concrete, "concrete", QT_TRANSLATE_NOOP("Surface", "Concrete"), 0xb8b5ad},
    {Surface::Lumber, "lumber", QT_TRANSLATE_NOOP("Surface", "Framing lumber"), 0xd4b380},
    {Surface::Sheathing, "sheathing", QT_TRANSLATE_NOOP("Surface", "Sheathing"), 0xc2a87a},
    {Surface::Ceiling, "ceiling", QT_TRANSLATE_NOOP("Surface", "Ceilings"), 0xf4f2ec},
};
const SurfaceInfo &info(Surface s)
{
    for (const SurfaceInfo &i : kSurfaces)
        if (i.s == s)
            return i;
    return kSurfaces[0];
}
} // namespace

QString surfaceKey(Surface s) { return QString::fromLatin1(info(s).key); }
QString surfaceLabel(Surface s) { return QCoreApplication::translate("Surface", info(s).label); }

bool isPartColorSurface(Surface s)
{
    return s != Surface::Siding && s != Surface::Roof && s != Surface::Trim && s != Surface::Fascia &&
           s != Surface::Floor && s != Surface::Wall;
}

unsigned surfaceColor(Surface s, const ExteriorFinish &ext)
{
    const unsigned trim = ext.trimColor ? ext.trimColor : ext.sidingColor;  // 0 = match siding
    switch (s) {
    case Surface::Siding: return ext.sidingColor;
    case Surface::Roof: return ext.roofColor;
    case Surface::Trim:
    case Surface::Fascia: return trim;
    default: break;
    }
    if (auto it = ext.partColors.find(surfaceKey(s)); it != ext.partColors.end())
        return it->second;
    return info(s).rgb;
}

// Closet shelving, fireplaces (with the hearth, and the chase outside the wall)
// and built-in bookcases and benches. See builtins.h.
void addBuiltInToMesh(const Project &p, const Fixture &f, double floorZ, Mesh &mesh)
{
    const double in = units::inches(1);
    const Vec2 fw = f.facing.normalized(), side{fw.y, -fw.x};
    const Vec2 backLeft = f.position - fw * (f.depth / 2) - side * (f.width / 2);
    const double base = floorZ + f.elevation;
    // A box across [x0, x1] of the width, [back, front] from the back face, between heights above the bottom.
    auto part = [&](double x0, double x1, double back, double front, double z0, double z1, Surface s) {
        addWallBox(mesh, backLeft + fw * ((back + front) / 2), side, (front - back) / 2, x0, x1, base + z0, base + z1, s);
    };
    const double w = f.width, d = f.depth;
    if (isClosetFitting(f.kind)) {
        const ClosetParts c = closetParts(f);
        const double shelfT = 0.75 * in;
        for (double z : c.shelves)
            part(0, w, 0, c.shelfDepth, z - shelfT, z, Surface::Trim);
        for (double z : c.rods)
            part(in, w - in, closet::kRodFromWall - 0.65 * in, closet::kRodFromWall + 0.65 * in, z - 0.65 * in, z + 0.65 * in, Surface::Appliance);
        if (f.kind == FixtureKind::ClosetShelves) {
            part(0, shelfT, 0, d, 0, f.height, Surface::Trim);  // sides
            part(w - shelfT, w, 0, d, 0, f.height, Surface::Trim);
            part(shelfT, w - shelfT, 0, d, 0, 3 * in, Surface::Trim);  // toe kick
        } else {
            part(0, w, 0, 0.75 * in, c.shelves.front() - 4.25 * in, c.shelves.front() - 0.75 * in, Surface::Trim);  // cleat
        }
        return;
    }
    switch (f.kind) {
    case FixtureKind::BuiltInBookcase: {
        const double t = 0.75 * in;
        part(0, t, 0, d, 0, f.height, Surface::Trim);
        part(w - t, w, 0, d, 0, f.height, Surface::Trim);
        part(t, w - t, 0, t, 0, f.height, Surface::Trim);       // back
        part(t, w - t, 0, d, f.height - 2 * in, f.height, Surface::Trim);  // top
        part(t, w - t, 0, d, 0, 32 * in, Surface::Trim);          // base cabinet with doors
        part(t + in, w / 2 - in / 4, d, d + in / 2, 4 * in, 30 * in, Surface::Trim);
        part(w / 2 + in / 4, w - t - in, d, d + in / 2, 4 * in, 30 * in, Surface::Trim);
        for (double z = 32 * in + 12 * in; z < f.height - 6 * in; z += 12 * in)
            part(t, w - t, t, d - in, z - t, z, Surface::Trim);
        break;
    }
    case FixtureKind::BuiltInBench:
        part(0, w, 0, d - in, 0, f.height - 1.5 * in, Surface::Trim);
        part(0, w, 0, d, f.height - 1.5 * in, f.height, Surface::Furniture);  // the seat top
        part(in, w - in, in, d - 2 * in, f.height, f.height + 3 * in, Surface::Fabric);  // cushion
        break;
    case FixtureKind::Fireplace:
    case FixtureKind::FireplaceChase: {
        const FireplaceParts fp = fireplaceParts(p, f);
        const double ox0 = (w - fp.openingWidth) / 2, ox1 = ox0 + fp.openingWidth;
        const double surround = d;
        // The surround around the opening, the firebox behind the glass, the mantel shelf.
        part(0, ox0, 0, surround, 0, fp.mantel - 2 * in, Surface::Concrete);
        part(ox1, w, 0, surround, 0, fp.mantel - 2 * in, Surface::Concrete);
        part(ox0, ox1, 0, surround, 0, fp.openingBottom, Surface::Concrete);
        part(ox0, ox1, 0, surround, fp.openingTop, fp.mantel - 2 * in, Surface::Concrete);
        part(ox0, ox1, 0, surround - 2 * in, fp.openingBottom, fp.openingTop, Surface::Appliance);
        part(ox0, ox1, surround - 1.5 * in, surround - in, fp.openingBottom, fp.openingTop, Surface::Glass);
        part(-in, w + in, 0, surround + 3 * in, fp.mantel - 2 * in, fp.mantel, Surface::Furniture);
        if (f.kind == FixtureKind::Fireplace) {
            // The framed box it sits in carries on up to the ceiling.
            double top = p.defaults.wallHeight;
            for (const Wall &wl : p.walls())
                if (wl.level == f.level)
                    top = std::max(top, wl.height);
            part(0, w, 0, d - in, fp.mantel, top - f.elevation, Surface::Wall);
        }
        // The hearth extension, a little above the floor.
        if (fp.hearth.size() == 4) {
            const Vec2 a = fp.hearth[0], b = fp.hearth[1];
            const double depth = distance(fp.hearth[1], fp.hearth[2]);
            addWallBox(mesh, a + fw * (depth / 2), (b - a).normalized(), depth / 2, 0, distance(a, b), floorZ, floorZ + in, Surface::Concrete);
        }
        if (fp.chase.size() == 4) {
            const Vec2 a = fp.chase[0], b = fp.chase[1];
            const double depth = distance(fp.chase[1], fp.chase[2]);
            const Vec2 dir = (b - a).normalized(), mid = a - fw * (depth / 2);
            const double bottom = floorZ - units::inches(8), top = floorZ + fp.chaseTop;
            addWallBox(mesh, mid, dir, depth / 2, 0, distance(a, b), bottom, top - 2 * in, Surface::Siding);
            addWallBox(mesh, mid, dir, depth / 2 + in, -in, distance(a, b) + in, top - 2 * in, top, Surface::Appliance);  // the chase cap
            addWallBox(mesh, mid, dir, 4 * in, distance(a, b) / 2 - 5 * in, distance(a, b) / 2 + 5 * in, top, top + 10 * in, Surface::Appliance);  // vent cap
        }
        break;
    }
    default:
        break;
    }
}

Mesh buildMesh(const Project &p, Id upToLevel, const MeshOptions &options)
{
    if (p.hasDemolition())
        return buildMesh(asBuilt(p), upToLevel, options);
    const Level *cap = upToLevel ? p.level(upToLevel) : nullptr;
    auto shown = [&](Id levelId) {
        const Level *l = p.level(levelId);
        return !cap || !l || l->elevation <= cap->elevation;
    };
    Mesh mesh;
    const Id foundation = foundationLevel(p);
    const bool hasSplit = std::any_of(p.levels().begin(), p.levels().end(), [](const Level &l) { return l.split; });
    std::map<Id, Polygon> outlines;  // outside outline of each floor, for which side of a wall is outside
    // Rooms with their bounding boxes, so finding the room at a point skips
    // most rooms without the full test (walls times triangles times rooms adds up).
    struct RoomBox {
        const Room *room;
        double x0, y0, x1, y1;
    };
    std::vector<RoomBox> roomBoxes;
    for (const Room &r : p.rooms()) {
        if (r.boundary.empty())
            continue;
        RoomBox b{&r, r.boundary[0].x, r.boundary[0].y, r.boundary[0].x, r.boundary[0].y};
        for (Vec2 v : r.boundary) {
            b.x0 = std::min(b.x0, v.x);
            b.y0 = std::min(b.y0, v.y);
            b.x1 = std::max(b.x1, v.x);
            b.y1 = std::max(b.y1, v.y);
        }
        roomBoxes.push_back(b);
    }
    auto roomAt = [&](Id level, Vec2 at) -> const Room * {
        for (const RoomBox &b : roomBoxes)
            if (b.room->level == level && at.x >= b.x0 && at.x <= b.x1 && at.y >= b.y0 && at.y <= b.y1 &&
                containsPoint(b.room->boundary, at))
                return b.room;
        return nullptr;
    };
    if (p.isLayerVisible(p.wallLayer())) {
        for (const Wall &w : p.walls()) {
            const double len = w.length();
            if (len < 1.0 || !shown(w.level))
                continue;
            const Vec2 dir = (w.end - w.start).normalized();
            const double half = w.thickness / 2;
            const Level *lvl = p.level(w.level);
            double base = lvl ? lvl->elevation : 0.0;
            // A wall beside a garage or porch slab comes down to that slab.
            double drop = 0.0;
            bool houseBeyond = false;  // the other side is the house floor, not outside
            // How far the floor beside the wall is stepped down at a point along it
            // (a garage slab on either side).
            auto dropBeside = [&](double along) {
                double most = 0.0;
                if (w.level != foundation)
                    return most;
                const Vec2 at = w.start + dir * std::clamp(along, 1.0, len - 1.0), side = dir.perpendicular() * (half + 200.0);
                for (double sgn : {1.0, -1.0})
                    for (const Room &r : p.rooms())
                        if (r.level == w.level && containsPoint(r.boundary, at + side * sgn))
                            most = std::max(most, roomStepDown(p, r));
                return most;
            };
            if (w.level == foundation) {
                const Vec2 mid = (w.start + w.end) * 0.5, side = dir.perpendicular() * (half + 200.0);
                for (double sgn : {1.0, -1.0}) {
                    const Vec2 at = mid + side * sgn;
                    double here = 0.0;
                    for (const Room &r : p.rooms())
                        if (r.level == w.level && containsPoint(r.boundary, at))
                            here = std::max(here, roomStepDown(p, r));
                    if (here > drop) {
                        drop = here;
                        const Vec2 other = mid - side * sgn;
                        auto outline = outlines.find(w.level);
                        if (outline == outlines.end())
                            outline = outlines.emplace(w.level, exteriorOutline(p, w.level)).first;
                        houseBeyond = outline->second.size() >= 3 && containsPoint(outline->second, other);
                    }
                }
            }
            base -= drop;
            // An exterior wall under a shown storey runs up through the floor structure
            // (the rim joist), so the house has no gap between floors.
            double height = w.height + drop;
            if (lvl && w.kind == WallKind::Exterior) {
                auto above = std::find_if(p.levels().begin(), p.levels().end(),
                                          [&](const Level &l) { return l.elevation > lvl->elevation; });
                if (hasSplit) {
                    // Split levels: the storey above is the one standing over this wall.
                    const Vec2 mid = (w.start + w.end) * 0.5;
                    above = std::find_if(p.levels().begin(), p.levels().end(), [&](const Level &l) {
                        if (l.elevation <= lvl->elevation)
                            return false;
                        auto outline = outlines.find(l.id);
                        if (outline == outlines.end())
                            outline = outlines.emplace(l.id, exteriorOutline(p, l.id)).first;
                        if (outline->second.size() < 3)
                            return false;
                        Polygon grown = outline->second;
                        if (signedArea(grown) < 0)
                            std::reverse(grown.begin(), grown.end());
                        return containsPoint(offsetPolygon(grown, w.thickness), mid);
                    });
                }
                if (above != p.levels().end() && shown(above->id))
                    height = std::max(height, above->elevation - lvl->elevation + drop);
            }
            const size_t first = mesh.triangles.size();
            // Extend joined ends so corners close, as in the plan.
            const double ext0 = joinedAt(p, w, w.start) ? half : 0.0;
            const double ext1 = joinedAt(p, w, w.end) ? half : 0.0;

            auto openings = p.openingsOnWall(w.id);
            std::sort(openings.begin(), openings.end(), [](const Opening &a, const Opening &b) { return a.offset < b.offset; });
            // Windows, and doors into the house, stay where they are; doors to the outside reach the slab.
            for (Opening &o : openings)
                if (o.kind == OpeningKind::Window || houseBeyond)
                    o.sill += drop;

            if (options.framing) {
                addWallFraming(p, w, openings, height, mesh);
                for (size_t i = first; i < mesh.triangles.size(); ++i)
                    for (Vec3 &v : mesh.triangles[i].p)
                        v.z += base;
                continue;
            }
            // Where another wall meets this one part way along (a garage wall teed into
            // the house), the wall is built in pieces: a piece past the tee can be
            // outside while the rest is between the house and the garage, and only
            // the piece beside a lower slab comes down to it.
            std::vector<double> cuts;
            for (const Wall &o : p.walls()) {
                if (o.id == w.id || o.level != w.level)
                    continue;
                for (Vec2 e : {o.start, o.end}) {
                    const double t = dot(e - w.start, dir);
                    const double off = std::abs(dot(e - w.start, dir.perpendicular()));
                    if (t > 1.0 && t < len - 1.0 && off < half + o.thickness / 2 + 1.0)
                        cuts.push_back(t);
                }
            }
            std::sort(cuts.begin(), cuts.end());
            auto wallBox = [&](double a, double b, double z0, double z1) {
                double from = a;
                auto piece = [&](double to) {
                    if (to - from < 0.5)
                        return;
                    // The bottom of the wall stands on the house floor except beside the slab.
                    const double bottom = z0 <= 0.0 && drop > 0.0 ? drop - dropBeside((from + to) / 2) : z0;
                    addWallBox(mesh, w.start, dir, half, from, to, std::min(bottom, z1), z1);
                    from = to;
                };
                for (double c : cuts)
                    if (c > from + 0.5 && c < b - 0.5)
                        piece(c);
                piece(b);
            };
            double cursor = -ext0;
            for (const Opening &o : openings) {
                const double a = std::max(o.offset - o.width / 2, cursor);
                const double b = std::min(o.offset + o.width / 2, len);
                if (b <= a)
                    continue;
                wallBox(cursor, a, 0, height);                    // solid up to the opening
                wallBox(a, b, 0, o.sill);                         // below a window
                wallBox(a, b, o.sill + o.height, height);         // above the head
                if (o.kind == OpeningKind::Door && o.doorStyle == DoorStyle::Niche) {
                    // The back of a niche: what is left of the wall behind the recess.
                    const double left = w.thickness - nicheDepth(w), s = o.swingFlipped ? 1.0 : -1.0;
                    addWallBox(mesh, w.start + dir.perpendicular() * (s * (half - left / 2)), dir, left / 2, a, b, o.sill, o.sill + o.height);
                }
                addOpeningUnit(mesh, w, o, options.openDoors);
                cursor = b;
            }
            wallBox(cursor, len + ext1, 0, height);

            if (w.kind == WallKind::Exterior) {
                // Which side is outside: the side away from the inside of the floor's outline.
                auto outline = outlines.find(w.level);
                if (outline == outlines.end())
                    outline = outlines.emplace(w.level, exteriorOutline(p, w.level)).first;
                const Vec2 left = dir.perpendicular();
                const Vec2 mid = (w.start + w.end) * 0.5;
                const bool leftInside = outline->second.size() >= 3 && containsPoint(outline->second, mid + left * (half + 50));
                const Vec2 out = leftInside ? left * -1.0 : left;
                // The outside face and the exposed ends take the siding. Each piece of a
                // face looks for itself whether it is outside the floor's outline: a wall
                // shared with a garage that runs on past the garage's front is outside
                // there on the side where the rest of it faces the garage.
                const bool haveOutline = outline->second.size() >= 3;
                for (size_t i = first; i < mesh.triangles.size(); ++i) {
                    Triangle &t = mesh.triangles[i];
                    if (t.surface != Surface::Wall || std::abs(t.normal.z) > 0.1)
                        continue;
                    const double facing = t.normal.x * out.x + t.normal.y * out.y;
                    const Vec2 c{(t.p[0].x + t.p[1].x + t.p[2].x) / 3, (t.p[0].y + t.p[1].y + t.p[2].y) / 3};
                    const double along = dot(c - w.start, dir);
                    const bool wallEnd = along < -ext0 + 1 || along > len + ext1 - 1;  // not the sides of an opening
                    const bool face = std::abs(facing) > 0.9;
                    if (!face && !(std::abs(facing) < 0.1 && wallEnd))
                        continue;
                    const bool outside = haveOutline ? !containsPoint(outline->second, c + Vec2{t.normal.x, t.normal.y} * 50.0)
                                                     : facing > 0.9 || !face;
                    if (outside)
                        t.surface = Surface::Siding;
                }
                // Casings around doors and windows, standing 1" proud of the siding.
                const double trim = units::inches(3.5), proud = units::inches(1);
                const Vec2 o = w.start + out * (half + proud / 2);
                for (const Opening &op : openings) {
                    if (op.kind == OpeningKind::Door && op.doorStyle == DoorStyle::Niche)
                        continue;
                    const double a = op.offset - op.width / 2, b = op.offset + op.width / 2;
                    const double bottom = openingBottom(op);
                    const double top = op.sill + op.height;
                    addWallBox(mesh, o, dir, proud / 2, a - trim, b + trim, top, top + trim, Surface::Trim);
                    addWallBox(mesh, o, dir, proud / 2, a - trim, a, bottom, top, Surface::Trim);
                    addWallBox(mesh, o, dir, proud / 2, b, b + trim, bottom, top, Surface::Trim);
                    if (op.kind == OpeningKind::Window)
                        addWallBox(mesh, o, dir, proud / 2, a - trim, b + trim, bottom - units::inches(2), bottom, Surface::Trim);
                }
            }
            // Inside faces take the paint colour of the room they face, or the wall side's own
            // paint, boards or tile.
            bool sideInside[2] = {false, false};
            unsigned sidePaint[2] = {0, 0};
            for (size_t i = first; i < mesh.triangles.size(); ++i) {
                Triangle &t = mesh.triangles[i];
                if (t.surface != Surface::Wall || std::abs(t.normal.z) > 0.1)
                    continue;
                const Vec2 n2{t.normal.x, t.normal.y};
                const int k = wallSideFacing(w, n2);
                const bool face = std::abs(dot(n2, dir)) < 0.1;  // a face along the wall, not an end
                const Vec2 c{(t.p[0].x + t.p[1].x + t.p[2].x) / 3 + t.normal.x * 60,
                             (t.p[0].y + t.p[1].y + t.p[2].y) / 3 + t.normal.y * 60};
                unsigned roomPaint = Room{}.wallColor;
                if (const Room *r = roomAt(w.level, c))
                    roomPaint = r->wallColor;
                const WallSide &sd = w.sides[k];
                t.color = face ? wallSidePaint(sd, roomPaint) : roomPaint;
                if (face) {
                    sideInside[k] = true;
                    sidePaint[k] = t.color;
                    if (sd.finish != WallFinish::Paint && sd.finishHeight <= 0) {
                        t.color = wallFinishColor(sd);
                        t.finish = 100 + int(sd.finish);
                    }
                }
            }
            // Wainscots: boards or tile up to a height, standing just proud of the wall,
            // stopping at doors and under windows, with a cap rail on boards.
            for (int k = 0; k < 2; ++k) {
                const WallSide &sd = w.sides[k];
                if (!sideInside[k] || sd.finish == WallFinish::Paint || sd.finishHeight <= 0)
                    continue;
                const Vec2 n = dir.perpendicular() * (k == 0 ? 1.0 : -1.0);
                const double proud = units::inches(0.375), h = std::min(sd.finishHeight, height);
                const size_t from = mesh.triangles.size();
                const Vec2 o = w.start + n * (half + proud / 2);
                const bool cap = sd.finish != WallFinish::Tile;
                const Vec2 oc = w.start + n * (half + units::inches(0.75) / 2);
                auto span = [&](double a, double b, double top) {
                    if (b - a < 1 || top < 1)
                        return;
                    addWallBox(mesh, o, dir, proud / 2, a, b, 0, top);
                    if (cap && top >= h - 1)
                        addWallBox(mesh, oc, dir, units::inches(0.75) / 2, a, b, h, h + units::inches(1.5));
                };
                double cursor = 0;
                for (const Opening &op : openings) {
                    const double a = std::max(op.offset - op.width / 2, cursor), b = std::min(op.offset + op.width / 2, len);
                    if (b <= a)
                        continue;
                    span(cursor, a, h);
                    if (op.kind == OpeningKind::Window)
                        span(a, b, std::min(h, op.sill));
                    cursor = b;
                }
                span(cursor, len, h);
                for (size_t i = from; i < mesh.triangles.size(); ++i) {
                    Triangle &t = mesh.triangles[i];
                    t.color = wallFinishColor(sd);
                    if (t.p[0].z < h + 1 || t.p[1].z < h + 1 || t.p[2].z < h + 1)
                        t.finish = 100 + int(sd.finish);
                }
                (void)sidePaint;
            }
            // Inside trim, painted: casings round doors and windows, a stool and apron under
            // each window, and baseboard along the floor, stopping at doors.
            for (int k = 0; k < 2 && !options.framing; ++k) {
                if (!sideInside[k])
                    continue;
                const WallSide &sd = w.sides[k];
                const Vec2 n = dir.perpendicular() * (k == 0 ? 1.0 : -1.0);
                const double face = half + (sd.finish != WallFinish::Paint && sd.finishHeight > 0 ? units::inches(0.375) : 0.0);
                const double trim = units::inches(2.5), casing = units::inches(0.625), baseH = units::inches(3.5),
                             baseT = units::inches(0.5);
                const size_t from = mesh.triangles.size();
                auto board = [&](double a, double b, double z0, double z1, double out) {
                    // Only where it faces a room: a wall running on past the house has none outside.
                    if (!roomAt(w.level, w.start + dir * ((a + b) / 2) + n * (face + 100)))
                        return;
                    addWallBox(mesh, w.start + n * (face + out / 2), dir, out / 2, a, b, z0, z1, Surface::Trim);
                };
                std::vector<std::pair<double, double>> gaps;  // along the wall, no baseboard
                for (const Opening &op : openings) {
                    if (op.kind == OpeningKind::Door && op.doorStyle == DoorStyle::Niche)
                        continue;
                    const double a = op.offset - op.width / 2, b = op.offset + op.width / 2;
                    const double bottom = openingBottom(op), top = op.sill + op.height;
                    const bool window = op.kind == OpeningKind::Window;
                    const double legsFrom = window ? op.sill : bottom;
                    if (top > height - 1)
                        continue;  // runs up to the ceiling: no room for a head casing
                    board(a - trim, b + trim, top, top + trim, casing);
                    board(a - trim, a, legsFrom, top, casing);
                    board(b, b + trim, legsFrom, top, casing);
                    if (window && op.sill > baseH + units::inches(4)) {
                        const double stool = units::inches(0.75), apron = units::inches(3);
                        board(a - trim - units::inches(1), b + trim + units::inches(1), op.sill - stool, op.sill, units::inches(2.25));
                        board(a - trim, b + trim, op.sill - stool - apron, op.sill - stool, casing - units::inches(0.125));
                    }
                    if (!window || op.sill < baseH + 1)
                        gaps.push_back({a - trim, b + trim});
                }
                double cursor = 0;
                for (const auto &[a, b] : gaps) {
                    if (a > cursor)
                        board(cursor, std::min(a, len), 0, baseH, baseT);
                    cursor = std::max(cursor, b);
                }
                if (cursor < len)
                    board(cursor, len, 0, baseH, baseT);
                for (size_t i = from; i < mesh.triangles.size(); ++i)
                    mesh.triangles[i].color = 0xf4f2ec;
            }
            for (size_t i = first; i < mesh.triangles.size(); ++i)
                for (Vec3 &v : mesh.triangles[i].p)
                    v.z += base;
        }
    }

    // Stair holes in each floor, with the floor's edge and a guard around the open sides.
    std::map<Id, std::vector<StairOpening>> openingsOn;
    if (p.isLayerVisible(p.stairLayer()))
        for (const Level &l : p.levels())
            if (shown(l.id))
                if (auto o = floorOpenings(p, l.id); !o.empty())
                    openingsOn[l.id] = std::move(o);
    for (const auto &[levelId, openings] : openingsOn) {
        const Level *lvl = p.level(levelId);
        const double z = lvl ? lvl->elevation : 0.0;
        for (const StairOpening &o : openings) {
            for (const Segment &e : o.edges) {
                // The cut edge of the floor: rim board from the ceiling below up to the floor.
                const Vec2 d = (e.b - e.a).normalized();
                const Vec2 out = d.perpendicular() * -19.0;  // nudge into the floor so it reads as the hole's side
                addBeam(mesh, e.a + out, e.b + out, 19.0, z - p.defaults.floorStructure, z + 2.0, Surface::Trim);
            }
            for (const Segment &g : o.guards) {
                const Vec2 u = (g.b - g.a).normalized();
                const double len = distance(g.a, g.b);
                const int bays = std::max(1, int(std::ceil(len / units::feet(5))));
                for (int i = 0; i <= bays; ++i) {
                    const Vec2 c = g.a + (g.b - g.a) * (double(i) / bays);
                    addBeam(mesh, c - u * 38, c + u * 38, 38, z, z + kStairGuardHeight, Surface::Railing);
                }
                addBeam(mesh, g.a, g.b, 32, z + kStairGuardHeight - 38, z + kStairGuardHeight, Surface::Railing);
                addBeam(mesh, g.a, g.b, 16, z + 60, z + 98, Surface::Railing);
                addBeam(mesh, g.a, g.b, 6, z + 98, z + kStairGuardHeight - 38, Surface::Railing);
            }
        }
    }

    if (p.isLayerVisible(p.roomLayer()) && !options.framing) {
        for (const Room &r : p.rooms()) {
            if (!shown(r.level))
                continue;
            const Level *lvl = p.level(r.level);
            const double z = (lvl ? lvl->elevation : 0.0) - roomStepDown(p, r) + 2.0;  // just above the slab so floors never flicker
            // Stair openings from the floor below are cut out of the floor.
            auto holes = openingsOn.find(r.level);
            for (const auto &t : triangulate(r.boundary)) {
                std::vector<Polygon> parts{{r.boundary[t[0]], r.boundary[t[1]], r.boundary[t[2]]}};
                if (holes != openingsOn.end())
                    for (const StairOpening &o : holes->second)
                        for (const Polygon &cut : o.pieces) {
                            std::vector<Polygon> next;
                            for (const Polygon &part : parts)
                                for (Polygon &left : subtractConvex(part, cut))
                                    next.push_back(std::move(left));
                            parts = std::move(next);
                        }
                for (const Polygon &part : parts)
                    for (size_t k = 1; k + 1 < part.size(); ++k) {
                        Vec3 a{part[0].x, part[0].y, z};
                        Vec3 b{part[k].x, part[k].y, z};
                        Vec3 c{part[k + 1].x, part[k + 1].y, z};
                        if (cross(b - a, c - a).z < 0)
                            std::swap(b, c);
                        mesh.triangles.push_back({{a, b, c}, {0, 0, 1}, Surface::Floor, r.floorColor ? r.floorColor : floorFinishColor(r.floor), int(r.floor)});
                    }
            }
        }
    }

    if (p.isLayerVisible(p.stairLayer())) {
        for (const Stair &s : p.stairs()) {
            if (!shown(s.level))
                continue;
            const Level *lvl = p.level(s.level);
            const double base = lvl ? lvl->elevation : 0.0;
            // Each step is a solid block from the floor up to its tread: simple and reads well.
            for (const StairStep &step : layoutStair(p, s).steps) {
                // A solid block under each tread, landing or winder: any convex outline.
                Polygon f = step.footprint;
                if (f.size() < 3)
                    continue;
                if (signedArea(f) < 0)
                    std::reverse(f.begin(), f.end());
                const double z0 = base, z1 = base + step.top;
                for (size_t i = 1; i + 1 < f.size(); ++i)
                    mesh.triangles.push_back({{Vec3{f[0].x, f[0].y, z1}, Vec3{f[i].x, f[i].y, z1}, Vec3{f[i + 1].x, f[i + 1].y, z1}},
                                              {0, 0, 1}, Surface::Stair});
                for (size_t i = 0; i < f.size(); ++i) {
                    const Vec2 a = f[i], b = f[(i + 1) % f.size()];
                    const Vec3 n3 = normalize(Vec3{b.y - a.y, a.x - b.x, 0});
                    const Vec3 A{a.x, a.y, z0}, B{b.x, b.y, z0}, C{b.x, b.y, z1}, D{a.x, a.y, z1};
                    mesh.triangles.push_back({{A, B, C}, n3, Surface::Stair});
                    mesh.triangles.push_back({{A, C, D}, n3, Surface::Stair});
                }
            }
        }
    }

    if (options.furniture && !options.framing) {
        for (const Fixture &f : p.fixtures()) {
            if (!shown(f.level) || isElectrical(f.kind) || !p.isLayerVisible(f.layer))
                continue;
            const Level *lvl = p.level(f.level);
            const double base = (lvl ? lvl->elevation : 0.0) + f.elevation;
            const Vec2 fw = f.facing.normalized();
            const Vec2 side{fw.y, -fw.x};
            // A box from `back` to `front` (measured from the back face), between heights.
            auto box = [&](double back, double front, double z0, double z1, Surface s, double inset = 0) {
                const Vec2 o = f.position - fw * (f.depth / 2 - (back + front) / 2) - side * (f.width / 2);
                addWallBox(mesh, o, side, (front - back) / 2, inset, f.width - inset, base + z0, base + z1, s);
            };
            const double top = units::inches(1.5);
            if (isCabinet(f.kind) || f.kind == FixtureKind::RangeHood || f.kind == FixtureKind::Microwave) {
                addCabinetToMesh(p, f, lvl ? lvl->elevation : 0.0, mesh);
                continue;
            }
            switch (f.kind) {
            case FixtureKind::Dishwasher:
                box(0, f.depth, 0, f.height, Surface::Appliance);
                addDishwasherTop(p, f, lvl ? lvl->elevation : 0.0, mesh);
                break;
            case FixtureKind::Refrigerator:
            case FixtureKind::Range:
            case FixtureKind::Washer:
            case FixtureKind::Dryer:
            case FixtureKind::WaterHeater:
                box(0, f.depth, 0, f.height, Surface::Appliance);
                break;
            case FixtureKind::Toilet:
                box(0, units::inches(8), 0, f.height, Surface::Porcelain, units::inches(1));
                box(units::inches(8), f.depth, 0, units::inches(15), Surface::Porcelain, units::inches(3));
                break;
            case FixtureKind::Bathtub:
                box(0, f.depth, 0, f.height, Surface::Porcelain);
                break;
            case FixtureKind::Shower:
                box(0, f.depth, 0, units::inches(3), Surface::Porcelain);
                box(f.depth - 8, f.depth, units::inches(3), units::inches(76), Surface::Glass);
                break;
            case FixtureKind::TubShower: {
                // A tub with a shower over it: curtain rod across the front, head on the back wall.
                const double in = units::inches(1);
                box(0, f.depth, 0, f.height, Surface::Porcelain);
                box(f.depth - 3 * in, f.depth - 2 * in, 78 * in, 79 * in, Surface::Appliance, 0);
                const Vec2 o = f.position - fw * (f.depth / 2) - side * (f.width / 2);
                addWallBox(mesh, o + fw * (3 * in), side, 1.5 * in, 6 * in, 9 * in, base + 72 * in, base + 74 * in, Surface::Appliance);
                break;
            }
            case FixtureKind::FreestandingTub: {
                // An oval-ish tub: a narrower base under a full-size rim.
                const double in = units::inches(1);
                box(3 * in, f.depth - 3 * in, 0, 4 * in, Surface::Porcelain, 6 * in);
                box(in, f.depth - in, 4 * in, f.height - 2 * in, Surface::Porcelain, 2 * in);
                box(0, f.depth, f.height - 2 * in, f.height, Surface::Porcelain, in);
                break;
            }
            case FixtureKind::WalkInShower: {
                // A low pan and one fixed glass panel over part of the open front.
                const double in = units::inches(1);
                box(0, f.depth, 0, 2 * in, Surface::Porcelain);
                const Vec2 o = f.position + fw * (f.depth / 2 - 4) - side * (f.width / 2);
                addWallBox(mesh, o, side, 4, 0, f.width * 0.6, base + 2 * in, base + 78 * in, Surface::Glass);
                break;
            }
            case FixtureKind::NeoAngleShower: {
                // Walls on the back and one side; glass on the other side, the angled door and the front.
                const double in = units::inches(1), cut = std::min(f.width, f.depth) * 0.42;
                const double w = f.width, d = f.depth;
                auto at = [&](double x, double y) {
                    if (f.mirrored)
                        x = w - x;
                    return f.position - fw * (d / 2) - side * (w / 2) + side * x + fw * y;
                };
                const Polygon pan{at(0, 0), at(w, 0), at(w, d - cut), at(w - cut, d), at(0, d)};
                const size_t from = mesh.triangles.size();
                for (size_t i = 1; i + 1 < pan.size(); ++i) {
                    Vec3 a{pan[0].x, pan[0].y, base + 3 * in}, b{pan[i].x, pan[i].y, base + 3 * in}, c{pan[i + 1].x, pan[i + 1].y, base + 3 * in};
                    if (cross(b - a, c - a).z < 0)
                        std::swap(b, c);
                    mesh.triangles.push_back({{a, b, c}, {0, 0, 1}, Surface::Porcelain});
                }
                (void)from;
                const std::pair<Vec2, Vec2> glass[] = {{at(w, 0), at(w, d - cut)}, {at(w, d - cut), at(w - cut, d)}, {at(w - cut, d), at(0, d)}};
                for (const auto &[a, b] : glass) {
                    const double len = distance(a, b);
                    if (len < 1)
                        continue;
                    const Vec2 u = (b - a) * (1.0 / len);
                    addWallBox(mesh, a, u, 3 * in, 0, len, base, base + 3 * in, Surface::Porcelain);  // curb
                    addWallBox(mesh, a, u, 4, 0, len, base + 3 * in, base + 76 * in, Surface::Glass);
                }
                break;
            }
            case FixtureKind::PedestalSink: {
                const double in = units::inches(1);
                box(in, 8 * in, 0, f.height - 6 * in, Surface::Porcelain, std::max(0.0, f.width / 2 - 3.5 * in));
                box(0, f.depth, f.height - 6 * in, f.height, Surface::Porcelain);
                box(0, 2 * in, f.height, f.height + 3 * in, Surface::Appliance, f.width / 2 - in);  // faucet
                break;
            }
            case FixtureKind::WallSink: {
                const double in = units::inches(1);
                box(0, f.depth, f.height - 7 * in, f.height, Surface::Porcelain);
                box(0, 2 * in, f.height, f.height + 3 * in, Surface::Appliance, f.width / 2 - in);
                break;
            }
            case FixtureKind::WallHungToilet: {
                // The bowl hangs off the wall, clear of the floor, with a flush plate above.
                const double in = units::inches(1);
                box(0, f.depth, 7 * in, f.height, Surface::Porcelain, in);
                box(0, in, 38 * in, 45 * in, Surface::Appliance, f.width / 2 - 4.5 * in);
                break;
            }
            case FixtureKind::Bidet: {
                const double in = units::inches(1);
                box(3 * in, f.depth - 2 * in, 0, 8 * in, Surface::Porcelain, 3.5 * in);
                box(0, f.depth, 8 * in, f.height, Surface::Porcelain, in);
                break;
            }
            case FixtureKind::MedicineCabinet:
                box(0, f.depth - 6, 0, f.height, Surface::Cabinet);
                box(f.depth - 6, f.depth, units::inches(0.5), f.height - units::inches(0.5), Surface::Glass, units::inches(0.5));
                break;
            case FixtureKind::TowelBar:
            case FixtureKind::GrabBar: {
                // Two posts off the wall and the bar between them.
                const double in = units::inches(1), r = f.kind == FixtureKind::GrabBar ? 0.75 * in : 0.4 * in;
                const double zc = f.height / 2;
                box(0, f.depth, zc - in, zc + in, Surface::Appliance, 0);
                box(0, f.depth, zc - in, zc + in, Surface::Appliance, f.width - 2 * in);
                box(f.depth - 2 * r - 0.5 * in, f.depth - 0.5 * in, zc - r, zc + r, Surface::Appliance, in);
                break;
            }
            case FixtureKind::PaperHolder:
                box(0, units::inches(1), 0, f.height, Surface::Appliance);
                box(units::inches(1), f.depth, units::inches(0.5), f.height - units::inches(0.5), Surface::Fabric, units::inches(1.5));
                break;
            case FixtureKind::QueenBed:
            case FixtureKind::KingBed:
            case FixtureKind::TwinBed:
                box(0, units::inches(3), 0, units::inches(44), Surface::Furniture);  // headboard
                box(units::inches(3), f.depth, units::inches(4), units::inches(14), Surface::Furniture, units::inches(1));
                box(units::inches(3), f.depth, units::inches(14), f.height, Surface::Fabric, units::inches(1));
                break;
            case FixtureKind::Sofa:
            case FixtureKind::Loveseat:
            case FixtureKind::Armchair: {
                const double arm = units::inches(6);
                box(0, f.depth, units::inches(4), units::inches(18), Surface::Fabric);
                box(0, units::inches(9), units::inches(18), f.height, Surface::Fabric);
                const Vec2 o = f.position - fw * (f.depth / 2) - side * (f.width / 2);
                addWallBox(mesh, o + fw * (f.depth / 2), side, f.depth / 2, 0, arm, base + units::inches(4), base + units::inches(25), Surface::Fabric);
                addWallBox(mesh, o + fw * (f.depth / 2), side, f.depth / 2, f.width - arm, f.width, base + units::inches(4), base + units::inches(25), Surface::Fabric);
                break;
            }
            case FixtureKind::DiningTable:
            case FixtureKind::CoffeeTable:
            case FixtureKind::Desk: {
                const double leg = units::inches(2.5), top = units::inches(1.5);
                box(0, f.depth, f.height - top, f.height, Surface::Furniture);
                box(units::inches(2), units::inches(2) + leg, 0, f.height - top, Surface::Furniture, units::inches(2));
                box(f.depth - units::inches(2) - leg, f.depth - units::inches(2), 0, f.height - top, Surface::Furniture, units::inches(2));
                break;
            }
            case FixtureKind::Dresser:
            case FixtureKind::Nightstand:
            case FixtureKind::TvConsole:
            case FixtureKind::Bookshelf:
                box(0, f.depth, units::inches(2), f.height, Surface::Furniture);
                break;
            case FixtureKind::ClosetShelfRod:
            case FixtureKind::ClosetDoubleRod:
            case FixtureKind::ClosetShelves:
            case FixtureKind::Fireplace:
            case FixtureKind::FireplaceChase:
            case FixtureKind::BuiltInBookcase:
            case FixtureKind::BuiltInBench:
                addBuiltInToMesh(p, f, lvl ? lvl->elevation : 0.0, mesh);
                break;
            default:
                break;
            }
        }
    }

    // The foundation and the first floor's structure; the ground sits at grade below them.
    addFoundationToMesh(p, mesh, options.subfloor);

    for (const Deck &d : p.decks())
        if (shown(d.level) && p.isLayerVisible(d.layer)) {
            addDeckToMesh(p, d, mesh, options.framing);
            addPorchCoverToMesh(p, d, mesh, options.roof && p.isLayerVisible(p.roofLayer()));
        }

    if (p.isLayerVisible(p.roofLayer()) && (p.roof.enabled || !p.roofPlanes.empty()) && options.roof) {
        const Id top = roofLevel(p);
        if (top && shown(top)) {
            if (options.framing)
                addRoofFramingToMesh(p, buildRoof(p), mesh);
            else
                addRoofToMesh(buildRoof(p), mesh);
        }
    }
    // Ceilings go with the roof: off, the rooms open to the sky. The level being
    // looked into keeps its ceiling off too.
    if (options.roof && !options.framing && p.isLayerVisible(p.roomLayer())) {
        for (const Room &r : p.rooms()) {
            if (!shown(r.level) || (upToLevel && r.level == upToLevel && cap && roofLevel(p) != upToLevel))
                continue;
            const CeilingShape shape = roomCeiling(p, r);
            // A stair going up through the floor above comes up through the ceiling too: cut its hole.
            const Level *upstairs = levelAbove(p, r.level);
            const auto holes = upstairs ? openingsOn.find(upstairs->id) : openingsOn.end();
            for (const auto &t : shape.triangles) {
                Vec3 a = t[0], b = t[1], c = t[2];
                if (cross(b - a, c - a).z > 0)
                    std::swap(b, c);
                const Vec3 normal = normalize(cross(b - a, c - a));
                std::vector<Polygon> parts{{{a.x, a.y}, {b.x, b.y}, {c.x, c.y}}};
                if (holes != openingsOn.end() && std::abs(normal.z) > 0.05)
                    for (const StairOpening &o : holes->second)
                        for (const Polygon &cut : o.pieces) {
                            std::vector<Polygon> next;
                            for (const Polygon &part : parts)
                                for (Polygon &left : subtractConvex(part, cut))
                                    next.push_back(std::move(left));
                            parts = std::move(next);
                        }
                if (parts.size() == 1 && parts.front().size() == 3) {
                    mesh.triangles.push_back({{a, b, c}, normal, Surface::Ceiling});
                    continue;
                }
                // Heights on the ceiling's plane, wherever the cut left corners.
                auto at = [&](Vec2 v) { return Vec3{v.x, v.y, a.z - (normal.x * (v.x - a.x) + normal.y * (v.y - a.y)) / normal.z}; };
                for (const Polygon &part : parts)
                    for (size_t k = 1; k + 1 < part.size(); ++k) {
                        Vec3 pa = at(part[0]), pb = at(part[k]), pc = at(part[k + 1]);
                        if (cross(pb - pa, pc - pa).z > 0)
                            std::swap(pb, pc);
                        mesh.triangles.push_back({{pa, pb, pc}, normal, Surface::Ceiling});
                    }
            }
            for (const auto &t : shape.ends)
                mesh.triangles.push_back({t, normalize(cross(t[1] - t[0], t[2] - t[0])), Surface::Wall, r.wallColor});
            // Coffers (painted, like trim) and exposed wood beams.
            for (const CeilingBeam &b : shape.beams)
                addSlopedBeam(mesh, b.a, b.b, b.width / 2, b.depth, b.coffer ? Surface::Trim : Surface::Furniture);
        }
    }
    if (options.framing)
        for (size_t i = 1; i < p.levels().size(); ++i)
            if (shown(p.levels()[i].id))
                addFloorJoists(p, p.levels()[i - 1].id, p.levels()[i], mesh);
    // Beams over each floor and the posts under them: lumber in the framing
    // view; in the finished house a dropped beam is cased in drywall where it
    // comes down through the ceiling, and its posts are cased too.
    if (p.isLayerVisible(p.wallLayer()))
        for (const FloorBeam &b : p.floorBeams) {
            if (!shown(b.level))
                continue;
            const BeamDesign d = designBeam(p, b);
            if (!d.valid)
                continue;
            const double hw = d.width / 2, wrap = options.framing ? 0.0 : units::inches(0.5);
            if (options.framing)
                addBeam(mesh, b.a, b.b, hw, d.bottom, d.top, Surface::Lumber);
            else if (d.bottom < d.ceiling - 1.0)
                addBeam(mesh, b.a, b.b, hw + wrap, d.bottom - wrap, d.ceiling, Surface::Ceiling);
            for (const BeamSupport &s : d.supports) {
                if (s.wall || s.postHeight < 1.0)
                    continue;
                const double half = b.postKind == BeamPostKind::SteelColumn ? units::inches(1.75) : units::inches(2.75);
                addBeam(mesh, s.at - d.direction * half, s.at + d.direction * half, half + wrap, d.floorZ, d.bottom - wrap,
                        options.framing ? Surface::Lumber : Surface::Wall);
            }
        }
    if (!options.siding)
        for (Triangle &t : mesh.triangles)
            if (t.surface == Surface::Siding || t.surface == Surface::Trim)
                t.surface = Surface::Sheathing;

    if (!mesh.triangles.empty()) {
        const double inf = std::numeric_limits<double>::infinity();
        mesh.min = {inf, inf, inf};
        mesh.max = {-inf, -inf, -inf};
        for (const Triangle &t : mesh.triangles)
            for (const Vec3 &v : t.p) {
                mesh.min = {std::min(mesh.min.x, v.x), std::min(mesh.min.y, v.y), std::min(mesh.min.z, v.z)};
                mesh.max = {std::max(mesh.max.x, v.x), std::max(mesh.max.y, v.y), std::max(mesh.max.z, v.z)};
            }
    }
    // Planting goes in after the bounds, so the camera still frames the house.
    if (options.landscape && !options.framing && !mesh.triangles.empty())
        addLandscapeMesh(p, mesh);
    return mesh;
}

void addBeam(Mesh &m, Vec2 a, Vec2 b, double halfWidth, double z0, double z1, Surface s)
{
    const double len = distance(a, b);
    if (len < 0.5 || z1 - z0 < 0.5)
        return;
    const Vec2 dir = (b - a) * (1.0 / len), n = dir.perpendicular() * halfWidth;
    auto P = [](Vec2 p, double z) { return Vec3{p.x, p.y, z}; };
    const Vec2 c[4] = {a - n, b - n, b + n, a + n};
    auto quad = [&](Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3) {
        const Vec3 nn = normalize(cross(p1 - p0, p2 - p0));
        m.triangles.push_back({{p0, p1, p2}, nn, s});
        m.triangles.push_back({{p0, p2, p3}, nn, s});
    };
    quad(P(c[0], z1), P(c[1], z1), P(c[2], z1), P(c[3], z1));  // top
    quad(P(c[3], z0), P(c[2], z0), P(c[1], z0), P(c[0], z0));  // bottom
    for (int i = 0; i < 4; ++i) {
        const Vec2 p = c[i], q = c[(i + 1) % 4];
        quad(P(p, z0), P(q, z0), P(q, z1), P(p, z1));
    }
}

} // namespace hewn
