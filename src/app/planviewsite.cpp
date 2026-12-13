// The site plan's own editing: placing, picking and dragging trees, shrubs and
// landscape lights (see landscape.h).
#include "planview.h"

#include "commands.h"
#include "document.h"
#include "landscape.h"
#include "planscene.h"
#include "theme.h"

#include <QMouseEvent>

using namespace hewn;

void PlanView::startSiteTool(int kind)
{
    m_siteTool = std::clamp(kind, 0, int(kLastLandscapeKind) + 1);
    if (!m_siteTool) {
        viewport()->setCursor(Qt::ArrowCursor);
        return;
    }
    if (m_tool != Tool::Select)
        setTool(Tool::Select);
    viewport()->setCursor(Qt::CrossCursor);
    emit hintChanged(tr("Click to place a %1. Esc when done; drag one to move it, Delete removes it.")
                         .arg(landscapeKindName(LandscapeKind(m_siteTool - 1)).toLower()));
}

bool PlanView::sitePress(QMouseEvent *event)
{
    const Vec2 raw = toModel(mapToScene(event->pos()));
    if (m_siteTool) {
        const Vec2 at = m_snapOn ? snapToGrid(raw, units::inches(6)) : raw;
        const auto kind = LandscapeKind(m_siteTool - 1);
        Id id = 0;
        applyEdit(tr("Add %1").arg(landscapeKindName(kind).toLower()), [&](Project &p) { id = addLandscapeItem(p, kind, at); });
        selectIds({id});
        return true;
    }
    const Id id = hitLandscape(m_doc->project(), raw, 12.0 / transform().m11());
    if (!id) {
        m_scene->clearSelection();
        return true;  // nothing else on the site plan is picked
    }
    Hit hit;
    hit.kind = HitKind::Landscape;
    hit.id = id;
    hit.point = raw;
    if (!(event->modifiers() & Qt::ShiftModifier))
        m_scene->clearSelection();
    selectIds({id});
    m_drag = Drag{hit, raw, event->pos(), m_doc->project(), false};
    return true;
}

bool PlanView::siteDrag(const Drag &d, Project &proj, Vec2 raw)
{
    LandscapeItem *it = landscapeItem(proj, d.hit.id);
    const LandscapeItem *was = landscapeItem(d.before, d.hit.id);
    if (!it || !was)
        return false;
    Vec2 delta = raw - d.pressModel;
    if (m_snapOn)
        delta = snapToGrid(delta, units::inches(6));
    it->at = was->at + delta;
    emit cursorInfo(tr("Moved %1 %2").arg(landscapeKindName(it->kind).toLower(), units::formatLength(delta.length(), proj.unitSystem)));
    return true;
}
