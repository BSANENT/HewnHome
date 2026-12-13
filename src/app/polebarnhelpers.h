#pragma once
// Small helpers the Pole Barn workspace, its canvas and its editing tools share.
#include "openingsizes.h"
#include "polebarn.h"

#include <algorithm>
#include <cmath>

namespace barnhelp {

using namespace hewn::barn;
using hewn::units::feet;
using hewn::units::inches;

inline double snapTo(double mm, double step) { return std::round(mm / step) * step; }
inline double snapInch(double mm) { return snapTo(mm, hewn::units::kMmPerInch); }

inline Opening defaultOpening(OpeningKind kind, double eave)
{
    Opening o;
    o.kind = kind;
    switch (kind) {
    case OpeningKind::Overhead: o.width = feet(10); o.height = std::min(feet(10), eave - feet(2)); break;
    case OpeningKind::Sliding: o.width = feet(12); o.height = std::min(feet(10), eave - feet(2)); break;
    case OpeningKind::WalkDoor: o.width = inches(36); o.height = inches(80); break;
    case OpeningKind::Window: o.width = inches(36); o.height = inches(36); o.sill = inches(48); break;
    }
    return o;
}

inline hewn::SizeFamily sizeFamily(OpeningKind k)
{
    switch (k) {
    case OpeningKind::Overhead: return hewn::SizeFamily::BarnOverhead;
    case OpeningKind::Sliding: return hewn::SizeFamily::BarnSliding;
    case OpeningKind::WalkDoor: return hewn::SizeFamily::BarnWalkDoor;
    case OpeningKind::Window: return hewn::SizeFamily::BarnWindow;
    }
    return hewn::SizeFamily::BarnWindow;
}

// Walk doors and windows on a sidewall snap to the middle of a bay when near it,
// so they sit between posts.
inline double snapToBay(const PoleBarn &b, const Opening &o, double offset)
{
    if (isEndwall(o.wall) || o.kind == OpeningKind::Overhead || o.kind == OpeningKind::Sliding)
        return offset;
    const BarnLayout l = layout(b);
    const double bay = l.sidewallPostSpacing;
    if (o.width > bay - inches(8))
        return offset;
    const double centre = offset + o.width / 2;
    const double mid = (std::floor(centre / bay) + 0.5) * bay;
    return std::abs(centre - mid) < inches(10) ? mid - o.width / 2 : offset;
}

// A new size for a door or window, keeping its centre on the wall (and a
// window's head height), inside the wall and under the eave.
inline void resizeOpening(const PoleBarn &b, Opening &o, double width, double height)
{
    const double wl = wallLength(b, o.wall);
    const double centre = o.offset + o.width / 2;
    const double head = o.sill + o.height;
    o.width = std::clamp(width, inches(12), wl);
    o.height = std::clamp(height, inches(12), std::max(inches(12), b.eaveHeight));
    o.offset = std::clamp(centre - o.width / 2, 0.0, wl - o.width);
    if (o.kind == OpeningKind::Window)
        o.sill = std::clamp(head - o.height, 0.0, std::max(0.0, b.eaveHeight - o.height));
}

} // namespace barnhelp
