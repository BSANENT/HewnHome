#include "validate.h"

#include <cmath>
#include <set>

namespace hewn {
namespace {

bool finite(Vec2 v) { return std::isfinite(v.x) && std::isfinite(v.y); }
bool finite(const Polygon &poly)
{
    for (const Vec2 &v : poly)
        if (!finite(v))
            return false;
    return true;
}

} // namespace

QStringList validateProject(const Project &p)
{
    QStringList bad;
    auto fail = [&](const QString &what) { bad << what; };

    std::set<Id> levels, layers, ids;
    for (const Level &l : p.levels())
        levels.insert(l.id);
    for (const Layer &l : p.layers())
        layers.insert(l.id);
    if (p.levels().empty())
        fail(QStringLiteral("no floors"));
    if (!levels.count(p.activeLevel()))
        fail(QStringLiteral("active floor %1 does not exist").arg(p.activeLevel()));
    for (size_t i = 1; i < p.levels().size(); ++i)
        if (p.levels()[i].elevation < p.levels()[i - 1].elevation)
            fail(QStringLiteral("floors out of order: %1 below %2").arg(p.levels()[i].name, p.levels()[i - 1].name));

    Project copy = p;
    const Id next = copy.nextId();
    auto checkId = [&](Id id, const char *kind) {
        if (id == 0)
            fail(QStringLiteral("%1 with id 0").arg(QLatin1String(kind)));
        else if (!ids.insert(id).second)
            fail(QStringLiteral("%1 %2: id used twice").arg(QLatin1String(kind)).arg(id));
        else if (id >= next)
            fail(QStringLiteral("%1 %2: id not below the next id %3").arg(QLatin1String(kind)).arg(id).arg(next));
    };
    auto checkLevel = [&](Id level, const char *kind, Id id) {
        if (!levels.count(level))
            fail(QStringLiteral("%1 %2 is on floor %3, which does not exist").arg(QLatin1String(kind)).arg(id).arg(level));
    };
    auto checkLayer = [&](Id layer, const char *kind, Id id) {
        if (!layers.count(layer))
            fail(QStringLiteral("%1 %2 is on layer %3, which does not exist").arg(QLatin1String(kind)).arg(id).arg(layer));
    };

    for (const Level &l : p.levels()) {
        checkId(l.id, "floor");
        if (!std::isfinite(l.elevation) || !std::isfinite(l.height) || l.height <= 0)
            fail(QStringLiteral("floor %1 has a bad height").arg(l.name));
    }
    for (const Layer &l : p.layers())
        checkId(l.id, "layer");

    for (const Wall &w : p.walls()) {
        checkId(w.id, "wall");
        checkLevel(w.level, "wall", w.id);
        checkLayer(w.layer, "wall", w.id);
        if (!finite(w.start) || !finite(w.end))
            fail(QStringLiteral("wall %1 has a point that is not a number").arg(w.id));
        else if (w.length() < 1)
            fail(QStringLiteral("wall %1 has no length").arg(w.id));
        if (!(w.thickness > 0) || !(w.height > 0))
            fail(QStringLiteral("wall %1 has no thickness or height").arg(w.id));
    }
    for (const Opening &o : p.openings()) {
        checkId(o.id, "opening");
        checkLayer(o.layer, "opening", o.id);
        const Wall *w = p.wall(o.wallId);
        if (!w) {
            fail(QStringLiteral("opening %1 is in wall %2, which does not exist").arg(o.id).arg(o.wallId));
            continue;
        }
        if (!(o.width > 0) || !(o.height > 0) || !std::isfinite(o.offset) || o.sill < 0)
            fail(QStringLiteral("opening %1 has a bad size").arg(o.id));
        const double tol = 1.0;  // a millimetre
        if (o.offset - o.width / 2 < -tol || o.offset + o.width / 2 > w->length() + tol)
            fail(QStringLiteral("opening %1 (%2 wide at %3) runs past the ends of wall %4 (%5 long)")
                     .arg(o.id).arg(o.width).arg(o.offset).arg(w->id).arg(w->length()));
    }
    for (const Room &r : p.rooms()) {
        checkId(r.id, "room");
        checkLevel(r.level, "room", r.id);
        checkLayer(r.layer, "room", r.id);
        if (r.boundary.size() < 3)
            fail(QStringLiteral("room %1 (%2) has fewer than three corners").arg(r.id).arg(r.name));
        else if (!finite(r.boundary))
            fail(QStringLiteral("room %1 (%2) has a corner that is not a number").arg(r.id).arg(r.name));
        else if (!(std::abs(r.area()) > 1))
            fail(QStringLiteral("room %1 (%2) has no area").arg(r.id).arg(r.name));
    }
    for (const Stair &s : p.stairs()) {
        checkId(s.id, "stair");
        checkLevel(s.level, "stair", s.id);
        checkLayer(s.layer, "stair", s.id);
        if (!finite(s.start) || !finite(s.direction) || std::abs(s.direction.length() - 1) > 1e-3)
            fail(QStringLiteral("stair %1 has a bad position or direction").arg(s.id));
        if (!(s.width > 0))
            fail(QStringLiteral("stair %1 has no width").arg(s.id));
    }
    for (const Fixture &f : p.fixtures()) {
        checkId(f.id, "fixture");
        checkLevel(f.level, "fixture", f.id);
        checkLayer(f.layer, "fixture", f.id);
        if (!finite(f.position) || !finite(f.facing) || !(f.width > 0) || !(f.depth > 0))
            fail(QStringLiteral("fixture %1 has a bad position or size").arg(f.id));
    }
    for (const Deck &d : p.decks()) {
        checkId(d.id, "deck");
        checkLevel(d.level, "deck", d.id);
        checkLayer(d.layer, "deck", d.id);
        if (d.boundary.size() < 3 || !finite(d.boundary))
            fail(QStringLiteral("deck %1 has a bad outline").arg(d.id));
    }
    for (const Annotation &a : p.annotations()) {
        checkId(a.id, "annotation");
        checkLevel(a.level, "annotation", a.id);
        checkLayer(a.layer, "annotation", a.id);
        if (!finite(a.start) || !finite(a.end) || !std::isfinite(a.offset))
            fail(QStringLiteral("annotation %1 has a point that is not a number").arg(a.id));
    }
    return bad;
}

} // namespace hewn
