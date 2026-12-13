#include "foundation.h"
#include "terrain.h"

#include "materials.h"
#include "finishes.h"
#include "mesh.h"
#include "roof.h"

#include <QObject>
#include <QStringList>
#include <algorithm>
#include <cmath>

namespace hewn {

QString foundationKindName(FoundationKind kind)
{
    switch (kind) {
    case FoundationKind::Slab: return QStringLiteral("Slab floor: monolithic slab (thickened edge)");
    case FoundationKind::StemWallSlab: return QStringLiteral("Slab floor: slab on grade inside a stem wall");
    case FoundationKind::Crawlspace: return QStringLiteral("Framed floor: joists and subfloor over a crawlspace");
    case FoundationKind::Basement: return QStringLiteral("Framed floor: joists and subfloor over a basement");
    }
    return {};
}

QString floorJoistName(FloorJoist joist)
{
    switch (joist) {
    case FloorJoist::TwoBy8: return QStringLiteral("2x8");
    case FloorJoist::TwoBy10: return QStringLiteral("2x10");
    case FloorJoist::TwoBy12: return QStringLiteral("2x12");
    case FloorJoist::IJoist9_5: return QStringLiteral("9 1/2\" I-joist");
    case FloorJoist::IJoist11_875: return QStringLiteral("11 7/8\" I-joist");
    case FloorJoist::IJoist14: return QStringLiteral("14\" I-joist");
    }
    return {};
}

bool isIJoist(FloorJoist joist) { return int(joist) >= int(FloorJoist::IJoist9_5); }

double floorJoistDepth(FloorJoist joist)
{
    switch (joist) {
    case FloorJoist::TwoBy8: return units::inches(7.25);
    case FloorJoist::TwoBy10: return units::inches(9.25);
    case FloorJoist::TwoBy12: return units::inches(11.25);
    case FloorJoist::IJoist9_5: return units::inches(9.5);
    case FloorJoist::IJoist11_875: return units::inches(11.875);
    case FloorJoist::IJoist14: return units::inches(14);
    }
    return units::inches(9.25);
}

double maxJoistSpan(const FoundationSettings &f)
{
    // At 16" on centre: conservative spans for #2 lumber, and typical I-joist series.
    double at16 = kMaxJoistSpan;
    switch (f.joist) {
    case FloorJoist::TwoBy8: at16 = units::feet(11); break;
    case FloorJoist::TwoBy10: at16 = kMaxJoistSpan; break;
    case FloorJoist::TwoBy12: at16 = units::feet(16.5); break;
    case FloorJoist::IJoist9_5: at16 = units::feet(15.5); break;
    case FloorJoist::IJoist11_875: at16 = units::feet(18.5); break;
    case FloorJoist::IJoist14: at16 = units::feet(21); break;
    }
    const double s = f.joistSpacing / units::kMmPerInch;
    const double k = s <= 12.5 ? 1.1 : s <= 16.5 ? 1.0 : s <= 19.5 ? 0.93 : 0.84;
    return at16 * k;
}

QString subfloorName(double thickness)
{
    const double in = thickness / units::kMmPerInch;
    if (in > 1.0)
        return QStringLiteral("1 1/8\" T&G");
    if (in > 0.8)
        return QStringLiteral("7/8\" T&G");
    return QStringLiteral("3/4\" T&G");
}

bool isSlabFoundation(FoundationKind kind)
{
    return kind == FoundationKind::Slab || kind == FoundationKind::StemWallSlab;
}

bool hasFramedFloor(FoundationKind kind)
{
    return kind == FoundationKind::Crawlspace || kind == FoundationKind::Basement;
}

FloorSystem floorSystem(const Project &p)
{
    const FoundationSettings &f = p.foundation;
    FloorSystem s;
    switch (f.kind) {
    case FoundationKind::Slab:
        s.slab = true;
        s.grade = -f.slabAboveGrade;
        s.slabTop = 0;
        s.slabBottom = -f.slabThickness;
        s.wallTop = 0;
        // The thickened edge is the footing: it goes down past the slab by the footing thickness.
        s.footingTop = s.slabBottom;
        s.footingBottom = std::min(s.slabBottom - f.footingDepth, s.grade - f.frostDepth);
        break;
    case FoundationKind::StemWallSlab:
        s.slab = true;
        s.grade = -f.slabAboveGrade;
        s.slabTop = 0;
        s.slabBottom = -f.slabThickness;
        s.wallTop = 0;
        s.footingTop = s.wallTop - f.wallHeight;
        s.footingBottom = s.footingTop - f.footingDepth;
        break;
    case FoundationKind::Crawlspace:
    case FoundationKind::Basement:
        s.framed = true;
        s.joistTop = -f.subfloorThickness;
        s.joistBottom = s.joistTop - floorJoistDepth(f.joist);
        s.wallTop = s.joistBottom - kSillThickness;
        s.grade = s.wallTop - f.stemHeight;
        if (f.kind == FoundationKind::Crawlspace) {
            s.footingTop = s.wallTop - f.wallHeight;
            s.footingBottom = s.footingTop - f.footingDepth;
            // A tall frost wall with little of it above grade: the inside is dug out to give
            // the usual 24" under the joists (codes want 18"), but not below the footing.
            s.crawlFloor = std::clamp(s.joistBottom - kCrawlHeadroom, std::min(s.grade, s.footingTop + units::inches(4)), s.grade);
        } else {
            s.slab = true;
            s.footingTop = s.wallTop - f.basementWallHeight;
            s.footingBottom = s.footingTop - f.footingDepth;
            s.slabBottom = s.footingTop;
            s.slabTop = s.slabBottom + f.slabThickness;
            s.crawlFloor = s.slabTop;
        }
        break;
    }
    if (f.kind != FoundationKind::Crawlspace && f.kind != FoundationKind::Basement)
        s.crawlFloor = s.grade;
    return s;
}

Id foundationLevel(const Project &p)
{
    // Split levels get their own wings (see terrain.h); the main foundation is under a full storey.
    for (int pass = 0; pass < 2; ++pass)
        for (const Level &l : p.levels())
            if ((pass == 1 || !l.split) && exteriorOutline(p, l.id).size() >= 3)
                return l.id;
    return p.levels().empty() ? 0 : p.levels().front().id;
}

bool roomOnSlab(const Project &p, const Room &r)
{
    if (r.floorKind == RoomFloor::House)
        return false;
    // The cheap tests first: working out the foundation's floor walks the walls.
    if (r.floorKind != RoomFloor::Slab) {
        const RoomType t = roomTypeOf(r);
        if (t != RoomType::Garage && t != RoomType::Porch)
            return false;
    }
    return r.level == foundationLevel(p);
}

double usualStepDown(const Project &p)
{
    return std::max(units::inches(4), floorSystem(p).aboveGrade() - units::inches(4));
}

double roomStepDown(const Project &p, const Room &r)
{
    if (!roomOnSlab(p, r))
        return 0.0;
    return r.stepDown >= 0 ? r.stepDown : usualStepDown(p);
}

Polygon offsetPolygon(const Polygon &poly, double d)
{
    const size_t n = poly.size();
    if (n < 3)
        return poly;
    const double sign = signedArea(poly) >= 0 ? 1.0 : -1.0;  // outward is right of each edge for CCW
    Polygon out;
    for (size_t i = 0; i < n; ++i) {
        const Vec2 prev = poly[(i + n - 1) % n], cur = poly[i], next = poly[(i + 1) % n];
        const Vec2 e1 = (cur - prev).normalized(), e2 = (next - cur).normalized();
        const Vec2 n1 = e1.perpendicular() * -sign, n2 = e2.perpendicular() * -sign;  // outward normals
        Vec2 bis = n1 + n2;
        const double len = bis.length();
        if (len < 1e-9) {
            out.push_back(cur + n1 * d);
            continue;
        }
        bis = bis * (1.0 / len);
        const double cosHalf = dot(bis, n1);
        out.push_back(cur + bis * (d / std::max(cosHalf, 0.2)));
    }
    return out;
}

namespace {

double perimeterOf(const Polygon &poly)
{
    double total = 0.0;
    for (size_t i = 0; i < poly.size(); ++i)
        total += distance(poly[i], poly[(i + 1) % poly.size()]);
    return total;
}

std::vector<Segment> chordsAt(const Polygon &poly, double c, bool alongX)
{
    std::vector<double> hits;
    for (size_t i = 0; i < poly.size(); ++i) {
        const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
        const double ac = alongX ? a.y : a.x, bc = alongX ? b.y : b.x;
        if ((ac <= c) == (bc <= c))
            continue;
        const double t = (c - ac) / (bc - ac);
        hits.push_back(alongX ? a.x + (b.x - a.x) * t : a.y + (b.y - a.y) * t);
    }
    std::sort(hits.begin(), hits.end());
    std::vector<Segment> out;
    for (size_t i = 0; i + 1 < hits.size(); i += 2) {
        if (alongX)
            out.push_back({{hits[i], c}, {hits[i + 1], c}});
        else
            out.push_back({{c, hits[i]}, {c, hits[i + 1]}});
    }
    return out;
}

} // namespace

std::vector<Segment> polygonChords(const Polygon &poly, double c, bool alongX)
{
    return chordsAt(poly, c, alongX);
}

FoundationPlan foundationPlan(const Project &p)
{
    if (p.hasDemolition())
        return foundationPlan(asBuilt(p));
    FoundationPlan plan;
    if (p.levels().empty())
        return plan;
    // The lowest floor that has closed exterior walls (not a split level, which has its own wing).
    plan.level = foundationLevel(p);
    Polygon centre = exteriorOutline(p, plan.level);
    if (centre.size() < 3)
        return plan;
    if (signedArea(centre) < 0)
        std::reverse(centre.begin(), centre.end());
    double thick = p.defaults.exteriorWallThickness;
    for (const Wall &w : p.walls())
        if (w.level == plan.level && w.kind == WallKind::Exterior) {
            thick = w.thickness;
            break;
        }
    const FoundationSettings &f = p.foundation;
    plan.outline = offsetPolygon(centre, thick / 2);
    plan.perimeter = perimeterOf(plan.outline);
    plan.area = area(plan.outline);
    plan.wallOuter = plan.outline;
    if (f.kind == FoundationKind::Slab) {
        plan.wallThickness = f.footingWidth;
        plan.wallInner = offsetPolygon(plan.outline, -f.footingWidth);
        plan.footingOuter = plan.wallOuter;
        plan.footingInner = plan.wallInner;
    } else {
        const double stem = f.wallThickness;
        plan.wallThickness = stem;
        plan.wallInner = offsetPolygon(plan.outline, -stem);
        const double mid = -stem / 2;
        plan.footingOuter = offsetPolygon(plan.outline, mid + f.footingWidth / 2);
        plan.footingInner = offsetPolygon(plan.outline, mid - f.footingWidth / 2);
    }

    // Anchor bolts in the sill: 12" from each corner, then no more than 6' apart.
    const Polygon sill = offsetPolygon(plan.outline, -units::inches(2.75));
    for (size_t i = 0; i < sill.size(); ++i) {
        const Vec2 a = sill[i], b = sill[(i + 1) % sill.size()];
        const double len = distance(a, b);
        const double end = units::inches(12);
        if (len < 2 * end) {
            plan.anchorBolts.push_back((a + b) * 0.5);
            continue;
        }
        const int gaps = std::max(1, int(std::ceil((len - 2 * end) / kAnchorSpacing - 1e-9)));
        for (int k = 0; k <= gaps; ++k)
            plan.anchorBolts.push_back(a + (b - a) * ((end + (len - 2 * end) * k / gaps) / len));
    }

    if (hasFramedFloor(f.kind)) {
        double minX = 1e18, maxX = -1e18, minY = 1e18, maxY = -1e18;
        for (Vec2 v : plan.wallInner) {
            minX = std::min(minX, v.x);
            maxX = std::max(maxX, v.x);
            minY = std::min(minY, v.y);
            maxY = std::max(maxY, v.y);
        }
        // Joists across the short way unless chosen; girders square to them.
        const bool alongX = f.joistRun == JoistRun::Auto ? (maxX - minX) >= (maxY - minY) : f.joistRun == JoistRun::NorthSouth;
        const double lo = alongX ? minY : minX, hi = alongX ? maxY : maxX;
        const double span = hi - lo;
        plan.joistDirection = alongX ? Vec2{0, 1} : Vec2{1, 0};
        const bool basement = f.kind == FoundationKind::Basement;
        if (!f.customSupports) {
            // Girders close enough that no joist spans farther than it can, piers 8' apart.
            const int rows = std::max(0, int(std::ceil(span / maxJoistSpan(f) - 1e-9)) - 1);
            for (int r = 1; r <= rows; ++r) {
                const double c = lo + span * r / (rows + 1);
                for (const Segment &g : chordsAt(plan.wallInner, c, alongX)) {
                    FoundationBeam beam;
                    beam.a = g.a, beam.b = g.b, beam.size = f.autoBeamSize;
                    plan.beams.push_back(beam);
                    const double len = distance(g.a, g.b);
                    const int bays = std::max(1, int(std::ceil(len / kPierSpacing - 1e-9)));
                    for (int k = 1; k < bays; ++k) {
                        FoundationPost post;
                        post.at = g.a + (g.b - g.a) * (double(k) / bays);
                        post.kind = basement ? SupportKind::SteelColumn : SupportKind::CmuPier;
                        if (basement)
                            post.padSize = units::inches(30), post.padDepth = units::inches(12);
                        plan.posts.push_back(post);
                    }
                }
            }
        } else {
            plan.beams = f.beams;
            plan.posts = f.posts;
        }
        for (const FoundationBeam &b : plan.beams)
            plan.girders.push_back({b.a, b.b});
        for (const FoundationPost &q : plan.posts)
            plan.piers.push_back(q.at);
        // The longest joist span: between the walls and the girders square to the joists.
        std::vector<double> lines{lo, hi};
        const Vec2 jd = plan.joistDirection;
        for (const FoundationBeam &b : plan.beams)
            if (distance(b.a, b.b) > 1 && std::abs(dot((b.b - b.a).normalized(), jd)) < 0.2)
                lines.push_back(dot((b.a + b.b) * 0.5, jd));
        std::sort(lines.begin(), lines.end());
        plan.joistSpan = 0;
        for (size_t i = 1; i < lines.size(); ++i)
            plan.joistSpan = std::max(plan.joistSpan, lines[i] - lines[i - 1]);
        // Pockets where a girder ends at the inside face of a wall.
        const size_t n = plan.wallInner.size();
        for (const FoundationBeam &b : plan.beams)
            for (Vec2 end : {b.a, b.b})
                for (size_t i = 0; i < n; ++i) {
                    const Vec2 a = plan.wallInner[i], c = plan.wallInner[(i + 1) % n];
                    if (distance(end, closestPointOnSegment(end, a, c)) < units::inches(4)) {
                        plan.pockets.push_back({closestPointOnSegment(end, a, c), (c - a).normalized().perpendicular() * -1.0,
                                                beamSize(b.size).width});
                        break;
                    }
                }
    }
    return plan;
}

const std::vector<BeamSize> &beamSizes()
{
    const double ply = units::inches(1.5), lvl = units::inches(1.75);
    static const std::vector<BeamSize> sizes = [&] {
        std::vector<BeamSize> v;
        for (const auto &[d, depth] : {std::pair{8, 7.25}, std::pair{10, 9.25}, std::pair{12, 11.25}})
            for (int plies : {2, 3, 4})
                v.push_back({QStringLiteral("%1-2x%2").arg(plies).arg(d),
                             QObject::tr("%1 2x%2s, built up").arg(plies == 2 ? QObject::tr("Two") : plies == 3 ? QObject::tr("Three") : QObject::tr("Four")).arg(d),
                             plies * ply, units::inches(depth), plies, BeamMaterial::Lumber});
        for (const auto &[depth, label] : {std::pair{9.25, "9 1/4"}, std::pair{11.875, "11 7/8"}, std::pair{14.0, "14"}, std::pair{16.0, "16"}})
            for (int plies : {2, 3})
                v.push_back({QStringLiteral("%1-lvl%2").arg(plies).arg(depth),
                             QObject::tr("%1-ply 1 3/4\" x %2\" LVL").arg(plies).arg(QString::fromLatin1(label)), plies * lvl,
                             units::inches(depth), plies, BeamMaterial::Lvl});
        for (const auto &[w, d, label] : {std::tuple{3.125, 12.0, "3 1/8\" x 12\""}, std::tuple{5.125, 12.0, "5 1/8\" x 12\""},
                                          std::tuple{5.125, 15.0, "5 1/8\" x 15\""}})
            v.push_back({QStringLiteral("glulam%1x%2").arg(w).arg(d), QObject::tr("%1 glulam").arg(QString::fromLatin1(label)),
                         units::inches(w), units::inches(d), 1, BeamMaterial::Glulam});
        for (const auto &[name, w, d] : {std::tuple{"W8x18", 5.25, 8.14}, std::tuple{"W8x24", 6.5, 7.93}, std::tuple{"W10x26", 5.77, 10.33},
                                         std::tuple{"W12x26", 6.49, 12.22}})
            v.push_back({QString::fromLatin1(name), QObject::tr("%1 steel beam").arg(QString::fromLatin1(name)), units::inches(w),
                         units::inches(d), 1, BeamMaterial::Steel});
        return v;
    }();
    return sizes;
}

const BeamSize &beamSize(const QString &key)
{
    for (const BeamSize &b : beamSizes())
        if (b.key == key)
            return b;
    return beamSizes()[4];  // 3-2x10
}

QString supportKindName(SupportKind kind)
{
    switch (kind) {
    case SupportKind::CmuPier: return QObject::tr("16\" CMU pier");
    case SupportKind::ConcretePier: return QObject::tr("12\" round concrete pier");
    case SupportKind::WoodPost: return QObject::tr("6x6 treated post on a post base");
    case SupportKind::SteelColumn: return QObject::tr("3\" adjustable steel column");
    }
    return {};
}

double supportWidth(SupportKind kind)
{
    switch (kind) {
    case SupportKind::CmuPier: return units::inches(16);
    case SupportKind::ConcretePier: return units::inches(12);
    case SupportKind::WoodPost: return units::inches(5.5);
    case SupportKind::SteelColumn: return units::inches(3);
    }
    return units::inches(16);
}

void makeSupportsEditable(Project &p)
{
    FoundationSettings &f = p.foundation;
    if (f.customSupports)
        return;
    const FoundationPlan plan = foundationPlan(p);
    f.beams = plan.beams;
    f.posts = plan.posts;
    for (FoundationBeam &b : f.beams)
        b.id = p.nextId();
    for (FoundationPost &q : f.posts)
        q.id = p.nextId();
    f.customSupports = true;
}

void resetSupports(Project &p)
{
    p.foundation.customSupports = false;
    p.foundation.beams.clear();
    p.foundation.posts.clear();
}

FoundationBeam *foundationBeam(Project &p, Id id)
{
    for (FoundationBeam &b : p.foundation.beams)
        if (b.id == id)
            return &b;
    return nullptr;
}
FoundationPost *foundationPost(Project &p, Id id)
{
    for (FoundationPost &q : p.foundation.posts)
        if (q.id == id)
            return &q;
    return nullptr;
}
const FoundationBeam *foundationBeam(const Project &p, Id id) { return foundationBeam(const_cast<Project &>(p), id); }
const FoundationPost *foundationPost(const Project &p, Id id) { return foundationPost(const_cast<Project &>(p), id); }

bool removeFoundationSupport(Project &p, Id id)
{
    auto &beams = p.foundation.beams;
    auto &posts = p.foundation.posts;
    const size_t before = beams.size() + posts.size();
    beams.erase(std::remove_if(beams.begin(), beams.end(), [id](const FoundationBeam &b) { return b.id == id; }), beams.end());
    posts.erase(std::remove_if(posts.begin(), posts.end(), [id](const FoundationPost &q) { return q.id == id; }), posts.end());
    return beams.size() + posts.size() != before;
}

Id addFoundationBeam(Project &p, Vec2 a, Vec2 b)
{
    makeSupportsEditable(p);
    FoundationBeam beam;
    beam.id = p.nextId();
    beam.a = a, beam.b = b;
    beam.size = p.foundation.autoBeamSize;
    p.foundation.beams.push_back(beam);
    return beam.id;
}

Id addFoundationPost(Project &p, Vec2 at)
{
    makeSupportsEditable(p);
    FoundationPost post;
    post.id = p.nextId();
    post.at = at;
    // Like the others already there, or the usual for the foundation.
    if (!p.foundation.posts.empty()) {
        const FoundationPost &like = p.foundation.posts.back();
        post.kind = like.kind, post.padSize = like.padSize, post.padDepth = like.padDepth;
    } else if (p.foundation.kind == FoundationKind::Basement) {
        post.kind = SupportKind::SteelColumn, post.padSize = units::inches(30), post.padDepth = units::inches(12);
    }
    p.foundation.posts.push_back(post);
    return post.id;
}

void extendBeamToWalls(Project &p, Id id)
{
    const FoundationPlan plan = foundationPlan(p);
    FoundationBeam *b = foundationBeam(p, id);
    if (!b || plan.wallInner.size() < 3 || distance(b->a, b->b) < 1)
        return;
    const Vec2 u = (b->b - b->a).normalized(), mid = (b->a + b->b) * 0.5;
    // The nearest crossings of the wall's inside face either side of the middle.
    double back = -1e18, ahead = 1e18;
    const size_t n = plan.wallInner.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = plan.wallInner[i], c = plan.wallInner[(i + 1) % n], e = c - a;
        const double den = u.x * e.y - u.y * e.x;
        if (std::abs(den) < 1e-9)
            continue;
        const Vec2 w = a - mid;
        const double t = (w.x * e.y - w.y * e.x) / den, s = (w.x * u.y - w.y * u.x) / den;
        if (s < -1e-9 || s > 1 + 1e-9)
            continue;
        if (t < 0)
            back = std::max(back, t);
        else
            ahead = std::min(ahead, t);
    }
    if (back > -1e17)
        b->a = mid + u * back;
    if (ahead < 1e17)
        b->b = mid + u * ahead;
}

int addPostsUnderBeam(Project &p, Id id, double spacing)
{
    const FoundationPlan plan = foundationPlan(p);
    const FoundationBeam *b = foundationBeam(p, id);
    if (!b)
        return 0;
    const FoundationBeam beam = *b;
    const BeamBearing bearing = beamBearing(plan, beam);
    const double len = distance(beam.a, beam.b);
    const Vec2 u = (beam.b - beam.a) * (1.0 / std::max(len, 1.0));
    // Fill each gap between supports (an unsupported end counts as one too).
    std::vector<double> at = bearing.at;
    if (!bearing.startSupported)
        at.insert(at.begin(), 0.0);
    if (!bearing.endSupported)
        at.push_back(len);
    int added = 0;
    auto place = [&](double d) {
        const Id nid = addFoundationPost(p, beam.a + u * d);
        (void)nid;
        ++added;
    };
    if (!bearing.startSupported)
        place(0);
    if (!bearing.endSupported)
        place(len);
    for (size_t i = 1; i < at.size(); ++i) {
        const double gap = at[i] - at[i - 1];
        const int bays = int(std::ceil(gap / spacing - 1e-9));
        for (int k = 1; k < bays; ++k)
            place(at[i - 1] + gap * k / bays);
    }
    return added;
}

Vec2 snapToBeam(const FoundationPlan &plan, Vec2 p, double tolerance)
{
    Vec2 best = p;
    double bestD = tolerance;
    for (const FoundationBeam &b : plan.beams) {
        const Vec2 c = closestPointOnSegment(p, b.a, b.b);
        if (distance(p, c) < bestD)
            bestD = distance(p, c), best = c;
    }
    return best;
}

Vec2 snapBeamEnd(const FoundationPlan &plan, Vec2 p, double tolerance)
{
    for (const FoundationPost &q : plan.posts)
        if (distance(p, q.at) < tolerance)
            return q.at;
    Vec2 best = p;
    double bestD = tolerance;
    const size_t n = plan.wallInner.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec2 c = closestPointOnSegment(p, plan.wallInner[i], plan.wallInner[(i + 1) % n]);
        if (distance(p, c) < bestD)
            bestD = distance(p, c), best = c;
    }
    return best;
}

BeamBearing beamBearing(const FoundationPlan &plan, const FoundationBeam &beam)
{
    BeamBearing out;
    const double len = distance(beam.a, beam.b);
    if (len < 1)
        return out;
    const Vec2 u = (beam.b - beam.a) * (1.0 / len);
    std::vector<std::pair<double, QString>> found;
    auto inPocket = [&](Vec2 end) {
        return std::any_of(plan.pockets.begin(), plan.pockets.end(), [&](const BeamPocket &k) { return distance(k.at, end) < units::inches(4.5); });
    };
    for (const FoundationPost &q : plan.posts) {
        const double t = dot(q.at - beam.a, u);
        const double off = std::abs(dot(q.at - beam.a, u.perpendicular()));
        if (off <= supportWidth(q.kind) / 2 + units::inches(1) && t >= -units::inches(6) && t <= len + units::inches(6))
            found.push_back({std::clamp(t, 0.0, len), supportKindName(q.kind)});
    }
    if (inPocket(beam.a))
        found.push_back({0.0, QObject::tr("pocket in the foundation wall")});
    if (inPocket(beam.b))
        found.push_back({len, QObject::tr("pocket in the foundation wall")});
    std::sort(found.begin(), found.end(), [](const auto &x, const auto &y) { return x.first < y.first; });
    const double nearEnd = units::inches(9);
    for (const auto &[t, what] : found) {
        out.at.push_back(t);
        out.supports << what;
        if (t <= nearEnd)
            out.startSupported = true;
        if (t >= len - nearEnd)
            out.endSupported = true;
    }
    // Clear spans, with any overhang at an unsupported end counted as one.
    double last = 0;
    for (double t : out.at) {
        out.longestSpan = std::max(out.longestSpan, t - last);
        last = t;
    }
    out.longestSpan = std::max(out.longestSpan, len - last);
    return out;
}

FoundationHit hitFoundation(const FoundationPlan &plan, Vec2 p, double tolerance)
{
    FoundationHit hit;
    for (int i = int(plan.posts.size()) - 1; i >= 0; --i) {
        const FoundationPost &q = plan.posts[size_t(i)];
        const double r = std::max(supportWidth(q.kind), units::inches(10)) / 2 + tolerance;
        if (std::abs(p.x - q.at.x) <= r && std::abs(p.y - q.at.y) <= r)
            return {FoundationHit::Post, i, true};
    }
    for (int i = int(plan.beams.size()) - 1; i >= 0; --i) {
        const FoundationBeam &b = plan.beams[size_t(i)];
        for (const auto &[end, atStart] : {std::pair{b.a, true}, std::pair{b.b, false}})
            if (distance(p, end) <= tolerance * 1.5)
                return {FoundationHit::BeamEnd, i, atStart};
    }
    for (int i = int(plan.beams.size()) - 1; i >= 0; --i) {
        const FoundationBeam &b = plan.beams[size_t(i)];
        if (distance(p, closestPointOnSegment(p, b.a, b.b)) <= beamSize(b.size).width / 2 + tolerance)
            return {FoundationHit::Beam, i, true};
    }
    return hit;
}

QStringList foundationNotes(const Project &p, const FoundationPlan &plan)
{
    const FoundationSettings &f = p.foundation;
    const FloorSystem fs = floorSystem(p);
    auto len = [](double mm) { return units::formatLength(mm, units::System::Imperial, 4); };
    QStringList notes;
    const QString slabNote = QStringLiteral("%1 concrete slab, 3000 psi, on 10 mil vapor barrier over 4\" compacted gravel").arg(len(f.slabThickness));
    switch (f.kind) {
    case FoundationKind::Slab:
        notes << slabNote << QStringLiteral("Welded wire mesh or #3 bars at 18\" each way, held up in the slab")
              << QStringLiteral("Monolithic pour: thickened edge %1 wide x %2 deep, two #4 bars continuous")
                     .arg(len(f.footingWidth), len(fs.slabTop - fs.footingBottom))
              << QStringLiteral("Top of slab %1 above grade").arg(len(f.slabAboveGrade));
        break;
    case FoundationKind::StemWallSlab:
        notes << QStringLiteral("%1 concrete stem wall on %2 x %3 footing, two #4 bars continuous in the footing")
                     .arg(len(f.wallThickness), len(f.footingWidth), len(f.footingDepth))
              << QStringLiteral("Stem wall %1 tall, #4 verticals at 48\" on centre, top %2 above grade")
                     .arg(len(fs.wallTop - fs.footingTop), len(f.slabAboveGrade))
              << slabNote + QStringLiteral(", poured inside the stem wall")
              << QStringLiteral("Welded wire mesh or #3 bars at 18\" each way; 1/2\" isolation joint at the stem wall");
        break;
    case FoundationKind::Crawlspace:
        notes << QStringLiteral("%1 concrete stem wall on %2 x %3 footing, two #4 bars continuous")
                     .arg(len(f.wallThickness), len(f.footingWidth), len(f.footingDepth))
              << QStringLiteral("Stem wall %1 tall, #4 verticals at 48\" on centre, top %2 above grade")
                     .arg(len(fs.wallTop - fs.footingTop), len(f.stemHeight));
        if (fs.crawlFloor < fs.grade - 1)
            notes << QStringLiteral("Dig the crawlspace %1 below grade inside for %2 under the joists")
                         .arg(len(fs.grade - fs.crawlFloor), len(fs.joistBottom - fs.crawlFloor));
        break;
    case FoundationKind::Basement:
        notes << QStringLiteral("%1 poured concrete basement walls, %2 tall, on %3 x %4 footing")
                     .arg(len(f.wallThickness), len(f.basementWallHeight), len(f.footingWidth), len(f.footingDepth))
              << QStringLiteral("#4 bars at 16\" each way in the walls; top of wall %1 above grade").arg(len(f.stemHeight))
              << QStringLiteral("%1 basement slab on 6 mil vapor barrier over 4\" gravel").arg(len(f.slabThickness))
              << QStringLiteral("Damp-proof the outside of the walls; 4\" perforated drain tile at the footing to daylight or a sump")
              << QStringLiteral("Brace the walls before backfilling; the floor framing holds the top");
        break;
    }
    if (hasFramedFloor(f.kind)) {
        // Each girder size and what holds it up.
        std::map<QString, int> sizes;
        for (const FoundationBeam &b : plan.beams)
            ++sizes[beamSize(b.size).name + (b.flush ? QStringLiteral(" flush beam") : QStringLiteral(" girder"))];
        std::map<QString, int> supports;
        for (const FoundationPost &q : plan.posts)
            ++supports[QStringLiteral("%1 on %2 x %2 x %3 footing").arg(supportKindName(q.kind), len(q.padSize), len(q.padDepth))];
        QStringList what;
        for (const auto &[name, count] : sizes)
            what << QStringLiteral("%1 (%2)").arg(name).arg(count);
        if (!what.isEmpty())
            notes << QStringLiteral("Girders: %1; 3\" min. bearing in wall pockets, 1/2\" air space at the sides").arg(what.join(QStringLiteral(", ")));
        for (const auto &[name, count] : supports)
            notes << QStringLiteral("%1 x %2").arg(count).arg(name);
        notes
              << QStringLiteral("%1 floor joists at %2 on centre, longest span %3")
                     .arg(floorJoistName(f.joist), len(f.joistSpacing), len(plan.joistSpan))
              << QStringLiteral("%1 subfloor, glued and screwed; finished floor %2 above grade")
                     .arg(subfloorName(f.subfloorThickness), len(fs.aboveGrade()));
        if (f.kind == FoundationKind::Crawlspace)
            notes << QStringLiteral("6 mil vapor barrier over the crawlspace ground; vents of 1 sq ft per 150 sq ft");
    }
    if (f.kind != FoundationKind::Basement)
        notes << QStringLiteral("Bottom of footings %1 below grade: confirm the local frost depth")
                     .arg(len(fs.grade - fs.footingBottom));
    else
        notes << QStringLiteral("Bottom of footings %1 below grade").arg(len(fs.grade - fs.footingBottom));
    notes << QStringLiteral("1/2\" anchor bolts, 7\" into concrete, 12\" from corners and 6' on centre max (%1 bolts)")
                 .arg(plan.anchorBolts.size())
          << QStringLiteral("Treated 2x6 sill plate on sill seal");
    notes << slopeNotes(p);
    return notes;
}

void addFoundationMaterials(const Project &p, std::vector<MaterialLine> &lines)
{
    if (p.hasDemolition())
        { addFoundationMaterials(asBuilt(p), lines); return; }
    const FoundationPlan plan = foundationPlan(p);
    if (plan.empty())
        return;
    const FoundationSettings &f = p.foundation;
    const FloorSystem fs = floorSystem(p);
    const QString cat = QStringLiteral("Foundation");
    auto add = [&](const QString &item, double qty, const QString &unit, const QString &note = {}) {
        if (qty > 0)
            lines.push_back({cat, item, qty, unit, note});
    };
    auto up = [](double x) { return std::ceil(x - 1e-9); };
    const double ft = 304.8, sqft = ft * ft, cuyd = 27 * sqft * ft;
    const double perimFt = plan.perimeter / ft;
    const double inside = area(plan.wallInner);

    // Garages and porches on their own slab: no framed floor over them.
    double slabRoomArea = 0.0;
    for (const Room &r : p.rooms())
        if (roomOnSlab(p, r))
            slabRoomArea += std::abs(area(r.boundary));
    const double framedShare = plan.area > 0 ? std::clamp(1.0 - slabRoomArea / plan.area, 0.0, 1.0) : 1.0;

    double footing = 0.0, walls = 0.0, slab = 0.0, piers = 0.0;
    double rebarFt = 0.0;
    double wallHeight = fs.wallTop - fs.footingTop;  // stem or basement wall
    const std::vector<FoundationRun> runs = foundationRuns(p, plan);  // a walkout's stepped walls
    if (f.kind == FoundationKind::Slab) {
        walls = plan.perimeter * f.footingWidth * (fs.slabTop - fs.footingBottom);
        slab = inside * f.slabThickness;
        rebarFt = 2 * perimFt;
    } else {
        footing = plan.perimeter * f.footingWidth * f.footingDepth;
        walls = plan.perimeter * f.wallThickness * wallHeight;
        if (!runs.empty()) {
            double wallArea = 0.0;
            walls = 0.0;
            for (const FoundationRun &r : runs) {
                const double l = distance(r.a, r.b);
                walls += l * f.wallThickness * (r.wallTop - r.footingTop);
                wallArea += l * (r.wallTop - r.footingTop);
            }
            wallHeight = plan.perimeter > 0 ? wallArea / plan.perimeter : wallHeight;  // the average, for rebar and forms
        }
        if (fs.slab)
            slab = inside * f.slabThickness;
        for (const FoundationPost &q : plan.posts)
            piers += q.padSize * q.padSize * q.padDepth;
        // Two or three bars in the footing, verticals at 48" (16" each way in a basement wall).
        const double wallFt = wallHeight / ft;
        rebarFt = 3 * perimFt + (f.kind == FoundationKind::Basement ? (perimFt / (16.0 / 12)) * (wallFt + 1) + (wallFt / (16.0 / 12)) * perimFt
                                                                     : (perimFt / 4) * (wallFt + 1));
    }
    double roomSlab = 0.0;
    if (fs.framed && slabRoomArea > 0)
        roomSlab = slabRoomArea * f.slabThickness;
    const double concrete = (footing + walls + slab + piers + roomSlab) / cuyd * 1.05;
    QStringList parts;
    if (footing > 0)
        parts << QStringLiteral("footings %1").arg(formatQuantity(std::round(footing / cuyd * 10) / 10));
    if (walls > 0)
        parts << (f.kind == FoundationKind::Slab ? QStringLiteral("thickened edge %1")
                  : f.kind == FoundationKind::Basement ? QStringLiteral("basement walls %1")
                                                       : QStringLiteral("stem walls %1"))
                     .arg(formatQuantity(std::round(walls / cuyd * 10) / 10));
    if (slab > 0)
        parts << QStringLiteral("slab %1").arg(formatQuantity(std::round(slab / cuyd * 10) / 10));
    if (roomSlab > 0)
        parts << QStringLiteral("garage and porch slabs %1").arg(formatQuantity(std::round(roomSlab / cuyd * 10) / 10));
    if (piers > 0)
        parts << QStringLiteral("pier footings %1").arg(formatQuantity(std::round(piers / cuyd * 10) / 10));
    add(QStringLiteral("Ready-mix concrete, 3000 psi"), up(concrete * 2) / 2, QStringLiteral("cu yd"),
        parts.join(QStringLiteral(", ")) + QStringLiteral(" cu yd, plus 5%"));
    add(QStringLiteral("#4 rebar, 20'"), up(rebarFt * 1.1 / 20), QStringLiteral("pcs"));
    if (f.kind != FoundationKind::Slab)
        add(QStringLiteral("Wall forms, rented"), up(perimFt * 2 * std::max(1.0, wallHeight / ft)), QStringLiteral("sq ft"),
            QStringLiteral("Both faces of %1 lin ft of wall, %2 tall").arg(formatQuantity(std::round(perimFt)), units::formatLength(wallHeight, units::System::Imperial, 4)));

    if (fs.slab) {
        add(QStringLiteral("Welded wire mesh, 5' x 10' sheets"), up(inside / sqft * 1.1 / 50), QStringLiteral("sheets"));
        add(f.kind == FoundationKind::Basement ? QStringLiteral("6 mil vapor barrier") : QStringLiteral("10 mil vapor barrier"),
            up(inside / sqft * 1.15), QStringLiteral("sq ft"), f.kind == FoundationKind::Basement ? QStringLiteral("Under the basement slab") : QString());
        add(QStringLiteral("Gravel base, 4\" compacted"), up(inside / sqft * (4.0 / 12) / 27 * 1.1), QStringLiteral("cu yd"));
    }
    if (roomSlab > 0) {
        add(QStringLiteral("Welded wire mesh, 5' x 10' sheets"), up(slabRoomArea / sqft * 1.1 / 50), QStringLiteral("sheets"),
            QStringLiteral("Garage and porch slabs"));
        add(QStringLiteral("Gravel base, 4\" compacted"), up(slabRoomArea / sqft * (4.0 / 12) / 27 * 1.1), QStringLiteral("cu yd"),
            QStringLiteral("Under the garage and porch slabs"));
    }
    if (f.kind == FoundationKind::StemWallSlab)
        add(QStringLiteral("Expansion joint, 1/2\" x 4\""), up(perimFt * 1.05), QStringLiteral("lin ft"), QStringLiteral("Between the slab and the stem wall"));
    if (!runs.empty())
        add(QStringLiteral("Form steps and bulkheads"), double(walkoutInfo(p).steps * 2), QStringLiteral("pcs"),
            QStringLiteral("Where the walkout's walls and footings step down"));
    if (f.kind == FoundationKind::Basement) {
        double belowArea = perimFt * std::max(0.0, fs.grade - fs.footingTop) / ft;
        if (!runs.empty()) {
            const GroundSlope g = houseGround(p);
            belowArea = 0.0;
            for (const FoundationRun &r : runs)
                belowArea += distance(r.a, r.b) / ft * std::max(0.0, std::max(g.at(r.a), g.at(r.b)) - r.footingTop) / ft;
        }
        add(QStringLiteral("Damp-proofing, foundation walls"), up(belowArea * 1.05), QStringLiteral("sq ft"),
            QStringLiteral("Outside face below grade"));
        add(QStringLiteral("Perforated drain tile, 4\""), up(perimFt * 1.1), QStringLiteral("lin ft"), QStringLiteral("In washed gravel at the footing"));
        add(QStringLiteral("Drain gravel, washed 3/4\""), up(perimFt * 2.0 * 1.0 / 27 * 1.1), QStringLiteral("cu yd"), QStringLiteral("About 2 sq ft of section around the drain tile"));
    }
    if (f.kind == FoundationKind::Crawlspace) {
        add(QStringLiteral("6 mil vapor barrier"), up(inside / sqft * 1.15), QStringLiteral("sq ft"), QStringLiteral("Over the crawlspace ground"));
        add(QStringLiteral("Foundation vents, 8\" x 16\""), up(inside / sqft / 150 / 0.45), QStringLiteral("pcs"),
            QStringLiteral("1 sq ft of vent per 150 sq ft of crawlspace"));
    }
    if (hasFramedFloor(f.kind)) {
        // Girders by size, and the posts and piers under them with their pads.
        std::map<QString, double> girderFt;
        for (const FoundationBeam &b : plan.beams)
            girderFt[b.size] += distance(b.a, b.b) / ft + (2 * units::inches(3)) / ft;  // into the pockets
        for (const auto &[key, feet] : girderFt) {
            const BeamSize &size = beamSize(key);
            const QString depth = units::formatInches(size.depth);
            switch (size.material) {
            case BeamMaterial::Lumber: {
                const QString board = key.section(QLatin1Char('-'), 1);
                add(QStringLiteral("%1 x 16' girder stock, treated").arg(board), up(feet * size.plies * 1.1 / 16), QStringLiteral("pcs"),
                    QStringLiteral("%1, joints over supports").arg(size.name));
                break;
            }
            case BeamMaterial::Lvl:
                add(QStringLiteral("1 3/4\" x %1 LVL").arg(depth), up(feet * size.plies * 1.05), QStringLiteral("lin ft"),
                    QStringLiteral("%1-ply girder, nailed or bolted per the maker").arg(size.plies));
                break;
            case BeamMaterial::Glulam:
                add(size.name, up(feet * 1.05), QStringLiteral("lin ft"), QStringLiteral("Girder, one piece where it can be"));
                break;
            case BeamMaterial::Steel:
                add(size.name, up(feet), QStringLiteral("lin ft"), QStringLiteral("Girder, with wood nailer on top"));
                break;
            }
        }
        std::map<SupportKind, int> postCount;
        for (const FoundationPost &q : plan.posts)
            ++postCount[q.kind];
        const double postHeight = std::max(units::inches(8), (fs.joistBottom - units::inches(9.25)) -
                                                                (f.kind == FoundationKind::Basement ? fs.slabTop : fs.crawlFloor - units::inches(2)));
        for (const auto &[kind, count] : postCount) {
            switch (kind) {
            case SupportKind::CmuPier:
                add(QStringLiteral("8x8x16 concrete blocks"), double(count) * 2 * up(postHeight / units::inches(8)), QStringLiteral("pcs"),
                    QStringLiteral("%1 piers, two blocks a course, cores grouted").arg(count));
                break;
            case SupportKind::ConcretePier:
                add(QStringLiteral("12\" concrete form tubes"), double(count), QStringLiteral("pcs"), QStringLiteral("One per pier, cut to height"));
                break;
            case SupportKind::WoodPost:
                add(QStringLiteral("6x6 x 8' treated posts"), double(count), QStringLiteral("pcs"), QStringLiteral("Cut to fit under the girder"));
                add(QStringLiteral("Post bases and post caps, 6x6"), double(count), QStringLiteral("sets"),
                    QStringLiteral("Base cast in or anchored to the pad; cap to the girder"));
                break;
            case SupportKind::SteelColumn:
                add(QStringLiteral("Adjustable steel columns, 3\" x 8'"), double(count), QStringLiteral("pcs"), QStringLiteral("Under the girders"));
                break;
            }
        }

        double minA = 1e18, maxA = -1e18;
        const Vec2 along = plan.joistDirection.perpendicular();
        for (Vec2 v : plan.wallInner) {
            minA = std::min(minA, dot(v, along));
            maxA = std::max(maxA, dot(v, along));
        }
        const double run = maxA - minA;
        // Each joist row: one per 16" across the run, plus doubles at the ends.
        double minJ = 1e18, maxJ = -1e18;
        for (Vec2 v : plan.wallInner) {
            minJ = std::min(minJ, dot(v, plan.joistDirection));
            maxJ = std::max(maxJ, dot(v, plan.joistDirection));
        }
        const int joistRows = std::max(1, int(std::lround((maxJ - minJ) / std::max(plan.joistSpan, 1.0))));
        const int perRow = int(up(run * framedShare / f.joistSpacing)) + 2;
        const int joistFeet = int(up((plan.joistSpan + units::inches(6)) / ft / 2) * 2);
        const QString joist = floorJoistName(f.joist);
        const QString spacing = units::formatLength(f.joistSpacing, units::System::Imperial);
        add(QStringLiteral("%1 x %2' floor joists").arg(joist).arg(joistFeet), double(joistRows * perRow), QStringLiteral("pcs"),
            QStringLiteral("%1 on centre, %2 rows").arg(spacing).arg(joistRows));
        if (isIJoist(f.joist)) {
            add(QStringLiteral("1 1/8\" x %1 x 16' LSL rim board").arg(units::formatLength(floorJoistDepth(f.joist), units::System::Imperial)),
                up(perimFt * 1.1 / 16), QStringLiteral("pcs"));
            add(QStringLiteral("I-joist hangers, %1").arg(joist), double(2 * perRow), QStringLiteral("pcs"),
                QStringLiteral("Where joists frame into girders or headers"));
            add(QStringLiteral("Web stiffeners and squash blocks"), double(perRow), QStringLiteral("sets"),
                QStringLiteral("At bearings and under point loads, per the joist maker"));
        } else {
            add(QStringLiteral("%1 x 16' rim board").arg(joist), up(perimFt * 1.1 / 16), QStringLiteral("pcs"));
            add(QStringLiteral("Joist hangers, %1").arg(joist), double(2 * perRow), QStringLiteral("pcs"),
                QStringLiteral("Where joists frame into girders or headers"));
            add(QStringLiteral("%1 solid blocking").arg(joist), up(run * framedShare / units::feet(8)), QStringLiteral("pcs"),
                QStringLiteral("A row at mid-span and over the girders"));
        }
        add(QStringLiteral("%1 subfloor, 4x8").arg(subfloorName(f.subfloorThickness)), up(plan.area * framedShare / sqft * 1.1 / 32),
            QStringLiteral("sheets"));
        add(QStringLiteral("Subfloor adhesive, 28 oz tubes"), up(plan.area * framedShare / sqft / 100 * 2), QStringLiteral("tubes"));
    }
    add(QStringLiteral("Anchor bolts, 1/2\" x 10\", nuts and washers"), double(plan.anchorBolts.size()), QStringLiteral("pcs"));
    add(QStringLiteral("2x6 x 16' sill plate, treated"), up(perimFt * 1.1 / 16), QStringLiteral("pcs"));
    add(QStringLiteral("Sill seal gasket, 50' roll"), up(perimFt / 50), QStringLiteral("rolls"));
}

namespace {

void quad3(Mesh &m, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Surface s)
{
    const Vec3 n = normalize(cross(b - a, c - a));
    m.triangles.push_back({{a, b, c}, n, s});
    m.triangles.push_back({{a, c, d}, n, s});
}

// A band between two counter-clockwise polygons with matching corners, from z0
// up to each side's own top (a side at or below z0 is left out).
void addRing(Mesh &m, const Polygon &outer, const Polygon &inner, double z0, const std::vector<double> &tops, Surface s, Surface outside)
{
    if (outer.size() != inner.size() || outer.size() < 3)
        return;
    const size_t n = outer.size();
    for (size_t i = 0; i < n; ++i) {
        const double z1 = tops[i];
        if (z1 - z0 < 0.5)
            continue;
        const size_t j = (i + 1) % n;
        const Vec2 a = outer[i], b = outer[j], c = inner[i], d = inner[j];
        quad3(m, {a.x, a.y, z0}, {b.x, b.y, z0}, {b.x, b.y, z1}, {a.x, a.y, z1}, outside);  // outside face
        quad3(m, {d.x, d.y, z0}, {c.x, c.y, z0}, {c.x, c.y, z1}, {d.x, d.y, z1}, s);        // inside face
        quad3(m, {a.x, a.y, z1}, {b.x, b.y, z1}, {d.x, d.y, z1}, {c.x, c.y, z1}, s);        // top
        quad3(m, {c.x, c.y, z0}, {d.x, d.y, z0}, {b.x, b.y, z0}, {a.x, a.y, z0}, s);        // bottom
        // Ends, where the next side stops at another height.
        const double prevTop = tops[(i + n - 1) % n], nextTop = tops[j];
        if (prevTop < z1 - 0.5)
            quad3(m, {c.x, c.y, std::max(z0, prevTop)}, {a.x, a.y, std::max(z0, prevTop)}, {a.x, a.y, z1}, {c.x, c.y, z1}, s);
        if (nextTop < z1 - 0.5)
            quad3(m, {b.x, b.y, std::max(z0, nextTop)}, {d.x, d.y, std::max(z0, nextTop)}, {d.x, d.y, z1}, {b.x, b.y, z1}, s);
    }
}

void addRing(Mesh &m, const Polygon &outer, const Polygon &inner, double z0, double z1, Surface s, Surface outside)
{
    addRing(m, outer, inner, z0, std::vector<double>(outer.size(), z1), s, outside);
}

// Convex pieces of a polygon with other polygons cut out of it.
std::vector<Polygon> cutOut(const Polygon &poly, const std::vector<Polygon> &cuts)
{
    std::vector<Polygon> parts;
    for (const auto &t : triangulate(poly))
        parts.push_back({poly[t[0]], poly[t[1]], poly[t[2]]});
    for (const Polygon &cut : cuts)
        for (const auto &t : triangulate(cut)) {
            const Polygon tri{cut[t[0]], cut[t[1]], cut[t[2]]};
            std::vector<Polygon> next;
            for (const Polygon &part : parts)
                for (Polygon &left : subtractConvex(part, tri))
                    next.push_back(std::move(left));
            parts = std::move(next);
        }
    return parts;
}

bool insideAny(const std::vector<Polygon> &polys, Vec2 pt)
{
    return std::any_of(polys.begin(), polys.end(), [&](const Polygon &q) { return containsPoint(q, pt); });
}

// A solid slab over a counter-clockwise polygon, from z0 to z1, less any cut-outs;
// edges inside a cut-out are left open.
void addSlab(Mesh &m, const Polygon &poly, double z0, double z1, Surface s, Surface edge, const std::vector<Polygon> &cuts = {})
{
    if (poly.size() < 3 || z1 - z0 < 0.5)
        return;
    for (const Polygon &part : cutOut(poly, cuts))
        for (size_t k = 1; k + 1 < part.size(); ++k) {
            Vec3 a{part[0].x, part[0].y, z1}, b{part[k].x, part[k].y, z1}, c{part[k + 1].x, part[k + 1].y, z1};
            if (cross(b - a, c - a).z < 0)
                std::swap(b, c);
            m.triangles.push_back({{a, b, c}, {0, 0, 1}, s});
            a.z = b.z = c.z = z0;
            m.triangles.push_back({{a, c, b}, {0, 0, -1}, s});
        }
    for (size_t i = 0; i < poly.size(); ++i) {
        const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
        const Vec2 in = (b - a).normalized().perpendicular();  // left of a->b: inside a counter-clockwise polygon
        if (insideAny(cuts, (a + b) * 0.5 + in * 300.0))
            continue;
        quad3(m, {a.x, a.y, z0}, {b.x, b.y, z0}, {b.x, b.y, z1}, {a.x, a.y, z1}, edge);
    }
}

} // namespace

void addFoundationToMesh(const Project &p, Mesh &mesh, bool subfloor)
{
    const FoundationPlan plan = foundationPlan(p);
    if (plan.empty())
        return;
    const FoundationSettings &f = p.foundation;
    const FloorSystem fs = floorSystem(p);
    mesh.groundZ = fs.grade;
    const Surface C = Surface::Concrete, L = Surface::Lumber;

    // Garages and porches on their own slab, below the house floor.
    std::vector<Polygon> slabRooms;
    double lowest = 0;
    for (const Room &r : p.rooms())
        if (r.boundary.size() >= 3 && roomOnSlab(p, r)) {
            Polygon b = r.boundary;
            if (signedArea(b) < 0)
                std::reverse(b.begin(), b.end());
            const double drop = roomStepDown(p, r);
            lowest = std::min(lowest, -drop);
            // The slab runs out under the walls to the outside of the foundation.
            slabRooms.push_back(offsetPolygon(b, units::inches(8)));
            const double top = -drop, bottom = top - f.slabThickness;
            addSlab(mesh, b, bottom, top, C, C);
            // The step up to the house floor, where the room meets the rest of the house.
            for (size_t i = 0; i < b.size(); ++i) {
                const Vec2 a = b[i], e = b[(i + 1) % b.size()];
                const Vec2 out = (e - a).normalized().perpendicular() * -1.0;
                if (!containsPoint(plan.outline, (a + e) * 0.5 + out * units::inches(12)))
                    continue;  // an exterior wall: the wall comes down to the slab
                quad3(mesh, {e.x, e.y, top}, {a.x, a.y, top}, {a.x, a.y, 0.0}, {e.x, e.y, 0.0}, C);
            }
        }
    auto underSlabRoom = [&](Vec2 a, Vec2 b, const Polygon &ringInner) {
        Q_UNUSED(ringInner);
        const Vec2 in = (b - a).normalized().perpendicular();
        return insideAny(slabRooms, (a + b) * 0.5 + in * units::inches(14));
    };
    // Foundation walls along a slab room stop at that slab.
    auto topsFor = [&](const Polygon &outer, double top) {
        std::vector<double> tops(outer.size(), top);
        for (size_t i = 0; i < outer.size(); ++i)
            if (underSlabRoom(outer[i], outer[(i + 1) % outer.size()], {}))
                tops[i] = std::min(top, lowest);
        return tops;
    };

    // Footing, then the wall on it (the thickened edge is the footing of a monolithic slab).
    // A walkout basement's walls and footings step down with the ground (see terrain.h).
    mesh.slope = houseGround(p);
    addWingsToMesh(p, mesh);
    if (const std::vector<FoundationRun> runs = foundationRuns(p, plan); !runs.empty()) {
        addFoundationRunsToMesh(p, runs, f.wallThickness, f.footingWidth, mesh);
    } else {
        addRing(mesh, plan.footingOuter, plan.footingInner, fs.footingBottom, fs.footingTop, C, C);
        if (f.kind != FoundationKind::Slab)
            addRing(mesh, plan.wallOuter, plan.wallInner, fs.footingTop, topsFor(plan.wallOuter, fs.wallTop), C, C);
    }
    switch (f.kind) {
    case FoundationKind::Slab:
        addSlab(mesh, plan.outline, fs.slabBottom, fs.slabTop, C, C, slabRooms);
        break;
    case FoundationKind::StemWallSlab:
        addSlab(mesh, plan.wallInner, fs.slabBottom, fs.slabTop, C, C, slabRooms);
        break;
    case FoundationKind::Basement:
        addSlab(mesh, plan.wallInner, fs.slabBottom, fs.slabTop, C, C);
        break;
    case FoundationKind::Crawlspace:
        break;
    }
    if (!fs.framed)
        return;

    // Sill on the wall, the rim joist around the outside (sided like the wall above),
    // joists between, and the subfloor over all of it; none of it under a slab room.
    const Polygon sillInner = offsetPolygon(plan.outline, -units::inches(5.5));
    // Sheathing, wrap and siding come down over the sill and rim to the top of the
    // foundation, so the outside face is sided, not bare lumber.
    addRing(mesh, plan.outline, sillInner, fs.wallTop, topsFor(plan.outline, fs.joistBottom), L, Surface::Siding);
    const Polygon rimInner = offsetPolygon(plan.outline, -units::inches(1.5));
    std::vector<double> rimTops = topsFor(plan.outline, fs.joistTop);
    for (double &t : rimTops)
        if (t < fs.joistTop)
            t = -1e9;  // no rim along a slab room
    addRing(mesh, plan.outline, rimInner, fs.joistBottom, rimTops, L, Surface::Siding);
    if (subfloor)
        addSlab(mesh, plan.outline, fs.joistTop, 0.0, L, Surface::Siding, slabRooms);

    const bool alongX = std::abs(plan.joistDirection.x) < 0.5;  // joists run along y: lines of constant x
    double lo = 1e18, hi = -1e18;
    for (Vec2 v : rimInner) {
        lo = std::min(lo, alongX ? v.x : v.y);
        hi = std::max(hi, alongX ? v.x : v.y);
    }
    const double spacing = f.joistSpacing, half = units::inches(0.75);
    const bool iJoist = isIJoist(f.joist);
    // Axis-aligned members, less the stretches under slab rooms.
    auto outsideSlabRooms = [&](const Segment &s) {
        std::vector<Segment> out;
        const double len = distance(s.a, s.b);
        if (len < 1)
            return out;
        const bool horizontal = std::abs(s.a.y - s.b.y) < 1.0;
        const double line = horizontal ? s.a.y : s.a.x;
        const Vec2 u = (s.b - s.a) * (1.0 / len);
        std::vector<std::pair<double, double>> keep{{0.0, 1.0}};
        for (const Polygon &room : slabRooms)
            for (const Segment &cut : polygonChords(room, line, horizontal)) {
                double t0 = dot(cut.a - s.a, u) / len, t1 = dot(cut.b - s.a, u) / len;
                if (t0 > t1)
                    std::swap(t0, t1);
                std::vector<std::pair<double, double>> next;
                for (const auto &[k0, k1] : keep) {
                    if (t1 <= k0 || t0 >= k1) {
                        next.push_back({k0, k1});
                        continue;
                    }
                    if (t0 > k0)
                        next.push_back({k0, t0});
                    if (t1 < k1)
                        next.push_back({t1, k1});
                }
                keep = std::move(next);
            }
        for (const auto &[k0, k1] : keep)
            out.push_back({s.a + (s.b - s.a) * k0, s.a + (s.b - s.a) * k1});
        return out;
    };
    for (double c = lo + spacing; c < hi - half; c += spacing)
        for (const Segment &s : polygonChords(rimInner, c, !alongX))
            for (const Segment &piece : outsideSlabRooms(s)) {
                if (!iJoist) {
                    addBeam(mesh, piece.a, piece.b, half, fs.joistBottom, fs.joistTop, L);
                    continue;
                }
                // Flanges top and bottom, a thin web between.
                const double flangeH = units::inches(1.375), flangeHalf = units::inches(1.25);
                addBeam(mesh, piece.a, piece.b, flangeHalf, fs.joistTop - flangeH, fs.joistTop, L);
                addBeam(mesh, piece.a, piece.b, flangeHalf, fs.joistBottom, fs.joistBottom + flangeH, L);
                addBeam(mesh, piece.a, piece.b, units::inches(0.1875), fs.joistBottom + flangeH, fs.joistTop - flangeH,
                        Surface::Sheathing);
            }

    // Girders under the joists (or flush with them), into their wall pockets,
    // on piers, posts or steel columns.
    double deepest = 0;
    for (const FoundationBeam &b : plan.beams) {
        const BeamSize &size = beamSize(b.size);
        const double top = b.flush ? fs.joistTop : fs.joistBottom, bottom = top - size.depth;
        deepest = std::max(deepest, size.depth);
        Vec2 a = b.a, z = b.b;
        const double len = distance(a, z);
        if (len < 1)
            continue;
        const Vec2 u = (z - a) * (1.0 / len);
        for (const BeamPocket &k : plan.pockets) {
            if (distance(k.at, a) < units::inches(4.5))
                a = a - u * units::inches(3);  // 3" of bearing in the pocket
            if (distance(k.at, z) < units::inches(4.5))
                z = z + u * units::inches(3);
        }
        const Surface s = size.material == BeamMaterial::Steel ? Surface::Appliance : L;
        for (const Segment &piece : outsideSlabRooms({a, z})) {
            if (size.material == BeamMaterial::Steel) {
                // A W-shape: flanges top and bottom, a web between.
                const double flange = units::inches(0.5);
                addBeam(mesh, piece.a, piece.b, size.width / 2, top - flange, top, s);
                addBeam(mesh, piece.a, piece.b, size.width / 2, bottom, bottom + flange, s);
                addBeam(mesh, piece.a, piece.b, units::inches(0.2), bottom + flange, top - flange, s);
            } else {
                addBeam(mesh, piece.a, piece.b, size.width / 2, bottom, top, s);
            }
        }
    }
    for (const FoundationPost &q : plan.posts) {
        const Vec2 c = q.at;
        if (insideAny(slabRooms, c))
            continue;
        // The underside of whatever girder it carries.
        double underGirder = fs.joistBottom - (deepest > 0 ? deepest : units::inches(9.25));
        for (const FoundationBeam &b : plan.beams)
            if (distance(c, closestPointOnSegment(c, b.a, b.b)) < units::inches(6))
                underGirder = (b.flush ? fs.joistTop : fs.joistBottom) - beamSize(b.size).depth;
        const Vec2 u{1, 0};
        const double half = q.padSize / 2;
        const bool basement = f.kind == FoundationKind::Basement;
        const double padTop = basement ? fs.slabBottom : fs.crawlFloor - units::inches(2);
        addBeam(mesh, c - u * half, c + u * half, half, padTop - q.padDepth, padTop, C);
        const double base = basement ? fs.slabTop : padTop;
        switch (q.kind) {
        case SupportKind::CmuPier:
            addBeam(mesh, c - u * units::inches(8), c + u * units::inches(8), units::inches(8), base, underGirder, C);
            break;
        case SupportKind::ConcretePier:
            addBeam(mesh, c - u * units::inches(6), c + u * units::inches(6), units::inches(6), base, underGirder, C);
            break;
        case SupportKind::WoodPost:
            addBeam(mesh, c - u * units::inches(2.75), c + u * units::inches(2.75), units::inches(2.75), base + units::inches(1), underGirder, L);
            break;
        case SupportKind::SteelColumn:
            addBeam(mesh, c - u * units::inches(1.5), c + u * units::inches(1.5), units::inches(1.5), base, underGirder, Surface::Appliance);
            break;
        }
    }
}

} // namespace hewn
