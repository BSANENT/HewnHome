#include "stairs.h"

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

} // namespace hewn
