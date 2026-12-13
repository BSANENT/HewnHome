#include "refpoints.h"

#include "units.h"

#include <cmath>
#include <map>
#include <set>

namespace hewn {

namespace {

Vec2 fixtureRight(const Fixture &f) { return f.facing.perpendicular(); }  // across its width

} // namespace

void attachPoint(const Project &p, Annotation &pt)
{
    pt.host = 0;
    pt.along = pt.across = 0;
    const Vec2 at = pt.start;
    // A wall: on its centre line or within its thickness (plus a little).
    double best = 1e18;
    for (const Wall &w : p.walls()) {
        if (w.level != pt.level || w.length() < 1)
            continue;
        const Vec2 d = (w.end - w.start).normalized();
        const double along = dot(at - w.start, d), across = dot(at - w.start, d.perpendicular());
        if (along < -w.thickness / 2 - 1 || along > w.length() + w.thickness / 2 + 1)
            continue;
        const double gap = std::abs(across) - w.thickness / 2;
        if (gap <= units::inches(1) && std::abs(across) < best) {
            best = std::abs(across);
            pt.host = w.id;
            pt.along = along;
            pt.across = across;
        }
    }
    if (pt.host)
        return;
    // A fixture: inside its footprint.
    for (const Fixture &f : p.fixtures()) {
        if (f.level != pt.level)
            continue;
        const Vec2 r = fixtureRight(f);
        const double x = dot(at - f.position, r), y = dot(at - f.position, f.facing);
        if (std::abs(x) <= f.width / 2 + 1 && std::abs(y) <= f.depth / 2 + 1) {
            pt.host = f.id;
            pt.along = x;
            pt.across = y;
            return;
        }
    }
}

void attachLeader(const Project &p, Annotation &note)
{
    note.endPoint = 0;
    for (const Annotation &a : p.annotations())
        if (a.kind == AnnotationKind::Point && a.level == note.level && distance(a.start, note.end) < 1.0)
            note.endPoint = a.id;
    Annotation tip = note;
    tip.start = note.end;
    attachPoint(p, tip);
    note.host = note.endPoint ? 0 : tip.host;
    note.along = tip.along;
    note.across = tip.across;
}

namespace {
// Where something riding on a wall or fixture is now, or false if its host is gone.
bool hostedAt(const Project &p, const Annotation &a, Vec2 &now)
{
    if (const Wall *w = p.wall(a.host); w && w->length() >= 1) {
        const Vec2 d = (w->end - w->start).normalized();
        now = w->start + d * std::min(a.along, w->length() + w->thickness / 2) + d.perpendicular() * a.across;
        return true;
    }
    if (const Fixture *f = p.fixture(a.host)) {
        now = f->position + fixtureRight(*f) * a.along + f->facing * a.across;
        return true;
    }
    return false;
}
} // namespace

bool resolveReferences(Project &p)
{
    bool changed = false;
    std::vector<Annotation> notes(p.annotations().begin(), p.annotations().end());
    std::map<Id, Vec2> where;
    for (Annotation &a : notes) {
        if (a.kind != AnnotationKind::Point)
            continue;
        if (a.host) {
            Vec2 now = a.start;
            if (!hostedAt(p, a, now)) {
                a.host = 0;  // its wall or fixture is gone: it stays put
                changed = true;
            }
            if (distance(now, a.start) > 0.01) {
                a.start = a.end = now;
                changed = true;
            }
        }
        where[a.id] = a.start;
    }
    // Note leaders: the tip follows its point, wall or fixture.
    for (Annotation &a : notes) {
        if (a.kind != AnnotationKind::Note || !a.leader)
            continue;
        Vec2 now = a.end;
        if (a.endPoint) {
            if (auto it = where.find(a.endPoint); it != where.end())
                now = it->second;
            else {
                a.endPoint = 0;
                changed = true;
            }
        } else if (a.host && !hostedAt(p, a, now)) {
            a.host = 0;
            changed = true;
        }
        if (distance(now, a.end) > 0.01) {
            a.end = now;
            changed = true;
        }
    }
    for (Annotation &a : notes) {
        if (a.kind != AnnotationKind::Dimension)
            continue;
        for (auto [ref, end] : {std::pair<Id *, Vec2 *>{&a.startPoint, &a.start}, {&a.endPoint, &a.end}}) {
            if (!*ref)
                continue;
            if (auto it = where.find(*ref); it != where.end()) {
                if (distance(*end, it->second) > 0.01) {
                    *end = it->second;
                    changed = true;
                }
            } else {
                *ref = 0;
                changed = true;
            }
        }
    }
    if (changed)
        for (const Annotation &a : notes)
            p.replaceAnnotation(a);
    return changed;
}

Id pointAt(const Project &p, Vec2 at, double tolerance)
{
    Id best = 0;
    double d = tolerance;
    for (const Annotation &a : p.annotations())
        if (a.kind == AnnotationKind::Point && a.level == p.activeLevel() && distance(a.start, at) <= d) {
            d = distance(a.start, at);
            best = a.id;
        }
    return best;
}

QString nextPointName(const Project &p)
{
    std::set<QString> used;
    for (const Annotation &a : p.annotations())
        if (a.kind == AnnotationKind::Point)
            used.insert(a.text);
    for (char c = 'A'; c <= 'Z'; ++c)
        if (!used.count(QString(QLatin1Char(c))))
            return QString(QLatin1Char(c));
    for (int n = 1;; ++n)
        if (!used.count(QStringLiteral("P%1").arg(n)))
            return QStringLiteral("P%1").arg(n);
}

} // namespace hewn
