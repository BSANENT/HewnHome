#include "splitjoin.h"

#include "planassist.h"

#include <QObject>
#include <cmath>

namespace hewn {

namespace {
constexpr double kNear = 3.0;            // mm: ends this close meet
constexpr double kLineDegrees = 0.5;     // walls within this of one direction run in a line
const double kMinPiece = units::inches(1);

Vec2 dirOf(const Wall &w) { return (w.end - w.start).normalized(); }

} // namespace

std::optional<double> splitPoint(const Project &project, Id wallId, double along)
{
    const Wall *w = project.wall(wallId);
    if (!w || w->curve || w->length() < 2 * kMinPiece)
        return std::nullopt;
    double cut = std::round(along / units::inches(1)) * units::inches(1);
    // Not through a door or window: the nearer jamb.
    for (const Opening &o : project.openings()) {
        if (o.wallId != wallId)
            continue;
        const double a = o.offset - o.width / 2, b = o.offset + o.width / 2;
        if (cut > a + 0.5 && cut < b - 0.5)
            cut = (cut - a < b - cut) ? a : b;
    }
    if (cut < kMinPiece - 0.01 || cut > w->length() - kMinPiece + 0.01)
        return std::nullopt;
    return cut;
}

std::optional<Id> splitWall(Project &project, Id wallId, double along)
{
    const auto cut = splitPoint(project, wallId, along);
    if (!cut)
        return std::nullopt;
    const Wall before = *project.wall(wallId);
    const auto far = splitWallAt(project, wallId, *cut);
    if (!far)
        return std::nullopt;
    // Points and arrows past the cut ride on the far half.
    std::vector<Annotation> moved;
    for (const Annotation &a : project.annotations())
        if (a.host == wallId && a.along > *cut) {
            Annotation m = a;
            m.host = *far;
            m.along -= *cut;
            moved.push_back(m);
        }
    for (const Annotation &m : moved)
        project.replaceAnnotation(m);
    // The far half's automatic dimension shows like the wall's did.
    if (const Wall *f = project.wall(*far)) {
        Wall copy = *f;
        copy.hideDimension = before.hideDimension;
        project.replaceWall(copy);
    }
    return far;
}

QString whyNotJoin(const Project &project, Id aId, Id bId)
{
    const Wall *a = project.wall(aId), *b = project.wall(bId);
    if (!a || !b || aId == bId)
        return QObject::tr("Select two walls to join.");
    if (a->curve || b->curve)
        return QObject::tr("Curved walls can't be joined.");
    if (a->level != b->level)
        return QObject::tr("The walls are on different floors.");
    if (a->divider != b->divider)
        return QObject::tr("A room divider can't be joined to a wall.");
    if (a->phase != b->phase)
        return QObject::tr("One wall is existing and the other new or to be removed.");
    if (a->length() < 1 || b->length() < 1)
        return QObject::tr("Select two walls to join.");
    const Vec2 da = dirOf(*a), db = dirOf(*b);
    const double cross = std::abs(da.x * db.y - da.y * db.x);
    if (cross > std::sin(kLineDegrees * M_PI / 180.0))
        return QObject::tr("The walls don't run in a line.");
    // Off the line: b's ends must sit on a's centre line.
    const Vec2 n = da.perpendicular();
    if (std::abs(dot(b->start - a->start, n)) > kNear || std::abs(dot(b->end - a->start, n)) > kNear)
        return QObject::tr("The walls are side by side, not in one line.");
    bool meet = false;
    for (Vec2 p : {a->start, a->end})
        for (Vec2 q : {b->start, b->end})
            meet = meet || distance(p, q) <= kNear;
    if (!meet)
        return QObject::tr("The walls don't meet end to end.");
    return {};
}

Id joinPartner(const Project &project, Id wallId)
{
    const Wall *w = project.wall(wallId);
    if (!w)
        return 0;
    Id found = 0;
    for (const Wall &o : project.allWalls()) {
        if (o.id == wallId || !whyNotJoin(project, wallId, o.id).isEmpty())
            continue;
        if (found)
            return 0;  // more than one: say which
        found = o.id;
    }
    return found;
}

std::optional<Id> joinWalls(Project &project, Id aId, Id bId, QString *why)
{
    const QString no = whyNotJoin(project, aId, bId);
    if (!no.isEmpty()) {
        if (why)
            *why = no;
        return std::nullopt;
    }
    const Wall *a = project.wall(aId), *b = project.wall(bId);
    const Wall keep = a->length() >= b->length() ? *a : *b;
    const Wall gone = a->length() >= b->length() ? *b : *a;
    const Vec2 d = dirOf(keep);
    // The new wall runs from the furthest end back to the furthest end forward,
    // the way `keep` ran.
    double lo = 0, hi = keep.length();
    for (Vec2 p : {gone.start, gone.end}) {
        const double t = dot(p - keep.start, d);
        lo = std::min(lo, t);
        hi = std::max(hi, t);
    }
    Wall joined = keep;
    joined.start = keep.start + d * lo;
    joined.end = keep.start + d * hi;
    joined.hideDimension = keep.hideDimension && gone.hideDimension;
    const bool reversed = dot(dirOf(gone), d) < 0;

    // Openings on either wall, placed where they are now.
    std::vector<Opening> moved;
    for (const Opening &o : project.openings()) {
        if (o.wallId != keep.id && o.wallId != gone.id)
            continue;
        const Wall &host = o.wallId == keep.id ? keep : gone;
        const Vec2 centre = host.start + dirOf(host) * o.offset;
        Opening m = o;
        m.wallId = joined.id;
        m.offset = dot(centre - joined.start, d);
        if (o.wallId == gone.id && reversed) {
            // Swing side and hinge jamb are told along the wall, which now runs the other way.
            m.swingFlipped = !m.swingFlipped;
            m.hingeAtEnd = !m.hingeAtEnd;
        }
        moved.push_back(m);
    }
    // Points and note arrows on either wall, placed where they are now.
    std::vector<Annotation> notes;
    for (const Annotation &an : project.annotations()) {
        if (an.host != keep.id && an.host != gone.id)
            continue;
        const Wall &host = an.host == keep.id ? keep : gone;
        const Vec2 hd = dirOf(host);
        const Vec2 at = host.start + hd * an.along + hd.perpendicular() * an.across;
        Annotation m = an;
        m.host = joined.id;
        m.along = dot(at - joined.start, d);
        m.across = dot(at - joined.start, d.perpendicular());
        notes.push_back(m);
    }
    project.replaceWall(joined);
    for (const Annotation &m : notes)
        project.replaceAnnotation(m);
    for (const Opening &m : moved)
        project.replaceOpening(m);
    project.removeWall(gone.id);
    return joined.id;
}

} // namespace hewn
