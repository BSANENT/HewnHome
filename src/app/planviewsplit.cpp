// Split a wall with one click, and join two walls in a line back into one.
// The Split wall tool shows where the cut goes and the two lengths it makes;
// type a distance from the nearer end for an exact cut. See core/splitjoin.h.
#include "planview.h"

#include "document.h"
#include "planscene.h"
#include "splitjoin.h"
#include "theme.h"

#include <QGraphicsItemGroup>
#include <QGraphicsPathItem>

using namespace hewn;

namespace {
Vec2 dirOf(const Wall &w) { return (w.end - w.start).normalized(); }
} // namespace

QString PlanView::splitWallHint() const
{
    if (m_splitWall)
        return tr("Click to split the wall here, or type the distance from the nearer end and press Return. "
                  "Doors and windows stay whole. Esc or Space stops.");
    return tr("Split wall: point at a wall to see where it splits, then click. Each piece keeps the wall's type; "
              "change one of them in Details. Join walls in the Edit menu puts two back together.");
}

void PlanView::clearWallSplitPreview()
{
    for (QGraphicsItem *item : m_splitItems)
        delete item;
    m_splitItems.clear();
}

void PlanView::updateWallSplitPreview(Vec2 p)
{
    clearWallSplitPreview();
    const Project &proj = m_doc->project();
    const Wall *w = nullptr;
    if (!m_typed.isEmpty() && m_splitWall)
        w = proj.wall(m_splitWall);  // typing: stay on the wall it started on
    if (!w)
        w = wallUnder(p);
    if (!w) {
        if (m_splitWall) {
            m_splitWall = 0;
            emit hintChanged(splitWallHint());
        }
        emit cursorInfo({});
        return;
    }
    if (w->curve) {
        m_splitWall = 0;
        emit cursorInfo(tr("A curved wall splits with its curve: make it straight in Details first"));
        return;
    }
    const bool hadWall = m_splitWall != 0;
    m_splitWall = w->id;
    if (!hadWall)
        emit hintChanged(splitWallHint());
    const Vec2 d = dirOf(*w);
    double along = dot(p - w->start, d);
    if (m_typed.isEmpty()) {
        m_splitFromEnd = along > w->length() / 2;
        // Snap to the middle, a door or window jamb, or else the grid along the wall.
        const double tol = 10.0 / std::max(1e-6, transform().m11());
        std::vector<double> marks = {w->length() / 2};
        for (const Opening &o : proj.openings())
            if (o.wallId == w->id) {
                marks.push_back(o.offset - o.width / 2);
                marks.push_back(o.offset + o.width / 2);
            }
        double best = tol;
        std::optional<double> hit;
        for (double m : marks)
            if (std::abs(m - along) < best)
                best = std::abs(m - along), hit = m;
        if (hit)
            along = *hit;
        else if (gridSnapOn()) {
            const double grid = proj.defaults.gridSpacing;
            along = std::round(along / grid) * grid;
        }
    } else if (const auto typed = units::parseLength(m_typed, proj.unitSystem)) {
        along = m_splitFromEnd ? w->length() - *typed : *typed;
    } else {
        emit cursorInfo(tr("Type a distance like 4' or 4' 6\", then Return"));
        return;
    }
    const auto cut = splitPoint(proj, w->id, along);
    if (!cut) {
        m_splitAlong = -1;
        emit cursorInfo(tr("Too close to the end of the wall to split"));
        return;
    }
    m_splitAlong = *cut;
    const Vec2 at = w->start + d * *cut, n = d.perpendicular();
    // A mark across the wall where it splits.
    const double half = w->thickness / 2 + units::inches(14);
    QPainterPath mark;
    mark.moveTo(toScene(at - n * half));
    mark.lineTo(toScene(at + n * half));
    QPen pen(theme().selection, 2.5);
    pen.setCosmetic(true);
    auto *line = m_scene->addPath(mark, pen);
    line->setZValue(55);
    line->setData(kKindRole, QStringLiteral("preview"));
    m_splitItems.push_back(line);
    // The two lengths it makes, on the wall's left side.
    const double off = w->thickness / 2 + units::inches(18);
    for (const auto &[a, b] : {std::pair{w->start, at}, std::pair{at, w->end}}) {
        auto *dim = PlanScene::makeDimension(a, b, off, units::formatLength(distance(a, b), proj.unitSystem));
        dim->setData(kKindRole, QStringLiteral("preview"));
        m_scene->addItem(dim);
        m_splitItems.push_back(dim);
    }
    emit cursorInfo(tr("Split into %1 and %2")
                        .arg(units::formatLength(*cut, proj.unitSystem), units::formatLength(w->length() - *cut, proj.unitSystem)));
}

void PlanView::commitWallSplit()
{
    const Project &proj = m_doc->project();
    const Wall *w = proj.wall(m_splitWall);
    if (!w || m_splitAlong < 0)
        return;
    const Id id = w->id;
    const double along = m_splitAlong;
    const QString a = units::formatLength(along, proj.unitSystem), b = units::formatLength(w->length() - along, proj.unitSystem);
    std::optional<Id> far;
    applyEdit(tr("Split wall"), [&](Project &p) { far = splitWall(p, id, along); });
    setTyped({});
    clearWallSplitPreview();
    if (far)
        emit cursorInfo(tr("Split into %1 and %2").arg(a, b));
    updateWallSplitPreview(m_cursor);
}

bool PlanView::splitWallHere(Vec2 at)
{
    const Wall *w = wallUnder(at);
    if (!w || w->curve)
        return false;
    const Id id = w->id;
    const double along = dot(at - w->start, dirOf(*w));
    const auto cut = splitPoint(m_doc->project(), id, along);
    if (!cut)
        return false;
    applyEdit(tr("Split wall"), [&](Project &p) { splitWall(p, id, *cut); });
    return true;
}

QString PlanView::joinSelectedWalls()
{
    const Project &proj = m_doc->project();
    std::vector<Id> walls;
    for (Id id : m_scene->selectedIds())
        if (proj.wall(id))
            walls.push_back(id);
    if (walls.size() == 1) {
        const Id other = joinPartner(proj, walls.front());
        if (!other)
            return tr("No wall carries on in a line from this one. Select the two walls to join.");
        walls.push_back(other);
    }
    if (walls.size() != 2)
        return tr("Select two walls that meet end to end in a line.");
    const QString why = whyNotJoin(proj, walls[0], walls[1]);
    if (!why.isEmpty())
        return why;
    const Wall *a = proj.wall(walls[0]), *b = proj.wall(walls[1]);
    const bool differ = a->kind != b->kind || std::abs(a->thickness - b->thickness) > 0.5 || std::abs(a->height - b->height) > 0.5;
    std::optional<Id> joined;
    applyEdit(tr("Join walls"), [&](Project &p) { joined = joinWalls(p, walls[0], walls[1]); });
    if (!joined)
        return tr("Couldn't join the walls.");
    selectOnly(*joined);
    const Wall *j = m_doc->project().wall(*joined);
    const QString len = j ? units::formatLength(j->length(), m_doc->project().unitSystem) : QString();
    return differ ? tr("Joined into one %1 wall; it took the longer wall's type, thickness and height").arg(len)
                  : tr("Joined into one %1 wall").arg(len);
}
