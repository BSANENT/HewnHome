#include "polebarn.h"
#include "openingsizes.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>

#include <algorithm>
#include <cmath>
#include <map>

namespace hewn::barn {

using units::feet;
using units::inches;

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kPanelCoverage = 914.4;  // 36" steel panel coverage
constexpr double kTrimPiece = 3200.4;     // 10'6" trim pieces
constexpr double kEps = 0.5;

QString tr(const char *s) { return QObject::tr(s); }
QString len(double mm) { return units::formatLength(mm); }

// Standard lumber lengths in feet.
const int kStock[] = {8, 10, 12, 14, 16, 18, 20};

// A stock length that spans `span` and splices on a post or truss: two spans if
// that is no more than 20', otherwise one.
int stockFor(double span)
{
    const double ft = span / units::kMmPerFoot;
    for (double want : {ft * 2, ft})
        for (int s : kStock)
            if (s + 1e-6 >= want)
                return s;
    return 20;
}

int roundUpEvenFeet(double mm)
{
    int ft = int(std::ceil(mm / units::kMmPerFoot - 1e-6));
    if (ft % 2)
        ++ft;
    return ft;
}

double girtFace(const PoleBarn &b)  // the girt's height on the wall
{
    if (b.girtMount == GirtMount::Bookshelf)
        return inches(1.5);
    return b.girtSize == GirtSize::TwoByFour ? inches(3.5) : inches(5.5);
}
QString girtName(const PoleBarn &b) { return b.girtSize == GirtSize::TwoByFour ? QStringLiteral("2x4") : QStringLiteral("2x6"); }
double splashTop(const PoleBarn &b) { return b.doubleSplash ? inches(14.5) : inches(7.25); }

struct Ply {
    int plies;
    QString lumber;
    double depth;
};
Ply carrierFor(double span)
{
    if (span <= feet(8) + kEps)
        return {2, QStringLiteral("2x10"), inches(9.25)};
    if (span <= feet(12) + kEps)
        return {2, QStringLiteral("2x12"), inches(11.25)};
    return {3, QStringLiteral("2x12"), inches(11.25)};
}
Ply headerFor(double span)
{
    if (span <= feet(6) + kEps)
        return {2, QStringLiteral("2x8"), inches(7.25)};
    if (span <= feet(9) + kEps)
        return {2, QStringLiteral("2x10"), inches(9.25)};
    if (span <= feet(12) + kEps)
        return {2, QStringLiteral("2x12"), inches(11.25)};
    if (span <= feet(16) + kEps)
        return {3, QStringLiteral("2x12"), inches(11.25)};
    return {3, QStringLiteral("1 3/4\" x 14\" LVL"), inches(14)};
}
QString plyName(const Ply &p) { return QStringLiteral("%1-ply %2").arg(p.plies).arg(p.lumber); }

bool coversHeight(const Opening &o, double bottom, double top)
{
    const double ob = o.kind == OpeningKind::Window ? o.sill : 0.0;
    return bottom < ob + o.height - kEps && top > ob + kEps;
}
bool isDoorway(const Opening &o) { return o.kind == OpeningKind::Overhead || o.kind == OpeningKind::Sliding; }
double openingTop(const Opening &o) { return (o.kind == OpeningKind::Window ? o.sill : 0.0) + o.height; }

const Wall kWalls[] = {Wall::Front, Wall::Back, Wall::Left, Wall::Right};
} // namespace

QString postSizeName(PostSize s)
{
    switch (s) {
    case PostSize::Solid4x6: return tr("4x6 treated");
    case PostSize::Solid6x6: return tr("6x6 treated");
    case PostSize::Laminated3x2x6: return tr("3-ply 2x6 laminated");
    case PostSize::Laminated3x2x8: return tr("3-ply 2x8 laminated");
    case PostSize::Laminated4x2x8: return tr("4-ply 2x8 laminated");
    }
    return {};
}
double postWidth(PostSize s)
{
    switch (s) {
    case PostSize::Solid4x6: return inches(3.5);
    case PostSize::Solid6x6: return inches(5.5);
    case PostSize::Laminated3x2x6:
    case PostSize::Laminated3x2x8: return inches(4.5);
    case PostSize::Laminated4x2x8: return inches(6);
    }
    return inches(5.5);
}
double postDepth(PostSize s)
{
    switch (s) {
    case PostSize::Solid4x6:
    case PostSize::Solid6x6:
    case PostSize::Laminated3x2x6: return inches(5.5);
    case PostSize::Laminated3x2x8:
    case PostSize::Laminated4x2x8: return inches(7.25);
    }
    return inches(5.5);
}

QString wallName(Wall w)
{
    switch (w) {
    case Wall::Front: return tr("Front sidewall");
    case Wall::Back: return tr("Back sidewall");
    case Wall::Left: return tr("Left endwall");
    case Wall::Right: return tr("Right endwall");
    }
    return {};
}
bool isEndwall(Wall w) { return w == Wall::Left || w == Wall::Right; }

QString addOnKindName(AddOnKind k)
{
    return k == AddOnKind::LeanTo ? tr("Lean-to") : tr("Gable porch");
}

double roofRunLeft(const PoleBarn &b)
{
    double r = b.gableOverhang;
    for (const AddOn &a : b.addOns)
        if (a.kind == AddOnKind::GablePorch && a.wall == Wall::Left)
            r = std::max(r, a.depth + b.gableOverhang);
    return r;
}
double roofRunRight(const PoleBarn &b)
{
    double r = b.gableOverhang;
    for (const AddOn &a : b.addOns)
        if (a.kind == AddOnKind::GablePorch && a.wall == Wall::Right)
            r = std::max(r, a.depth + b.gableOverhang);
    return r;
}

std::vector<AddOnGeometry> addOnGeometry(const PoleBarn &b)
{
    std::vector<AddOnGeometry> out;
    const double bay = std::max(b.baySpacing, feet(4));
    for (const AddOn &a : b.addOns) {
        AddOnGeometry g;
        g.kind = a.kind;
        g.wall = a.wall;
        const double wl = wallLength(b, a.wall);
        g.from = std::clamp(a.from, 0.0, wl);
        g.to = a.to > a.from + 1 ? std::clamp(a.to, g.from, wl) : wl;
        if (a.kind == AddOnKind::GablePorch) {
            g.from = 0;
            g.to = wl;
        }
        g.length = g.to - g.from;
        g.enclosed = a.kind == AddOnKind::LeanTo && a.enclosed;
        g.slab = a.slab;
        g.overhang = a.kind == AddOnKind::LeanTo ? std::max(0.0, a.overhang) : b.gableOverhang;
        g.depth = std::max(a.depth, feet(2));
        g.a = wallPoint(b, a.wall, g.from);
        g.b = wallPoint(b, a.wall, g.to);
        switch (a.wall) {
        case Wall::Front: g.out = {0, -1}; break;
        case Wall::Back: g.out = {0, 1}; break;
        case Wall::Left: g.out = {-1, 0}; break;
        case Wall::Right: g.out = {1, 0}; break;
        }
        const double pd = postDepth(b.postSize);
        const Vec2 dir = (g.b - g.a).normalized();
        if (a.kind == AddOnKind::LeanTo) {
            g.pitch = std::max(a.pitch, 0.5);
            g.high = a.highHeight > 0 ? a.highHeight : b.eaveHeight - inches(6);
            g.low = g.high - g.depth * g.pitch / 12.0;
            g.postHeight = g.low;
            const double theta = std::atan(g.pitch / 12.0);
            g.slopeLength = (g.depth + g.overhang) / std::cos(theta);
            // Posts along the outer line, evenly at no more than the bay spacing.
            const int n = std::max(1, int(std::ceil(g.length / bay - 1e-6)));
            for (int i = 0; i <= n; ++i) {
                const double t = std::clamp(i * g.length / n, pd / 2, g.length - pd / 2);
                g.posts.push_back(g.a + dir * t + g.out * (g.depth - pd / 2));
            }
            g.rafters = int(std::ceil(g.length / feet(4) - 1e-6)) + 1;
            g.rafterSize = g.depth <= feet(10) + 1 ? QStringLiteral("2x8") : g.depth <= feet(14) + 1 ? QStringLiteral("2x10") : QStringLiteral("2x12");
            g.rafterDepth = g.rafterSize == QLatin1String("2x8") ? inches(7.25) : g.rafterSize == QLatin1String("2x10") ? inches(9.25) : inches(11.25);
            g.purlinRows = int(std::ceil(g.slopeLength / inches(24) - 1e-6)) + 1;
            if (g.low < feet(7))
                g.warnings << tr("The %1 lean-to's low eave is %2; make it shallower, flatter or higher.").arg(wallName(a.wall).toLower(), len(g.low));
            if (g.high > b.eaveHeight - inches(4) && !isEndwall(a.wall))
                g.warnings << tr("The %1 lean-to must tie in under the main eave.").arg(wallName(a.wall).toLower());
            if (g.depth > feet(20))
                g.warnings << tr("A lean-to deeper than 20' needs trusses designed for it.");
        } else {
            g.pitch = b.pitch;
            g.high = b.eaveHeight;
            g.low = b.eaveHeight;
            g.postHeight = b.bearing == TrussBearing::AtPosts ? b.eaveHeight + inches(5.5) / std::cos(std::atan(b.pitch / 12.0)) : b.eaveHeight;
            // Posts along both eave lines out to the porch's end.
            const int n = std::max(1, int(std::ceil(g.depth / bay - 1e-6)));
            for (double y : {pd / 2, b.width - pd / 2})
                for (int i = 1; i <= n; ++i) {
                    const double d = std::min(i * g.depth / n, g.depth - pd / 2);
                    const double x = a.wall == Wall::Left ? -d : b.length + d;
                    g.posts.push_back({x, y});
                }
            const double ts = b.bearing == TrussBearing::AtPosts ? g.depth / n : std::max(b.trussSpacing, feet(1));
            g.rafters = std::max(1, int(std::ceil(g.depth / ts - 1e-6)));
            if (!isEndwall(a.wall))
                g.warnings << tr("A gable porch goes on an endwall.");
        }
        out.push_back(g);
    }
    return out;
}

double addOnReach(const PoleBarn &b, Wall w)
{
    double r = 0;
    for (const AddOnGeometry &g : addOnGeometry(b))
        if (g.wall == w)
            r = std::max(r, g.depth + g.overhang);
    return r;
}

QString frameRoleName(FrameRole r)
{
    switch (r) {
    case FrameRole::Header: return tr("Header");
    case FrameRole::Sill: return tr("Sill");
    case FrameRole::Jamb: return tr("Jamb");
    }
    return {};
}

QString partitionFinishName(PartitionFinish f)
{
    switch (f) {
    case PartitionFinish::None: return tr("Studs only");
    case PartitionFinish::Osb: return tr("OSB both sides");
    case PartitionFinish::Drywall: return tr("Drywall both sides");
    case PartitionFinish::SteelLiner: return tr("Steel liner both sides");
    }
    return {};
}

double partitionHeight(const PoleBarn &b, const Partition &p)
{
    return p.height > 1 ? std::min(p.height, b.eaveHeight) : b.eaveHeight;
}

double partitionThickness(const Partition &p)
{
    const double studs = p.twoBySix ? inches(5.5) : inches(3.5);
    double face = 0;
    switch (p.finish) {
    case PartitionFinish::None: face = 0; break;
    case PartitionFinish::Osb: face = inches(7.0 / 16); break;
    case PartitionFinish::Drywall: face = inches(0.5); break;
    case PartitionFinish::SteelLiner: face = inches(0.25); break;
    }
    return studs + 2 * face;
}

std::vector<SteelColor> steelColors()
{
    return {{tr("Polar White"), 0xf4f4f1}, {tr("Light Stone"), 0xe8e4d8}, {tr("Ash Gray"), 0xb8b8b2},
            {tr("Tan"), 0xc9b48f},         {tr("Clay"), 0xa8957a},        {tr("Brown"), 0x5a3e2b},
            {tr("Burnished Slate"), 0x4a4239}, {tr("Charcoal"), 0x2b2b2b}, {tr("Black"), 0x161616},
            {tr("Barn Red"), 0x7a1f1f},    {tr("Brite Red"), 0xb3202a},   {tr("Hunter Green"), 0x2f4f3a},
            {tr("Gallery Blue"), 0x2f5d8a}, {tr("Copper Metallic"), 0xb06c3a}, {tr("Galvalume"), 0xc0c4c6}};
}

QString steelColorName(unsigned rgb)
{
    for (const SteelColor &c : steelColors())
        if (c.rgb == (rgb & 0xffffff))
            return c.name;
    return {};
}

void resizeBarn(PoleBarn &b, Wall moved, double size)
{
    const PoleBarn old = b;
    Vec2 shift{0, 0};
    switch (moved) {
    case Wall::Front: shift = {0, size - b.width}; b.width = size; break;
    case Wall::Back: b.width = size; break;
    case Wall::Left: shift = {size - b.length, 0}; b.length = size; break;
    case Wall::Right: b.length = size; break;
    }
    // Where a point on the ground lands along a wall of the resized building.
    auto alongNew = [&](Wall w, Vec2 p) {
        const Vec2 a = wallPoint(b, w, 0), z = wallPoint(b, w, wallLength(b, w));
        return dot(p - a, (z - a).normalized());
    };
    for (Opening &o : b.openings) {
        const Vec2 c = wallPoint(old, o.wall, o.offset + o.width / 2) + shift;
        const double wl = wallLength(b, o.wall);
        o.width = std::min(o.width, wl);
        o.offset = std::clamp(alongNew(o.wall, c) - o.width / 2, 0.0, wl - o.width);
    }
    for (AddOn &a : b.addOns) {
        if (a.to <= a.from + 1)
            continue;  // the whole wall
        const double wl = wallLength(b, a.wall);
        double f = alongNew(a.wall, wallPoint(old, a.wall, a.from) + shift);
        double t = alongNew(a.wall, wallPoint(old, a.wall, a.to) + shift);
        if (f > t)
            std::swap(f, t);
        a.from = std::clamp(f, 0.0, wl);
        a.to = std::clamp(t, 0.0, wl);
        if (a.to - a.from < feet(2) || (a.from < 1 && a.to > wl - 1)) {
            a.from = 0;
            a.to = 0;
        }
    }
    for (Partition &p : b.partitions) {
        for (Vec2 *v : {&p.a, &p.b}) {
            *v = *v + shift;
            v->x = std::clamp(v->x, 0.0, b.length);
            v->y = std::clamp(v->y, 0.0, b.width);
        }
    }
}

QString openingKindName(OpeningKind k)
{
    switch (k) {
    case OpeningKind::Overhead: return tr("Overhead door");
    case OpeningKind::Sliding: return tr("Sliding door");
    case OpeningKind::WalkDoor: return tr("Walk door");
    case OpeningKind::Window: return tr("Window");
    }
    return {};
}

void applyRoofSystemA(PoleBarn &b)
{
    b.bearing = TrussBearing::OnCarriers;
    b.baySpacing = feet(8);
    b.trussSpacing = feet(4);
    b.purlinMount = PurlinMount::Flat;
    b.purlinSize = PurlinSize::TwoByFour;
    b.purlinSpacing = inches(24);
}
void applyRoofSystemB(PoleBarn &b)
{
    b.bearing = TrussBearing::AtPosts;
    if (b.baySpacing < feet(8))
        b.baySpacing = feet(8);
    b.purlinMount = PurlinMount::OnEdge;
    b.purlinSize = PurlinSize::Auto;
    b.purlinSpacing = inches(24);
}

PoleBarn defaultBarn()
{
    PoleBarn b;
    b.openings.push_back({OpeningKind::Overhead, Wall::Right, feet(9), feet(12), feet(10), 0});
    b.openings.push_back({OpeningKind::WalkDoor, Wall::Front, feet(34), inches(36), inches(80), 0});
    b.openings.push_back({OpeningKind::Window, Wall::Front, feet(10), inches(36), inches(36), inches(48)});
    b.openings.push_back({OpeningKind::Window, Wall::Back, feet(18), inches(36), inches(36), inches(48)});
    return b;
}

double wallLength(const PoleBarn &b, Wall w) { return isEndwall(w) ? b.width : b.length; }

Vec2 wallPoint(const PoleBarn &b, Wall w, double along)
{
    switch (w) {
    case Wall::Front: return {along, 0};
    case Wall::Back: return {b.length - along, b.width};
    case Wall::Left: return {0, b.width - along};
    case Wall::Right: return {b.length, along};
    }
    return {};
}

double roofRise(const PoleBarn &b) { return b.width / 2 * b.pitch / 12.0; }

double wallTop(const PoleBarn &b, Wall w, double along)
{
    if (!isEndwall(w))
        return b.eaveHeight;
    const double d = std::clamp(std::min(along, b.width - along), 0.0, b.width / 2);
    return b.eaveHeight + d * b.pitch / 12.0;
}

namespace {
double trussSpacingActual(const PoleBarn &b, const BarnLayout &l)
{
    return b.bearing == TrussBearing::AtPosts ? l.sidewallPostSpacing : l.trussSpacing;
}
QString purlinSizeFor(const PoleBarn &b, double trussSpacing)
{
    switch (b.purlinSize) {
    case PurlinSize::TwoByFour: return QStringLiteral("2x4");
    case PurlinSize::TwoBySix: return QStringLiteral("2x6");
    case PurlinSize::TwoByEight: return QStringLiteral("2x8");
    case PurlinSize::Auto: break;
    }
    if (b.purlinMount == PurlinMount::Flat || trussSpacing <= feet(4) + kEps)
        return QStringLiteral("2x4");
    if (trussSpacing <= feet(9) + kEps)
        return QStringLiteral("2x6");
    return QStringLiteral("2x8");
}
double lumberDepth(const QString &size)
{
    if (size == QLatin1String("2x4")) return inches(3.5);
    if (size == QLatin1String("2x6")) return inches(5.5);
    if (size == QLatin1String("2x8")) return inches(7.25);
    return inches(5.5);
}
} // namespace

double purlinDepth(const PoleBarn &b)
{
    if (b.purlinMount == PurlinMount::Flat)
        return inches(1.5);
    BarnLayout tmp;
    tmp.sidewallPostSpacing = b.length / std::max(1.0, std::ceil(b.length / std::max(b.baySpacing, feet(2)) - 1e-6));
    tmp.trussSpacing = b.length / std::max(1.0, std::ceil(b.length / std::max(b.trussSpacing, feet(1)) - 1e-6));
    return lumberDepth(purlinSizeFor(b, trussSpacingActual(b, tmp)));
}

BarnLayout layout(const PoleBarn &b)
{
    BarnLayout l;
    const double W = b.width, L = b.length;
    const double pw = postWidth(b.postSize), pd = postDepth(b.postSize);
    const double theta = std::atan(b.pitch / 12.0);
    l.heelHeight = inches(5.5) / std::cos(theta);
    l.rafterLength = (W / 2) / std::cos(theta);
    l.roofSlopeLength = (W / 2 + b.eaveOverhang) / std::cos(theta);

    if (W < feet(8) || L < feet(8))
        l.warnings << tr("A pole barn should be at least 8' each way.");
    if (b.eaveHeight < feet(7))
        l.warnings << tr("Eave height is under 7'.");
    if (b.pitch < 3 - 1e-6)
        l.warnings << tr("Through-fastened steel roofing needs at least a 3/12 slope.");
    if (b.mount == PostMount::Embedded && b.holeDepth < b.frostDepth)
        l.warnings << tr("The post holes (%1) are not below the frost depth (%2).").arg(len(b.holeDepth), len(b.frostDepth));

    // ---- Sidewall posts
    const int bays = std::max(1, int(std::ceil(L / std::max(b.baySpacing, feet(2)) - 1e-6)));
    l.sidewallPostSpacing = L / bays;
    // posts per wall, keyed by `along`
    std::map<Wall, std::vector<Post>> byWall;
    auto addPost = [&](Wall w, double along, bool corner, bool jamb) {
        const double half = pw / 2;
        along = std::clamp(along, half, wallLength(b, w) - half);
        Vec2 p = wallPoint(b, w, along);
        // Move the centre inside the building line by half the depth.
        switch (w) {
        case Wall::Front: p.y += pd / 2; break;
        case Wall::Back: p.y -= pd / 2; break;
        case Wall::Left: p.x += pd / 2; break;
        case Wall::Right: p.x -= pd / 2; break;
        }
        byWall[w].push_back({p, w, corner, jamb, 0});
    };
    for (Wall w : {Wall::Front, Wall::Back})
        for (int i = 0; i <= bays; ++i)
            addPost(w, i * l.sidewallPostSpacing, i == 0 || i == bays, false);
    // Endwall posts between the corners.
    const int endBays = std::max(1, int(std::ceil(W / std::max(b.endwallPostSpacing, feet(2)) - 1e-6)));
    for (Wall w : {Wall::Left, Wall::Right})
        for (int j = 1; j < endBays; ++j)
            addPost(w, j * W / endBays, false, false);

    auto alongOf = [&](Wall w, Vec2 c) {
        switch (w) {
        case Wall::Front: return c.x;
        case Wall::Back: return L - c.x;
        case Wall::Left: return W - c.y;
        case Wall::Right: return c.y;
        }
        return 0.0;
    };
    // Corner posts belong to the sidewalls, but an endwall opening must not run into them.
    auto cornerAlongs = [&](Wall w) {
        std::vector<double> out;
        if (isEndwall(w))
            out = {pd / 2, W - pd / 2};
        return out;
    };

    // ---- Openings: take out posts in the way, add jamb posts, and a header over them.
    for (const Opening &o : b.openings) {
        const double wl = wallLength(b, o.wall);
        const double a = o.offset, z = o.offset + o.width;
        if (o.width <= 0 || o.height <= 0)
            continue;
        if (a < -kEps || z > wl + kEps) {
            l.warnings << tr("%1 on the %2 runs past the corner.").arg(openingKindName(o.kind), wallName(o.wall).toLower());
            continue;
        }
        if (isDoorway(o) && openingTop(o) > b.eaveHeight - inches(12) + kEps)
            l.warnings << tr("%1 on the %2 needs 12\" or more of headroom under a %3 eave.")
                              .arg(openingKindName(o.kind), wallName(o.wall).toLower(), len(b.eaveHeight));
        auto &posts = byWall[o.wall];
        const double clear = isEndwall(o.wall) ? pd / 2 : pw / 2;  // corner posts: half their face along this wall
        Q_UNUSED(clear);
        bool removed = false;
        for (auto it = posts.begin(); it != posts.end();) {
            const double c = alongOf(o.wall, it->center);
            if (c + pw / 2 > a + kEps && c - pw / 2 < z - kEps) {
                if (it->corner) {
                    l.warnings << tr("%1 on the %2 runs into a corner post.").arg(openingKindName(o.kind), wallName(o.wall).toLower());
                    ++it;
                    continue;
                }
                it = posts.erase(it);
                removed = true;
            } else {
                ++it;
            }
        }
        for (double c : cornerAlongs(o.wall))
            if (c + pd / 2 > a + kEps && c - pd / 2 < z - kEps)
                l.warnings << tr("%1 on the %2 runs into a corner post.").arg(openingKindName(o.kind), wallName(o.wall).toLower());
        const bool wide = isDoorway(o) || removed;
        if (!wide)
            continue;
        // Jamb posts tight to each side, unless a post is already within 8".
        // Plain wall posts crowding a jamb (closer than 2') come out.
        for (double edge : {a - pw / 2, z + pw / 2})
            posts.erase(std::remove_if(posts.begin(), posts.end(), [&](const Post &p) {
                            const double d = std::abs(alongOf(o.wall, p.center) - edge);
                            return !p.corner && !p.jamb && d >= inches(8) && d < feet(2);
                        }),
                        posts.end());
        for (double edge : {a - pw / 2, z + pw / 2}) {
            bool near = false;
            for (const Post &p : posts)
                if (std::abs(alongOf(o.wall, p.center) - edge) < inches(8))
                    near = true;
            for (double c : cornerAlongs(o.wall))
                if (std::abs(c - edge) < inches(8))
                    near = true;
            if (!near && edge > pw / 2 - kEps && edge < wl - pw / 2 + kEps)
                addPost(o.wall, edge, false, true);
        }
        const Ply h = headerFor(o.width);
        l.headers.push_back({o.wall, a, z, openingTop(o), plyName(h)});
        if (removed && !isEndwall(o.wall) && b.bearing == TrussBearing::AtPosts)
            l.warnings << tr("A truss over the %1 on the %2 bears on its header; have the header sized for it.")
                              .arg(openingKindName(o.kind).toLower(), wallName(o.wall).toLower());
        if (o.width > feet(16) + kEps)
            l.warnings << tr("The %1' opening needs an engineered header.").arg(int(std::round(o.width / units::kMmPerFoot)));
    }

    // ---- Framing around windows and walk doors: header, sill and jambs between the posts.
    const double face = girtFace(b);
    for (int i = 0; i < int(b.openings.size()); ++i) {
        const Opening &o = b.openings[size_t(i)];
        if (isDoorway(o) || o.width <= 0 || o.height <= 0)
            continue;
        const double wl = wallLength(b, o.wall);
        const double a = o.offset, z = o.offset + o.width;
        if (a < -kEps || z > wl + kEps)
            continue;
        // The posts either side: centre and half their face along this wall.
        double lc = 0, lh = 0, rc = wl, rh = 0;
        bool haveL = false, haveR = false;
        auto consider = [&](double c, double half) {
            if (c < (a + z) / 2) {
                if (!haveL || c > lc) {
                    lc = c;
                    lh = half;
                    haveL = true;
                }
            } else if (!haveR || c < rc) {
                rc = c;
                rh = half;
                haveR = true;
            }
        };
        for (const Post &p : byWall[o.wall])
            consider(alongOf(o.wall, p.center), pw / 2);
        for (double c : cornerAlongs(o.wall))
            consider(c, pd / 2);
        if (lc + lh > a + kEps || rc - rh < z - kEps)
            continue;  // a post stands in the opening: warned about above
        bool betweenPosts = true;  // false: posts came out for it, so it has jamb posts and a built-up header
        for (const Header &h : l.headers)
            if (h.wall == o.wall && std::abs(h.from - a) < kEps && std::abs(h.to - z) < kEps)
                betweenPosts = false;
        const bool flat = b.girtMount == GirtMount::Flat;
        const double from = flat ? lc : lc + lh, to = flat ? rc : rc - rh;  // flat: lapped onto the posts like a girt
        const double top = openingTop(o), bottom = o.kind == OpeningKind::Window ? o.sill : 0.0;
        if (betweenPosts)
            l.openingFrames.push_back({o.wall, FrameRole::Header, from, to, top, top + face, i});
        if (o.kind == OpeningKind::Window && bottom - face >= splashTop(b) - kEps)
            l.openingFrames.push_back({o.wall, FrameRole::Sill, from, to, bottom - face, bottom, i});
        if (!betweenPosts)
            continue;  // the jamb posts are the jambs
        // A jamb of the girt lumber turned on edge to the opening, where it fits.
        if (a - (lc + lh) >= face - kEps)
            l.openingFrames.push_back({o.wall, FrameRole::Jamb, a - face, a, bottom, top, i});
        if ((rc - rh) - z >= face - kEps)
            l.openingFrames.push_back({o.wall, FrameRole::Jamb, z, z + face, bottom, top, i});
    }

    // ---- Trusses
    if (b.bearing == TrussBearing::AtPosts) {
        l.trussSpacing = l.sidewallPostSpacing;
        for (int i = 0; i <= bays; ++i)
            l.trusses.push_back(std::clamp(i * l.sidewallPostSpacing, inches(0.75), L - inches(0.75)));
    } else {
        const int n = std::max(1, int(std::ceil(L / std::max(b.trussSpacing, feet(1)) - 1e-6)));
        l.trussSpacing = L / n;
        for (int i = 0; i <= n; ++i)
            l.trusses.push_back(std::clamp(i * l.trussSpacing, inches(0.75), L - inches(0.75)));
        const Ply c = carrierFor(l.sidewallPostSpacing);
        l.carrierSize = plyName(c);
        if (l.sidewallPostSpacing > feet(12) + kEps)
            l.warnings << tr("Bays over 12' need an engineered truss carrier.");
    }
    l.trussCount = int(l.trusses.size());
    l.purlinSize = purlinSizeFor(b, l.trussSpacing);
    if (b.purlinMount == PurlinMount::Flat && l.trussSpacing > feet(4) + kEps)
        l.warnings << tr("Flat purlins need trusses no more than 4' apart; set the purlins on edge.");
    l.purlinRows = int(std::ceil(l.roofSlopeLength / std::max(b.purlinSpacing, inches(6)) - 1e-6)) + 1;
    const double pDepth = b.purlinMount == PurlinMount::Flat ? inches(1.5) : lumberDepth(l.purlinSize);
    l.ridgeHeight = b.eaveHeight + l.heelHeight + roofRise(b) + pDepth;

    // ---- Post heights
    for (Wall w : kWalls)
        for (Post p : byWall[w]) {
            if (!isEndwall(w))
                p.height = b.bearing == TrussBearing::AtPosts ? b.eaveHeight + l.heelHeight : b.eaveHeight;
            else
                p.height = b.eaveHeight;
            l.posts.push_back(p);
        }

    // ---- Girts: rows up each wall, broken at openings and their framing.
    std::vector<double> rows;
    const double carrierDepth = l.carrierSize.isEmpty() ? 0.0 : carrierFor(l.sidewallPostSpacing).depth;
    for (Wall w : kWalls) {
        const double wl = wallLength(b, w);
        const double top = isEndwall(w) ? b.eaveHeight : b.eaveHeight - carrierDepth;
        rows.clear();
        for (double h = splashTop(b) + b.girtSpacing - face; h + face < top - inches(4); h += b.girtSpacing)
            rows.push_back(h);
        rows.push_back(top - face);  // top girt (under the carrier, or at the eave)
        if (isEndwall(w))  // gable girts on the end truss's verticals
            for (double h = rows.back() + b.girtSpacing; h + face < b.eaveHeight + roofRise(b) - inches(6); h += b.girtSpacing)
                rows.push_back(h);
        for (double h : rows) {
            double from = 0, to = wl;
            if (h + face > b.eaveHeight + kEps) {  // in the gable: the run where the gable is tall enough
                const double d = (h + face - b.eaveHeight) * 12.0 / b.pitch;
                from = d;
                to = wl - d;
                if (to - from < inches(12))
                    continue;
            }
            std::vector<std::pair<double, double>> cuts;
            for (const Opening &o : b.openings)
                if (o.wall == w && coversHeight(o, h, h + face))
                    cuts.push_back({o.offset, o.offset + o.width});
            for (const OpeningFrame &f : l.openingFrames)
                if (f.wall == w && h < f.top - kEps && h + face > f.bottom + kEps)
                    cuts.push_back({f.from, f.to});
            std::sort(cuts.begin(), cuts.end());
            // A scrap shorter than 6" left between a cut and a post is left out.
            auto piece = [&](double pa, double pz) {
                if (pz - pa > inches(6) - kEps || (pz - pa > kEps && cuts.empty()))
                    l.girts.push_back({w, h, pa, pz});
            };
            double at = from;
            for (auto [ca, cz] : cuts) {
                if (ca > at + kEps)
                    piece(at, std::min(ca, to));
                at = std::max(at, cz);
            }
            if (to > at + kEps)
                piece(at, to);
        }
    }
    for (const AddOnGeometry &g : addOnGeometry(b))
        l.warnings << g.warnings;
    return l;
}

// ---- Materials

namespace {
struct Takeoff {
    std::vector<MaterialLine> lines;
    void add(const QString &section, const QString &item, double qty, const QString &unit, const QString &note = {})
    {
        if (qty > 1e-9)
            lines.push_back({section, item, qty, unit, note});
    }
};

// Steel panel columns across a wall: their lengths, with doors cut out.
struct PanelRun {
    std::map<int, int> upper;  // length in whole inches -> count
    std::map<int, int> wainscot;
};
void panelColumns(const PoleBarn &b, Wall w, PanelRun &run)
{
    const double wl = wallLength(b, w);
    const int cols = int(std::ceil(wl / kPanelCoverage - 1e-6));
    const double wains = b.wainscotHeight;
    for (int i = 0; i < cols; ++i) {
        const double a = i * kPanelCoverage, z = std::min(wl, a + kPanelCoverage);
        const double top = std::max(wallTop(b, w, a), wallTop(b, w, z));
        double bottom = 0;
        bool underDoor = false;
        for (const Opening &o : b.openings)
            if (o.wall == w && isDoorway(o) && a > o.offset - inches(6) && z < o.offset + o.width + inches(6)) {
                bottom = std::max(bottom, openingTop(o));
                underDoor = true;
            }
        const double upperBottom = underDoor ? bottom : wains;
        const double upper = top - upperBottom;
        if (upper > inches(3))
            run.upper[int(std::ceil(upper / units::kMmPerInch))]++;
        if (!underDoor && wains > 0)
            run.wainscot[int(std::ceil(wains / units::kMmPerInch))]++;
    }
}
QString inchesName(int in)
{
    return units::formatLength(in * units::kMmPerInch);
}
} // namespace

std::vector<MaterialLine> materials(const PoleBarn &b)
{
    const BarnLayout l = layout(b);
    Takeoff t;
    const QString posts = tr("Posts and footings"), framing = tr("Wall and roof framing"), trusses = tr("Trusses"),
                  roof = tr("Roof steel and trim"), walls = tr("Wall steel and trim"), doors = tr("Doors and windows"),
                  floor = tr("Floor"), hardware = tr("Hardware");
    const double W = b.width, L = b.length;
    const double pw = postWidth(b.postSize), pd = postDepth(b.postSize);

    // ---- Posts
    std::map<int, int> postLengths;
    double embed = 0;
    if (b.mount == PostMount::Embedded)
        embed = b.holeDepth - (b.footing == Footing::PrecastPad ? inches(4) : b.footingThickness);
    for (const Post &p : l.posts)
        postLengths[roundUpEvenFeet(p.height + embed)]++;
    for (auto [ft, n] : postLengths)
        t.add(posts, QStringLiteral("%1, %2'").arg(postSizeName(b.postSize)).arg(ft), n, tr("ea"),
              b.mount == PostMount::Embedded ? tr("ground-contact treated below grade") : QString());
    const int nPosts = int(l.posts.size());
    const double r = b.holeDiameter / 2;
    const double cuFt = std::pow(units::kMmPerFoot, 3);
    if (b.mount == PostMount::Embedded) {
        double concrete = 0;
        if (b.footing == Footing::PouredFooting)
            concrete += kPi * r * r * b.footingThickness;
        else
            t.add(posts, tr("Precast footing pad, %1 round").arg(units::formatInches(b.holeDiameter)), nPosts, tr("ea"));
        if (b.collarHeight > 0)
            concrete += (kPi * r * r - pw * pd) * b.collarHeight;
        concrete *= nPosts;
        t.add(posts, tr("Post holes, %1 x %2 deep").arg(units::formatInches(b.holeDiameter), len(b.holeDepth)), nPosts, tr("ea"));
        if (concrete > 0) {
            const double ft3 = concrete / cuFt * 1.1;
            t.add(posts, tr("Concrete mix, 80 lb bags (footings and collars)"), std::ceil(ft3 / 0.6), tr("bags"),
                  tr("%1 cu ft with 10% extra").arg(ft3, 0, 'f', 1));
        }
        t.add(posts, tr("Uplift cleats, 2x6 treated x 18\" (two per post)"), nPosts * 2, tr("ea"));
    } else {
        const double pr = b.pierDiameter / 2;
        const double ft3 = kPi * pr * pr * b.holeDepth * nPosts / cuFt * 1.1;
        t.add(posts, tr("Concrete piers, %1 x %2 deep").arg(units::formatInches(b.pierDiameter), len(b.holeDepth)), nPosts, tr("ea"));
        t.add(posts, tr("Concrete for piers"), ft3 / 27.0, tr("cu yd"), tr("%1 cu ft with 10% extra").arg(ft3, 0, 'f', 1));
        t.add(posts, tr("Pier forms (tube), %1").arg(units::formatInches(b.pierDiameter)), nPosts, tr("ea"));
        t.add(posts, tr("Wet-set post brackets for %1").arg(postSizeName(b.postSize)), nPosts, tr("ea"));
    }

    // ---- Framing
    const double perim = 2 * (W + L);
    double doorWidths = 0;
    for (const Opening &o : b.openings)
        if (o.kind != OpeningKind::Window)
            doorWidths += o.width;
    const double splashLf = (perim - doorWidths) * (b.doubleSplash ? 2 : 1);
    t.add(framing, tr("Splash (skirt) board, 2x8 treated, 16'"), std::ceil(splashLf / feet(16) * 1.05), tr("ea"),
          tr("%1 lin ft").arg(int(std::ceil(splashLf / units::kMmPerFoot))));
    {
        double sideLf = 0, endLf = 0;
        for (const Girt &g : l.girts)
            (isEndwall(g.wall) ? endLf : sideLf) += g.to - g.from;
        const int sideStock = stockFor(l.sidewallPostSpacing), endStock = stockFor(W / std::max(1.0, std::ceil(W / std::max(b.endwallPostSpacing, feet(2)) - 1e-6)));
        const QString kind = b.girtMount == GirtMount::Flat ? tr("flat") : tr("bookshelf");
        t.add(framing, tr("Sidewall girts, %1 %2, %3'").arg(girtName(b), kind).arg(sideStock),
              std::ceil(sideLf / feet(sideStock) * 1.1), tr("ea"), tr("%1 lin ft").arg(int(std::ceil(sideLf / units::kMmPerFoot))));
        t.add(framing, tr("Endwall and gable girts, %1 %2, %3'").arg(girtName(b), kind).arg(endStock),
              std::ceil(endLf / feet(endStock) * 1.1), tr("ea"), tr("%1 lin ft").arg(int(std::ceil(endLf / units::kMmPerFoot))));
        if (b.girtMount == GirtMount::Bookshelf)
            t.add(hardware, tr("Girt hangers / clips"), double(l.girts.size()) * 2, tr("ea"));
    }
    if (!l.carrierSize.isEmpty()) {
        const Ply c = carrierFor(l.sidewallPostSpacing);
        const int stock = stockFor(l.sidewallPostSpacing);
        const double lf = 2 * L * c.plies;
        t.add(framing, tr("Truss carrier, %1, %2'").arg(c.lumber).arg(stock), std::ceil(lf / feet(stock)), tr("ea"),
              tr("%1 each sidewall, splices on posts").arg(plyName(c)));
    }
    for (const Header &h : l.headers) {
        const Ply p = headerFor(h.to - h.from);
        const int ft = roundUpEvenFeet(h.to - h.from + pw * 2);
        t.add(framing, tr("Door header, %1 %2, %3' (%4)").arg(p.lumber).arg(p.plies).arg(ft).arg(wallName(h.wall).toLower()),
              p.plies, tr("ea"), tr("%1-ply").arg(p.plies));
    }
    // Headers, sills and jambs at windows and walk doors between the posts.
    {
        std::map<int, int> across;  // stock feet -> pieces
        double jambLf = 0, longestJamb = 0;
        int jambs = 0;
        for (const OpeningFrame &f : l.openingFrames) {
            if (f.role == FrameRole::Jamb) {
                ++jambs;
                jambLf += f.top - f.bottom;
                longestJamb = std::max(longestJamb, f.top - f.bottom);
            } else {
                across[std::max(8, roundUpEvenFeet(f.to - f.from))]++;
            }
        }
        const QString kind = b.girtMount == GirtMount::Flat ? tr("flat") : tr("on edge");
        for (auto [ft, n] : across)
            t.add(framing, tr("Window and door headers and sills, %1 %2, %3'").arg(girtName(b), kind).arg(ft), n, tr("ea"),
                  tr("post to post, in the girt line"));
        if (jambLf > 0) {
            int stock = 20;
            for (int s : kStock)
                if (s * units::kMmPerFoot + kEps >= longestJamb) {
                    stock = s;
                    break;
                }
            const int perBoard = std::max(1, int(std::floor(feet(stock) / longestJamb + 1e-6)));
            t.add(framing, tr("Window and door jambs, %1, %2'").arg(girtName(b)).arg(stock), std::ceil(double(jambs) / perBoard), tr("ea"),
                  tr("%1 lin ft, girts stop at them").arg(int(std::ceil(jambLf / units::kMmPerFoot))));
        }
    }
    if (b.kneeBraces) {
        int braces = 0;
        for (const Post &p : l.posts)
            if (!isEndwall(p.wall))
                ++braces;
        t.add(framing, tr("Knee braces, 2x6, 4'"), braces * (b.bearing == TrussBearing::AtPosts ? 1 : 2), tr("ea"));
    }
    {
        const double runLf = L + roofRunLeft(b) + roofRunRight(b);
        const int stock = b.purlinMount == PurlinMount::OnEdge && b.bearing == TrussBearing::AtPosts ? stockFor(l.trussSpacing) : 16;
        const double lf = runLf * l.purlinRows * 2;
        t.add(framing, tr("Purlins, %1 %2, %3'").arg(l.purlinSize, b.purlinMount == PurlinMount::OnEdge ? tr("on edge") : tr("flat")).arg(stock),
              std::ceil(lf / feet(stock) * 1.05), tr("ea"),
              tr("%1 rows each side at %2").arg(l.purlinRows).arg(units::formatInches(b.purlinSpacing)));
        if (b.purlinMount == PurlinMount::OnEdge)
            t.add(hardware, tr("Purlin hangers or clips"), double(l.purlinRows) * 2 * l.trussCount, tr("ea"));
    }

    // ---- Trusses
    {
        const QString span = len(W);
        t.add(trusses, tr("Common trusses, %1 span, %2/12, %3 heel").arg(span).arg(b.pitch, 0, 'g', 3).arg(units::formatInches(l.heelHeight)),
              std::max(0, l.trussCount - 2), tr("ea"), tr("at %1 o.c.").arg(len(l.trussSpacing)));
        t.add(trusses, tr("Gable end trusses, %1 span, with girt verticals").arg(span), 2, tr("ea"));
        t.add(trusses, tr("Truss bracing (2x4 lateral and diagonal), 16'"), std::ceil(L / feet(16) + 0.01) * 4 + 4, tr("ea"),
              tr("per the truss drawings"));
    }

    // ---- Roof
    {
        const double run = L + roofRunLeft(b) + roofRunRight(b);
        const int perSide = int(std::ceil(run / kPanelCoverage - 1e-6));
        const double panelLen = l.roofSlopeLength + inches(1.5);
        const int panelIn = int(std::ceil(panelLen / units::kMmPerInch));
        const QString drip = b.condensation == Condensation::DripStop ? tr(", drip stop") : QString();
        t.add(roof, tr("Roof panels, 29 ga, 36\" coverage, %1%2").arg(inchesName(panelIn), drip), perSide * 2, tr("ea"));
        const double area = run * l.roofSlopeLength * 2;
        t.add(roof, tr("Roof area"), area / std::pow(units::kMmPerFoot, 2) / 100.0, tr("squares"));
        t.add(roof, tr("Ridge cap, 10'6\""), std::ceil(run / feet(10)), tr("ea"));
        t.add(roof, tr("Eave trim, 10'6\""), std::ceil(2 * run / feet(10)), tr("ea"));
        t.add(roof, tr("Rake (gable) trim, 10'6\""), std::ceil(4 * l.roofSlopeLength / feet(10)), tr("ea"));
        t.add(roof, tr("Inside closures (eave)"), std::ceil(2 * run / kPanelCoverage), tr("ea"));
        t.add(roof, tr("Outside closures (ridge)"), std::ceil(2 * run / kPanelCoverage), tr("ea"));
        const double screws = perSide * 2.0 * l.purlinRows * 4 * 1.1;
        t.add(roof, tr("Roof screws, #10 x 1 1/2\" wood-grip"), std::ceil(screws / 250.0), tr("bags of 250"));
        t.add(roof, tr("Stitch screws (trim and laps)"), 1, tr("bag of 250"));
        if (b.condensation == Condensation::Blanket)
            t.add(roof, tr("Roof insulation blanket, faced"), area / std::pow(units::kMmPerFoot, 2) * 1.05, tr("sq ft"));
        if (b.eaveOverhang > 0) {
            t.add(roof, tr("Vented soffit (eaves)"), 2 * L * b.eaveOverhang / std::pow(units::kMmPerFoot, 2), tr("sq ft"));
            t.add(roof, tr("Soffit F-channel / J-channel, 10'6\""), std::ceil(4 * run / feet(10)), tr("ea"));
        }
        if (b.gableOverhang > 0)
            t.add(roof, tr("Gable soffit"), 4 * l.roofSlopeLength * b.gableOverhang / std::pow(units::kMmPerFoot, 2), tr("sq ft"));
    }

    // ---- Walls
    {
        PanelRun run;
        for (Wall w : kWalls)
            panelColumns(b, w, run);
        for (auto it = run.upper.rbegin(); it != run.upper.rend(); ++it)
            t.add(walls, tr("Wall panels, 29 ga, 36\" coverage, %1").arg(inchesName(it->first)), it->second, tr("ea"));
        for (auto [in, n] : run.wainscot)
            t.add(walls, tr("Wainscot panels, %1").arg(inchesName(in)), n, tr("ea"));
        const double cornerH = b.eaveHeight;
        t.add(walls, tr("Outside corner trim, 10'6\""), 4 * std::ceil(cornerH / feet(10)), tr("ea"));
        const double baseLf = perim - doorWidths;
        t.add(walls, b.wainscotHeight > 0 ? tr("Base trim, 10'6\"") : tr("Base trim, 10'6\""), std::ceil(baseLf / feet(10)), tr("ea"));
        if (b.wainscotHeight > 0)
            t.add(walls, tr("Wainscot transition trim, 10'6\""), std::ceil(baseLf / feet(10)), tr("ea"));
        double jLf = 0;
        for (const Opening &o : b.openings)
            jLf += o.kind == OpeningKind::Window ? 2 * (o.width + o.height) : 2 * o.height + o.width;
        t.add(walls, tr("Door and window J-trim, 10'6\""), std::ceil(jLf / feet(10)), tr("ea"));
        t.add(walls, tr("Inside closures (base)"), std::ceil(baseLf / kPanelCoverage), tr("ea"));
        int wallPanels = 0;
        for (auto [in, n] : run.upper)
            wallPanels += n;
        for (auto [in, n] : run.wainscot)
            wallPanels += n;
        const int girtRows = int(std::ceil((b.eaveHeight - splashTop(b)) / b.girtSpacing)) + 2;
        t.add(walls, tr("Wall screws, #10 x 1\" wood-grip"), std::ceil(wallPanels * girtRows * 3 * 1.1 / 250.0), tr("bags of 250"));
    }

    // ---- Doors and windows
    {
        std::map<QString, int> counts;
        for (const Opening &o : b.openings) {
            const QString size = QStringLiteral("%1 x %2").arg(len(o.width), len(o.height));
            QString item;
            switch (o.kind) {
            case OpeningKind::Overhead: item = tr("Overhead door, %1 (tracks and spring)").arg(size); break;
            case OpeningKind::Sliding: item = tr("Sliding door kit, %1 (track, trolleys, framing)").arg(size); break;
            case OpeningKind::WalkDoor: item = tr("Steel walk door, prehung, %1").arg(size); break;
            case OpeningKind::Window: item = tr("Window, %1").arg(size); break;
            }
            counts[item]++;
        }
        for (auto &[item, n] : counts)
            t.add(doors, item, n, tr("ea"));
        int framed = 0;
        for (const Opening &o : b.openings)
            if (!isDoorway(o))
                ++framed;
        if (framed)
            t.add(doors, tr("Jamb and sill framing, 2x6, 12'"), framed * 2, tr("ea"), tr("for walk doors and windows between posts"));
    }

    // ---- Floor
    if (b.slab) {
        const double area = W * L;
        const double yd3 = area * b.slabThickness / cuFt / 27.0 * 1.05;
        t.add(floor, tr("Concrete slab, %1").arg(units::formatInches(b.slabThickness)), yd3, tr("cu yd"), tr("with 5% extra"));
        t.add(floor, tr("Gravel base, 4\""), area * inches(4) / cuFt / 27.0, tr("cu yd"));
        t.add(floor, tr("Vapor barrier, 10 mil"), area / std::pow(units::kMmPerFoot, 2) * 1.1, tr("sq ft"));
        t.add(floor, tr("Wire mesh or fiber"), area / std::pow(units::kMmPerFoot, 2), tr("sq ft"));
    }

    // ---- Insulation and liner
    {
        const QString ins = tr("Insulation and liner");
        const double sqft = std::pow(units::kMmPerFoot, 2);
        double wallArea = 0;
        for (Wall w : kWalls) {
            const double wl = wallLength(b, w);
            wallArea += wl * b.eaveHeight;
        }
        for (const Opening &o : b.openings)
            wallArea -= o.width * o.height;
        wallArea = std::max(0.0, wallArea);
        switch (b.wallInsulation) {
        case WallInsulation::None: break;
        case WallInsulation::Batts:
            t.add(ins, b.girtMount == GirtMount::Bookshelf ? tr("Wall batts, R-19 faced (between bookshelf girts)") : tr("Wall batts, R-13 faced"),
                  wallArea / sqft * 1.05, tr("sq ft"));
            t.add(ins, tr("Vapor retarder, 6 mil, inside the walls"), wallArea / sqft * 1.1, tr("sq ft"));
            break;
        case WallInsulation::SprayFoam:
            t.add(ins, tr("Closed-cell spray foam, 2\" on the wall steel"), wallArea / sqft, tr("sq ft"), tr("about R-13"));
            break;
        }
        const double ceilArea = W * L;
        switch (b.ceilingInsulation) {
        case CeilingInsulation::None: break;
        case CeilingInsulation::BlownOnLiner:
            t.add(ins, tr("Ceiling liner panels, 29 ga white, %1").arg(len(W)), std::ceil(L / kPanelCoverage - 1e-6), tr("ea"),
                  tr("screwed to the truss bottom chords"));
            t.add(ins, tr("Blown fiberglass, R-38 (about 15\")"), ceilArea / sqft, tr("sq ft"));
            t.add(ins, tr("Eave baffles at every truss bay"), 2 * std::max(1, l.trussCount - 1), tr("ea"));
            break;
        case CeilingInsulation::BattsOnLiner:
            t.add(ins, tr("Ceiling liner panels, 29 ga white, %1").arg(len(W)), std::ceil(L / kPanelCoverage - 1e-6), tr("ea"));
            t.add(ins, tr("Ceiling batts, R-30 unfaced"), ceilArea / sqft * 1.05, tr("sq ft"));
            break;
        }
        if (b.ceilingInsulation != CeilingInsulation::None)
            t.add(ins, tr("Ceiling strapping, 2x4 at 24\" across the bottom chords, 16'"), std::ceil(W / inches(24) + 1) * std::ceil(L / feet(16)), tr("ea"),
                  tr("carries the liner when trusses are 4' or more apart"));
        if (b.wallLiner) {
            const double h = b.linerHeight > 0 ? std::min(b.linerHeight, b.eaveHeight) : b.eaveHeight;
            const int panels = int(std::ceil(2 * (W + L) / kPanelCoverage - 1e-6));
            t.add(ins, tr("Wall liner panels, 29 ga white, %1").arg(len(h)), panels, tr("ea"));
            t.add(ins, tr("Liner trim (top, corners and openings), 10'6\""), std::ceil(2 * (W + L) / feet(10)) + 4, tr("ea"));
        }
    }

    // ---- Lean-tos and porches
    for (const AddOnGeometry &g : addOnGeometry(b)) {
        const QString sec = tr("%1, %2").arg(addOnKindName(g.kind), wallName(g.wall).toLower());
        const int n = int(g.posts.size());
        const int ft = roundUpEvenFeet(g.postHeight + embed);
        t.add(sec, QStringLiteral("%1, %2'").arg(postSizeName(b.postSize)).arg(ft), n, tr("ea"));
        if (b.mount == PostMount::Embedded) {
            double c = (b.footing == Footing::PouredFooting ? kPi * r * r * b.footingThickness : 0.0) +
                       (b.collarHeight > 0 ? (kPi * r * r - pw * pd) * b.collarHeight : 0.0);
            t.add(sec, tr("Post holes, %1 x %2 deep").arg(units::formatInches(b.holeDiameter), len(b.holeDepth)), n, tr("ea"));
            if (c > 0)
                t.add(sec, tr("Concrete mix, 80 lb bags"), std::ceil(c * n / cuFt * 1.1 / 0.6), tr("bags"));
        } else {
            t.add(sec, tr("Wet-set post brackets and piers"), n, tr("ea"));
        }
        const double bay = std::max(b.baySpacing, feet(4));
        const Ply hdr = carrierFor(bay);
        if (g.kind == AddOnKind::LeanTo) {
            const int stock = stockFor(bay);
            t.add(sec, tr("Outer header, %1 %2'").arg(hdr.lumber).arg(stock), std::ceil(g.length * hdr.plies / feet(stock)), tr("ea"), plyName(hdr));
            t.add(sec, tr("Ledger on the main posts, 2x10, %1'").arg(stock), std::ceil(g.length * 2 / feet(stock)), tr("ea"), tr("2-ply, bolted to each post"));
            const int rl = roundUpEvenFeet(g.slopeLength + inches(6));
            t.add(sec, tr("Rafters, %1 x %2' at 4' o.c.").arg(g.rafterSize).arg(rl), g.rafters, tr("ea"));
            t.add(sec, tr("Rafter hangers at the ledger"), g.rafters, tr("ea"));
            t.add(sec, tr("Hurricane ties at the header"), g.rafters, tr("ea"));
            t.add(sec, tr("Purlins, 2x4 flat at 24\", 16'"), std::ceil(g.length * g.purlinRows / feet(16) * 1.05), tr("ea"), tr("%1 rows").arg(g.purlinRows));
            const int panelIn = int(std::ceil((g.slopeLength + inches(1.5)) / units::kMmPerInch));
            t.add(sec, tr("Roof panels, 29 ga, 36\" coverage, %1").arg(inchesName(panelIn)), std::ceil(g.length / kPanelCoverage - 1e-6), tr("ea"));
            t.add(sec, tr("Eave trim, 10'6\""), std::ceil(g.length / feet(10)), tr("ea"));
            t.add(sec, tr("Rake trim, 10'6\""), 2 * std::ceil(g.slopeLength / feet(10)), tr("ea"));
            t.add(sec, tr("Transition flashing where the lean-to meets the wall, 10'6\""), std::ceil(g.length / feet(10)), tr("ea"));
            t.add(sec, tr("Roof screws"), std::ceil(std::ceil(g.length / kPanelCoverage) * g.purlinRows * 4 * 1.1 / 250.0), tr("bags of 250"));
            // Enclosed: steel on the outer wall and both ends.
            if (g.enclosed) {
                const int outer = int(std::ceil(g.length / kPanelCoverage - 1e-6));
                t.add(sec, tr("Wall panels, %1 (outer wall)").arg(len(g.low)), outer, tr("ea"));
                const int ends = int(std::ceil(g.depth / kPanelCoverage - 1e-6));
                t.add(sec, tr("Wall panels, up to %1, cut to the slope (ends)").arg(len(g.high)), ends * 2, tr("ea"));
                const double perim = g.length + 2 * g.depth;
                const int rows = std::max(1, int(std::ceil((g.low - inches(7.25)) / b.girtSpacing)));
                t.add(sec, tr("Girts, %1, 16'").arg(girtName(b)), std::ceil(perim * (rows + 1) / feet(16) * 1.1), tr("ea"));
                t.add(sec, tr("Splash board, 2x8 treated, 16'"), std::ceil(perim / feet(16) * 1.05), tr("ea"));
                t.add(sec, tr("Corner, base and J-trim, 10'6\""), std::ceil(perim / feet(10)) + 4, tr("ea"));
            }
        } else {
            t.add(sec, tr("Eave carriers, %1, both sides").arg(plyName(hdr)), std::ceil(2 * g.depth * hdr.plies / feet(stockFor(bay))), tr("ea"),
                  tr("%1' pieces").arg(stockFor(bay)));
            t.add(sec, tr("Common trusses, %1 span (porch)").arg(len(W)), g.rafters, tr("ea"), tr("roof steel and purlins are in the main roof"));
            t.add(sec, tr("Hurricane ties"), g.rafters * 2, tr("ea"));
        }
        if (g.slab) {
            const double area = g.length * g.depth;
            t.add(sec, tr("Concrete slab, %1").arg(units::formatInches(b.slabThickness)), area * b.slabThickness / cuFt / 27.0 * 1.05, tr("cu yd"));
        }
    }

    // ---- Inside walls
    if (!b.partitions.empty()) {
        const QString inside = tr("Inside walls");
        const double oc = inches(16), plate = inches(1.5), doorH = inches(80);
        std::map<std::pair<bool, int>, int> studs;  // (2x6, feet) -> count
        double bottom[2] = {0, 0}, top[2] = {0, 0}, face = 0;
        std::map<PartitionFinish, double> faces;    // finish -> area of one face, summed
        std::map<PartitionFinish, int> linerPanels;
        std::map<QString, int> doorsBySize;
        std::map<std::pair<bool, int>, int> headers;  // (2x6, feet) -> pieces
        for (const Partition &p : b.partitions) {
            const double L = distance(p.a, p.b);
            if (L < inches(6))
                continue;
            const double H = partitionHeight(b, p);
            const int k = p.twoBySix ? 1 : 0;
            const double door = std::clamp(p.doorWidth, 0.0, L);
            int n = int(std::ceil(L / oc)) + 1;
            if (door > 0)
                n += 4 - int(std::floor(door / oc));  // king and jack studs each side, less the ones in the doorway
            studs[{p.twoBySix, roundUpEvenFeet(H - 3 * plate)}] += std::max(n, 2);
            bottom[k] += L - door;
            top[k] += 2 * L;
            if (door > 0) {
                headers[{p.twoBySix, std::max(4, roundUpEvenFeet(door + inches(3)))}] += 2;
                ++doorsBySize[sizeName(door, doorH)];
            }
            face = L * H - door * doorH;
            if (p.finish == PartitionFinish::SteelLiner)
                linerPanels[p.finish] += 2 * int(std::ceil(L / kPanelCoverage - 1e-6));
            else if (p.finish != PartitionFinish::None)
                faces[p.finish] += 2 * face;
        }
        for (auto [key, n] : studs)
            t.add(inside, tr("Studs, %1 x %2' at 16\" o.c.").arg(key.first ? QStringLiteral("2x6") : QStringLiteral("2x4")).arg(key.second), n, tr("ea"));
        for (int k : {0, 1}) {
            const QString sz = k ? QStringLiteral("2x6") : QStringLiteral("2x4");
            t.add(inside, tr("Bottom plate, %1 treated, 16'").arg(sz), std::ceil(bottom[k] / feet(16) * 1.1), tr("ea"));
            t.add(inside, tr("Top plates (doubled), %1, 16'").arg(sz), std::ceil(top[k] / feet(16) * 1.1), tr("ea"));
        }
        for (auto [key, n] : headers)
            t.add(inside, tr("Door headers, %1 x %2'").arg(key.first ? QStringLiteral("2x10") : QStringLiteral("2x8")).arg(key.second), n, tr("ea"),
                  tr("doubled, on edge"));
        const double sheet = 32 * std::pow(units::kMmPerFoot, 2);
        for (auto [f, area] : faces) {
            if (f == PartitionFinish::Osb)
                t.add(inside, tr("OSB 7/16\" 4x8, both faces"), std::ceil(area / sheet * 1.1), tr("sheets"));
            else if (f == PartitionFinish::Drywall) {
                t.add(inside, tr("Drywall 1/2\" 4x8, both faces"), std::ceil(area / sheet * 1.1), tr("sheets"));
                t.add(inside, tr("Joint compound and tape"), std::ceil(area / std::pow(units::kMmPerFoot, 2) / 500.0), tr("buckets"),
                      tr("about 500 sq ft each"));
            }
        }
        for (auto [f, n] : linerPanels)
            t.add(inside, tr("Liner panels, 29 ga white, 36\" coverage"), n, tr("ea"), tr("both faces"));
        for (auto [size, n] : doorsBySize)
            t.add(inside, tr("Interior door, prehung, %1").arg(size), n, tr("ea"));
    }

    // ---- Hardware
    {
        int side = 0;
        for (const Post &p : l.posts)
            if (!isEndwall(p.wall))
                ++side;
        if (b.bearing == TrussBearing::OnCarriers)
            t.add(hardware, tr("Carriage bolts, 1/2\" x 10\", carrier to post"), side * 2, tr("ea"));
        else
            t.add(hardware, tr("Carriage bolts, 1/2\" x 8\", truss to post"), side * 2, tr("ea"));
        t.add(hardware, tr("Hurricane ties, truss to carrier or post"), l.trussCount * 2, tr("ea"));
        t.add(hardware, tr("Ring-shank nails, 20d (girts, splash)"), std::ceil(double(l.girts.size()) * 6 / 400.0 + 1), tr("boxes"));
    }
    return t.lines;
}

// ---- JSON

namespace {
constexpr int kBarnFormat = 1;

template <typename E> QString enumName(E v, std::initializer_list<const char *> names)
{
    const int i = int(v);
    return i >= 0 && i < int(names.size()) ? QString::fromLatin1(names.begin()[i]) : QString();
}
template <typename E> E enumValue(const QJsonValue &v, std::initializer_list<const char *> names, E fallback)
{
    const QString s = v.toString();
    int i = 0;
    for (const char *n : names) {
        if (s == QLatin1String(n))
            return E(i);
        ++i;
    }
    return fallback;
}
#define POST_SIZES {"4x6", "6x6", "3ply2x6", "3ply2x8", "4ply2x8"}
#define MOUNTS {"embedded", "bracket"}
#define FOOTINGS {"precast", "poured"}
#define BEARINGS {"posts", "carriers"}
#define GIRT_SIZES {"2x4", "2x6"}
#define GIRT_MOUNTS {"flat", "bookshelf"}
#define PURLIN_MOUNTS {"edge", "flat"}
#define PURLIN_SIZES {"auto", "2x4", "2x6", "2x8"}
#define CONDENSATION {"none", "dripstop", "blanket"}
#define WALLS {"front", "back", "left", "right"}
#define OPENINGS {"overhead", "sliding", "walk", "window"}
#define PARTITION_FINISHES {"none", "osb", "drywall", "liner"}

QString hex(unsigned c) { return QStringLiteral("#%1").arg(c, 6, 16, QLatin1Char('0')); }
unsigned unhex(const QJsonValue &v, unsigned fallback)
{
    bool ok = false;
    const unsigned c = v.toString().mid(1).toUInt(&ok, 16);
    return ok ? c : fallback;
}
} // namespace

QByteArray toJson(const PoleBarn &b)
{
    QJsonObject o;
    o["format"] = QStringLiteral("hewnbarn");
    o["version"] = kBarnFormat;
    o["name"] = b.name;
    o["width"] = b.width;
    o["length"] = b.length;
    o["eaveHeight"] = b.eaveHeight;
    o["pitch"] = b.pitch;
    o["eaveOverhang"] = b.eaveOverhang;
    o["gableOverhang"] = b.gableOverhang;
    o["baySpacing"] = b.baySpacing;
    o["endwallPostSpacing"] = b.endwallPostSpacing;
    o["postSize"] = enumName(b.postSize, POST_SIZES);
    o["mount"] = enumName(b.mount, MOUNTS);
    o["holeDepth"] = b.holeDepth;
    o["holeDiameter"] = b.holeDiameter;
    o["footing"] = enumName(b.footing, FOOTINGS);
    o["footingThickness"] = b.footingThickness;
    o["collarHeight"] = b.collarHeight;
    o["pierDiameter"] = b.pierDiameter;
    o["girtSize"] = enumName(b.girtSize, GIRT_SIZES);
    o["girtMount"] = enumName(b.girtMount, GIRT_MOUNTS);
    o["girtSpacing"] = b.girtSpacing;
    o["doubleSplash"] = b.doubleSplash;
    o["wainscotHeight"] = b.wainscotHeight;
    o["kneeBraces"] = b.kneeBraces;
    o["bearing"] = enumName(b.bearing, BEARINGS);
    o["trussSpacing"] = b.trussSpacing;
    o["purlinMount"] = enumName(b.purlinMount, PURLIN_MOUNTS);
    o["purlinSize"] = enumName(b.purlinSize, PURLIN_SIZES);
    o["purlinSpacing"] = b.purlinSpacing;
    o["condensation"] = enumName(b.condensation, CONDENSATION);
    o["groundSnow"] = b.groundSnow;
    o["windSpeed"] = b.windSpeed;
    o["exposure"] = b.exposure;
    o["soilBearing"] = b.soilBearing;
    o["frostDepth"] = b.frostDepth;
    o["slab"] = b.slab;
    o["slabThickness"] = b.slabThickness;
    o["colors"] = QJsonObject{{"roof", hex(b.colors.roof)}, {"walls", hex(b.colors.walls)},
                              {"trim", hex(b.colors.trim)}, {"wainscot", hex(b.colors.wainscot)}};
    QJsonArray ops;
    for (const Opening &op : b.openings)
        ops.append(QJsonObject{{"kind", enumName(op.kind, OPENINGS)}, {"wall", enumName(op.wall, WALLS)}, {"offset", op.offset},
                               {"width", op.width}, {"height", op.height}, {"sill", op.sill}});
    o["openings"] = ops;
    QJsonArray adds;
    for (const AddOn &a : b.addOns)
        adds.append(QJsonObject{{"kind", a.kind == AddOnKind::LeanTo ? QStringLiteral("leanto") : QStringLiteral("porch")},
                                {"wall", enumName(a.wall, WALLS)}, {"from", a.from}, {"to", a.to}, {"depth", a.depth},
                                {"highHeight", a.highHeight}, {"pitch", a.pitch}, {"overhang", a.overhang},
                                {"enclosed", a.enclosed}, {"slab", a.slab}});
    o["addOns"] = adds;
    QJsonArray parts;
    for (const Partition &p : b.partitions)
        parts.append(QJsonObject{{"ax", p.a.x}, {"ay", p.a.y}, {"bx", p.b.x}, {"by", p.b.y}, {"height", p.height},
                                 {"studs", p.twoBySix ? QStringLiteral("2x6") : QStringLiteral("2x4")},
                                 {"finish", enumName(p.finish, PARTITION_FINISHES)}, {"doorWidth", p.doorWidth}, {"doorAt", p.doorAt}});
    if (!parts.isEmpty())
        o["partitions"] = parts;
    o["wallInsulation"] = enumName(b.wallInsulation, {"none", "batts", "foam"});
    o["ceilingInsulation"] = enumName(b.ceilingInsulation, {"none", "blown", "batts"});
    o["wallLiner"] = b.wallLiner;
    o["linerHeight"] = b.linerHeight;
    return QJsonDocument(o).toJson(QJsonDocument::Indented);
}

bool fromJson(const QByteArray &data, PoleBarn *out, QString *error)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
    if (!doc.isObject()) {
        if (error)
            *error = pe.errorString();
        return false;
    }
    const QJsonObject o = doc.object();
    if (o["format"].toString() != QLatin1String("hewnbarn")) {
        if (error)
            *error = tr("This is not a HewnHome pole barn file.");
        return false;
    }
    if (o["version"].toInt() > kBarnFormat) {
        if (error)
            *error = tr("This pole barn was saved by a newer HewnHome.");
        return false;
    }
    PoleBarn b;
    b.openings.clear();
    auto num = [&](const char *k, double &v) { if (o.contains(QLatin1String(k))) v = o[QLatin1String(k)].toDouble(v); };
    auto flag = [&](const char *k, bool &v) { if (o.contains(QLatin1String(k))) v = o[QLatin1String(k)].toBool(v); };
    b.name = o["name"].toString(b.name);
    num("width", b.width);
    num("length", b.length);
    num("eaveHeight", b.eaveHeight);
    num("pitch", b.pitch);
    num("eaveOverhang", b.eaveOverhang);
    num("gableOverhang", b.gableOverhang);
    num("baySpacing", b.baySpacing);
    num("endwallPostSpacing", b.endwallPostSpacing);
    b.postSize = enumValue(o["postSize"], POST_SIZES, b.postSize);
    b.mount = enumValue(o["mount"], MOUNTS, b.mount);
    num("holeDepth", b.holeDepth);
    num("holeDiameter", b.holeDiameter);
    b.footing = enumValue(o["footing"], FOOTINGS, b.footing);
    num("footingThickness", b.footingThickness);
    num("collarHeight", b.collarHeight);
    num("pierDiameter", b.pierDiameter);
    b.girtSize = enumValue(o["girtSize"], GIRT_SIZES, b.girtSize);
    b.girtMount = enumValue(o["girtMount"], GIRT_MOUNTS, b.girtMount);
    num("girtSpacing", b.girtSpacing);
    flag("doubleSplash", b.doubleSplash);
    num("wainscotHeight", b.wainscotHeight);
    flag("kneeBraces", b.kneeBraces);
    b.bearing = enumValue(o["bearing"], BEARINGS, b.bearing);
    num("trussSpacing", b.trussSpacing);
    b.purlinMount = enumValue(o["purlinMount"], PURLIN_MOUNTS, b.purlinMount);
    b.purlinSize = enumValue(o["purlinSize"], PURLIN_SIZES, b.purlinSize);
    num("purlinSpacing", b.purlinSpacing);
    b.condensation = enumValue(o["condensation"], CONDENSATION, b.condensation);
    b.groundSnow = o["groundSnow"].toString(b.groundSnow);
    b.windSpeed = o["windSpeed"].toString(b.windSpeed);
    b.exposure = o["exposure"].toString(b.exposure);
    b.soilBearing = o["soilBearing"].toString(b.soilBearing);
    num("frostDepth", b.frostDepth);
    flag("slab", b.slab);
    num("slabThickness", b.slabThickness);
    const QJsonObject c = o["colors"].toObject();
    b.colors.roof = unhex(c["roof"], b.colors.roof);
    b.colors.walls = unhex(c["walls"], b.colors.walls);
    b.colors.trim = unhex(c["trim"], b.colors.trim);
    b.colors.wainscot = unhex(c["wainscot"], b.colors.wainscot);
    for (const QJsonValue &v : o["openings"].toArray()) {
        const QJsonObject op = v.toObject();
        Opening x;
        x.kind = enumValue(op["kind"], OPENINGS, OpeningKind::WalkDoor);
        x.wall = enumValue(op["wall"], WALLS, Wall::Front);
        x.offset = op["offset"].toDouble();
        x.width = op["width"].toDouble();
        x.height = op["height"].toDouble();
        x.sill = op["sill"].toDouble();
        b.openings.push_back(x);
    }
    for (const QJsonValue &v : o["addOns"].toArray()) {
        const QJsonObject a = v.toObject();
        AddOn x;
        x.kind = a["kind"].toString() == QLatin1String("porch") ? AddOnKind::GablePorch : AddOnKind::LeanTo;
        x.wall = enumValue(a["wall"], WALLS, Wall::Front);
        x.from = a["from"].toDouble();
        x.to = a["to"].toDouble();
        x.depth = a["depth"].toDouble(x.depth);
        x.highHeight = a["highHeight"].toDouble();
        x.pitch = a["pitch"].toDouble(x.pitch);
        x.overhang = a["overhang"].toDouble(x.overhang);
        x.enclosed = a["enclosed"].toBool();
        x.slab = a["slab"].toBool(true);
        b.addOns.push_back(x);
    }
    for (const QJsonValue &v : o["partitions"].toArray()) {
        const QJsonObject q = v.toObject();
        Partition x;
        x.a = {q["ax"].toDouble(), q["ay"].toDouble()};
        x.b = {q["bx"].toDouble(), q["by"].toDouble()};
        x.height = q["height"].toDouble();
        x.twoBySix = q["studs"].toString() == QLatin1String("2x6");
        x.finish = enumValue(q["finish"], PARTITION_FINISHES, x.finish);
        x.doorWidth = q["doorWidth"].toDouble();
        x.doorAt = q["doorAt"].toDouble();
        b.partitions.push_back(x);
    }
    b.wallInsulation = enumValue(o["wallInsulation"], {"none", "batts", "foam"}, b.wallInsulation);
    b.ceilingInsulation = enumValue(o["ceilingInsulation"], {"none", "blown", "batts"}, b.ceilingInsulation);
    flag("wallLiner", b.wallLiner);
    num("linerHeight", b.linerHeight);
    *out = b;
    return true;
}

} // namespace hewn::barn
