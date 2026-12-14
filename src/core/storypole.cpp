#include "storypole.h"
#include "terrain.h"

#include "ceiling.h"
#include "foundation.h"
#include "roof.h"
#include "units.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace hewn {

namespace {

double levelWallHeight(const Project &p, const Level &l)
{
    double h = 0;
    for (const Wall &w : p.walls())
        if (w.level == l.id && w.phase != Phase::Demolish)
            h = std::max(h, w.height);
    return h > 0 ? h : p.defaults.wallHeight;
}

} // namespace

std::vector<StoryMark> storyPole(const Project &p, const StoryPoleSettings &s)
{
    std::vector<StoryMark> marks;
    if (!s.show || p.levels().empty())
        return marks;
    const bool many = p.levels().size() > 1;
    auto add = [&](double z, const QString &label, StoryMarkKind kind) { marks.push_back({z, label, kind}); };

    if (!p.walls().empty()) {
        const FloorSystem fs = floorSystem(p);
        if (s.footing && fs.footingTop < fs.grade - 1)  // a slab's thickened edge has no footing top of its own
            add(fs.footingTop, QStringLiteral("TOP OF FOOTING"), StoryMarkKind::Footing);
        if (s.grade) {
            add(fs.grade, QStringLiteral("GRADE"), StoryMarkKind::Grade);
            // A walkout or split level: the low grade too.
            if (const GroundSlope g = houseGround(p); g.on)
                add(g.z1, hasWalkout(p) ? QStringLiteral("GRADE AT WALKOUT") : QStringLiteral("GRADE AT LOWER LEVEL"), StoryMarkKind::Grade);
        }
        if (s.foundation && std::abs(fs.wallTop) > 3)
            add(fs.wallTop, fs.slab && !fs.framed ? QStringLiteral("TOP OF SLAB") : QStringLiteral("TOP OF FOUNDATION"),
                StoryMarkKind::Foundation);
        if (s.subfloor && fs.framed && fs.wallTop < -units::inches(4))
            add(fs.wallTop + kSillThickness, QStringLiteral("TOP OF SILL"), StoryMarkKind::Subfloor);
    }

    for (const Level &l : p.levels()) {
        const QString name = l.name.toUpper();
        const double plate = levelWallHeight(p, l);
        if (s.floors)
            add(l.elevation, many ? QStringLiteral("%1 FIN. FLOOR").arg(name) : QStringLiteral("FIN. FLOOR"), StoryMarkKind::Floor);
        if (s.plates)
            add(l.elevation + plate, many ? QStringLiteral("%1 TOP PLATE").arg(name) : QStringLiteral("TOP PLATE"), StoryMarkKind::Plate);
        if (s.heads) {
            // The head heights used on this floor, most common first; at most two of each.
            std::map<long, int> windows, doors;
            for (const Opening &o : p.openings()) {
                const Wall *w = p.wall(o.wallId);
                if (!w || w->level != l.id || o.phase == Phase::Demolish)
                    continue;
                if (o.kind == OpeningKind::Door && o.doorStyle == DoorStyle::Garage)
                    continue;  // the garage door's head is its own story
                const long key = std::lround((o.sill + o.height) / units::inches(0.25));
                ++(o.kind == OpeningKind::Window ? windows : doors)[key];
            }
            auto top = [](const std::map<long, int> &counts) {
                std::vector<std::pair<int, long>> v;
                for (const auto &[k, n] : counts)
                    v.push_back({-n, k});
                std::sort(v.begin(), v.end());
                std::vector<double> out;
                for (size_t i = 0; i < v.size() && i < 2; ++i)
                    out.push_back(v[i].second * units::inches(0.25));
                return out;
            };
            const QString prefix = many ? name + QLatin1Char(' ') : QString();
            for (double h : top(windows))
                add(l.elevation + h, prefix + QStringLiteral("WINDOW HEAD"), StoryMarkKind::Head);
            for (double h : top(doors))
                add(l.elevation + h, prefix + QStringLiteral("DOOR HEAD"), StoryMarkKind::Head);
        }
        if (s.ceilings) {
            for (const Room &r : p.rooms()) {
                if (r.level != l.id)
                    continue;
                if ((r.ceiling == CeilingKind::Flat || r.ceiling == CeilingKind::Coffered) && r.ceilingHeight > 0 && std::abs(r.ceilingHeight - plate) > 3)
                    add(l.elevation + r.ceilingHeight, QStringLiteral("%1 CEILING").arg(r.name.toUpper()), StoryMarkKind::Ceiling);
                if (r.ceiling == CeilingKind::Vaulted || r.ceiling == CeilingKind::Tray) {
                    const CeilingShape c = roomCeiling(p, r);
                    if (c.high - c.low > 3)
                        add(l.elevation + c.high,
                            QStringLiteral("%1 %2").arg(r.name.toUpper(), r.ceiling == CeilingKind::Vaulted ? QStringLiteral("VAULT") : QStringLiteral("TRAY")),
                            StoryMarkKind::Ceiling);
                }
            }
        }
    }
    if (s.points)
        for (const Annotation &a : p.annotations())
            if (a.kind == AnnotationKind::Point && a.height >= 0) {
                const Level *l = p.level(a.level);
                add((l ? l->elevation : 0.0) + a.height,
                    QStringLiteral("POINT %1").arg(a.text.isEmpty() ? QStringLiteral("?") : a.text.toUpper()), StoryMarkKind::Point);
            }
    if (s.ridge && (p.roof.enabled || !p.roofPlanes.empty())) {
        const RoofModel roof = buildRoof(p);
        if (roof.valid())
            add(roof.ridgeHeight, QStringLiteral("RIDGE"), StoryMarkKind::Ridge);
    }

    std::stable_sort(marks.begin(), marks.end(), [](const StoryMark &a, const StoryMark &b) { return a.z < b.z; });
    std::vector<StoryMark> merged;
    for (const StoryMark &m : marks) {
        if (!merged.empty() && std::abs(m.z - merged.back().z) < units::inches(0.25)) {
            if (!merged.back().label.split(QStringLiteral(" / ")).contains(m.label))
                merged.back().label += QStringLiteral(" / ") + m.label;
            continue;
        }
        merged.push_back(m);
    }
    return merged;
}

QString storyPoleSummary(const Project &p, const std::vector<StoryMark> &marks)
{
    if (marks.empty())
        return {};
    return QStringLiteral("%1 marks, %2 overall").arg(marks.size()).arg(units::formatLength(marks.back().z - marks.front().z, p.unitSystem));
}

} // namespace hewn
