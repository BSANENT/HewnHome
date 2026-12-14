#include "keyplan.h"

#include "framing.h"
#include "interior.h"
#include "section.h"
#include "wallsections.h"

#include <algorithm>

namespace hewn {

namespace {

Id levelOf(const Project &p, Id level) { return level && p.level(level) ? level : (p.levels().empty() ? 0 : p.levels().front().id); }

void coverLevel(const Project &p, Id level, KeyPlan &k)
{
    for (const Room &r : p.rooms())
        if (r.level == level && r.boundary.size() >= 3)
            k.covered.push_back(r.boundary);
}

} // namespace

KeyPlan keyPlanFor(const Project &p, const LayoutSheet &sheet)
{
    KeyPlan k;
    double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
    for (const Room &r : p.rooms()) {
        if (r.boundary.size() < 3)
            continue;
        k.outline.push_back(r.boundary);
        for (Vec2 v : r.boundary) {
            x0 = std::min(x0, v.x), y0 = std::min(y0, v.y);
            x1 = std::max(x1, v.x), y1 = std::max(y1, v.y);
        }
    }
    if (k.outline.empty())
        return k;
    for (const LayoutView &v : sheet.views) {
        switch (v.kind) {
        case LayoutViewKind::Plan:
        case LayoutViewKind::Framing:
        case LayoutViewKind::Plumbing:
        case LayoutViewKind::Hvac:
        case LayoutViewKind::Electrical: coverLevel(p, levelOf(p, v.level), k); break;
        case LayoutViewKind::Site:
        case LayoutViewKind::Foundation:
        case LayoutViewKind::Picture3D:
        case LayoutViewKind::JobTitle: k.whole = true; break;
        case LayoutViewKind::Elevation: {
            // The side the elevation looks at, a little outside the house.
            const QString f = v.arg.toUpper();
            const double g = std::max(x1 - x0, y1 - y0) * 0.06;
            if (f == QLatin1String("N"))
                k.marks.push_back({{x0, y1 + g}, {x1, y1 + g}});
            else if (f == QLatin1String("E"))
                k.marks.push_back({{x1 + g, y0}, {x1 + g, y1}});
            else if (f == QLatin1String("W"))
                k.marks.push_back({{x0 - g, y0}, {x0 - g, y1}});
            else
                k.marks.push_back({{x0, y0 - g}, {x1, y0 - g}});
            break;
        }
        case LayoutViewKind::Section: {
            const SectionCut cut = defaultSectionCut(p);
            if (cut.valid())
                k.marks.push_back({cut.a, cut.b});
            break;
        }
        case LayoutViewKind::WallSection: {
            const std::vector<WallSectionType> types = wallSectionTypes(p);
            const auto it = std::find_if(types.begin(), types.end(), [&](const WallSectionType &t) { return t.key == v.arg; });
            const WallSectionType *t = it != types.end() ? &*it : (v.arg.isEmpty() && !types.empty() ? &types.front() : nullptr);
            if (t) {
                const Vec2 look = t->look.normalized();
                const double len = std::max(x1 - x0, y1 - y0) * 0.12;
                k.marks.push_back({t->markAt - look * len, t->markAt + look * len});
            }
            break;
        }
        case LayoutViewKind::Interior: {
            const auto all = interiorElevations(p);
            const int i = v.arg.toInt();
            if (i >= 0 && i < int(all.size()))
                if (const Room *r = p.room(all[size_t(i)].room); r && r->boundary.size() >= 3)
                    if (std::find(k.covered.begin(), k.covered.end(), r->boundary) == k.covered.end())
                        k.covered.push_back(r->boundary);
            break;
        }
        case LayoutViewKind::WallFraming: {
            const auto all = wallFramingElevations(p);
            const int i = v.arg.toInt();
            if (i >= 0 && i < int(all.size()))
                if (const Wall *w = p.wall(all[size_t(i)].wall))
                    k.marks.push_back({w->start, w->end});
            break;
        }
        default: break;
        }
    }
    return k;
}

} // namespace hewn
