#include "decks.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace hewn {

namespace {
constexpr double kJoistDepth = 184.15;    // 2x8, 7 1/4"
constexpr double kBoardThickness = 25.4;  // 5/4 decking, 1"
constexpr double kStepDown = 25.4;        // deck surface 1" below the floor inside
constexpr double kRailHeight = 914.4;     // 36"

double levelFloor(const Project &p, Id level)
{
    const Level *l = p.level(level);
    return l ? l->elevation : 0.0;
}
} // namespace

bool deckEdgeAgainstHouse(const Project &project, const Deck &deck, size_t edge)
{
    const Vec2 a = deck.boundary[edge], b = deck.boundary[(edge + 1) % deck.boundary.size()];
    const double len = distance(a, b);
    if (len < 1)
        return false;
    const Vec2 dir = (b - a) * (1.0 / len);
    const Vec2 mid = (a + b) * 0.5;
    for (const Wall &w : project.walls()) {
        if (w.level != deck.level || w.length() < 1)
            continue;
        const Vec2 wd = (w.end - w.start).normalized();
        if (std::abs(dot(wd, dir)) < 0.999)
            continue;  // not parallel
        const Vec2 q = closestPointOnSegment(mid, w.start, w.end);
        if (distance(q, mid) <= w.thickness / 2 + units::inches(2))
            return true;
    }
    return false;
}

Vec2 deckBoardDirection(const Project &project, const Deck &deck)
{
    const size_t n = deck.boundary.size();
    Vec2 best{1, 0};
    double bestLen = -1;
    bool bestAgainst = false;
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = deck.boundary[i], b = deck.boundary[(i + 1) % n];
        const double len = distance(a, b);
        const bool against = deckEdgeAgainstHouse(project, deck, i);
        if ((against && !bestAgainst) || (against == bestAgainst && len > bestLen)) {
            best = (b - a).normalized();
            bestLen = len;
            bestAgainst = against;
        }
    }
    return best;
}

DeckFraming deckFraming(const Project &project, const Deck &deck)
{
    DeckFraming f;
    const Vec2 u = deckBoardDirection(project, deck), v = u.perpendicular();
    double u0 = std::numeric_limits<double>::infinity(), u1 = -u0, v0 = u0, v1 = -u0;
    for (Vec2 pt : deck.boundary) {
        u0 = std::min(u0, dot(pt, u));
        u1 = std::max(u1, dot(pt, u));
        v0 = std::min(v0, dot(pt, v));
        v1 = std::max(v1, dot(pt, v));
    }
    f.length = u1 - u0;
    f.width = v1 - v0;
    f.joists = int(std::ceil(f.length / units::inches(16) - 1e-6)) + 1;
    for (size_t i = 0; i < deck.boundary.size(); ++i) {
        const double len = distance(deck.boundary[i], deck.boundary[(i + 1) % deck.boundary.size()]);
        if (deckEdgeAgainstHouse(project, deck, i)) {
            f.ledger += len;
        } else {
            f.rim += len;
            if (deck.railing)
                f.railing += len;
        }
    }
    // 2x8 joists span about 12'; a beam every 12' of span, posts every 8' along it.
    // Free-standing decks need a beam on the house side too.
    f.beamRows = int(std::ceil(f.width / units::feet(12) - 1e-6)) + (f.ledger > 0 ? 0 : 1);
    f.beamRows = std::max(f.beamRows, 1);
    f.posts = f.beamRows * (int(std::ceil(f.length / units::feet(8) - 1e-6)) + 1);
    f.postLength = std::max(0.0, deck.height - kBoardThickness - kJoistDepth) + units::feet(2);  // plus 2' set in the footing
    return f;
}

namespace {

void addBox(Mesh &m, Vec2 a, Vec2 b, double halfWidth, double z0, double z1, Surface s)
{
    // A box centred on the line a-b.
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

} // namespace

void addDeckToMesh(const Project &project, const Deck &deck, Mesh &mesh)
{
    const size_t n = deck.boundary.size();
    if (n < 3)
        return;
    // A step down from the floor inside, but never under the ground plane.
    const double top = std::max(levelFloor(project, deck.level) - kStepDown, 6.0);
    // The model puts the lowest floor on the ground (z = 0), so posts never go below it.
    const double ground = std::max(top - deck.height, 0.0);
    const double underside = std::max(top - kBoardThickness - kJoistDepth, ground);

    // Board surface.
    for (const auto &t : triangulate(deck.boundary)) {
        Vec3 a{deck.boundary[t[0]].x, deck.boundary[t[0]].y, top};
        Vec3 b{deck.boundary[t[1]].x, deck.boundary[t[1]].y, top};
        Vec3 c{deck.boundary[t[2]].x, deck.boundary[t[2]].y, top};
        if (cross(b - a, c - a).z < 0)
            std::swap(b, c);
        mesh.triangles.push_back({{a, b, c}, {0, 0, 1}, Surface::Deck});
    }
    const DeckFraming f = deckFraming(project, deck);
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = deck.boundary[i], b = deck.boundary[(i + 1) % n];
        const bool house = deckEdgeAgainstHouse(project, deck, i);
        // Rim joist face under the boards, inset so it sits inside the outline.
        const Vec2 inward = (b - a).normalized().perpendicular() * (signedArea(deck.boundary) > 0 ? 1.0 : -1.0);
        if (!house)
            addBox(mesh, a + inward * 19, b + inward * 19, 19, underside, top - 0.5, Surface::Deck);
        if (house || !deck.railing)
            continue;
        // Railing: posts every 6' or less, a top rail and a bottom rail, with balusters suggested by a screen.
        const double len = distance(a, b);
        const int spans = std::max(1, int(std::ceil(len / units::feet(6))));
        for (int k = 0; k <= spans; ++k) {
            const Vec2 p = a + (b - a) * (double(k) / spans) + inward * 45;
            addBox(mesh, p - (b - a).normalized() * 45, p + (b - a).normalized() * 45, 45, top, top + kRailHeight,
                   Surface::Railing);
        }
        const Vec2 a2 = a + inward * 45, b2 = b + inward * 45;
        addBox(mesh, a2, b2, 32, top + kRailHeight - 38, top + kRailHeight, Surface::Railing);
        addBox(mesh, a2, b2, 19, top + 90, top + 128, Surface::Railing);
        addBox(mesh, a2, b2, 6, top + 128, top + kRailHeight - 38, Surface::Railing);
    }
    // Posts down to the ground under each beam row.
    if (underside - ground > 1) {
        const Vec2 u = deckBoardDirection(project, deck), v = u.perpendicular();
        double u0 = std::numeric_limits<double>::infinity(), u1 = -u0, v0 = u0, v1 = -u0;
        for (Vec2 pt : deck.boundary) {
            u0 = std::min(u0, dot(pt, u));
            u1 = std::max(u1, dot(pt, u));
            v0 = std::min(v0, dot(pt, v));
            v1 = std::max(v1, dot(pt, v));
        }
        // Beams sit at the far edge from the house and evenly between.
        const bool houseAtLow = [&] {
            for (size_t i = 0; i < n; ++i)
                if (deckEdgeAgainstHouse(project, deck, i)) {
                    const Vec2 mid = (deck.boundary[i] + deck.boundary[(i + 1) % n]) * 0.5;
                    return dot(mid, v) - v0 < v1 - dot(mid, v);
                }
            return true;
        }();
        const int perRow = f.posts / std::max(1, f.beamRows);
        for (int r = 0; r < f.beamRows; ++r) {
            double t = f.ledger > 0 ? double(r + 1) / f.beamRows : (f.beamRows > 1 ? double(r) / (f.beamRows - 1) : 1.0);
            if (f.ledger > 0 && !houseAtLow)
                t = 1.0 - t;
            const double vv = v0 + (v1 - v0) * t + (t > 0.5 ? -1 : 1) * units::inches(18);  // a little in from the edge
            for (int k = 0; k < perRow; ++k) {
                const double uu = u0 + units::inches(6) + (u1 - u0 - units::inches(12)) * (perRow > 1 ? double(k) / (perRow - 1) : 0.5);
                const Vec2 c = u * uu + v * vv;
                if (!containsPoint(deck.boundary, c))
                    continue;
                addBox(mesh, c - u * 70, c + u * 70, 70, ground, underside, Surface::Railing);
            }
        }
    }
}

} // namespace hewn
