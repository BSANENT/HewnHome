// Guides from any corner: while drawing, a dotted line runs from a wall end or
// corner when the mouse lines up with it across or down the plan, and the point
// lines up exactly. Like CAD object tracking, with nothing to turn on.
#include "planview.h"

#include "document.h"
#include "planscene.h"
#include "theme.h"

#include <QGraphicsPathItem>

using namespace hewn;

bool PlanView::usesCornerGuides() const
{
    // The tools that put down points; not the camera, which only looks.
    return isDrawingTool() && m_tool != Tool::ElevationCamera && !(isWallTool() && m_arcSecond);
}

void PlanView::applyCornerGuide(SnapResult &r, QPointF viewPos, const Vec2 *anchor) const
{
    if (!m_snapOn || !m_snapOptions.cornerGuides || !usesCornerGuides())
        return;
    // Only where nothing firmer was found: a wall end, a middle or a wall win over a guide.
    if (r.kind != SnapKind::Grid && r.kind != SnapKind::None && r.kind != SnapKind::Angle)
        return;
    const Vec2 raw = toModel(mapToScene(viewPos.toPoint()));
    SnapSettings s = baseSnap();
    if (isWallTool())
        s.wallFaces = s.faceCorners = false;  // walls line up on their centre lines, like they join
    std::vector<Vec2> extra;
    if (m_chainStart)
        extra.push_back(*m_chainStart);  // close a run of walls square
    for (Vec2 c : m_points)
        extra.push_back(c);
    const bool onLine = anchor && r.kind == SnapKind::Angle;
    if (auto g = cornerGuide(m_doc->project(), raw, r.point, s, anchor, onLine, extra)) {
        // With ortho on and a first point, the point must stay on its ortho line.
        if (anchor && m_snapOptions.ortho && !onLine)
            return;
        r = {g->point, SnapKind::Guide};
        m_cornerGuide = std::move(g);
    }
}

void PlanView::showCornerGuide()
{
    if (!m_cornerGuide) {
        if (m_guideLines)
            m_guideLines->setVisible(false);
        return;
    }
    QPainterPath path;
    for (Vec2 from : m_cornerGuide->from) {
        // From a little past the corner to a little past the point, so it reads as a line through both.
        const Vec2 d = m_cornerGuide->point - from;
        const double len = d.length();
        if (len < 1)
            continue;
        const Vec2 u = d * (1.0 / len);
        const double over = 12.0 / std::max(1e-6, transform().m11());  // 12 px
        path.moveTo(toScene(from - u * over));
        path.lineTo(toScene(m_cornerGuide->point + u * over));
        // A small cross on the corner it comes from.
        const double c = 4.0 / std::max(1e-6, transform().m11());
        path.moveTo(toScene(from + Vec2{-c, -c}));
        path.lineTo(toScene(from + Vec2{c, c}));
        path.moveTo(toScene(from + Vec2{-c, c}));
        path.lineTo(toScene(from + Vec2{c, -c}));
    }
    if (!m_guideLines) {
        QPen pen(theme().selection, 1.3);
        pen.setDashPattern({2.0, 3.0});
        pen.setCosmetic(true);
        m_guideLines = m_scene->addPath(QPainterPath(), pen);
        m_guideLines->setZValue(46);
        m_guideLines->setData(kKindRole, QStringLiteral("preview"));
    }
    m_guideLines->setPath(path);
    m_guideLines->setVisible(true);
}
