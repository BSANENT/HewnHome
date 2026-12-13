#include "landscape.h"

#include "fixtures.h"
#include "materials.h"
#include "mesh.h"
#include "site.h"
#include "units.h"

#include <QObject>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

namespace hewn {

namespace {
constexpr double kFt = 304.8;

double segDistance(Vec2 p, Vec2 a, Vec2 b)
{
    const Vec2 ab = b - a;
    const double l2 = dot(ab, ab);
    const double t = l2 > 0 ? std::clamp(dot(p - a, ab) / l2, 0.0, 1.0) : 0.0;
    return distance(p, a + ab * t);
}

double polygonDistance(const Polygon &poly, Vec2 p)
{
    double best = 1e300;
    for (size_t i = 0; i < poly.size(); ++i)
        best = std::min(best, segDistance(p, poly[i], poly[(i + 1) % poly.size()]));
    return best;
}

Vec2 outwardOf(const Polygon &poly, size_t i)
{
    const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
    Vec2 n = (b - a).normalized().perpendicular();
    if (containsPoint(poly, (a + b) * 0.5 + n * 10.0))
        n = n * -1.0;
    return n;
}

// Paving on the site: drawn flatwork and the automatic driveway.
std::vector<Polygon> paving(const Project &p, const SitePlan &plan)
{
    std::vector<Polygon> out;
    if (plan.driveway.size() >= 3)
        out.push_back(plan.driveway);
    for (const SitePlan::Flat &f : plan.flatwork)
        out.push_back(f.outline);
    for (const Polygon &d : plan.decks)
        out.push_back(d);
    (void)p;
    return out;
}

bool clearOf(const std::vector<Polygon> &areas, Vec2 at, double gap)
{
    for (const Polygon &a : areas)
        if (containsPoint(a, at) || polygonDistance(a, at) < gap)
            return false;
    return true;
}

bool inLot(const SitePlan &plan, Vec2 at, double gap)
{
    return plan.lot.size() < 3 || (containsPoint(plan.lot, at) && polygonDistance(plan.lot, at) >= gap);
}

// Door centres on the ground floor's outside walls, with which way is out.
struct OutsideDoor {
    Vec2 at, out, along;
    double width = 0;
    bool garage = false, street = false;
    Id wall = 0;
    double thickness = 0;
};
std::vector<OutsideDoor> outsideDoors(const Project &p, const Polygon &footprint)
{
    std::vector<OutsideDoor> out;
    if (p.levels().empty())
        return out;
    const Id ground = p.levels().front().id;
    for (const Opening &o : p.openings()) {
        if (o.kind != OpeningKind::Door)
            continue;
        const Wall *w = p.wall(o.wallId);
        if (!w || w->level != ground || w->kind != WallKind::Exterior)
            continue;
        const Vec2 dir = (w->end - w->start).normalized();
        const Vec2 mid = w->start + dir * o.offset;
        Vec2 n = dir.perpendicular();
        if (containsPoint(footprint, mid + n * w->thickness))
            n = n * -1.0;
        out.push_back({mid, n, dir, o.width, o.doorStyle == DoorStyle::Garage, n.y < -0.7, w->id, w->thickness});
    }
    return out;
}
} // namespace

QString landscapeKindName(LandscapeKind k)
{
    switch (k) {
    case LandscapeKind::ShadeTree: return QObject::tr("Shade tree");
    case LandscapeKind::OrnamentalTree: return QObject::tr("Ornamental tree");
    case LandscapeKind::Evergreen: return QObject::tr("Evergreen tree");
    case LandscapeKind::Shrub: return QObject::tr("Shrub");
    case LandscapeKind::Perennial: return QObject::tr("Perennial");
    case LandscapeKind::Groundcover: return QObject::tr("Groundcover");
    case LandscapeKind::PathLight: return QObject::tr("Path light");
    case LandscapeKind::Uplight: return QObject::tr("Uplight");
    case LandscapeKind::PostLight: return QObject::tr("Post light");
    }
    return {};
}

bool isLandscapeLight(LandscapeKind k)
{
    return k == LandscapeKind::PathLight || k == LandscapeKind::Uplight || k == LandscapeKind::PostLight;
}

bool isTree(LandscapeKind k)
{
    return k == LandscapeKind::ShadeTree || k == LandscapeKind::OrnamentalTree || k == LandscapeKind::Evergreen;
}

const std::vector<PlantChoice> &plantChoices(LandscapeKind k)
{
    // Hardy, mostly drought-tolerant choices common across much of the US; the
    // landscape designer or nursery confirms them for the zone.
    static const std::map<LandscapeKind, std::vector<PlantChoice>> table = {
        {LandscapeKind::ShadeTree,
         {{QStringLiteral("Autumn Blaze maple (Acer x freemanii)"), 40 * kFt, QStringLiteral("2\" cal.")},
          {QStringLiteral("Swamp white oak (Quercus bicolor)"), 45 * kFt, QStringLiteral("2\" cal.")},
          {QStringLiteral("Honeylocust (Gleditsia triacanthos inermis)"), 35 * kFt, QStringLiteral("2\" cal.")},
          {QStringLiteral("Hackberry (Celtis occidentalis)"), 40 * kFt, QStringLiteral("2\" cal.")},
          {QStringLiteral("Linden (Tilia cordata)"), 30 * kFt, QStringLiteral("2\" cal.")}}},
        {LandscapeKind::OrnamentalTree,
         {{QStringLiteral("Serviceberry (Amelanchier x grandiflora)"), 15 * kFt, QStringLiteral("6' ht.")},
          {QStringLiteral("Redbud (Cercis canadensis)"), 20 * kFt, QStringLiteral("1.5\" cal.")},
          {QStringLiteral("Crabapple (Malus 'Prairifire')"), 18 * kFt, QStringLiteral("1.5\" cal.")},
          {QStringLiteral("Japanese tree lilac (Syringa reticulata)"), 15 * kFt, QStringLiteral("1.5\" cal.")}}},
        {LandscapeKind::Evergreen,
         {{QStringLiteral("Colorado spruce (Picea pungens)"), 15 * kFt, QStringLiteral("6' ht.")},
          {QStringLiteral("Austrian pine (Pinus nigra)"), 20 * kFt, QStringLiteral("6' ht.")},
          {QStringLiteral("Rocky Mountain juniper (Juniperus scopulorum)"), 10 * kFt, QStringLiteral("5' ht.")},
          {QStringLiteral("Arborvitae (Thuja occidentalis)"), 4 * kFt, QStringLiteral("5' ht.")}}},
        {LandscapeKind::Shrub,
         {{QStringLiteral("Boxwood (Buxus 'Green Velvet')"), 3 * kFt, QStringLiteral("5 gal")},
          {QStringLiteral("Potentilla (Dasiphora fruticosa)"), 3 * kFt, QStringLiteral("5 gal")},
          {QStringLiteral("Dwarf lilac (Syringa 'Miss Kim')"), 5 * kFt, QStringLiteral("5 gal")},
          {QStringLiteral("Hydrangea (Hydrangea paniculata)"), 5 * kFt, QStringLiteral("5 gal")},
          {QStringLiteral("Dwarf ninebark (Physocarpus 'Little Devil')"), 3 * kFt, QStringLiteral("5 gal")}}},
        {LandscapeKind::Perennial,
         {{QStringLiteral("Catmint (Nepeta x faassenii)"), 2 * kFt, QStringLiteral("1 gal")},
          {QStringLiteral("Daylily (Hemerocallis 'Stella de Oro')"), 1.5 * kFt, QStringLiteral("1 gal")},
          {QStringLiteral("Feather reed grass (Calamagrostis 'Karl Foerster')"), 2 * kFt, QStringLiteral("1 gal")},
          {QStringLiteral("Russian sage (Perovskia atriplicifolia)"), 3 * kFt, QStringLiteral("1 gal")}}},
        {LandscapeKind::Groundcover,
         {{QStringLiteral("Creeping thyme (Thymus serpyllum)"), 1.5 * kFt, QStringLiteral("4\" pot")},
          {QStringLiteral("Sedum (Sedum spurium)"), 1.5 * kFt, QStringLiteral("4\" pot")}}},
        {LandscapeKind::PathLight, {{QStringLiteral("Path light, LED 3 W, 12 V"), 0, QStringLiteral("18\" ht.")}}},
        {LandscapeKind::Uplight, {{QStringLiteral("Uplight, LED 5 W, 12 V"), 0, QStringLiteral("in-grade")}}},
        {LandscapeKind::PostLight, {{QStringLiteral("Post light, LED, 120 V"), 0, QStringLiteral("7' post")}}},
    };
    static const std::vector<PlantChoice> none;
    auto it = table.find(k);
    return it != table.end() ? it->second : none;
}

const PlantChoice *plantChoice(LandscapeKind k, const QString &name)
{
    for (const PlantChoice &c : plantChoices(k))
        if (c.name == name)
            return &c;
    return nullptr;
}

QString landscapeName(const LandscapeItem &it)
{
    if (!it.name.trimmed().isEmpty())
        return it.name.trimmed();
    const auto &c = plantChoices(it.kind);
    return c.empty() ? landscapeKindName(it.kind) : c.front().name;
}

double landscapeSpread(const LandscapeItem &it)
{
    if (isLandscapeLight(it.kind))
        return units::inches(it.kind == LandscapeKind::PostLight ? 24 : 16);
    if (it.spread > 0)
        return it.spread;
    if (const PlantChoice *c = plantChoice(it.kind, landscapeName(it)); c && c->spread > 0)
        return c->spread;
    const auto &c = plantChoices(it.kind);
    return c.empty() ? 3 * kFt : c.front().spread;
}

QString landscapeKey(const LandscapeItem &it)
{
    if (isLandscapeLight(it.kind))
        return it.kind == LandscapeKind::PathLight ? QStringLiteral("PL") : it.kind == LandscapeKind::Uplight ? QStringLiteral("UL") : QStringLiteral("LP");
    QString common = landscapeName(it);
    if (const int b = common.indexOf('('); b > 0)
        common = common.left(b);
    common.remove('\'');
    const QStringList words = common.split(QRegularExpression(QStringLiteral("[\\s-]+")), Qt::SkipEmptyParts);
    QString key;
    for (const QString &w : words)
        if (!w.isEmpty() && w[0].isLetter())
            key += w[0].toUpper();
    if (key.size() == 1 && !words.isEmpty() && words.front().size() > 1)
        key += words.front()[1].toUpper();
    return key.left(3);
}

LandscapeItem *landscapeItem(Project &p, Id id)
{
    for (LandscapeItem &it : p.site.landscape)
        if (it.id == id)
            return &it;
    return nullptr;
}

const LandscapeItem *landscapeItem(const Project &p, Id id)
{
    for (const LandscapeItem &it : p.site.landscape)
        if (it.id == id)
            return &it;
    return nullptr;
}

Id addLandscapeItem(Project &p, LandscapeKind kind, Vec2 at, const QString &name)
{
    LandscapeItem it;
    it.id = p.nextId();
    it.kind = kind;
    it.at = at;
    it.name = name;
    p.site.landscape.push_back(it);
    return it.id;
}

bool removeLandscapeItem(Project &p, Id id)
{
    auto &v = p.site.landscape;
    const auto before = v.size();
    v.erase(std::remove_if(v.begin(), v.end(), [id](const LandscapeItem &it) { return it.id == id; }), v.end());
    return v.size() != before;
}

Id hitLandscape(const Project &p, Vec2 at, double tolerance)
{
    Id best = 0;
    double bestSize = 1e300;
    for (const LandscapeItem &it : p.site.landscape) {
        const double r = landscapeSpread(it) / 2;
        // Big canopies only count near their middle or edge, so what's under them stays pickable.
        const double d = distance(at, it.at);
        const bool hit = isTree(it.kind) ? (d < std::max(tolerance, r * 0.35) || std::abs(d - r) < tolerance) : d < r + tolerance;
        if (hit && r < bestSize)
            bestSize = r, best = it.id;
    }
    return best;
}

int autoPlanting(Project &p)
{
    auto &items = p.site.landscape;
    items.erase(std::remove_if(items.begin(), items.end(), [](const LandscapeItem &it) { return it.autoPlaced && !isLandscapeLight(it.kind); }),
                items.end());
    const SitePlan plan = sitePlan(p);
    if (plan.empty())
        return 0;
    const Polygon &fp = plan.footprint;
    const std::vector<Polygon> paved = paving(p, plan);
    const std::vector<OutsideDoor> doors = outsideDoors(p, fp);
    int placed = 0;
    auto add = [&](LandscapeKind k, Vec2 at, int choice = 0) {
        const auto &c = plantChoices(k);
        Id id = addLandscapeItem(p, k, at, c.empty() ? QString() : c[size_t(std::min<int>(choice, int(c.size()) - 1))].name);
        landscapeItem(p, id)->autoPlaced = true;
        ++placed;
    };
    // Foundation shrubs along the walls that face the street.
    double frontY = 1e300, leftX = 1e300, rightX = -1e300;
    for (size_t i = 0; i < fp.size(); ++i) {
        const Vec2 a = fp[i], b = fp[(i + 1) % fp.size()];
        const Vec2 n = outwardOf(fp, i);
        frontY = std::min({frontY, a.y, b.y});
        leftX = std::min({leftX, a.x, b.x});
        rightX = std::max({rightX, a.x, b.x});
        if (n.y > -0.7 || distance(a, b) < 5 * kFt)
            continue;
        const Vec2 d = (b - a).normalized();
        const double len = distance(a, b);
        const double spacing = 4 * kFt;
        const int count = int((len - 3 * kFt) / spacing) + 1;
        const double start = (len - (count - 1) * spacing) / 2;
        for (int k = 0; k < count; ++k) {
            const Vec2 on = a + d * (start + k * spacing);
            const Vec2 at = on + n * (3 * kFt);
            bool blocked = false;
            for (const OutsideDoor &door : doors)
                if (segDistance(on, door.at - door.along * (door.width / 2 + 2 * kFt), door.at + door.along * (door.width / 2 + 2 * kFt)) <
                    door.thickness)
                    blocked = true;
            if (blocked || !clearOf(paved, at, 1.5 * kFt) || !inLot(plan, at, 1 * kFt) || polygonDistance(fp, at) < 2 * kFt)
                continue;
            add(LandscapeKind::Shrub, at, k % 3 == 1 ? 1 : 0);  // boxwood with potentilla between
        }
    }
    // An ornamental tree off each front corner.
    for (const Vec2 corner : {Vec2{leftX, frontY}, Vec2{rightX, frontY}}) {
        // The footprint point nearest that corner of its bounds.
        Vec2 c = fp.front();
        for (Vec2 v : fp)
            if (distance(v, corner) < distance(c, corner))
                c = v;
        const double side = corner.x == leftX ? -1.0 : 1.0;
        // Out on the diagonal, or straight forward of the corner and a little in when the side yard is narrow.
        for (const Vec2 at : {c + Vec2{side, -1.0}.normalized() * (9 * kFt), c + Vec2{-side * 3 * kFt, -9 * kFt}, c + Vec2{-side * 6 * kFt, -8 * kFt}})
            if (clearOf(paved, at, 4 * kFt) && inLot(plan, at, 3 * kFt) && polygonDistance(fp, at) > 6 * kFt) {
                add(LandscapeKind::OrnamentalTree, at);
                break;
            }
    }
    // A shade tree in the wider stretch of the front yard, 20' or more from the house.
    if (!plan.edges.empty()) {
        double lotFront = 1e300, lotLeft = 1e300, lotRight = -1e300;
        for (Vec2 v : plan.lot)
            lotFront = std::min(lotFront, v.y), lotLeft = std::min(lotLeft, v.x), lotRight = std::max(lotRight, v.x);
        const double yardDepth = frontY - lotFront;
        // A shade tree 20' or more off the house where the yard is deep enough; else an ornamental tree.
        const bool deep = yardDepth >= 32 * kFt;
        if (yardDepth > 18 * kFt) {
            const double y = deep ? frontY - std::min(std::max(20 * kFt, yardDepth * 0.6), yardDepth - 10 * kFt)
                                  : frontY - std::min(std::max(12 * kFt, yardDepth * 0.6), yardDepth - 6 * kFt);
            double bestLen = 0, bestMid = 0, runStart = 0;
            bool inRun = false;
            const double step = 1 * kFt;
            for (double x = lotLeft + 5 * kFt; x <= lotRight - 5 * kFt + 1; x += step) {
                const bool ok = clearOf(paved, {x, y}, 8 * kFt) && inLot(plan, {x, y}, 5 * kFt);
                if (ok && !inRun)
                    runStart = x, inRun = true;
                if ((!ok || x + step > lotRight - 5 * kFt + 1) && inRun) {
                    const double end = ok ? x : x - step;
                    if (end - runStart > bestLen)
                        bestLen = end - runStart, bestMid = (runStart + end) / 2;
                    inRun = false;
                }
            }
            if (bestLen >= 4 * kFt)
                add(deep ? LandscapeKind::ShadeTree : LandscapeKind::OrnamentalTree, {bestMid, y}, deep ? 0 : 1);
        }
    }
    return placed;
}

ExteriorLighting autoExteriorLighting(Project &p)
{
    ExteriorLighting out;
    auto &items = p.site.landscape;
    items.erase(std::remove_if(items.begin(), items.end(), [](const LandscapeItem &it) { return it.autoPlaced && isLandscapeLight(it.kind); }),
                items.end());
    const SitePlan plan = sitePlan(p);
    if (plan.empty() || p.levels().empty())
        return out;
    const Polygon &fp = plan.footprint;
    const Id ground = p.levels().front().id;
    // Replace the wall lights already outside the house on the ground floor.
    std::vector<Id> outside;
    for (const Fixture &f : p.fixtures())
        if (f.level == ground && f.kind == FixtureKind::WallLight && !containsPoint(fp, f.position))
            outside.push_back(f.id);
    for (Id id : outside)
        p.removeFixture(id);
    const std::vector<OutsideDoor> doors = outsideDoors(p, fp);
    // The entry: the widest non-garage door facing the street.
    int entry = -1;
    for (size_t i = 0; i < doors.size(); ++i)
        if (!doors[i].garage && doors[i].street && (entry < 0 || doors[i].width > doors[size_t(entry)].width))
            entry = int(i);
    std::vector<Vec2> placed;
    auto wallLight = [&](const OutsideDoor &d, double side) {
        const FixtureSpec &spec = fixtureSpec(FixtureKind::WallLight);
        const double off = d.width / 2 + units::inches(d.garage ? 18 : 10);
        const Vec2 at = d.at + d.along * (side * off) + d.out * (d.thickness / 2 + spec.depth / 2);
        for (Vec2 q : placed)
            if (distance(q, at) < 2 * kFt)
                return;  // between two garage doors: one light serves both
        // Stay on the wall: not past its ends.
        if (const Wall *w = p.wall(d.wall)) {
            const double t = dot(at - w->start, d.along);
            if (t < units::inches(6) || t > w->length() - units::inches(6))
                return;
        }
        Fixture f = p.makeFixture(FixtureKind::WallLight, at, d.out);
        f.level = ground;
        f.elevation = units::inches(d.garage ? 84 : 66);
        p.addFixture(f);
        placed.push_back(at);
        ++out.wallLights;
    };
    for (size_t i = 0; i < doors.size(); ++i) {
        const OutsideDoor &d = doors[i];
        if (int(i) == entry || d.garage) {
            wallLight(d, -1);
            wallLight(d, 1);
        } else {
            wallLight(d, 1);
        }
    }
    // Path lights along walks, staggered side to side every 8', and a post light at the street end.
    auto addLight = [&](LandscapeKind k, Vec2 at) {
        const Id id = addLandscapeItem(p, k, at, plantChoices(k).front().name);
        landscapeItem(p, id)->autoPlaced = true;
    };
    bool post = false;
    for (const Deck &dk : p.decks()) {
        if (dk.kind != OutdoorKind::Walkway || dk.boundary.size() < 3)
            continue;
        const Polygon &w = dk.boundary;
        // The two longest edges are the walk's sides.
        std::vector<size_t> order(w.size());
        for (size_t i = 0; i < w.size(); ++i)
            order[i] = i;
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            return distance(w[a], w[(a + 1) % w.size()]) > distance(w[b], w[(b + 1) % w.size()]);
        });
        for (int s = 0; s < 2 && s < int(order.size()); ++s) {
            const size_t i = order[size_t(s)];
            const Vec2 a = w[i], b = w[(i + 1) % w.size()];
            if (distance(a, b) < 6 * kFt)
                continue;
            const Vec2 n = outwardOf(w, i), d = (b - a).normalized();
            for (double t = 4 * kFt + s * 4 * kFt; t < distance(a, b) - 2 * kFt; t += 8 * kFt) {
                const Vec2 at = a + d * t + n * (1 * kFt);
                if (polygonDistance(fp, at) < 3 * kFt || !inLot(plan, at, 0.5 * kFt))
                    continue;
                addLight(LandscapeKind::PathLight, at);
                ++out.pathLights;
            }
        }
        if (!post) {
            // The walk's far end from the house.
            Vec2 far = w.front();
            for (Vec2 v : w)
                if (polygonDistance(fp, v) > polygonDistance(fp, far))
                    far = v;
            // Beside the walk, 2' back from its end.
            const Vec2 axis = (w[(order[0] + 1) % w.size()] - w[order[0]]).normalized();
            const Vec2 v = far - centroid(w);
            const Vec2 along = axis * (dot(v, axis) >= 0 ? 1.0 : -1.0);
            const Vec2 side = (v - along * dot(v, along)).normalized();
            const Vec2 at = far + side * (1.5 * kFt) - along * (2 * kFt);
            if (inLot(plan, at, 0.5 * kFt) || plan.lot.size() < 3) {
                addLight(LandscapeKind::PostLight, at);
                ++out.postLights;
                post = true;
            }
        }
    }
    // Uplights under the trees.
    std::vector<Vec2> trees;
    for (const LandscapeItem &it : items)
        if (isTree(it.kind) && it.kind != LandscapeKind::Evergreen)
            trees.push_back(it.at);
    for (Vec2 t : trees) {
        addLight(LandscapeKind::Uplight, t + Vec2{0, -2.5 * kFt});
    }
    return out;
}

std::vector<PlantRow> plantSchedule(const Project &p)
{
    std::vector<PlantRow> rows;
    for (const LandscapeItem &it : p.site.landscape) {
        const QString name = landscapeName(it);
        auto row = std::find_if(rows.begin(), rows.end(), [&](const PlantRow &r) { return r.kind == it.kind && r.name == name; });
        if (row == rows.end()) {
            PlantRow r;
            r.kind = it.kind;
            r.name = name;
            r.key = landscapeKey(it);
            r.spread = isLandscapeLight(it.kind) ? 0 : landscapeSpread(it);
            const PlantChoice *c = plantChoice(it.kind, name);
            r.size = c ? c->size : QString();
            rows.push_back(r);
            row = rows.end() - 1;
        }
        ++row->count;
    }
    std::stable_sort(rows.begin(), rows.end(), [](const PlantRow &a, const PlantRow &b) { return int(a.kind) < int(b.kind); });
    // Keys unique: a number after any that repeat.
    std::map<QString, int> seen;
    for (PlantRow &r : rows) {
        const int n = ++seen[r.key];
        if (n > 1)
            r.key += QString::number(n);
    }
    return rows;
}

QStringList landscapeNotes(const Project &p)
{
    QStringList notes;
    bool plants = false, lights = false;
    for (const LandscapeItem &it : p.site.landscape)
        (isLandscapeLight(it.kind) ? lights : plants) = true;
    if (plants) {
        notes << QObject::tr("Plants shown at mature spread. Confirm species and hardiness for the zone with the nursery.");
        notes << QObject::tr("Keep shrubs 3' and trees 8' or more from the foundation; mulch beds 3\" deep with landscape fabric under rock.");
        notes << QObject::tr("Call 811 to locate utilities before digging.");
    }
    if (lights)
        notes << QObject::tr("Landscape lights on a 12 V transformer with photocell and timer, wired to an exterior GFCI outlet. "
                             "Post light on its own 120 V circuit in conduit, 18\" deep (NEC 300.5).");
    return notes;
}

void addLandscapeMesh(const Project &p, Mesh &mesh)
{
    double z0 = mesh.groundZ;  // each plant sits on the ground where it is (see below)
    auto tri = [&](Vec3 a, Vec3 b, Vec3 c, Surface s, unsigned color) {
        const Vec3 n = normalize(cross(b - a, c - a));
        mesh.triangles.push_back({{a, b, c}, n, s, color});
    };
    // A ring of `sides` points at height z and radius r.
    auto ring = [](Vec2 c, double r, double z, int sides, double turn = 0) {
        std::vector<Vec3> out;
        for (int k = 0; k < sides; ++k) {
            const double a = turn + k * 2 * std::numbers::pi / sides;
            out.push_back({c.x + r * std::cos(a), c.y + r * std::sin(a), z});
        }
        return out;
    };
    // Sides between two rings (counter-clockwise seen from above), facing out.
    auto band = [&](const std::vector<Vec3> &lo, const std::vector<Vec3> &hi, Surface s, unsigned color) {
        const size_t n = lo.size();
        for (size_t k = 0; k < n; ++k) {
            const size_t j = (k + 1) % n;
            tri(lo[k], lo[j], hi[j], s, color);
            tri(lo[k], hi[j], hi[k], s, color);
        }
    };
    auto cap = [&](const std::vector<Vec3> &r, Vec3 tip, Surface s, unsigned color, bool up) {
        const size_t n = r.size();
        for (size_t k = 0; k < n; ++k) {
            const size_t j = (k + 1) % n;
            up ? tri(r[k], r[j], tip, s, color) : tri(r[j], r[k], tip, s, color);
        }
    };
    // A rounded crown: rings of a squashed sphere.
    auto crown = [&](Vec2 c, double r, double zMid, double halfHeight, unsigned color, int sides = 10) {
        const int stacks = 5;
        std::vector<std::vector<Vec3>> rings;
        for (int i = 1; i < stacks; ++i) {
            const double phi = -std::numbers::pi / 2 + i * std::numbers::pi / stacks;
            rings.push_back(ring(c, r * std::cos(phi), zMid + halfHeight * std::sin(phi), sides, i * 0.3));
        }
        for (size_t i = 0; i + 1 < rings.size(); ++i)
            band(rings[i], rings[i + 1], Surface::Furniture, color);
        cap(rings.front(), {c.x, c.y, zMid - halfHeight}, Surface::Furniture, color, false);
        cap(rings.back(), {c.x, c.y, zMid + halfHeight}, Surface::Furniture, color, true);
    };
    const unsigned bark = 0x5b4636, leaf = 0x4f7a3a, dark = 0x2f5a3a, light = 0x7aa35a, metal = 0x2b2b2b, lamp = 0xf2d27a;
    for (const LandscapeItem &it : p.site.landscape) {
        const double r = landscapeSpread(it) / 2;
        const Vec2 c = it.at;
        z0 = mesh.groundAt(c);
        switch (it.kind) {
        case LandscapeKind::ShadeTree:
        case LandscapeKind::OrnamentalTree: {
            const double height = it.kind == LandscapeKind::ShadeTree ? std::max(r * 1.6, 3000.0) : std::max(r * 1.4, 2500.0);
            const double trunkTop = z0 + height * 0.38, trunkR = it.kind == LandscapeKind::ShadeTree ? 160.0 : 90.0;
            band(ring(c, trunkR, z0, 6), ring(c, trunkR * 0.7, trunkTop + r * 0.3, 6), Surface::Lumber, bark);
            crown(c, r * 0.95, trunkTop + (height - (trunkTop - z0)) * 0.5, (height - (trunkTop - z0)) * 0.55, it.kind == LandscapeKind::ShadeTree ? leaf : light);
            break;
        }
        case LandscapeKind::Evergreen: {
            const double height = std::max(r * 2.6, 2500.0);
            band(ring(c, 110, z0, 6), ring(c, 90, z0 + height * 0.15, 6), Surface::Lumber, bark);
            const auto base = ring(c, r, z0 + height * 0.12, 10);
            cap(base, {c.x, c.y, z0 + height}, Surface::Furniture, dark, true);
            cap(base, {c.x, c.y, z0 + height * 0.12}, Surface::Furniture, dark, false);
            break;
        }
        case LandscapeKind::Shrub:
            crown(c, r, z0 + r * 0.45, r * 0.6, leaf, 8);
            break;
        case LandscapeKind::Perennial:
        case LandscapeKind::Groundcover:
            crown(c, r, z0 + r * 0.15, r * (it.kind == LandscapeKind::Perennial ? 0.35 : 0.12), light, 8);
            break;
        case LandscapeKind::PathLight:
        case LandscapeKind::PostLight: {
            const double h = it.kind == LandscapeKind::PostLight ? 2100.0 : 460.0, w = it.kind == LandscapeKind::PostLight ? 50.0 : 20.0;
            band(ring(c, w, z0, 4, 0.785), ring(c, w, z0 + h, 4, 0.785), Surface::Railing, metal);
            const double lr = it.kind == LandscapeKind::PostLight ? 160.0 : 70.0;
            band(ring(c, lr * 0.6, z0 + h, 6), ring(c, lr, z0 + h + lr * 1.2, 6), Surface::Glass, lamp);
            cap(ring(c, lr, z0 + h + lr * 1.2, 6), {c.x, c.y, z0 + h + lr * 1.8}, Surface::Railing, metal, true);
            break;
        }
        case LandscapeKind::Uplight:
            break;  // in the ground
        }
    }
}

void addLandscapeMaterials(const Project &p, std::vector<MaterialLine> &lines)
{
    const auto rows = plantSchedule(p);
    if (rows.empty())
        return;
    const QString cat = QStringLiteral("Landscaping");
    int lowVoltage = 0;
    double mulchSqFt = 0;
    for (const PlantRow &r : rows) {
        lines.push_back({cat, QStringLiteral("%1: %2%3").arg(landscapeKindName(r.kind), r.name, r.size.isEmpty() ? QString() : QStringLiteral(", ") + r.size),
                         double(r.count), QStringLiteral("ea"), QStringLiteral("Key %1").arg(r.key)});
        if (r.kind == LandscapeKind::PathLight || r.kind == LandscapeKind::Uplight)
            lowVoltage += r.count;
        if (r.kind == LandscapeKind::Shrub || r.kind == LandscapeKind::Perennial || r.kind == LandscapeKind::Groundcover) {
            const double side = r.spread / kFt + 1;  // a bed a foot wider than the plant
            mulchSqFt += r.count * side * side;
        }
        if (isTree(r.kind))
            mulchSqFt += r.count * 28.0;  // a 6' ring
    }
    if (lowVoltage) {
        lines.push_back({cat, QStringLiteral("Low-voltage transformer, 300 W, photocell and timer"), std::ceil(lowVoltage * 5.0 / 250.0),
                         QStringLiteral("ea"), QStringLiteral("On an exterior GFCI outlet")});
        lines.push_back({cat, QStringLiteral("Low-voltage cable, 12/2 direct burial"), std::ceil(lowVoltage * 12.0 / 50.0) * 50.0,
                         QStringLiteral("lin ft"), {}});
    }
    if (mulchSqFt > 0)
        lines.push_back({cat, QStringLiteral("Shredded bark mulch, 3\" deep"), std::ceil(mulchSqFt * 0.25 / 27.0 * 1.1), QStringLiteral("cu yd"),
                         QStringLiteral("%1 sq ft of beds and tree rings").arg(std::lround(mulchSqFt))});
}

} // namespace hewn
