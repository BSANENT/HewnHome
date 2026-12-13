// PlanView's beam tool: click a beam's two ends on the floor it stands over
// (wall faces, ends and the grid snap; type a length and angle like the Wall
// tool), and drag beams to move them or their free ends to stretch them.
// The model work is in core/beams.
#include "planview.h"

#include "beams.h"
#include "commands.h"
#include "document.h"
#include "foundation.h"
#include "planscene.h"

#include <QPainterPath>

using namespace hewn;

QString PlanView::beamHint() const
{
    const Project &p = m_doc->project();
    const bool top = !p.levels().empty() && p.levels().back().id == p.activeLevel();
    const QString what = top ? tr("ceiling") : tr("floor above");
    if (m_anchor)
        return tr("Click where the beam ends, or type a length like 14' and press Return. An end on a wall bears on it; "
                  "a free end gets a post.");
    return tr("%1 beam in the %2: click where it starts. Draw it square to the joists (the arrow on the framing plan); "
              "it is sized from the load it carries.")
        .arg(m_beamFlush ? tr("Flush") : tr("Dropped"), what);
}

void PlanView::setBeamFlush(bool flush)
{
    m_beamFlush = flush;
    if (m_tool != Tool::Beam)
        setTool(Tool::Beam);
    else
        emit hintChanged(beamHint());
}

QPainterPath PlanView::beamPreview(Vec2 a, Vec2 b)
{
    QPainterPath path;
    const Project &proj = m_doc->project();
    if (distance(a, b) < 1.0)
        return path;
    const Vec2 u = (b - a).normalized(), n = u.perpendicular() * units::inches(2.625);
    QPolygonF poly{toScene(a + n), toScene(b + n), toScene(b - n), toScene(a - n)};
    poly << poly.first();
    path.addPolygon(poly);
    m_previewDim = PlanScene::makeDimension(a, b, units::inches(18), units::formatLength(distance(a, b), proj.unitSystem));
    m_previewDim->setData(kKindRole, QStringLiteral("preview"));
    m_scene->addItem(m_previewDim);
    // How it would be sized, as it is drawn.
    Project trial = proj;
    const Id id = addFloorBeam(trial, trial.activeLevel(), a, b, m_beamFlush);
    const BeamDesign d = designBeam(trial, *floorBeam(trial, id));
    emit cursorInfo(tr("Length %1 · %2 · carries %3 of %4")
                        .arg(units::formatLength(distance(a, b), proj.unitSystem), d.sizeName,
                             units::formatLength(d.tributary, proj.unitSystem), d.carriesFloor ? tr("floor") : tr("ceiling")));
    return path;
}

bool PlanView::commitBeamPoint(Vec2 point)
{
    if (!m_anchor) {
        m_anchor = point;
        setTyped({});
        emit hintChanged(beamHint());
        return true;
    }
    const Vec2 a = *m_anchor;
    if (distance(a, point) < units::inches(12)) {
        setTyped({});
        return true;
    }
    Id id = 0;
    const bool flush = m_beamFlush;
    applyEdit(tr("Add beam"), [&](Project &p) { id = addFloorBeam(p, p.activeLevel(), a, point, flush); });
    cancelTool();
    emit hintChanged(beamHint());
    selectIds({id});
    const Project &p = m_doc->project();
    if (const FloorBeam *b = floorBeam(p, id)) {
        const BeamDesign d = designBeam(p, *b);
        emit cursorInfo(d.problems.isEmpty() ? tr("%1: %2, longest span %3").arg(d.mark, d.sizeName, units::formatLength(d.longestSpan, p.unitSystem))
                                             : tr("%1: %2").arg(d.mark, d.problems.front()));
    }
    return true;
}

void PlanView::beamDrag(const Drag &d, Project &proj, Vec2 raw)
{
    FloorBeam *b = floorBeam(proj, d.hit.id);
    const FloorBeam *was = floorBeam(d.before, d.hit.id);
    if (!b || !was)
        return;
    const auto system = proj.unitSystem;
    if (d.hit.kind == HitKind::FloorBeam) {
        // Sideways only when it is square with the house: beams usually slide along the joists.
        Vec2 delta = raw - d.pressModel;
        if (m_snapOn)
            delta = snapToGrid(delta, units::inches(1));
        b->a = was->a + delta, b->b = was->b + delta;
        emit cursorInfo(tr("Moved %1").arg(units::formatLength(delta.length(), system)));
        return;
    }
    const bool atStart = d.hit.edge == 0;
    const Vec2 other = atStart ? was->b : was->a;
    Vec2 at = m_snapOn ? snap(mapFromScene(toScene(raw)), &other).point : raw;
    if (std::abs(at.x - other.x) < std::abs(at.y - other.y) * 0.08)
        at.x = other.x;
    else if (std::abs(at.y - other.y) < std::abs(at.x - other.x) * 0.08)
        at.y = other.y;
    // Posts keep their places along the beam from the end that stays.
    const double oldLen = distance(was->a, was->b), newLen = distance(other, at);
    (atStart ? b->a : b->b) = at;
    b->posts.clear();
    for (double x : was->posts) {
        const double fromOther = atStart ? oldLen - x : x;
        const bool movedEnd = atStart ? x < 1.0 : x > oldLen - 1.0;
        const double kept = movedEnd ? newLen : std::min(fromOther, newLen);
        b->posts.push_back(atStart ? newLen - kept : kept);
    }
    std::sort(b->posts.begin(), b->posts.end());
    emit cursorInfo(tr("Beam %1 long").arg(units::formatLength(newLen, system)));
}
