#include "site.h"

#include "foundation.h"
#include "materials.h"
#include "roof.h"
#include "units.h"

#include <algorithm>
#include <cmath>

namespace hewn {

namespace {

struct Box {
    Vec2 lo{1e18, 1e18}, hi{-1e18, -1e18};
    void add(Vec2 v)
    {
        lo = {std::min(lo.x, v.x), std::min(lo.y, v.y)};
        hi = {std::max(hi.x, v.x), std::max(hi.y, v.y)};
    }
    void add(const Polygon &poly)
    {
        for (Vec2 v : poly)
            add(v);
    }
    bool valid() const { return lo.x <= hi.x; }
};

Polygon rect(Vec2 lo, Vec2 hi) { return {lo, {hi.x, lo.y}, hi, {lo.x, hi.y}}; }

// Outside face of a floor's outside walls.
Polygon outsideFace(const Project &p, Id level)
{
    const Polygon centre = exteriorOutline(p, level);
    if (centre.size() < 3)
        return {};
    double t = 0;
    for (const Wall &w : p.walls())
        if (w.level == level && w.kind == WallKind::Exterior)
            t = std::max(t, w.thickness);
    return offsetPolygon(centre, t / 2);
}

Box houseBox(const Project &p)
{
    Box b;
    for (const Level &l : p.levels())
        b.add(outsideFace(p, l.id));
    return b;
}

QString len(const Project &p, double mm) { return units::formatLength(mm, p.unitSystem); }

} // namespace

Vec2 houseOffset(const Project &p, const SiteSettings &site)
{
    const Box b = houseBox(p);
    if (!b.valid())
        return {};
    return b.lo - site.lotCorner;
}

Vec2 lotCornerFor(const Project &p, Vec2 offset)
{
    const Box b = houseBox(p);
    return b.valid() ? b.lo - offset : Vec2{};
}

SiteSettings effectiveSite(const Project &p)
{
    SiteSettings s = p.site;
    if (s.placed)
        return s;
    const Box b = houseBox(p);
    if (!b.valid())
        return s;
    // Big enough for the house, its setbacks and some yard.
    const Vec2 size = b.hi - b.lo;
    s.lotWidth = std::max(s.lotWidth, size.x + 2 * s.sideSetback + units::feet(10));
    s.lotDepth = std::max(s.lotDepth, size.y + s.frontSetback + s.rearSetback + units::feet(20));
    const double left = (s.lotWidth - size.x) / 2;
    const double front = s.frontSetback + units::feet(5);
    s.lotCorner = b.lo - Vec2{left, front};
    return s;
}

SitePlan sitePlan(const Project &p)
{
    if (p.hasDemolition())
        return sitePlan(asBuilt(p));
    SitePlan plan;
    if (p.levels().empty())
        return plan;
    plan.footprint = outsideFace(p, p.levels().front().id);
    if (plan.empty())
        return plan;
    const SiteSettings s = plan.site = effectiveSite(p);
    const Vec2 c = s.lotCorner;
    plan.lot = rect(c, c + Vec2{s.lotWidth, s.lotDepth});
    const Vec2 blo = c + Vec2{s.sideSetback, s.frontSetback};
    const Vec2 bhi = c + Vec2{s.lotWidth - s.sideSetback, s.lotDepth - s.rearSetback};
    if (bhi.x > blo.x && bhi.y > blo.y)
        plan.buildable = rect(blo, bhi);

    Box house;
    house.add(plan.footprint);
    for (size_t i = 1; i < p.levels().size(); ++i) {
        Polygon up = outsideFace(p, p.levels()[i].id);
        if (up.size() < 3)
            continue;
        Box ub;
        ub.add(up);
        house.add(up);
        Box fb;
        fb.add(plan.footprint);
        if (ub.lo.x < fb.lo.x - 1 || ub.lo.y < fb.lo.y - 1 || ub.hi.x > fb.hi.x + 1 || ub.hi.y > fb.hi.y + 1)
            plan.upper.push_back(up);
    }
    if (p.roof.enabled || !p.roofPlanes.empty()) {
        const RoofModel roof = buildRoof(p);
        if (roof.valid())
            plan.eaves = roof.eaves;
    }
    for (const Deck &d : p.decks())
        if (d.boundary.size() >= 3) {
            if (d.flatwork())
                plan.flatwork.push_back({d.boundary, d.name, d.kind == OutdoorKind::PaverPatio});
            else
                plan.decks.push_back(d.boundary);
        }

    // A driveway straight from each garage door that faces the street.
    const bool drawnDriveway = std::any_of(p.decks().begin(), p.decks().end(), [](const Deck &d) { return d.kind == OutdoorKind::Driveway; });
    if (s.driveway && !drawnDriveway) {
        const Id ground = p.levels().front().id;
        for (const Opening &o : p.openings()) {
            if (o.kind != OpeningKind::Door || o.doorStyle != DoorStyle::Garage)
                continue;
            const Wall *w = p.wall(o.wallId);
            if (!w || w->level != ground)
                continue;
            const Vec2 dir = (w->end - w->start).normalized();
            const Vec2 mid = w->start + dir * o.offset;
            Vec2 out = dir.perpendicular();
            if (containsPoint(plan.footprint, mid + out * (w->thickness)))
                out = out * -1.0;
            if (out.y > -0.7)
                continue;  // not facing the street
            const double half = o.width / 2 + units::feet(1);
            const double top = mid.y - w->thickness / 2;
            if (top <= c.y)
                continue;
            plan.driveway = rect({mid.x - half, c.y}, {mid.x + half, top});
            break;
        }
    }

    plan.lotArea = s.lotWidth * s.lotDepth;
    plan.houseArea = area(plan.footprint);
    plan.coveredArea = plan.houseArea + area(plan.driveway);
    for (const SitePlan::Flat &fl : plan.flatwork)
        plan.coveredArea += std::abs(area(fl.outline));
    for (const Polygon &d : plan.decks)
        plan.coveredArea += area(d);

    plan.left = house.lo.x - c.x;
    plan.right = c.x + s.lotWidth - house.hi.x;
    plan.front = house.lo.y - c.y;
    plan.rear = c.y + s.lotDepth - house.hi.y;
    auto check = [&](double have, double need, const QString &side) {
        if (have < need - 1.0)
            plan.problems << QStringLiteral("The house is %1 from the %2 lot line; the setback is %3.")
                                 .arg(len(p, std::max(0.0, have)), side, len(p, need));
    };
    check(plan.front, s.frontSetback, QStringLiteral("front"));
    check(plan.rear, s.rearSetback, QStringLiteral("rear"));
    check(plan.left, s.sideSetback, QStringLiteral("left"));
    check(plan.right, s.sideSetback, QStringLiteral("right"));
    return plan;
}

QStringList siteNotes(const Project &p, const SitePlan &plan)
{
    QStringList notes;
    const SiteSettings &s = plan.site;
    auto sq = [&](double a) { return units::formatArea(a, p.unitSystem); };
    notes << QStringLiteral("Lot %1 x %2, %3.").arg(len(p, s.lotWidth), len(p, s.lotDepth), sq(plan.lotArea));
    notes << QStringLiteral("House footprint %1; house, decks and driveway cover %2 (%3% of the lot).")
                 .arg(sq(plan.houseArea), sq(plan.coveredArea))
                 .arg(plan.lotArea > 0 ? std::round(plan.coveredArea / plan.lotArea * 1000) / 10 : 0.0);
    notes << QStringLiteral("Setbacks: front %1, sides %2, rear %3.")
                 .arg(len(p, s.frontSetback), len(p, s.sideSetback), len(p, s.rearSetback));
    if (plan.problems.isEmpty())
        notes << QStringLiteral("The house sits inside all setbacks.");
    else
        notes << plan.problems;
    notes << QStringLiteral("Lot lines and setbacks are as entered. Confirm them with a survey and the local zoning code.");
    return notes;
}

void addSiteMaterials(const Project &p, std::vector<MaterialLine> &lines)
{
    const SitePlan plan = sitePlan(p);
    if (plan.empty() || plan.driveway.size() < 3)
        return;
    const double ft = 304.8, sqft = ft * ft;
    const double a = area(plan.driveway) / sqft;
    auto up = [](double x) { return std::ceil(x - 1e-9); };
    const QString cat = QStringLiteral("Site work");
    lines.push_back({cat, QStringLiteral("Ready-mix concrete, 4000 psi"), up(a * (4.0 / 12) / 27 * 1.05 * 2) / 2, QStringLiteral("cu yd"),
                     QStringLiteral("Driveway, %1 sq ft at 4\", plus 5%").arg(std::lround(a))});
    lines.push_back({cat, QStringLiteral("Gravel base, 4\" compacted"), up(a * (4.0 / 12) / 27 * 1.1), QStringLiteral("cu yd"), {}});
    lines.push_back({cat, QStringLiteral("Welded wire mesh, 5' x 10' sheets"), up(a * 1.1 / 50), QStringLiteral("sheets"), {}});
    lines.push_back({cat, QStringLiteral("Expansion joint, 1/2\" x 4\""), up((plan.driveway[1].x - plan.driveway[0].x) / ft * (1 + a / 400)),
                     QStringLiteral("lin ft"), QStringLiteral("At the garage and every 10'")});
}

} // namespace hewn
