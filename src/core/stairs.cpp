#include "stairs.h"

#include <algorithm>
#include <cmath>

namespace hewn {

const Level *levelAbove(const Project &p, Id levelId)
{
    const auto &levels = p.levels();
    for (size_t i = 0; i + 1 < levels.size(); ++i)
        if (levels[i].id == levelId)
            return &levels[i + 1];
    return nullptr;
}

namespace {
// A rectangle `depth` long along `d` starting at `from`, `width` wide centred on the line.
Polygon box(Vec2 from, Vec2 d, double depth, double width)
{
    const Vec2 n = d.perpendicular() * (width / 2);
    const Vec2 to = from + d * depth;
    return {from - n, to - n, to + n, from + n};
}
} // namespace

StairLayout layoutStair(const Project &p, const Stair &s)
{
    StairLayout out;
    const Level *lvl = p.level(s.level);
    const Level *above = lvl ? levelAbove(p, lvl->id) : nullptr;
    out.rise = above ? above->elevation - lvl->elevation
                     : (lvl ? lvl->height : p.defaults.wallHeight + p.defaults.floorStructure);
    out.risers = std::max(2, int(std::ceil(out.rise / p.defaults.maxRiser - 1e-9)));
    out.riser = out.rise / out.risers;
    out.tread = p.defaults.treadDepth;
    const int treads = out.risers - 1;  // the top riser steps onto the floor above

    const Vec2 d = s.direction.normalized();
    if (s.shape == StairShape::Straight) {
        for (int i = 0; i < treads; ++i)
            out.steps.push_back({box(s.start + d * (i * out.tread), d, out.tread, s.width), (i + 1) * out.riser});
        out.walkLine = {s.start, s.start + d * (treads * out.tread)};
        return out;
    }

    // L-shaped: half the treads, a square landing, then the rest at 90 degrees.
    const Vec2 turn = s.shape == StairShape::LTurnLeft ? d.perpendicular() : d.perpendicular() * -1.0;
    const int first = treads / 2;
    const int second = treads - first - 1;  // the landing takes one riser
    for (int i = 0; i < first; ++i)
        out.steps.push_back({box(s.start + d * (i * out.tread), d, out.tread, s.width), (i + 1) * out.riser});
    const Vec2 landingStart = s.start + d * (first * out.tread);
    out.steps.push_back({box(landingStart, d, s.width, s.width), (first + 1) * out.riser, true});
    const Vec2 landingCentre = landingStart + d * (s.width / 2);
    const Vec2 secondStart = landingCentre + turn * (s.width / 2);
    for (int j = 0; j < second; ++j)
        out.steps.push_back(
            {box(secondStart + turn * (j * out.tread), turn, out.tread, s.width), (first + 2 + j) * out.riser});
    out.walkLine = {s.start, landingCentre, secondStart + turn * (second * out.tread)};
    return out;
}

QString shapeName(StairShape shape)
{
    switch (shape) {
    case StairShape::Straight: return QStringLiteral("Straight");
    case StairShape::LTurnLeft: return QStringLiteral("L-shaped, turning left");
    case StairShape::LTurnRight: return QStringLiteral("L-shaped, turning right");
    }
    return {};
}

namespace {

// Removes the parameter ranges in `cuts` (fractions of a->b) from the segment.
std::vector<Segment> cutSegment(const Segment &s, std::vector<std::pair<double, double>> cuts)
{
    std::sort(cuts.begin(), cuts.end());
    std::vector<Segment> out;
    double t = 0.0;
    const double len = distance(s.a, s.b);
    auto at = [&](double u) { return s.a + (s.b - s.a) * u; };
    for (auto [c0, c1] : cuts) {
        c0 = std::clamp(c0, 0.0, 1.0);
        c1 = std::clamp(c1, 0.0, 1.0);
        if (c1 <= c0)
            continue;
        if ((c0 - t) * len > 25.0)
            out.push_back({at(t), at(c0)});
        t = std::max(t, c1);
    }
    if ((1.0 - t) * len > 25.0)
        out.push_back({at(t), at(1.0)});
    return out;
}

// The range of `s` that lies along the line a-b (within `tolerance` of it, and parallel).
bool overlapRange(const Segment &s, Vec2 a, Vec2 b, double tolerance, std::pair<double, double> &range)
{
    const double len = distance(s.a, s.b);
    if (len < 1.0 || distance(a, b) < 1.0)
        return false;
    const Vec2 d = (s.b - s.a) * (1.0 / len);
    const Vec2 e = (b - a).normalized();
    if (std::abs(d.x * e.y - d.y * e.x) > 0.02)
        return false;
    auto off = [&](Vec2 p) { return std::abs(d.x * (p.y - s.a.y) - d.y * (p.x - s.a.x)); };
    if (off(a) > tolerance || off(b) > tolerance)
        return false;
    double t0 = dot(a - s.a, d) / len, t1 = dot(b - s.a, d) / len;
    if (t0 > t1)
        std::swap(t0, t1);
    if (t1 <= 0.0 || t0 >= 1.0)
        return false;
    range = {t0, t1};
    return true;
}

} // namespace

double StairOpening::guardLength() const
{
    double total = 0.0;
    for (const Segment &g : guards)
        total += distance(g.a, g.b);
    return total;
}

StairOpening stairOpening(const Project &p, const Stair &s)
{
    StairOpening out;
    out.stair = s.id;
    const Level *lvl = p.level(s.level);
    const Level *above = lvl ? levelAbove(p, lvl->id) : nullptr;
    if (!above)
        return out;
    out.level = above->id;
    const StairLayout l = layoutStair(p, s);
    if (l.steps.empty())
        return out;

    // A tread needs the hole once the underside of the floor above is closer than the headroom.
    const double underside = l.rise - p.defaults.floorStructure;
    auto needs = [&](const StairStep &st) { return underside - st.top < kStairHeadroom; };

    // Merge consecutive treads of a flight into one rectangle; the landing is its own piece.
    // Step footprints run {from-n, to-n, to+n, from+n}.
    const StairStep *runStart = nullptr, *runEnd = nullptr;
    auto flush = [&]() {
        if (runStart)
            out.pieces.push_back({runStart->footprint[0], runEnd->footprint[1], runEnd->footprint[2], runStart->footprint[3]});
        runStart = runEnd = nullptr;
    };
    for (const StairStep &st : l.steps) {
        if (!needs(st) || st.footprint.size() != 4)
            continue;
        if (st.landing) {
            flush();
            out.pieces.push_back(st.footprint);
            continue;
        }
        if (!runStart)
            runStart = &st;
        runEnd = &st;
    }
    flush();
    if (out.pieces.empty())
        return out;

    // Outline: piece edges not shared with another piece.
    for (size_t i = 0; i < out.pieces.size(); ++i) {
        const Polygon &poly = out.pieces[i];
        for (size_t k = 0; k < poly.size(); ++k) {
            const Segment e{poly[k], poly[(k + 1) % poly.size()]};
            std::vector<std::pair<double, double>> cuts;
            for (size_t j = 0; j < out.pieces.size(); ++j) {
                if (j == i)
                    continue;
                const Polygon &other = out.pieces[j];
                for (size_t m = 0; m < other.size(); ++m) {
                    std::pair<double, double> r;
                    if (overlapRange(e, other[m], other[(m + 1) % other.size()], 2.0, r))
                        cuts.push_back(r);
                }
            }
            for (const Segment &piece : cutSegment(e, cuts))
                out.edges.push_back(piece);
        }
    }

    // Guards: leave out the top edge (where you step off) and anything along a wall upstairs.
    const StairStep &last = l.steps.back();
    const Vec2 topA = last.footprint[1], topB = last.footprint[2];
    for (const Segment &e : out.edges) {
        std::vector<std::pair<double, double>> cuts;
        std::pair<double, double> r;
        if (overlapRange(e, topA, topB, 2.0, r))
            cuts.push_back(r);
        for (const Wall &w : p.walls()) {
            if (w.level != above->id)
                continue;
            const Vec2 d = (w.end - w.start).normalized() * (w.thickness / 2);
            if (overlapRange(e, w.start - d, w.end + d, w.thickness / 2 + 30.0, r))
                cuts.push_back(r);
        }
        for (const Segment &g : cutSegment(e, cuts))
            out.guards.push_back(g);
    }
    return out;
}

std::vector<StairOpening> floorOpenings(const Project &p, Id level)
{
    std::vector<StairOpening> out;
    for (const Stair &s : p.stairs()) {
        StairOpening o = stairOpening(p, s);
        if (o.level == level && !o.pieces.empty())
            out.push_back(std::move(o));
    }
    return out;
}

} // namespace hewn
