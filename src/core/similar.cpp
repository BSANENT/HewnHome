#include "similar.h"
#include "finishes.h"

#include <QCoreApplication>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <map>

namespace hewn {

namespace {
QString tr(const char *text) { return QCoreApplication::translate("hewn::similar", text); }
bool near(double a, double b) { return std::abs(a - b) < 1.0; }

Id openingLevel(const Project &p, const Opening &o)
{
    const Wall *w = p.wall(o.wallId);
    return w ? w->level : 0;
}
} // namespace

ItemKind itemKind(const Project &p, Id id)
{
    if (const Wall *w = p.wall(id))
        return w->divider ? ItemKind::Divider : ItemKind::Wall;
    if (const Opening *o = p.opening(id))
        return o->kind == OpeningKind::Door ? ItemKind::Door : ItemKind::Window;
    if (p.room(id))
        return ItemKind::Room;
    if (p.stair(id))
        return ItemKind::Stair;
    if (p.fixture(id))
        return ItemKind::Fixture;
    if (const Annotation *a = p.annotation(id)) {
        switch (a->kind) {
        case AnnotationKind::Note: return ItemKind::Note;
        case AnnotationKind::Dimension: return ItemKind::Dimension;
        case AnnotationKind::Point: return ItemKind::Point;
        case AnnotationKind::Revision: return ItemKind::Revision;
        }
    }
    if (p.deck(id))
        return ItemKind::Deck;
    return ItemKind::None;
}

QString itemKindName(ItemKind kind, bool plural)
{
    switch (kind) {
    case ItemKind::Wall: return plural ? tr("walls") : tr("wall");
    case ItemKind::Divider: return plural ? tr("room dividers") : tr("room divider");
    case ItemKind::Door: return plural ? tr("doors") : tr("door");
    case ItemKind::Window: return plural ? tr("windows") : tr("window");
    case ItemKind::Room: return plural ? tr("rooms") : tr("room");
    case ItemKind::Stair: return plural ? tr("stairs") : tr("stair");
    case ItemKind::Fixture: return plural ? tr("cabinets and fixtures") : tr("cabinet or fixture");
    case ItemKind::Note: return plural ? tr("notes") : tr("note");
    case ItemKind::Dimension: return plural ? tr("dimensions") : tr("dimension");
    case ItemKind::Point: return plural ? tr("reference points") : tr("reference point");
    case ItemKind::Revision: return plural ? tr("revision clouds") : tr("revision cloud");
    case ItemKind::Deck: return plural ? tr("decks and patios") : tr("deck or patio");
    case ItemKind::None: break;
    }
    return plural ? tr("other things") : tr("other thing");
}

std::vector<Id> similarItems(const Project &p, const std::vector<Id> &picked)
{
    std::vector<Id> out;
    auto add = [&](Id id) {
        if (!itemLocked(p, id) && std::find(out.begin(), out.end(), id) == out.end())
            out.push_back(id);
    };
    for (Id id : picked) {
        add(id);
        if (const Wall *w = p.wall(id)) {
            for (const Wall &o : p.allWalls())
                if (o.level == w->level && o.divider == w->divider && o.kind == w->kind && near(o.thickness, w->thickness) &&
                    (o.curve != 0) == (w->curve != 0))
                    add(o.id);
        } else if (const Opening *o = p.opening(id)) {
            const Id level = openingLevel(p, *o);
            for (const Opening &x : p.openings())
                if (x.kind == o->kind && openingLevel(p, x) == level && near(x.width, o->width) && near(x.height, o->height) &&
                    (x.kind == OpeningKind::Door ? x.doorStyle == o->doorStyle : x.windowStyle == o->windowStyle))
                    add(x.id);
        } else if (const Room *r = p.room(id)) {
            const RoomType t = roomTypeOf(*r);
            for (const Room &x : p.rooms())
                if (x.level == r->level && roomTypeOf(x) == t)
                    add(x.id);
        } else if (const Stair *s = p.stair(id)) {
            for (const Stair &x : p.stairs())
                if (x.level == s->level)
                    add(x.id);
        } else if (const Fixture *f = p.fixture(id)) {
            for (const Fixture &x : p.fixtures())
                if (x.level == f->level && x.kind == f->kind && near(x.width, f->width))
                    add(x.id);
        } else if (const Annotation *a = p.annotation(id)) {
            for (const Annotation &x : p.annotations())
                if (x.level == a->level && x.kind == a->kind)
                    add(x.id);
        } else if (const Deck *d = p.deck(id)) {
            for (const Deck &x : p.decks())
                if (x.level == d->level && x.kind == d->kind)
                    add(x.id);
        }
    }
    return out;
}

Id itemLayer(const Project &p, Id id)
{
    if (const Wall *w = p.wall(id))
        return w->layer;
    if (const Opening *o = p.opening(id))
        return o->layer;
    if (const Room *r = p.room(id))
        return r->layer;
    if (const Stair *s = p.stair(id))
        return s->layer;
    if (const Fixture *f = p.fixture(id))
        return f->layer;
    if (const Annotation *a = p.annotation(id))
        return a->layer;
    if (const Deck *d = p.deck(id))
        return d->layer;
    return 0;
}

bool itemLocked(const Project &p, Id id)
{
    const Id layer = itemLayer(p, id);
    return layer && p.isLayerLocked(layer);
}

QString describeItems(const Project &p, const std::vector<Id> &ids)
{
    std::map<ItemKind, int> counts;
    for (Id id : ids)
        ++counts[itemKind(p, id)];
    QStringList parts;
    for (auto [kind, n] : counts)
        parts << QStringLiteral("%1 %2").arg(n).arg(itemKindName(kind, n != 1));
    if (parts.size() <= 1)
        return parts.join(QString());
    const QString last = parts.takeLast();
    return tr("%1 and %2").arg(parts.join(QStringLiteral(", ")), last);
}

} // namespace hewn
