#include "planview.h"

#include "commands.h"
#include "document.h"
#include "planscene.h"

#include <QGraphicsEllipseItem>
#include <QGraphicsPathItem>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QWheelEvent>
#include <cmath>

using namespace hewn;

namespace {
constexpr double kInitialScale = 40.0 / units::kMmPerFoot;  // about 40 px per foot
constexpr double kSnapPixels = 12.0;
constexpr double kMinScale = 0.005;
constexpr double kMaxScale = 2.0;
} // namespace

PlanView::PlanView(Document *doc, PlanScene *scene, QWidget *parent)
    : QGraphicsView(scene, parent), m_doc(doc), m_scene(scene)
{
    setRenderHint(QPainter::Antialiasing);
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setMouseTracking(true);
    setDragMode(QGraphicsView::RubberBandDrag);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // A large working area (about 1 km square) so panning never hits an edge.
    scene->setSceneRect(-500000, -500000, 1000000, 1000000);
    scale(kInitialScale, kInitialScale);
    centerOn(units::feet(20), -units::feet(15));
}

void PlanView::setTool(Tool tool)
{
    cancelTool();
    m_tool = tool;
    setDragMode(tool == Tool::Select ? QGraphicsView::RubberBandDrag : QGraphicsView::NoDrag);
    viewport()->setCursor(tool == Tool::Select ? Qt::ArrowCursor : Qt::CrossCursor);
    if (tool != Tool::Select)
        m_scene->clearSelection();
    emit hintChanged(hintForTool());
}

QString PlanView::hintForTool() const
{
    switch (m_tool) {
    case Tool::Select:
        return tr("Click to select. Drag to select an area. Press Delete to remove. Scroll to zoom, hold Space to pan.");
    case Tool::Wall:
        return m_anchor ? tr("Click to end this wall and start the next. Esc or double-click to stop.")
                        : tr("Click where the wall starts.");
    case Tool::Room:
        return m_anchor ? tr("Click the opposite corner of the room.") : tr("Click one corner of the room.");
    case Tool::Door:
        return tr("Click on a wall to place a door.");
    case Tool::Window:
        return tr("Click on a wall to place a window.");
    }
    return {};
}

const Vec2 *PlanView::angleAnchor() const
{
    // Only walls lock to 15-degree angles; a room's second corner is free.
    return m_tool == Tool::Wall && m_anchor ? &*m_anchor : nullptr;
}

SnapResult PlanView::snap(QPointF viewPos, const Vec2 *anchor) const
{
    const Vec2 raw = toModel(mapToScene(viewPos.toPoint()));
    if (!m_snapOn)
        return {raw, SnapKind::None};
    SnapSettings s;
    s.gridSpacing = m_doc->project().defaults.gridSpacing;
    s.tolerance = kSnapPixels / transform().m11();
    return snapPoint(m_doc->project(), raw, s, anchor);
}

// ----------------------------------------------------------------- drawing

void PlanView::drawBackground(QPainter *painter, const QRectF &rect)
{
    painter->fillRect(rect, QColor(252, 252, 250));
    const double px = transform().m11();
    const double minor = units::feet(1);
    const double major = units::feet(5);

    auto drawGrid = [&](double step, QColor color) {
        if (step * px < 6.0)
            return;  // too dense to be useful at this zoom
        QPen pen(color, 0);
        painter->setPen(pen);
        const double left = std::floor(rect.left() / step) * step;
        const double topY = std::floor(rect.top() / step) * step;
        QVector<QLineF> lines;
        for (double x = left; x < rect.right(); x += step)
            lines.append(QLineF(x, rect.top(), x, rect.bottom()));
        for (double y = topY; y < rect.bottom(); y += step)
            lines.append(QLineF(rect.left(), y, rect.right(), y));
        painter->drawLines(lines);
    };
    drawGrid(minor, QColor(234, 234, 230));
    drawGrid(major, QColor(214, 214, 208));
}

void PlanView::clearPreview()
{
    delete m_preview;  // deleting a QGraphicsItem removes it from its scene
    m_preview = nullptr;
    delete m_previewDim;
    m_previewDim = nullptr;
}

void PlanView::cancelTool()
{
    m_anchor.reset();
    clearPreview();
    emit hintChanged(hintForTool());
}

void PlanView::updatePreview(const Vec2 &p)
{
    clearPreview();
    if (!m_anchor)
        return;
    const Project &proj = m_doc->project();
    QPainterPath path;
    QPen pen(QColor(40, 110, 220), 2.0, Qt::DashLine);
    pen.setCosmetic(true);

    if (m_tool == Tool::Wall) {
        Wall w;
        w.start = *m_anchor;
        w.end = p;
        w.thickness = proj.defaults.exteriorWallThickness;
        Polygon o = w.outline();
        QPolygonF poly;
        for (Vec2 v : o)
            poly << toScene(v);
        path.addPolygon(poly);
        path.closeSubpath();
        if (distance(*m_anchor, p) > 1.0) {
            m_previewDim = PlanScene::makeDimension(*m_anchor, p, w.thickness / 2 + units::inches(18),
                                                    units::formatLength(distance(*m_anchor, p), proj.unitSystem));
            m_previewDim->setData(kKindRole, QStringLiteral("preview"));
            m_scene->addItem(m_previewDim);
        }
        emit cursorInfo(tr("Length %1").arg(units::formatLength(distance(*m_anchor, p), proj.unitSystem)));
    } else if (m_tool == Tool::Room) {
        const QRectF r = QRectF(toScene(*m_anchor), toScene(p)).normalized();
        path.addRect(r);
        const double wmm = std::abs(p.x - m_anchor->x);
        const double hmm = std::abs(p.y - m_anchor->y);
        emit cursorInfo(tr("%1 by %2, %3")
                            .arg(units::formatLength(wmm, proj.unitSystem), units::formatLength(hmm, proj.unitSystem),
                                 units::formatArea(wmm * hmm, proj.unitSystem)));
    }
    m_preview = m_scene->addPath(path, pen, QColor(40, 110, 220, 30));
    m_preview->setZValue(50);
    m_preview->setData(kKindRole, QStringLiteral("preview"));
}

void PlanView::finishRoom()
{
    m_anchor.reset();
    clearPreview();
    emit hintChanged(hintForTool());
}

void PlanView::placeOpening(const Vec2 &p)
{
    Project &proj = m_doc->project();
    const double tolerance = kSnapPixels / transform().m11() + proj.defaults.exteriorWallThickness;
    const Wall *best = nullptr;
    double bestDist = tolerance;
    for (const Wall &w : proj.walls()) {
        const double d = distance(p, closestPointOnSegment(p, w.start, w.end));
        if (d <= bestDist) {
            bestDist = d;
            best = &w;
        }
    }
    if (!best) {
        emit hintChanged(tr("Doors and windows go in a wall. Click on a wall."));
        return;
    }
    const OpeningKind kind = m_tool == Tool::Door ? OpeningKind::Door : OpeningKind::Window;
    Opening o = proj.makeOpening(best->id, kind, 0);
    const double len = best->length();
    if (o.width > len) {
        emit hintChanged(tr("This wall is too short for a %1 opening.").arg(units::formatLength(o.width, proj.unitSystem)));
        return;
    }
    const Vec2 dir = (best->end - best->start).normalized();
    double offset = dot(p - best->start, dir);
    // Round to the inch and keep the opening fully inside the wall.
    offset = std::round(offset / units::kMmPerInch) * units::kMmPerInch;
    o.offset = std::clamp(offset, o.width / 2, len - o.width / 2);
    m_doc->undoStack()->push(new AddOpeningCommand(m_doc, o));
}

// ----------------------------------------------------------------- input

void PlanView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && m_spaceDown)) {
        m_panning = true;
        m_panLast = event->pos();
        viewport()->setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (event->button() == Qt::RightButton) {
        cancelTool();
        return;
    }
    if (event->button() != Qt::LeftButton || m_tool == Tool::Select) {
        QGraphicsView::mousePressEvent(event);
        return;
    }

    const SnapResult s = snap(event->position(), angleAnchor());
    Project &proj = m_doc->project();

    switch (m_tool) {
    case Tool::Wall:
        if (!m_anchor) {
            m_anchor = s.point;
        } else if (distance(*m_anchor, s.point) > 1.0) {
            m_doc->undoStack()->push(new AddWallCommand(m_doc, proj.makeWall(*m_anchor, s.point)));
            // Chain: the next wall starts where this one ended.
            m_anchor = s.point;
        }
        break;
    case Tool::Room:
        if (!m_anchor) {
            m_anchor = s.point;
        } else {
            const Vec2 a = *m_anchor, b = s.point;
            if (std::abs(a.x - b.x) > 1.0 && std::abs(a.y - b.y) > 1.0) {
                const Polygon boundary{{a.x, a.y}, {b.x, a.y}, {b.x, b.y}, {a.x, b.y}};
                m_doc->undoStack()->push(makeRoomWithWallsCommand(m_doc, boundary, m_buildWalls));
            }
            finishRoom();
            return;
        }
        break;
    case Tool::Door:
    case Tool::Window:
        placeOpening(toModel(mapToScene(event->pos())));
        return;
    case Tool::Select:
        break;
    }
    emit hintChanged(hintForTool());
    updatePreview(s.point);
}

void PlanView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_panning) {
        const QPoint delta = event->pos() - m_panLast;
        m_panLast = event->pos();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        return;
    }

    if (m_tool == Tool::Wall || m_tool == Tool::Room) {
        const SnapResult s = snap(event->position(), angleAnchor());
        if (!m_snapMarker) {
            m_snapMarker = m_scene->addEllipse(-4, -4, 8, 8, QPen(QColor(40, 110, 220)), Qt::NoBrush);
            m_snapMarker->setFlag(QGraphicsItem::ItemIgnoresTransformations);
            m_snapMarker->setZValue(60);
            m_snapMarker->setData(kKindRole, QStringLiteral("preview"));
        }
        m_snapMarker->setVisible(true);
        m_snapMarker->setPos(toScene(s.point));
        m_snapMarker->setBrush(s.kind == SnapKind::Endpoint ? QBrush(QColor(40, 110, 220)) : Qt::NoBrush);
        if (m_anchor)
            updatePreview(s.point);
        else
            emit cursorInfo({});
    } else if (m_snapMarker) {
        m_snapMarker->setVisible(false);
    }
    QGraphicsView::mouseMoveEvent(event);
}

void PlanView::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_panning) {
        m_panning = false;
        viewport()->setCursor(m_spaceDown ? Qt::OpenHandCursor
                                          : (m_tool == Tool::Select ? Qt::ArrowCursor : Qt::CrossCursor));
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
}

void PlanView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (m_tool == Tool::Wall) {
        cancelTool();
        return;
    }
    QGraphicsView::mouseDoubleClickEvent(event);
}

void PlanView::showEvent(QShowEvent *event)
{
    QGraphicsView::showEvent(event);
    if (!m_shown) {
        m_shown = true;
        zoomToFit();  // frames a 40' x 30' starting area on an empty plan
    }
}

void PlanView::wheelEvent(QWheelEvent *event)
{
    // Pinch-style zoom on trackpads and mouse wheels alike.
    const double factor = std::pow(1.0015, event->angleDelta().y());
    zoomBy(factor);
}

void PlanView::zoomBy(double factor)
{
    const double current = transform().m11();
    const double target = std::clamp(current * factor, kMinScale, kMaxScale);
    scale(target / current, target / current);
}

void PlanView::zoomToFit()
{
    QRectF bounds;
    for (QGraphicsItem *item : m_scene->items())
        if (item != m_snapMarker && item->isVisible() && !(item->flags() & QGraphicsItem::ItemIgnoresTransformations))
            bounds |= item->sceneBoundingRect();
    if (bounds.isEmpty())
        bounds = QRectF(0, -units::feet(30), units::feet(40), units::feet(30));
    fitInView(bounds.adjusted(-units::feet(5), -units::feet(5), units::feet(5), units::feet(5)), Qt::KeepAspectRatio);
}

void PlanView::deleteSelection()
{
    const auto ids = m_scene->selectedIds();
    if (ids.empty())
        return;
    auto *cmd = new DeleteCommand(m_doc, ids);
    if (cmd->isEmpty()) {
        delete cmd;
        return;
    }
    m_doc->undoStack()->push(cmd);
}

void PlanView::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Escape:
        if (m_anchor)
            cancelTool();
        else
            m_scene->clearSelection();
        return;
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        deleteSelection();
        return;
    case Qt::Key_Space:
        if (!event->isAutoRepeat()) {
            m_spaceDown = true;
            viewport()->setCursor(Qt::OpenHandCursor);
        }
        return;
    default:
        QGraphicsView::keyPressEvent(event);
    }
}

void PlanView::keyReleaseEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        m_spaceDown = false;
        viewport()->setCursor(m_tool == Tool::Select ? Qt::ArrowCursor : Qt::CrossCursor);
        return;
    }
    QGraphicsView::keyReleaseEvent(event);
}
