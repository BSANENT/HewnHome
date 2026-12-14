#include "planview.h"
#include "similar.h"
#include "openingsizes.h"

#include "builtins.h"
#include "beams.h"
#include "landscape.h"
#include "drafting.h"
#include "plandims.h"
#include "section.h"
#include <QContextMenuEvent>
#include "refpoints.h"
#include "annotations.h"
#include "theme.h"

#include "commands.h"
#include "decks.h"
#include "roof.h"
#include "document.h"
#include "fixtures.h"
#include "planscene.h"
#include "presets.h"
#include "stairs.h"
#include "trace.h"
#include "editing.h"
#include "finishes.h"
#include "foundation.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>

#include <QGraphicsEllipseItem>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QInputDialog>
#include <QMessageBox>
#include <QCursor>
#include <QFontMetricsF>
#include <QTimer>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>
#include <QWheelEvent>
#include <cmath>

using namespace hewn;

namespace {
constexpr double kInitialScale = 40.0 / units::kMmPerFoot;  // about 40 px per foot
constexpr double kSnapPixels = 12.0;
constexpr double kMinScale = 0.005;
constexpr double kMaxScale = 2.0;
double crossZ(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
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

    m_entry = new QLabel(viewport());
    m_entry->setStyleSheet(
        QStringLiteral("QLabel { background: white; border: 1px solid %1; border-radius: 4px; padding: 3px 6px; color: #1e1e1e; }")
            .arg(theme().selection.name()));
    m_entry->hide();
    // Later, never inside the selection change: updateSpanDims deletes scene
    // items, and code that selects items one by one while walking
    // scene->items() (Select all, selectIds) would then touch deleted ones.
    connect(scene, &QGraphicsScene::selectionChanged, this, &PlanView::scheduleSpanDims);
    connect(doc, &Document::changed, this, &PlanView::scheduleSpanDims);
}

void PlanView::setTool(Tool tool)
{
    if (m_tool != Tool::Select && tool != m_tool)
        m_lastTool = m_tool;  // Space or Enter in Select brings it back
    m_connectFirst = 0;
    m_splitRoom = 0;
    m_splitWall = 0;
    clearWallSplitPreview();
    m_cornerGuide.reset();
    showCornerGuide();
    m_bumpWall = 0;
    cancelTool();
    emit cursorInfo({});
    if (tool != Tool::Note)
        m_pendingDetail.clear();
    m_openingTemplate.reset();
    m_closet = false;
    m_matchSource = 0;
    if (tool == Tool::MatchProperties) {
        // A wall, door or window already selected is what gets copied.
        const auto ids = m_scene->selectedIds();
        if (ids.size() == 1 && canMatchFrom(m_doc->project(), ids.front()))
            m_matchSource = ids.front();
    }
    m_tool = tool;
    setDragMode(tool == Tool::Select ? QGraphicsView::RubberBandDrag : QGraphicsView::NoDrag);
    viewport()->setCursor(tool == Tool::Select ? Qt::ArrowCursor : Qt::CrossCursor);
    if (tool != Tool::Select && !m_matchSource)
        m_scene->clearSelection();
    emit hintChanged(hintForTool());
    emit toolChanged(tool);
}

QString PlanView::hintForTool() const
{
    switch (m_tool) {
    case Tool::Select:
        return tr("Drag a corner to reshape, a wall to move it, a door or window to slide it. Click a selected wall's orange "
                  "size to type a new one. Double-click a room to set its type. Drag empty space to select an area; "
                  "Delete removes. Scroll to zoom, hold Space to pan.");
    case Tool::Wall:
    case Tool::InsideWall:
        if (m_wallShape != WallShape::Straight)
            return (m_tool == Tool::Wall ? wallTypes().at(size_t(m_wallType)).name + QStringLiteral(". ") : QString()) + arcHint();
        return (m_tool == Tool::Wall ? wallTypes().at(size_t(m_wallType)).name + QStringLiteral(": ") : QString()) +
               (m_anchor ? tr("Click to end this wall, or type a length like 12' 6\" (and an angle: 12' 6\" < 45) and press Return. Esc or double-click to stop.")
                        : tr("Click where the wall starts."));
    case Tool::Room:
        if (m_closet)
            return m_anchor ? tr("Click the opposite corner, or type a size like 2 x 6 and press Return. Under 4' 6\" deep it is a reach-in, deeper a walk-in.")
                            : tr("Closet: click one corner, on the walls' centre lines. It gets walls, a door and shelving with a rod, sized to the space.");
        return m_anchor ? tr("Click the opposite corner, or type a size like 12 x 14 and press Return.")
                        : tr("Click one corner of the room.");
    case Tool::Deck:
        if (m_outdoorKind != OutdoorKind::Deck)
            return m_anchor ? tr("Click the opposite corner, or type a size like 4 x 30 and press Return.")
                            : tr("%1: click one corner. Use Any shape on the bar below for curves and angles.").arg(outdoorKindName(m_outdoorKind));
        return m_anchor ? tr("Click the opposite corner, or type a size like 12 x 16 and press Return. The side against the house gets a ledger, the others a railing.")
                        : tr("Click one corner of the deck or porch, usually on the outside face of a wall.");
    case Tool::OutdoorShape:
        if (m_points.size() >= 3)
            return tr("Click the next corner, or click the first corner, double-click or press Return to finish.");
        return m_anchor ? tr("Click the next corner, or type a length and press Return.")
                        : tr("%1: click the first corner.").arg(outdoorKindName(m_outdoorKind));
    case Tool::RoofPlane:
        if (m_points.size() >= 3)
            return tr("%1 in 12 roof plane: click the next corner, or click the first corner or press Return to finish.").arg(m_roofPlanePitch);
        return m_anchor ? (m_points.size() == 1 ? tr("Click the other end of the eave this plane slopes up from.")
                                                : tr("Click the next corner, or type a length and press Return."))
                        : tr("Draw a roof plane: click one end of its eave (the low edge). It joins the automatic roof; the higher roof shows.");
    case Tool::CustomRoom:
        if (m_points.size() >= 3)
            return tr("Click the next corner or type a length. Click the first corner, double-click or press Return to finish.");
        return m_anchor ? tr("Click the next corner, or type a length and press Return.")
                        : tr("Click the first corner of the room.");
    case Tool::Stairs:
        return m_anchor ? tr("Point the way up and click. Change width or make it L-shaped in Details.")
                        : tr("Click where the bottom step starts.");
    case Tool::Preset:
        return tr("Click where the %1's lower-left corner goes. Cmd+R turns it a quarter turn. Walls and items come with it; change any of them after.")
            .arg(roomPresets().at(size_t(m_preset)).name.toLower());
    case Tool::Fixture:
        return fixtureSpec(m_fixtureKind).againstWall
                   ? tr("Click to place the %1. Near a wall it backs up against it; R turns it, Shift+R back; resize it in Details.")
                         .arg(fixtureSpec(m_fixtureKind).name.toLower())
                   : tr("Click to place the %1. R turns it a quarter, Shift+R back; resize it in Details.").arg(fixtureSpec(m_fixtureKind).name.toLower());
    case Tool::Point:
        return tr("Click to place a reference point to measure to. On a wall or cabinet it moves with it; "
                  "give it a height in Details to put it on the story pole.");
    case Tool::MovePoints:
        return m_anchor ? tr("Click where that point goes. Esc cancels.")
                        : tr("Click a base point on the selection: a wall corner, end, reference point or cabinet centre.");
    case Tool::Note:
        if (m_noteLeader)
            return m_anchor ? tr("Click where the note's words go, then type it.")
                            : tr("Click what the note points to (a wall, cabinet or reference point), then where its words go.");
        return tr("Click where the note goes, then type it. Drag a note to move it; change its words in Details.");
    case Tool::Dimension:
        if (m_dimEnd)
            return tr("Move to one side to place the dimension line, then click.");
        return m_anchor ? tr("Click the second point, or type a length and press Return.")
                        : tr("Click the first point to measure from. Corners and wall ends snap.");
    case Tool::TraceScale:
        return m_anchor ? tr("Click the other end of that line. You'll type its real length next.")
                        : tr("Click one end of a line on the sketch whose length you know, like a wall with a dimension.");
    case Tool::TraceMove:
        return m_anchor ? tr("Click where that point should go.")
                        : tr("Click a point on the sketch, like a corner, then click where it should go.");
    case Tool::Door:
        if (isDoorless(m_doorStyle))
            return tr("%1: point at a wall to see where it goes, then click. Pick another style above.").arg(doorStyleName(m_doorStyle));
        return tr("%1 door: point at a wall to see where it goes, then click. Pick another style above.").arg(doorStyleName(m_doorStyle));
    case Tool::Window:
        return tr("%1 window: point at a wall to see where it goes, then click. Pick another style above.").arg(windowStyleName(m_windowStyle));
    case Tool::SplitRoom:
    case Tool::ConnectRooms:
        return draftingHint();
    case Tool::BumpOut:
        return bumpHint();
    case Tool::SplitWall:
        return splitWallHint();  // planviewsplit.cpp
    case Tool::MatchProperties: {
        const Project &p = m_doc->project();
        if (const Wall *w = p.wall(m_matchSource))
            return tr("Copying a %1 %2 wall, %3 high: click other walls to match it. Alt-click picks something else to copy; Esc stops.")
                .arg(units::formatLength(w->thickness, p.unitSystem), w->kind == WallKind::Exterior ? tr("exterior") : tr("interior"),
                     units::formatLength(w->height, p.unitSystem));
        if (const Opening *o = p.opening(m_matchSource))
            return tr("Copying a %1 %2 %3: click other %4 to match it. Alt-click picks something else to copy; Esc stops.")
                .arg(units::formatLength(o->width, p.unitSystem) + QStringLiteral(" x ") + units::formatLength(o->height, p.unitSystem),
                     (o->kind == OpeningKind::Door ? doorStyleName(o->doorStyle) : windowStyleName(o->windowStyle)).toLower(),
                     o->kind == OpeningKind::Door ? tr("door") : tr("window"), o->kind == OpeningKind::Door ? tr("doors") : tr("windows"));
        return tr("Match properties: click the wall, door or window to copy from.");
    }
    case Tool::Beam:
        return beamHint();  // planviewbeams.cpp
    case Tool::Measure:
        return m_measureStart && !m_measureEnd ? tr("Click the second point. Nothing is added to the plan.")
                                               : tr("Tape measure: click two points to measure between them. Nothing is added to the plan; Esc clears it.");
    case Tool::ElevationCamera:
        return m_anchor ? tr("Point the way to look and click. Everything behind you is cut away.")
                        : tr("Click where to stand for an elevation: outside the house, or inside it for a cut-away view.");
    }
    return {};
}

bool PlanView::isDrawingTool() const
{
    return isWallTool() || isRectTool() || isPolygonTool() || m_tool == Tool::Stairs ||
           m_tool == Tool::Dimension || m_tool == Tool::ElevationCamera || m_tool == Tool::Beam || m_tool == Tool::Measure;
}

bool PlanView::drawsLines() const
{
    return isWallTool() || isPolygonTool() || m_tool == Tool::Stairs || (m_tool == Tool::Dimension && !m_dimEnd) ||
           m_tool == Tool::Beam;
}

WallKind PlanView::wallKind() const
{
    return m_tool == Tool::InsideWall ? WallKind::Interior : wallTypes().at(size_t(m_wallType)).kind;
}

bool PlanView::keepsStraight() const
{
    // Walls, beams and the sides of rooms; not dimensions or moves, which go where they are put.
    return m_snapOptions.keepStraight && (isWallTool() || isPolygonTool() || m_tool == Tool::Beam);
}

const Vec2 *PlanView::angleAnchor() const
{
    // Only walls lock to 15-degree angles; a room's second corner is free, and so
    // is the point a curve bends through.
    if (isWallTool() && m_wallShape == WallShape::Arc && m_arcSecond)
        return nullptr;
    if (m_tool == Tool::Measure)
        return nullptr;  // the tape measure goes point to point, with no angle steps
    return drawsLines() && m_anchor ? &*m_anchor : nullptr;
}

void PlanView::setSnapOptions(const SnapSettings &options)
{
    m_snapOptions = options;
    m_snapOptions.ignoreWalls.clear();
}

SnapSettings PlanView::baseSnap() const
{
    SnapSettings s = m_snapOptions;
    s.gridSpacing = m_doc->project().defaults.gridSpacing;
    s.tolerance = kSnapPixels / transform().m11();
    s.ortho = false;
    s.keepStraight = false;  // only lines drawn from a point (snapUnlocked) and wall end handles
    s.preferCentreLine = true;
    return s;
}

SnapResult PlanView::snap(QPointF viewPos, const Vec2 *anchor) const
{
    m_cornerGuide.reset();
    SnapResult r = snapUnlocked(viewPos, anchor);
    // Keep straight holds with snapping off too: a wall drawn a little off
    // square is square, until the mouse is clearly off at an angle.
    if (anchor && !m_snapOn && keepsStraight() && !m_snapOptions.ortho) {
        const Vec2 raw = toModel(mapToScene(viewPos.toPoint()));
        SnapSettings s = baseSnap();
        if (const auto base = straightBase(m_doc->project(), *anchor, raw, s))
            r = {projectOnOrtho(*anchor, raw, raw, 90.0, *base), SnapKind::Angle};
    }
    // Ortho lock: from a first point, whatever was snapped to slides onto the
    // nearest ortho line toward the mouse. It holds with snapping off too, as in CAD.
    if (anchor && m_snapOptions.ortho) {
        const Vec2 raw = toModel(mapToScene(viewPos.toPoint()));
        if (distance(raw, *anchor) > 1e-6) {
            const Vec2 on = projectOnOrtho(*anchor, raw, r.point, m_snapOptions.orthoStepDegrees);
            if (distance(on, r.point) > 0.5)
                r = {on, SnapKind::Angle};
        }
    }
    applyCornerGuide(r, viewPos, anchor);  // planviewguides.cpp
    return r;
}

SnapResult PlanView::snapUnlocked(QPointF viewPos, const Vec2 *anchor) const
{
    const Vec2 raw = toModel(mapToScene(viewPos.toPoint()));
    if (!m_snapOn)
        return {raw, SnapKind::None};
    SnapSettings s = baseSnap();
    s.ortho = m_snapOptions.ortho;
    s.keepStraight = keepsStraight();
    s.preferCentreLine = isWallTool();
    // A custom room closes when you come back to its first corner.
    if (isPolygonTool() && m_points.size() >= 3 && distance(raw, m_points.front()) <= s.tolerance)
        return {m_points.front(), SnapKind::Endpoint};
    const Project &proj = m_doc->project();
    const bool measuring = m_tool == Tool::Dimension || m_tool == Tool::Point || m_tool == Tool::Note || m_tool == Tool::MovePoints ||
                           m_tool == Tool::Measure;
    if (measuring) {
        // Reference points first, then the corners of the walls, then the centre of a fixture.
        if (const Id pt = pointAt(proj, raw, s.tolerance * 1.5))
            return {proj.annotation(pt)->start, SnapKind::Endpoint};
        {
            double best = s.tolerance;
            std::optional<Vec2> corner;
            for (Vec2 c : wallFaceCorners(proj, proj.activeLevel()))
                if (distance(raw, c) <= best) {
                    best = distance(raw, c);
                    corner = c;
                }
            if (corner)
                return {*corner, SnapKind::Endpoint};
        }
        for (const Fixture &f : proj.fixtures())
            if (f.level == proj.activeLevel() && distance(f.position, raw) <= s.tolerance)
                return {f.position, SnapKind::Endpoint};
    }
    if (m_tool == Tool::Point) {
        // On a wall: its nearer face, at the spot clicked (to the nearest inch).
        for (const Wall &w : proj.walls()) {
            if (!proj.onActiveLevel(w) || w.length() < 1)
                continue;
            const Vec2 d = (w.end - w.start).normalized();
            const double along = dot(raw - w.start, d), across = dot(raw - w.start, d.perpendicular());
            if (along >= 0 && along <= w.length() && std::abs(across) <= w.thickness / 2 + s.tolerance * 0.5) {
                const double a = std::round(along / units::inches(1)) * units::inches(1);
                return {w.start + d * a + d.perpendicular() * (across < 0 ? -w.thickness / 2 : w.thickness / 2), SnapKind::OnWall};
            }
        }
        if (const SnapResult r = snapPoint(proj, raw, s, nullptr); r.kind == SnapKind::Endpoint)
            return r;
        return {snapToGrid(raw, units::inches(1)), SnapKind::Grid};
    }
    return snapPoint(proj, raw, s, anchor);
}

// ----------------------------------------------------------------- drawing

void PlanView::drawBackground(QPainter *painter, const QRectF &rect)
{
    placeQuickTools();  // follows the selection as the view pans and zooms
    painter->fillRect(rect, theme().paper);
    const double px = transform().m11();
    const bool metric = m_doc->project().unitSystem == units::System::Metric;
    const double minor = metric ? 500.0 : units::feet(1);
    const double major = metric ? 2500.0 : units::feet(5);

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
    drawGrid(minor, theme().gridMinor);
    drawGrid(major, theme().gridMajor);
}

void PlanView::clearPreview()
{
    clearReadouts();
    delete m_closingGhost;
    m_closingGhost = nullptr;
    delete m_preview;  // deleting a QGraphicsItem removes it from its scene
    m_preview = nullptr;
    delete m_previewDim;
    m_previewDim = nullptr;
    delete m_guide;
    m_guide = nullptr;
}

void PlanView::cancelTool()
{
    setTyped({});
    m_anchor.reset();
    m_arcSecond.reset();
    m_chainStart.reset();
    m_chainWalls.clear();
    m_dimEnd.reset();
    m_points.clear();
    clearPreview();
    updateEntryLabel();
    clearMeasure();
    emit hintChanged(hintForTool());
}

void PlanView::updatePreview(const Vec2 &p)
{
    clearPreview();
    if (!m_anchor)
        return;
    if (drawArcPreview(p))
        return;
    const Project &proj = m_doc->project();
    QPainterPath path;
    QPen pen(theme().selection, 2.0, Qt::DashLine);
    pen.setCosmetic(true);

    if (isWallTool()) {
        Wall w;
        w.start = *m_anchor;
        w.end = p;
        w.thickness = wallKind() == WallKind::Interior ? proj.defaults.interiorWallThickness
                                                       : proj.defaults.exteriorWallThickness;
        if (drawingDivider()) {
            w.thickness = 0;  // a room divider is a line
            path.moveTo(toScene(w.start));
            path.lineTo(toScene(w.end));
        } else {
            Polygon o = w.outline();
            QPolygonF poly;
            for (Vec2 v : o)
                poly << toScene(v);
            path.addPolygon(poly);
            path.closeSubpath();
        }
        if (distance(*m_anchor, p) > 1.0) {
            m_previewDim = PlanScene::makeDimension(*m_anchor, p, w.thickness / 2 + units::inches(18),
                                                    units::formatLength(distance(*m_anchor, p), proj.unitSystem));
            m_previewDim->setData(kKindRole, QStringLiteral("preview"));
            m_scene->addItem(m_previewDim);
        }
        // Polar tracking: on a 15-degree line (or the ortho step), a guide runs through the start point,
        // and the angle shows with the length.
        const Vec2 d = p - *m_anchor;
        double deg = std::atan2(d.y, d.x) * 180.0 / M_PI;
        if (deg < 0)
            deg += 360;
        const double step = m_snapOptions.ortho ? m_snapOptions.orthoStepDegrees : m_snapOptions.angleStepDegrees;
        double base = 0;
        if (!m_snapOptions.ortho && keepsStraight())
            if (const auto b = straightBase(proj, *m_anchor, p, baseSnap()))
                base = *b;  // held straight: square, or in line with a wall already drawn
        const double nearest = base + std::round((deg - base) / (base != 0 ? 90.0 : step)) * (base != 0 ? 90.0 : step);
        if (distance(*m_anchor, p) > 1.0 && std::abs(deg - nearest) < 0.05) {
            const Vec2 u = d.normalized();
            const double reach = units::feet(400);
            QPainterPath guide;
            guide.moveTo(toScene(*m_anchor - u * reach));
            guide.lineTo(toScene(*m_anchor + u * reach));
            QPen gp(theme().selection, 1.0, Qt::DashDotLine);
            gp.setCosmetic(true);
            m_guide = m_scene->addPath(guide, gp);
            m_guide->setZValue(45);
            m_guide->setData(kKindRole, QStringLiteral("preview"));
        }
        emit cursorInfo(tr("Length %1 · %2°")
                            .arg(units::formatLength(distance(*m_anchor, p), proj.unitSystem))
                            .arg(QString::number(std::fmod(std::round(deg * 10) / 10, 360.0))));
        updateClosingGhost();
    } else if (m_tool == Tool::MovePoints) {
        path.moveTo(toScene(*m_anchor));
        path.lineTo(toScene(p));
        // The selection's outline, carried along.
        const Selection sel = gather(proj, m_moveIds);
        const Vec2 dv = p - *m_anchor;
        for (const Wall &w : sel.walls) {
            QPolygonF poly;
            for (Vec2 v : w.outline())
                poly << toScene(v + dv);
            path.addPolygon(poly);
            path.closeSubpath();
        }
        for (const Fixture &f : sel.fixtures) {
            QPolygonF poly;
            for (Vec2 v : f.outline())
                poly << toScene(v + dv);
            path.addPolygon(poly);
            path.closeSubpath();
        }
        emit cursorInfo(tr("%1 %2").arg(m_moveCopy ? tr("Copy") : tr("Move"), units::formatLength(dv.length(), proj.unitSystem)));
    } else if (m_tool == Tool::Beam) {
        path = beamPreview(*m_anchor, p);  // planviewbeams.cpp
    } else if (m_tool == Tool::ElevationCamera) {
        if (distance(*m_anchor, p) > 1.0) {
            // An eye, an arrow the way it looks, and the cut line across it.
            const Vec2 look = (p - *m_anchor).normalized(), across = look.perpendicular();
            const double cutHalf = units::feet(6), head = units::inches(12);
            path.moveTo(toScene(*m_anchor));
            path.lineTo(toScene(p));
            path.moveTo(toScene(p - look * head + across * head * 0.6));
            path.lineTo(toScene(p));
            path.lineTo(toScene(p - look * head - across * head * 0.6));
            path.moveTo(toScene(*m_anchor - across * cutHalf));
            path.lineTo(toScene(*m_anchor + across * cutHalf));
            path.addEllipse(toScene(*m_anchor), units::inches(8), units::inches(8));
        }
        emit cursorInfo(tr("Looking %1").arg(compassWord(p - *m_anchor)));
    } else if (m_tool == Tool::Note) {
        path.moveTo(toScene(*m_anchor));
        path.lineTo(toScene(p));
        emit cursorInfo(tr("Click where the note's words go"));
    } else if (m_tool == Tool::Dimension) {
        const Vec2 end = m_dimEnd ? *m_dimEnd : p;
        if (distance(*m_anchor, end) > 1.0) {
            const double offset = m_dimEnd ? dimensionOffset(p) : 0.0;
            m_previewDim = PlanScene::makeDimension(*m_anchor, end, offset,
                                                    units::formatLength(distance(*m_anchor, end), proj.unitSystem));
            m_previewDim->setData(kKindRole, QStringLiteral("preview"));
            m_scene->addItem(m_previewDim);
        }
        emit cursorInfo(tr("Length %1").arg(units::formatLength(distance(*m_anchor, end), proj.unitSystem)));
    } else if (m_tool == Tool::Stairs) {
        if (distance(*m_anchor, p) > 1.0) {
            Stair s;  // a preview only, so it takes no id
            s.level = proj.activeLevel();
            s.start = *m_anchor;
            s.direction = (p - *m_anchor).normalized();
            s.width = proj.defaults.stairWidth;
            s.shape = m_stairShape;
            path = PlanScene::stairSymbol(proj, s);
            const StairLayout layout = layoutStair(proj, s);
            emit cursorInfo(tr("%1 risers of %2, %3 deep")
                                .arg(layout.risers)
                                .arg(units::formatLength(layout.riser, proj.unitSystem, 8))
                                .arg(units::formatLength((layout.risers - 1) * layout.tread, proj.unitSystem)));
        }
    } else if (isPolygonTool()) {
        QPolygonF poly;
        for (Vec2 v : m_points)
            poly << toScene(v);
        poly << toScene(p);
        path.addPolygon(poly);  // open outline; the fill shows the closed shape
        Polygon closed = m_points;
        closed.push_back(p);
        emit cursorInfo(tr("Side %1, area %2")
                            .arg(units::formatLength(distance(*m_anchor, p), proj.unitSystem),
                                 units::formatArea(area(closed), proj.unitSystem)));
    } else if (m_tool == Tool::TraceScale || m_tool == Tool::TraceMove) {
        path.moveTo(toScene(*m_anchor));
        path.lineTo(toScene(p));
        if (m_tool == Tool::TraceScale)
            emit cursorInfo(tr("Measures %1 at the sketch's current scale").arg(units::formatLength(distance(*m_anchor, p), proj.unitSystem)));
    } else if (isRectTool()) {
        const QRectF r = QRectF(toScene(*m_anchor), toScene(p)).normalized();
        path.addRect(r);
        const double wmm = std::abs(p.x - m_anchor->x);
        const double hmm = std::abs(p.y - m_anchor->y);
        emit cursorInfo(tr("%1 by %2, %3")
                            .arg(units::formatLength(wmm, proj.unitSystem), units::formatLength(hmm, proj.unitSystem),
                                 units::formatArea(wmm * hmm, proj.unitSystem)));
    }
    m_preview = m_scene->addPath(path, pen, QColor(theme().selection.red(), theme().selection.green(), theme().selection.blue(), 30));
    m_preview->setZValue(50);
    m_preview->setData(kKindRole, QStringLiteral("preview"));
}

void PlanView::finishRoom()
{
    setTyped({});
    m_anchor.reset();
    clearPreview();
    emit hintChanged(hintForTool());
}

void PlanView::setOutdoor(OutdoorKind kind, bool anyShape)
{
    m_outdoorKind = kind;
    m_outdoorAnyShape = anyShape;
    setTool(anyShape ? Tool::OutdoorShape : Tool::Deck);
    emit hintChanged(hintForTool());
}

void PlanView::startClosetTool()
{
    setTool(Tool::Room);
    m_closet = true;
    emit hintChanged(hintForTool());
    emit toolChanged(Tool::Room);
}

void PlanView::setRoofPlanePitch(double pitch)
{
    m_roofPlanePitch = std::clamp(pitch, 0.0, 24.0);
    setTool(Tool::RoofPlane);
}

void PlanView::finishCustomRoom()
{
    if (m_tool == Tool::OutdoorShape) {
        if (m_points.size() >= 3 && std::abs(area(m_points)) > 1.0) {
            const Deck deck = m_doc->project().makeDeck(m_points, m_outdoorKind);
            applyEdit(tr("Add %1").arg(deck.name.toLower()), [&](Project &p) { p.addDeck(deck); });
        }
        cancelTool();
        return;
    }
    if (m_tool == Tool::RoofPlane) {
        if (m_points.size() >= 3 && std::abs(area(m_points)) > 1.0) {
            Project before = m_doc->project();
            CustomRoofPlane plane;
            plane.id = m_doc->project().nextId();
            plane.level = m_doc->project().activeLevel();
            plane.outline = m_points;
            plane.baseEdge = 0;
            plane.pitch = m_roofPlanePitch;
            // Over the house the eave sits on the wall top. Off the house, like a porch
            // or lean-to, the high side tucks in at the wall top, under the main eaves.
            const Project &proj = m_doc->project();
            double top = 0;
            for (const Wall &w : proj.walls())
                if (w.level == plane.level && w.kind == WallKind::Exterior)
                    top = std::max(top, w.height);
            if (top <= 0)
                top = proj.defaults.wallHeight;
            Vec2 centre{0, 0};
            for (Vec2 v : m_points)
                centre = centre + v;
            centre = centre * (1.0 / double(m_points.size()));
            const Polygon house = exteriorOutline(proj, plane.level);
            if (house.size() >= 3 && !containsPoint(house, centre)) {
                const Vec2 a = m_points[0], b = m_points[1];
                const Vec2 n = (b - a).normalized().perpendicular();
                double run = 0;
                for (Vec2 v : m_points)
                    run = std::max(run, std::abs(dot(v - a, n)));
                plane.baseHeight = std::max(units::feet(7), top - run * m_roofPlanePitch / 12.0);
            } else {
                plane.baseHeight = top;
            }
            m_doc->project().roofPlanes.push_back(plane);
            m_doc->notifyChanged();
            m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Draw roof plane"), std::move(before), m_doc->project()));
        }
        cancelTool();
        return;
    }
    if (m_points.size() >= 3 && area(m_points) > 1.0)
        // Built walls go inside the outline drawn: its size is the outside of the walls.
        m_doc->undoStack()->push(makeRoomWithWallsCommand(
            m_doc, m_buildWalls ? roomOutlineForOutsideFaces(m_doc->project(), m_points) : m_points, m_buildWalls));
    cancelTool();
}

void PlanView::setRoomPreset(int index)
{
    m_preset = std::clamp(index, 0, int(roomPresets().size()) - 1);
    setTool(Tool::Preset);
}

void PlanView::showPresetPreview(const Vec2 &corner)
{
    clearPreview();
    const RoomPreset &preset = roomPresets().at(size_t(m_preset));
    Project scratch;  // draw the room and its items as they would land, without touching the plan
    scratch.defaults = m_doc->project().defaults;
    QPainterPath path;
    QPolygonF outline;
    for (Vec2 v : presetOutline(preset, corner, m_presetTurned))
        outline << toScene(v);
    outline << outline.first();
    path.addPolygon(outline);
    addRoomPreset(scratch, preset, corner, m_presetTurned, true, m_furnish);
    for (const Fixture &f : scratch.fixtures())
        path.addPath(PlanScene::fixtureSymbol(f));
    QPen pen(theme().selection, 1.5);
    pen.setCosmetic(true);
    m_preview = m_scene->addPath(path, pen, QColor(theme().selection.red(), theme().selection.green(), theme().selection.blue(), 30));
    m_preview->setZValue(50);
    m_preview->setData(kKindRole, QStringLiteral("preview"));
    const double w = units::feet(m_presetTurned ? preset.depth : preset.width), d = units::feet(m_presetTurned ? preset.width : preset.depth);
    emit cursorInfo(tr("%1, %2 x %3").arg(preset.name, units::formatLength(w, m_doc->project().unitSystem),
                                          units::formatLength(d, m_doc->project().unitSystem)));
}

void PlanView::setFixtureKind(FixtureKind kind)
{
    if (kind != m_fixtureKind)
        m_fixtureWidth = m_fixtureHeight = 0;
    m_fixtureKind = kind;
    setTool(Tool::Fixture);
}

Fixture PlanView::fixtureAt(const Vec2 &cursor) const
{
    const Project &proj = m_doc->project();
    const FixtureSpec &spec = fixtureSpec(m_fixtureKind);
    Fixture f;
    f.level = proj.activeLevel();
    f.kind = m_fixtureKind;
    f.facing = {0, -1};
    f.width = spec.width;
    f.depth = spec.depth;
    f.height = spec.height;
    f.elevation = spec.elevation;
    f.cabinetStyle = proj.defaults.cabinetDoors;
    if (m_fixtureWidth > 0)
        f.width = m_fixtureWidth;
    if (m_fixtureHeight > 0)
        f.height = m_fixtureHeight;
    f.layer = proj.layerForFixture(m_fixtureKind);
    // R turns it a quarter at a time (Shift+R back). Unturned, it backs up
    // against a wall it is near; turned, it goes exactly as turned.
    for (int k = 0; k < m_fixtureTurns; ++k)
        f.facing = Vec2{f.facing.y, -f.facing.x};
    const double reach = units::inches(24) + kSnapPixels / transform().m11();
    if (m_fixtureTurns == 0 && placeAgainstWall(proj, f, cursor, reach)) {
        if (const Wall *w = wallBehind(proj, f)) {
            const Vec2 dir = (w->end - w->start).normalized();
            const double along = dot(f.position - w->start, dir);
            if (const auto c = nearestWallCentre(*w, along))
                f.position = f.position + dir * (*c - along);
        }
        return f;
    }
    f.position = gridSnapOn() ? snapToGrid(cursor, proj.defaults.gridSpacing) : cursor;
    return f;
}

void PlanView::showFixturePreview(const Vec2 &cursor)
{
    clearPreview();
    const Fixture f = fixtureAt(cursor);
    QPen pen(theme().selection, 1.5);
    pen.setCosmetic(true);
    QPainterPath path = PlanScene::fixtureSymbol(f);
    path.addPath(PlanScene::fixtureText(f));
    bool centred = false;
    if (const Wall *w = wallBehind(m_doc->project(), f)) {
        const double along = dot(f.position - w->start, (w->end - w->start).normalized());
        if ((centred = isWallCentre(*w, along)))
            path.addPath(centreMark(*w, along));
    }
    m_preview = m_scene->addPath(path, pen, QColor(theme().selection.red(), theme().selection.green(), theme().selection.blue(), 30));
    m_preview->setZValue(50);
    m_preview->setData(kKindRole, QStringLiteral("preview"));
    showReadouts(f.outline(), {});
    emit cursorInfo(tr("%1, %2 wide%3").arg(fixtureSpec(f.kind).name, units::formatLength(f.width, m_doc->project().unitSystem),
                                             centred ? tr(" · centred") : QString()));
}

const std::vector<PlanView::WallType> &PlanView::wallTypes()
{
    static const std::vector<WallType> types{
        {tr("Exterior wall"), WallKind::Exterior, 0.0, 0.0},
        {tr("Exterior wall, 2x4"), WallKind::Exterior, units::inches(4.5), 0.0},
        {tr("Interior wall"), WallKind::Interior, 0.0, 0.0},
        {tr("Plumbing wall, 2x6"), WallKind::Interior, units::inches(6.5), 0.0},
        {tr("Half wall, 42\""), WallKind::Interior, 0.0, units::inches(42)},
        {tr("Room divider"), WallKind::Interior, 0.0, 0.0, true},
    };
    return types;
}

void PlanView::setWallType(int index)
{
    m_wallType = std::clamp(index, 0, int(wallTypes().size()) - 1);
    if (wallTypes().at(size_t(m_wallType)).divider)
        m_wallShape = WallShape::Straight;  // dividers are straight lines
    if (m_tool != Tool::Wall)
        setTool(Tool::Wall);
    else
        emit hintChanged(hintForTool());
}

void PlanView::setDoorStyle(DoorStyle s)
{
    m_openingTemplate.reset();
    m_doorStyle = s;
    if (m_tool != Tool::Door)
        setTool(Tool::Door);
}

void PlanView::setWindowStyle(WindowStyle s)
{
    m_openingTemplate.reset();
    m_windowStyle = s;
    if (m_tool != Tool::Window)
        setTool(Tool::Window);
}

std::optional<Opening> PlanView::openingAt(const Vec2 &p, QString *problem)
{
    Project &proj = m_doc->project();
    const double tolerance = kSnapPixels / transform().m11() + proj.defaults.exteriorWallThickness;
    const Wall *best = nullptr;
    double bestDist = tolerance;
    for (const Wall &w : proj.walls()) {
        if (!proj.onActiveLevel(w) || w.phase == Phase::Demolish)
            continue;
        const double d = distance(p, closestPointOnSegment(p, w.start, w.end));
        if (d <= bestDist) {
            bestDist = d;
            best = &w;
        }
    }
    if (!best) {
        if (problem)
            *problem = tr("Doors and windows go in a wall. Click on a wall.");
        return std::nullopt;
    }
    const OpeningKind kind = m_openingTemplate ? m_openingTemplate->kind : m_tool == Tool::Door ? OpeningKind::Door : OpeningKind::Window;
    Opening o = proj.makeOpening(best->id, kind, 0);
    if (m_openingTemplate) {
        // A copied door or window: the same style, size, sill, header and finish.
        const Id id = o.id;
        o = *m_openingTemplate;
        o.id = id;
        o.wallId = best->id;
        o.offset = 0;
    } else if (kind == OpeningKind::Door) {
        o.width = typicalWidth(o.doorStyle);
        hewn::setDoorStyle(o, m_doorStyle, proj.defaults);
    } else {
        o.windowStyle = m_windowStyle;
        o.width = typicalWidth(m_windowStyle);
    }
    const double len = best->length();
    if (best->curve) {
        // A curved wall: it gets a flat section of its own where it is clicked (placeOpening).
        const auto arc = curveArc(proj, best->curve);
        if (!arc || o.width + units::inches(4) > 2 * arc->radius || o.width > arc->length()) {
            if (problem)
                *problem = tr("This curved wall is too small for a %1 opening.").arg(units::formatLength(o.width, proj.unitSystem));
            return std::nullopt;
        }
    } else if (o.width > len) {
        if (problem)
            *problem = tr("This wall is too short for a %1 opening.").arg(units::formatLength(o.width, proj.unitSystem));
        return std::nullopt;
    }
    const Vec2 dir = (best->end - best->start).normalized();
    double offset = dot(p - best->start, dir);
    // Round to the inch, or snap to the middle of the wall or of a room's stretch of
    // it, and keep the opening fully inside the wall.
    offset = std::round(offset / units::kMmPerInch) * units::kMmPerInch;
    if (const auto c = nearestWallCentre(*best, offset))
        offset = *c;
    o.offset = o.width >= len ? len / 2 : std::clamp(offset, o.width / 2, len - o.width / 2);
    // Smart guides: line up with the centre of a door or window across the plan.
    if (const auto g = guidedOffset(*best, o, o.offset, nullptr))
        o.offset = *g;
    // New windows share the head height most windows on this floor have.
    if (kind == OpeningKind::Window && !m_openingTemplate)
        if (const auto head = commonWindowHead(proj, best->level); head && *head - o.height >= units::inches(12))
            o.sill = *head - o.height;
    if (kind == OpeningKind::Door) {
        // Smart default: doors swing into the room (outside doors into the house).
        const Vec2 c = best->start + dir * o.offset;
        const Vec2 n = dir.perpendicular() * (best->thickness / 2 + units::inches(12));
        auto inRoom = [&proj](Vec2 pt) {
            return std::any_of(proj.rooms().begin(), proj.rooms().end(),
                               [&](const Room &r) { return proj.onActiveLevel(r) && containsPoint(r.boundary, pt); });
        };
        o.swingFlipped = !inRoom(c + n) && inRoom(c - n);
        // The cursor a little to one side of the wall's centre line: the door swings
        // into that side's room. A little to one end of the door: the hinges go there.
        const Vec2 side = dir.perpendicular();
        const double across = dot(p - c, side), along = dot(p - c, dir);
        if (std::abs(across) > units::inches(0.5))
            o.swingFlipped = across < 0;
        if ((o.doorStyle == DoorStyle::Hinged || o.doorStyle == DoorStyle::Dutch || o.doorStyle == DoorStyle::EntrySidelights ||
             o.doorStyle == DoorStyle::Barn || o.doorStyle == DoorStyle::FoldingPatio) && std::abs(along) > units::inches(2))
            o.hingeAtEnd = along > 0;
    }
    return o;
}

void PlanView::showOpeningPreview(const Vec2 &p)
{
    clearPreview();
    const std::optional<Opening> o = openingAt(p);
    if (!o) {
        emit cursorInfo({});
        return;
    }
    const Wall *w = m_doc->project().wall(o->wallId);
    const Vec2 dir = (w->end - w->start).normalized();
    const Vec2 n = dir.perpendicular();
    const Vec2 c = w->start + dir * o->offset;
    const double t = w->thickness / 2 + 2.0;
    QPainterPath path;
    QPolygonF gap;
    for (Vec2 v : {c - dir * (o->width / 2) + n * t, c + dir * (o->width / 2) + n * t, c + dir * (o->width / 2) - n * t,
                   c - dir * (o->width / 2) - n * t})
        gap << toScene(v);
    gap << gap.first();
    path.addPolygon(gap);
    path.addPath(PlanScene::openingSymbol(*w, *o));
    const bool centred = isWallCentre(*w, o->offset);
    if (centred)
        path.addPath(centreMark(*w, o->offset));
    QPainterPath guide;
    const bool lined = guidedOffset(*w, *o, o->offset, &guide).has_value();
    path.addPath(guide);
    QPen pen(theme().selection, 2.0);
    pen.setCosmetic(true);
    m_preview = m_scene->addPath(path, pen, QColor(theme().selection.red(), theme().selection.green(), theme().selection.blue(), 70));
    m_preview->setZValue(50);
    m_preview->setData(kKindRole, QStringLiteral("preview"));
    const auto system = m_doc->project().unitSystem;
    // Distances from the opening's edges to the wall ends help place it.
    const double left = o->offset - o->width / 2, right = w->length() - o->offset - o->width / 2;
    emit cursorInfo(tr("%1 %2, %3 wide · %4 and %5 to the wall ends%6")
                        .arg(o->kind == OpeningKind::Door ? doorStyleName(o->doorStyle) : windowStyleName(o->windowStyle),
                             o->kind == OpeningKind::Door ? tr("door") : tr("window"),
                             units::formatLength(o->width, system), units::formatLength(left, system),
                             units::formatLength(right, system), centred ? tr(" · centred") : QString()) +
                    (lined ? tr(" · lined up") : QString()) +
                    (o->kind == OpeningKind::Window ? tr(" · head %1").arg(units::formatLength(o->sill + o->height, system)) : QString()));
}

void PlanView::placeOpening(const Vec2 &p)
{
    QString problem;
    const std::optional<Opening> o = openingAt(p, &problem);
    if (!o) {
        explainClick(problem);
        return;
    }
    clearPreview();
    if (const Wall *w = m_doc->project().wall(o->wallId); w && w->curve) {
        applyEdit(o->kind == OpeningKind::Door ? tr("Add door to curved wall") : tr("Add window to curved wall"),
                  [&](Project &proj) { addOpeningOnCurve(proj, *o, p); });
        return;
    }
    m_doc->undoStack()->push(new AddOpeningCommand(m_doc, *o));
}

// "north", "northeast" and so on, for a direction on the plan (north is up).
QString PlanView::compassWord(Vec2 d)
{
    static const char *names[] = {QT_TR_NOOP("east"), QT_TR_NOOP("northeast"), QT_TR_NOOP("north"), QT_TR_NOOP("northwest"),
                                  QT_TR_NOOP("west"), QT_TR_NOOP("southwest"), QT_TR_NOOP("south"), QT_TR_NOOP("southeast")};
    const double deg = std::atan2(d.y, d.x) * 180.0 / M_PI;
    const int k = (int(std::lround(deg / 45.0)) % 8 + 8) % 8;
    return tr(names[k]);
}

// ----------------------------------------------------------------- input

void PlanView::contextMenuEvent(QContextMenuEvent *event)
{
    if (m_tool != Tool::Select) {
        QGraphicsView::contextMenuEvent(event);
        return;
    }
    const Vec2 at = toModel(mapToScene(event->pos()));
    const Hit hit = hitTest(m_doc->project(), at, kSnapPixels / transform().m11());
    const auto selected = m_scene->selectedIds();
    if (hit.kind != HitKind::None && hit.id && std::find(selected.begin(), selected.end(), hit.id) == selected.end())
        selectIds({hit.id});
    emit contextMenuRequested(event->globalPos(), at, !m_scene->selectedIds().empty());
    event->accept();
}

void PlanView::mousePressEvent(QMouseEvent *event)
{
    m_lastPressPos = event->pos();
    if (m_inlineEdit && event->type() != QEvent::MouseButtonDblClick)
        m_inlineEdit->setObjectName(QStringLiteral("cancelled"));  // a click away leaves a double-click box as it was
    if (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && m_spaceDown)) {
        m_spacePanned = m_spaceDown;
        m_panning = true;
        m_panLast = event->pos();
        viewport()->setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (event->button() == Qt::RightButton) {
        cancelTool();
        return;
    }
    if (m_scene->mode() == PlanMode::Foundation && event->button() == Qt::LeftButton && foundationPress(event))
        return;  // posts and girders under a framed floor
    if (m_scene->mode() == PlanMode::Site && event->button() == Qt::LeftButton && sitePress(event))
        return;  // trees, shrubs and landscape lights (planviewsite.cpp)
    if (m_scene->mode() != PlanMode::Floor) {
        // The foundation and framing plans are worked out from the floor plan, not drawn.
        if (event->button() == Qt::LeftButton && m_tool != Tool::Select)
            explainClick(tr("This plan is worked out from the floor plan, so nothing is drawn on it. "
                            "Pick Floor plan in Show to draw walls, rooms, doors and windows."));
        return;
    }
    if (m_tool == Tool::Select && event->button() == Qt::LeftButton && issueMarkerClick(event->pos()))
        return;
    if (m_tool == Tool::Measure && event->button() == Qt::LeftButton) {
        measureClick(snap(event->position(), angleAnchor()).point);
        return;
    }
    if (m_tool == Tool::Select && event->button() == Qt::LeftButton && editSpanAt(event->pos()))
        return;
    if (m_tool == Tool::Select && event->button() == Qt::LeftButton && shiftClickSelect(event))
        return;
    if (m_tool == Tool::Select && event->button() == Qt::LeftButton && beginDrag(event))
        return;
    if (event->button() != Qt::LeftButton || m_tool == Tool::Select) {
        QGraphicsView::mousePressEvent(event);
        return;
    }

    if (m_tool == Tool::TraceScale || m_tool == Tool::TraceMove) {
        // Sketch points are picked where clicked: snapping to the grid would throw the scale off.
        const Vec2 at = toModel(mapToScene(event->pos()));
        if (!m_anchor) {
            m_anchor = at;
            emit hintChanged(hintForTool());
            return;
        }
        const Vec2 a = *m_anchor;
        const Tool tool = m_tool;
        cancelTool();
        if (tool == Tool::TraceMove) {
            applyEdit(tr("Move sketch"), [&](Project &p) {
                if (TraceImage *t = traceFor(p, p.activeLevel()))
                    t->origin = t->origin + (at - a);
            });
        } else if (distance(a, at) > 1.0) {
            bool ok = false;
            const QString text = QInputDialog::getText(this, tr("Set sketch scale"),
                                                       tr("How long is that line really? For example 12' 6\" or 3.8 m."),
                                                       QLineEdit::Normal, {}, &ok);
            if (!ok)
                return;
            const auto length = units::parseLength(text, m_doc->project().unitSystem);
            if (!length || *length <= 0) {
                QMessageBox::information(this, tr("Set sketch scale"), tr("That isn't a length HewnHome understands. Try again with something like 12' 6\"."));
                return;
            }
            applyEdit(tr("Set sketch scale"), [&](Project &p) {
                if (TraceImage *t = traceFor(p, p.activeLevel()))
                    calibrateTrace(*t, a, at, *length);
            });
        } else {
            return;
        }
        setTool(Tool::Select);
        return;
    }
    if (m_tool == Tool::Door || m_tool == Tool::Window) {
        placeOpening(toModel(mapToScene(event->pos())));
        return;
    }
    if (m_tool == Tool::SplitRoom) {
        commitSplit(std::nullopt);
        return;
    }
    if (m_tool == Tool::SplitWall) {
        m_cursor = toModel(mapToScene(event->pos()));
        updateWallSplitPreview(m_cursor);
        commitWallSplit();
        return;
    }
    if (m_tool == Tool::MatchProperties) {
        matchClick(event);
        return;
    }
    if (m_tool == Tool::ConnectRooms) {
        connectRoomsClick(toModel(mapToScene(event->pos())));
        return;
    }
    if (m_tool == Tool::BumpOut) {
        bumpClick(toModel(mapToScene(event->pos())));
        return;
    }
    if (m_tool == Tool::Point) {
        const Vec2 at = snap(event->position(), nullptr).point;
        Project &proj = m_doc->project();
        if (pointAt(proj, at, 1.0))
            return;  // one already here
        Annotation pt = proj.makePoint(at, nextPointName(proj));
        attachPoint(proj, pt);
        applyEdit(tr("Add reference point %1").arg(pt.text), [&](Project &p) { p.addAnnotation(pt); });
        return;
    }
    if (m_tool == Tool::MovePoints) {
        const Vec2 at = snap(event->position(), m_anchor ? &*m_anchor : nullptr).point;
        if (!m_anchor) {
            m_anchor = at;  // the base point
            emit hintChanged(hintForTool());
            return;
        }
        const Vec2 delta = at - *m_anchor;
        const std::vector<Id> ids = m_moveIds;
        const bool copy = m_moveCopy;
        cancelTool();
        const Selection sel = gather(m_doc->project(), ids);
        if (!sel.empty() && delta.length() > 0.01) {
            std::vector<Id> made;
            applyEdit(copy ? tr("Copy point to point") : tr("Move point to point"), [&](Project &p) {
                if (copy)
                    made = insertCopy(p, sel, translateBy(delta));
                else
                    transformInPlace(p, sel, translateBy(delta));
            });
            emit cursorInfo(tr("%1 %2").arg(copy ? tr("Copied") : tr("Moved"),
                                             units::formatLength(delta.length(), m_doc->project().unitSystem)));
            setTool(Tool::Select);
            selectIds(copy ? made : ids);
        } else {
            setTool(Tool::Select);
            selectIds(ids);
        }
        return;
    }
    if (m_tool == Tool::Note) {
        const Vec2 at = snap(event->position(), nullptr).point;
        if (m_noteLeader && !m_anchor) {
            m_anchor = at;  // the arrow's tip first
            emit hintChanged(hintForTool());
            return;
        }
        const std::optional<Vec2> tip = m_anchor;
        cancelTool();
        if (!m_pendingDetail.isEmpty()) {
            const QString id = m_pendingDetail;
            m_pendingDetail.clear();
            Annotation bubble = m_doc->project().makeNote(at, id);
            bubble.detail = id;
            if (tip && distance(*tip, at) > 1.0) {
                bubble.leader = true;
                bubble.end = *tip;
                attachLeader(m_doc->project(), bubble);
            }
            applyEdit(tr("Add detail callout"), [&](Project &p) {
                p.addAnnotation(bubble);
                if (!p.details.contains(id))
                    p.details << id;
            });
            setNoteLeader(m_noteLeaderWas);
            setTool(Tool::Select);
            return;
        }
        bool ok = false;
        const QString text = QInputDialog::getMultiLineText(this, tr("Add a note"), tr("Note:"), {}, &ok);
        if (ok)
            addNote(at, text, tip);
        return;
    }
    if (m_tool == Tool::Preset) {
        const Vec2 corner = snap(event->position(), nullptr).point;
        const RoomPreset &preset = roomPresets().at(size_t(m_preset));
        const bool turned = m_presetTurned, walls = m_buildWalls, furnish = m_furnish;
        applyEdit(tr("Add %1").arg(preset.name.toLower()),
                  [&](Project &p) { addRoomPreset(p, preset, corner, turned, walls, furnish); });
        return;
    }
    if (m_tool == Tool::Fixture) {
        Fixture f = fixtureAt(toModel(mapToScene(event->pos())));
        f.id = m_doc->project().nextId();
        placeFixtureChecked(f);  // planviewassist.cpp
        return;
    }
    const SnapResult snapped = snap(event->position(), angleAnchor());
    m_cursor = snapped.point;
    // A valid typed length wins over the click position's distance, but keeps its direction.
    commitPoint(effectivePoint());
}

void PlanView::commitPoint(Vec2 point)
{
    Project &proj = m_doc->project();
    switch (m_tool) {
    case Tool::Wall:
    case Tool::InsideWall: {
        if (commitArcPoint(point))  // a curved wall (planviewcurves.cpp)
            break;
        if (!m_anchor) {
            m_anchor = point;
            m_chainStart = point;
            m_chainWalls.clear();
            setTyped({});
            break;
        }
        if (distance(*m_anchor, point) <= 1.0) {
            setTyped({});
            break;
        }
        auto makeWall = [&](Vec2 a, Vec2 b) {
            if (drawingDivider())
                return proj.makeDivider(a, b);
            Wall wall = proj.makeWall(a, b, wallKind());
            if (m_tool == Tool::Wall) {
                const WallType &type = wallTypes().at(size_t(m_wallType));
                if (type.thickness > 0)
                    wall.thickness = type.thickness;
                if (type.height > 0)
                    wall.height = type.height;
            }
            return wall;
        };
        // Coming back to where the walls started closes the shape and ends the run.
        // Within 18" counts: angle snapping can hold the click a few inches off the start.
        const bool closing = m_chainStart && m_chainWalls.size() >= 2 && distance(point, *m_chainStart) < units::inches(18);
        if (closing) {
            point = *m_chainStart;
            // Keep it square: a slightly short wall is stretched to line up, rather than the
            // closing wall going in at an angle.
            const Wall *prev = proj.wall(m_chainWalls.back());
            if (prev && distance(prev->end, *m_anchor) < 1.0) {
                if (const auto corner = squaredClosingCorner(prev->start, prev->end, point)) {
                    const Id prevId = prev->id;
                    const double change = distance(prev->start, *corner) - prev->length();
                    const Wall closingWall = makeWall(*corner, point);
                    std::vector<Id> run = m_chainWalls;
                    run.push_back(closingWall.id);
                    applyEdit(tr("Close walls square"), [&](Project &p) {
                        Wall w = *p.wall(prevId);
                        w.end = *corner;
                        p.replaceWall(w);
                        p.addWall(closingWall);
                        // A closed outline of exterior walls measures to their outside faces.
                        insetClosedRun(p, run);
                    });
                    emit cursorInfo(tr("Closed square: the last wall was %1 %2 to line up")
                                        .arg(change > 0 ? tr("stretched") : tr("shortened"),
                                             units::formatLength(std::abs(change), proj.unitSystem)));
                    cancelTool();
                    return;
                }
            }
        }
        const Wall wall = makeWall(*m_anchor, point);
        // A wall drawn clean across a room splits it into two rooms. A divider has no
        // thickness, so its ends count up to 4" off the room's edge (a wall face).
        const double splitTolerance = wall.divider ? units::inches(4) : wall.thickness / 2 + 1.0;
        Project trial = proj;
        if (splitRoomsAlong(trial, wall.start, wall.end, splitTolerance) > 0) {
            Project before = proj;
            proj.addWall(wall);
            splitRoomsAlong(proj, wall.start, wall.end, splitTolerance);
            m_doc->notifyChanged();
            m_doc->undoStack()->push(new SnapshotCommand(m_doc, wall.divider ? tr("Draw room divider and split room") : tr("Draw wall and split room"),
                                                         std::move(before), proj));
        } else {
            m_doc->undoStack()->push(new AddWallCommand(m_doc, wall));
        }
        if (closing) {
            // A closed outline of exterior walls measures to their outside faces, like the lines drawn.
            std::vector<Id> run = m_chainWalls;
            run.push_back(wall.id);
            Project trialRun = m_doc->project();
            if (insetClosedRun(trialRun, run)) {
                applyEdit(tr("Walls to the outside face"), [&](Project &p) { insetClosedRun(p, run); });
                emit cursorInfo(tr("Closed: the walls' outside faces are on the lines you drew"));
            }
            cancelTool();
            return;
        }
        // Chain: the next wall starts where this one ended.
        m_chainWalls.push_back(wall.id);
        m_anchor = point;
        setTyped({});
        break;
    }
    case Tool::Dimension:
        if (!m_anchor) {
            m_anchor = point;
            m_dimStartRef = pointAt(proj, point, 1.0);
        } else if (!m_dimEnd) {
            if (distance(*m_anchor, point) > 1.0) {
                m_dimEnd = point;
                m_dimEndRef = pointAt(proj, point, 1.0);
            }
        } else {
            Annotation dim = proj.makeDimension(*m_anchor, *m_dimEnd, dimensionOffset(point));
            dim.startPoint = m_dimStartRef;
            dim.endPoint = m_dimEndRef;
            applyEdit(tr("Add dimension"), [&](Project &p) { p.addAnnotation(dim); });
            cancelTool();
            return;
        }
        setTyped({});
        break;
    case Tool::Beam:
        if (commitBeamPoint(point))  // planviewbeams.cpp
            return;
        break;
    case Tool::ElevationCamera:
        if (!m_anchor) {
            m_anchor = point;
            emit hintChanged(hintForTool());
        } else if (distance(*m_anchor, point) > 1.0) {
            const Vec2 at = *m_anchor, look = (point - at).normalized();
            cancelTool();
            emit elevationRequested(at, look);
            return;
        }
        break;
    case Tool::Stairs:
        if (!m_anchor) {
            m_anchor = point;
        } else if (distance(*m_anchor, point) > 1.0) {
            Stair st = proj.makeStair(*m_anchor, point - *m_anchor);
            st.shape = m_stairShape;
            m_doc->undoStack()->push(new AddStairCommand(m_doc, st));
            cancelTool();
            return;
        }
        break;
    case Tool::CustomRoom:
    case Tool::RoofPlane:
    case Tool::OutdoorShape:
        if (!m_anchor) {
            m_points = {point};
            m_anchor = point;
        } else if (m_points.size() >= 3 && distance(point, m_points.front()) < 1.0) {
            finishCustomRoom();
            return;
        } else if (distance(*m_anchor, point) > 1.0) {
            m_points.push_back(point);
            m_anchor = point;
        }
        setTyped({});
        break;
    case Tool::Room:
    case Tool::Deck:
        if (!m_anchor) {
            m_anchor = point;
        } else {
            const Vec2 a = *m_anchor, b = point;
            if (std::abs(a.x - b.x) > 1.0 && std::abs(a.y - b.y) > 1.0) {
                const Polygon boundary{{a.x, a.y}, {b.x, a.y}, {b.x, b.y}, {a.x, b.y}};
                if (m_tool == Tool::Deck) {
                    const Deck deck = proj.makeDeck(boundary, m_outdoorKind);
                    applyEdit(tr("Add %1").arg(deck.name.toLower()), [&](Project &p) { p.addDeck(deck); });
                } else if (m_closet) {
                    Project before = proj;
                    if (addCloset(m_doc->project(), boundary)) {
                        m_doc->notifyChanged();
                        m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Add closet"), std::move(before), m_doc->project()));
                    } else {
                        m_doc->project() = std::move(before);
                        emit cursorInfo(tr("A closet needs to be at least 2' each way."));
                    }
                } else {
                    // Built walls go inside the outline drawn: a typed 36 x 36 measures 36' to the outside.
                    m_doc->undoStack()->push(makeRoomWithWallsCommand(
                        m_doc, m_buildWalls ? roomOutlineForOutsideFaces(proj, boundary) : boundary, m_buildWalls));
                }
            }
            finishRoom();
            return;
        }
        break;
    default:
        return;
    }
    emit hintChanged(hintForTool());
    updatePreview(effectivePoint());
}

// ----------------------------------------------------------------- dragging

void PlanView::selectOnly(Id id)
{
    m_scene->clearSelection();
    for (QGraphicsItem *item : m_scene->items())
        if (item->data(kIdRole).toULongLong() == id)
            item->setSelected(true);
}

void PlanView::matchClick(QMouseEvent *event)
{
    const Project &p = m_doc->project();
    const Hit hit = hitTest(p, toModel(mapToScene(event->pos())), kSnapPixels / transform().m11());
    const Id id = hit.kind == HitKind::Wall || hit.kind == HitKind::Corner || hit.kind == HitKind::Opening ? hit.id : 0;
    if (!id || !canMatchFrom(p, id)) {
        if (m_matchSource)
            explainClick(tr("Match properties copies onto walls, doors and windows. Click one, or press Esc to stop."));
        else
            explainClick(tr("Click a wall, door or window to copy from."));
        return;
    }
    // The first click, an Alt-click, or a click on a different kind of thing picks what to copy.
    const bool sameKind = m_matchSource && ((p.wall(m_matchSource) && p.wall(id)) ||
                                            (p.opening(m_matchSource) && p.opening(id) && p.opening(m_matchSource)->kind == p.opening(id)->kind));
    if (!m_matchSource || (event->modifiers() & Qt::AltModifier) || !sameKind || id == m_matchSource) {
        m_matchSource = id;
        selectOnly(id);
        emit hintChanged(hintForTool());
        return;
    }
    const Id source = m_matchSource;
    bool done = false;
    applyEdit(tr("Match properties"), [&](Project &q) { done = matchProperties(q, source, id); });
    selectOnly(source);
    emit cursorInfo(done ? tr("Matched") : QString());
}

bool PlanView::shiftClickSelect(QMouseEvent *event)
{
    // Shift-click adds a wall (or anything else) to the selection, or takes it out.
    if (!(event->modifiers() & Qt::ShiftModifier) || (event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)))
        return false;
    const Hit hit = hitTest(m_doc->project(), toModel(mapToScene(event->pos())), kSnapPixels / transform().m11());
    if (hit.kind == HitKind::None || hit.kind == HitKind::Corner || !hit.id)
        return false;
    std::vector<QGraphicsItem *> items;
    bool selected = false;
    for (QGraphicsItem *item : m_scene->items())
        if ((item->flags() & QGraphicsItem::ItemIsSelectable) && item->data(kIdRole).toULongLong() == hit.id) {
            items.push_back(item);
            selected = selected || item->isSelected();
        }
    if (items.empty())
        return false;
    for (QGraphicsItem *item : items)
        item->setSelected(!selected);
    event->accept();
    return true;
}

bool PlanView::beginDrag(QMouseEvent *event)
{
    if (event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::MetaModifier))
        return false;  // shift-click keeps the usual add-to-selection behaviour
    const Vec2 p = toModel(mapToScene(event->pos()));
    // The end handles of a selected wall: stretch or shorten it along its line.
    if (const auto ids = m_scene->selectedIds(); ids.size() == 1)
        if (const int end = wallEndHandleAt(ids.front(), p); end >= 0) {
            const Wall *w = m_doc->project().wall(ids.front());
            Drag d{Hit{HitKind::Corner, w->id, end == 0 ? w->start : w->end}, p, event->pos(), m_doc->project(), false};
            d.wallEnd = end;
            m_drag = std::move(d);
            return true;
        }
    const Hit hit = hitTest(m_doc->project(), p, kSnapPixels / transform().m11());
    if (hit.kind != HitKind::None && itemLocked(m_doc->project(), hit.id)) {
        const Layer *layer = m_doc->project().layer(itemLayer(m_doc->project(), hit.id));
        explainClick(tr("That is on the %1 layer, which is locked. Unlock it in the Layers panel to change it.")
                         .arg(layer ? layer->name : tr("locked")));
        return true;  // nothing to pick or drag
    }
    if (hit.kind == HitKind::None)
        return beginRoomEdgeDrag(event);  // a side of a room, walls or not
    // Pressing on one of several selected walls drags them all together.
    std::vector<Id> walls;
    if (hit.kind == HitKind::Wall) {
        const auto ids = m_scene->selectedIds();
        if (std::find(ids.begin(), ids.end(), hit.id) != ids.end())
            for (Id id : ids)
                if (m_doc->project().wall(id))
                    walls.push_back(id);
        if (walls.size() < 2)
            walls = {hit.id};
    }
    if (hit.kind == HitKind::Corner)
        m_scene->clearSelection();
    else if (walls.size() < 2)
        selectOnly(hit.id);
    m_drag = Drag{hit, p, event->pos(), m_doc->project(), false};
    m_drag->walls = std::move(walls);
    return true;
}

void PlanView::updateDrag(QMouseEvent *event)
{
    Drag &d = *m_drag;
    if (!d.active) {
        if ((event->pos() - d.pressPos).manhattanLength() < 4)
            return;
        d.active = true;
        viewport()->setCursor(Qt::ClosedHandCursor);
    }
    const Vec2 raw = toModel(mapToScene(event->pos()));
    const auto system = d.before.unitSystem;

    // Start every frame from the model as it was at the press, so the edit
    // is always "before + total movement" and never drifts.
    Project &proj = m_doc->project();
    proj = d.before;

    if (d.roomEdge >= 0) {
        const Room *r = proj.room(d.hit.id);
        const size_t n = r->boundary.size();
        const Vec2 a = r->boundary[size_t(d.roomEdge)], b = r->boundary[(size_t(d.roomEdge) + 1) % n];
        const Vec2 out = (b - a).normalized().perpendicular() * (signedArea(r->boundary) >= 0 ? -1.0 : 1.0);
        double dist = dot(raw - d.pressModel, out);
        if (m_snapOn)
            dist = std::round(dist / units::inches(1)) * units::inches(1);
        const QString name = r->name;
        pushRoomEdge(proj, d.hit.id, d.roomEdge, dist);
        const Room *now = proj.room(d.hit.id);
        emit cursorInfo(tr("%1: side moved %2 %3 · now %4").arg(name, dist >= 0 ? tr("out") : tr("in"),
                                                              units::formatLength(std::abs(dist), system),
                                                              units::formatArea(now->area(), system)));
        m_doc->notifyChanged();
        showDragReadouts();
        return;
    }
    if (d.wallEnd >= 0) {
        wallEndDrag(d, proj, raw);
        clampOpenings(proj);
        m_doc->notifyChanged();
        showDragReadouts();
        return;
    }
    switch (d.hit.kind) {
    case HitKind::Corner: {
        SnapSettings s = baseSnap();
        for (const WallEnd &e : wallEndsAt(proj, d.hit.point))
            s.ignoreWalls.push_back(e.wall);
        const Vec2 target = m_snapOn ? snapPoint(proj, raw, s).point : raw;
        moveCorner(proj, d.hit.point, target);
        emit cursorInfo(tr("Moved %1").arg(units::formatLength(distance(d.hit.point, target), system)));
        break;
    }
    case HitKind::DeckEdge: {
        const Deck *dk = proj.deck(d.hit.id);
        const size_t n = dk->boundary.size();
        const Vec2 a = dk->boundary[size_t(d.hit.edge)], b = dk->boundary[(size_t(d.hit.edge) + 1) % n];
        Vec2 out = (b - a).normalized().perpendicular() * -1.0;
        if (signedArea(dk->boundary) < 0)
            out = out * -1.0;
        double dist = dot(raw - d.pressModel, out);
        if (m_snapOn)
            dist = std::round(dist / units::inches(1)) * units::inches(1);
        pushDeckEdge(proj, d.hit.id, d.hit.edge, dist);
        emit cursorInfo(tr("Side moved %1 %2").arg(dist >= 0 ? tr("out") : tr("in"), units::formatLength(std::abs(dist), system)));
        break;
    }
    case HitKind::Deck: {
        Vec2 delta = raw - d.pressModel;
        if (m_snapOn)
            delta = snapToGrid(delta, units::inches(1));
        Deck dk = *proj.deck(d.hit.id);
        for (Vec2 &v : dk.boundary)
            v = v + delta;
        proj.replaceDeck(dk);
        emit cursorInfo(tr("Moved %1").arg(units::formatLength(delta.length(), system)));
        break;
    }
    case HitKind::Wall: {
        const Wall *w = proj.wall(d.hit.id);
        const std::vector<Id> walls = d.walls.empty() ? std::vector<Id>{d.hit.id} : d.walls;
        const QString what = walls.size() > 1 ? tr("Moved %1 walls").arg(walls.size()) : tr("Moved wall");
        if (!wallsParallel(proj, walls)) {
            // Walls running different ways move freely, on the grid.
            Vec2 delta = raw - d.pressModel;
            if (gridSnapOn())
                delta = snapToGrid(delta, proj.defaults.gridSpacing);
            moveWalls(proj, walls, delta);
            emit cursorInfo(tr("%1 %2").arg(what, units::formatLength(delta.length(), system)));
            break;
        }
        const Vec2 n = (w->end - w->start).normalized().perpendicular();
        double dist = dot(raw - d.pressModel, n);
        QString lined;
        // A face (or the centre line) flush with a parallel wall's beats the grid.
        const double reach = kSnapPixels / transform().m11();
        const auto ups = m_snapOn && m_snapOptions.wallFaces ? faceLineUps(proj, d.hit.id, walls, dist) : std::vector<FaceLineUp>{};
        if (!ups.empty() && std::abs(ups.front().distance - dist) <= reach) {
            dist = ups.front().distance;
            lined = ups.front().centres ? tr(" · centre in line with a wall") : tr(" · face flush with a wall");
        } else if (gridSnapOn()) {
            dist = std::round(dist / proj.defaults.gridSpacing) * proj.defaults.gridSpacing;
        }
        moveWalls(proj, walls, n * dist);
        emit cursorInfo(tr("%1 %2%3").arg(what, units::formatLength(std::abs(dist), system), lined));
        break;
    }
    case HitKind::Fixture: {
        Fixture f = *proj.fixture(d.hit.id);
        Vec2 delta = raw - d.pressModel;
        if (gridSnapOn())
            delta = snapToGrid(delta, proj.defaults.gridSpacing);
        // Things that belong against a wall stick to one when dragged close.
        if (!placeAgainstWall(proj, f, f.position + delta, f.depth / 2 + units::inches(6)))
            f.position = d.before.fixture(f.id)->position + delta;
        proj.replaceFixture(f);
        emit cursorInfo(tr("Moved %1").arg(fixtureSpec(f.kind).name.toLower()));
        break;
    }
    case HitKind::Annotation: {
        Annotation a = *proj.annotation(d.hit.id);
        Vec2 delta = raw - d.pressModel;
        if (a.kind == AnnotationKind::Point) {
            // Moving a point re-seats it on whatever wall or fixture it lands on.
            a.start = a.end = m_snapOn ? snapToGrid(a.start + delta, units::inches(1)) : a.start + delta;
            attachPoint(proj, a);
            emit cursorInfo(tr("Moved point %1").arg(a.text));
        } else if (a.kind == AnnotationKind::Note) {
            const Annotation *was = d.before.annotation(a.id);
            if (a.leader && was && distance(d.pressModel, was->end) < kNoteTextHeight * 1.2) {
                // Dragging the arrow's tip: it lands on whatever point, wall or fixture is there.
                const Vec2 to = snap(event->position(), nullptr).point;
                a.end = to;
                attachLeader(proj, a);
                emit cursorInfo(tr("Moved the note's arrow"));
            } else {
                if (gridSnapOn())
                    delta = snapToGrid(delta, proj.defaults.gridSpacing / 2);
                a.start = was ? was->start + delta : a.start + delta;
                if (!a.leader)
                    a.end = a.start;
                emit cursorInfo(tr("Moved note"));
            }
        } else if (a.kind == AnnotationKind::Revision) {
            if (const Annotation *was = d.before.annotation(a.id)) {
                if (gridSnapOn())
                    delta = snapToGrid(delta, proj.defaults.gridSpacing);
                a.start = was->start + delta;
                a.end = was->end + delta;
            }
            emit cursorInfo(tr("Moved revision cloud"));
        } else {
            // Dragging a dimension slides its line nearer or further from what it measures.
            const Vec2 left = (a.end - a.start).normalized().perpendicular();
            double shift = dot(delta, left);
            if (m_snapOn)
                shift = std::round(shift / units::inches(3)) * units::inches(3);
            a.offset += shift;
            emit cursorInfo(tr("Dimension %1 from what it measures").arg(units::formatLength(std::abs(a.offset), system)));
        }
        proj.replaceAnnotation(a);
        break;
    }
    case HitKind::Stair: {
        Stair s = *proj.stair(d.hit.id);
        Vec2 delta = raw - d.pressModel;
        if (gridSnapOn())
            delta = snapToGrid(delta, proj.defaults.gridSpacing);
        s.start = s.start + delta;
        proj.replaceStair(s);
        emit cursorInfo(tr("Moved stairs %1").arg(units::formatLength(delta.length(), system)));
        break;
    }
    case HitKind::Opening: {
        Opening o = *proj.opening(d.hit.id);
        const Wall *w = proj.wall(o.wallId);
        if (w->curve) {
            // On a curved wall: its flat section slides round the curve with it.
            if (const auto arc = curveArc(proj, w->curve)) {
                const double along = arc->along(raw);
                placeOnCurve(proj, o.id, along);
                emit cursorInfo(tr("%1 along the curve from its start to the centre")
                                    .arg(units::formatLength(along, system)));
            }
            break;
        }
        if (d.hit.edge >= 0 && d.before.opening(d.hit.id)) {
            // Dragging a jamb: the other jamb stays put. Whole inches, and a standard width when within 1".
            const Opening &was = *d.before.opening(d.hit.id);
            const Vec2 dir = (w->end - w->start).normalized();
            const double u = std::clamp(dot(raw - w->start, dir), 0.0, w->length());
            const double fixed = d.hit.edge == 0 ? was.offset + was.width / 2 : was.offset - was.width / 2;
            double width = std::round(std::abs(fixed - u) / units::kMmPerInch) * units::kMmPerInch;
            for (const StandardSize &s : standardSizes(sizeFamily(was)))
                if (std::abs(s.width - width) <= units::inches(1)) {
                    width = s.width;
                    break;
                }
            width = std::max(width, units::inches(12));
            o.width = width;
            o.offset = d.hit.edge == 0 ? fixed - width / 2 : fixed + width / 2;
            proj.replaceOpening(o);
            emit cursorInfo(tr("%1 wide (%2)").arg(units::formatLength(o.width, system),
                                                    sizeName(o.width, o.height, usesSizeCode(sizeFamily(o)))));
            break;
        }
        // Keep the spot you grabbed under the pointer instead of jumping to the centre.
        const Vec2 dir = (w->end - w->start).normalized();
        const double grab = o.offset - dot(d.pressModel - w->start, dir);
        o.offset = slideOffset(*w, o, raw + dir * grab);
        if (const auto c = nearestWallCentre(*w, o.offset))
            o.offset = std::clamp(*c, o.width / 2, w->length() - o.width / 2);
        if (const auto g = guidedOffset(*w, o, o.offset, nullptr))
            o.offset = *g;
        proj.replaceOpening(o);
        emit cursorInfo(tr("%1 from the wall's end to its edge")
                            .arg(units::formatLength(o.offset - o.width / 2, system)));
        break;
    }
    case HitKind::Landscape:
        siteDrag(d, proj, raw);
        break;
    case HitKind::FloorBeam:
    case HitKind::FloorBeamEnd:
        beamDrag(d, proj, raw);  // planviewbeams.cpp
        break;
    case HitKind::FoundationPost: {
        FoundationPost *q = foundationPost(proj, d.hit.id);
        if (!q)
            break;
        Vec2 delta = raw - d.pressModel;
        if (m_snapOn)
            delta = snapToGrid(delta, units::inches(1));
        const Vec2 was = q->at;
        // Onto a girder's line when near one.
        q->at = snapToBeam(foundationPlan(d.before), was + delta, kSnapPixels / transform().m11());
        emit cursorInfo(tr("Moved %1").arg(units::formatLength(distance(was, q->at), system)));
        break;
    }
    case HitKind::FoundationBeam: {
        FoundationBeam *b = foundationBeam(proj, d.hit.id);
        if (!b)
            break;
        Vec2 delta = raw - d.pressModel;
        if (m_snapOn)
            delta = snapToGrid(delta, units::inches(1));
        b->a = b->a + delta, b->b = b->b + delta;
        emit cursorInfo(tr("Moved %1").arg(units::formatLength(delta.length(), system)));
        break;
    }
    case HitKind::FoundationBeamEnd: {
        FoundationBeam *b = foundationBeam(proj, d.hit.id);
        if (!b)
            break;
        const bool atStart = d.hit.edge == 0;
        const Vec2 other = atStart ? b->b : b->a;
        Vec2 at = m_snapOn ? snapToGrid(raw, units::inches(1)) : raw;
        // Square with the house when nearly so, then onto a wall face or post.
        if (std::abs(at.x - other.x) < std::abs(at.y - other.y) * 0.08)
            at.x = other.x;
        else if (std::abs(at.y - other.y) < std::abs(at.x - other.x) * 0.08)
            at.y = other.y;
        at = snapBeamEnd(foundationPlan(d.before), at, kSnapPixels / transform().m11());
        (atStart ? b->a : b->b) = at;
        emit cursorInfo(tr("Girder %1 long").arg(units::formatLength(distance(b->a, b->b), system)));
        break;
    }
    case HitKind::None:
        break;
    }
    clampOpenings(proj);
    m_doc->notifyChanged();
    showDragReadouts();
}

// ----------------------------------------------------------------- foundation supports

void PlanView::startFoundationTool(int kind)
{
    stopFoundationTool();
    if (kind == 0)
        return;
    m_foundationTool = kind;
    viewport()->setCursor(Qt::CrossCursor);
    emit hintChanged(kind == 1 ? tr("Click to place a post or pier. Near a girder it lands on the girder's line. Esc when done.")
                               : tr("Click where the girder starts, then where it ends: on a wall face it bears in a pocket. Esc when done."));
}

void PlanView::stopFoundationTool()
{
    m_foundationTool = 0;
    m_beamStart.reset();
    if (m_beamPreview) {
        m_scene->removeItem(m_beamPreview);
        delete m_beamPreview;
        m_beamPreview = nullptr;
    }
    viewport()->setCursor(Qt::ArrowCursor);
}

bool PlanView::foundationPress(QMouseEvent *event)
{
    const Project &proj = m_doc->project();
    if (!hasFramedFloor(proj.foundation.kind))
        return false;
    const double tol = kSnapPixels / transform().m11();
    const Vec2 raw = toModel(mapToScene(event->pos()));
    const Vec2 grid = m_snapOn ? snapToGrid(raw, units::inches(1)) : raw;
    const FoundationPlan plan = foundationPlan(proj);
    if (m_foundationTool == 1) {
        const Vec2 at = snapToBeam(plan, grid, tol * 2);
        Id id = 0;
        applyEdit(tr("Add post"), [&](Project &p) { id = addFoundationPost(p, at); });
        selectIds({id});
        return true;
    }
    if (m_foundationTool == 2) {
        Vec2 at = snapBeamEnd(plan, grid, tol * 2);
        if (!m_beamStart) {
            m_beamStart = at;
            if (!m_beamPreview) {
                QPen pen(theme().selection, 2, Qt::DashLine);
                pen.setCosmetic(true);
                m_beamPreview = m_scene->addLine(QLineF(toScene(at), toScene(at)), pen);
                m_beamPreview->setZValue(60);
                m_beamPreview->setData(kKindRole, QStringLiteral("preview"));
            }
            return true;
        }
        const Vec2 a = *m_beamStart;
        if (std::abs(at.x - a.x) < std::abs(at.y - a.y) * 0.08)
            at.x = a.x;
        else if (std::abs(at.y - a.y) < std::abs(at.x - a.x) * 0.08)
            at.y = a.y;
        m_beamStart.reset();
        if (m_beamPreview) {
            m_scene->removeItem(m_beamPreview);
            delete m_beamPreview;
            m_beamPreview = nullptr;
        }
        if (distance(a, at) < units::inches(12))
            return true;
        Id id = 0;
        applyEdit(tr("Add girder"), [&](Project &p) { id = addFoundationBeam(p, a, at); });
        selectIds({id});
        return true;
    }
    // Nothing else is drawn on the foundation plan, so any tool picks here.
    const FoundationHit h = hitFoundation(plan, raw, tol);
    if (h.kind == FoundationHit::None) {
        m_scene->clearSelection();
        return true;
    }
    if (!proj.foundation.customSupports)
        applyEdit(tr("Edit foundation supports"), [](Project &p) { makeSupportsEditable(p); });
    const FoundationSettings &f = m_doc->project().foundation;
    const bool post = h.kind == FoundationHit::Post;
    if (h.index < 0 || h.index >= int(post ? f.posts.size() : f.beams.size()))
        return true;
    Hit hit;
    hit.kind = post ? HitKind::FoundationPost : h.kind == FoundationHit::Beam ? HitKind::FoundationBeam : HitKind::FoundationBeamEnd;
    hit.id = post ? f.posts[size_t(h.index)].id : f.beams[size_t(h.index)].id;
    hit.edge = h.atStart ? 0 : 1;
    hit.point = raw;
    selectOnly(hit.id);
    m_drag = Drag{hit, raw, event->pos(), m_doc->project(), false};
    return true;
}

int PlanView::wallEndHandleAt(Id wallId, Vec2 p) const
{
    if (m_tool != Tool::Select || m_scene->mode() != PlanMode::Floor)
        return -1;
    const Project &proj = m_doc->project();
    const Wall *w = proj.wall(wallId);
    if (!w || w->curve || !proj.onActiveLevel(*w) || w->length() < 1.0)
        return -1;
    // The handle, or anywhere on the wall's end within the snap distance.
    const double reach = std::max(kSnapPixels / transform().m11(), w->thickness / 2);
    const double ds = distance(p, w->start), de = distance(p, w->end);
    if (std::min(ds, de) > reach)
        return -1;
    return ds <= de ? 0 : 1;
}

void PlanView::wallEndDrag(const Drag &d, Project &proj, Vec2 raw)
{
    const Wall *was = d.before.wall(d.hit.id);
    if (!was)
        return;
    const bool atStart = d.wallEnd == 0;
    const Vec2 fixed = atStart ? was->end : was->start, end = atStart ? was->start : was->end;
    const Vec2 u = (end - fixed).normalized();
    const double ownDeg = std::atan2(u.y, u.x) * 180.0 / M_PI;
    const Vec2 target = end + (raw - d.pressModel);  // keep where on the handle it was grabbed
    const auto system = proj.unitSystem;

    SnapSettings s = baseSnap();
    s.ignoreWalls.push_back(was->id);
    for (const WallEnd &e : wallEndsAt(proj, end))
        s.ignoreWalls.push_back(e.wall);
    s.keepStraight = m_snapOptions.keepStraight;
    // Along the wall's own line, unless the mouse is clearly off it: then the
    // end swings free (square, or to another wall's angle, when near one).
    const double offDeg = std::abs(std::remainder(std::atan2((target - fixed).y, (target - fixed).x) * 180.0 / M_PI - ownDeg, 360.0));
    const double side = std::abs(crossZ(u, target - fixed));
    const bool along = m_snapOptions.keepStraight && dot(target - fixed, u) > 0 &&
                       (offDeg <= s.straightToleranceDegrees || side <= s.tolerance);
    if (along) {
        double length = dot(target - fixed, u);
        if (m_snapOn) {
            // Snap on the line: wall ends and faces in line, walls it runs into, the grid.
            SnapSettings onLine = s;
            onLine.keepStraight = false;
            onLine.angles = true;
            onLine.angleStepDegrees = 90.0;
            onLine.angleBaseDegrees = ownDeg;
            const Vec2 at = snapPoint(proj, fixed + u * length, onLine, &fixed).point;
            length = dot(at - fixed, u);
        }
        length = std::max(length, units::inches(1));
        stretchWallEnd(proj, was->id, atStart, length);
        emit cursorInfo(tr("Wall %1 long (was %2)").arg(units::formatLength(length, system), units::formatLength(was->length(), system)));
        return;
    }
    Vec2 to = target;
    if (m_snapOn)
        to = snapPoint(proj, target, s, &fixed).point;
    else if (s.keepStraight)
        if (const auto base = straightBase(proj, fixed, target, s))
            to = projectOnOrtho(fixed, target, target, 90.0, *base);
    if (distance(to, fixed) < units::inches(1))
        return;
    moveCorner(proj, end, to);
    const Vec2 v = to - fixed;
    double deg = std::atan2(v.y, v.x) * 180.0 / M_PI;
    if (deg < 0)
        deg += 360;
    emit cursorInfo(tr("Wall %1 long · %2°").arg(units::formatLength(v.length(), system), QString::number(std::round(deg * 10) / 10)));
}

void PlanView::endDrag()
{
    Drag d = std::move(*m_drag);
    m_drag.reset();
    placeQuickTools();  // back beside the selection: it was hidden or left behind during the press
    viewport()->setCursor(Qt::ArrowCursor);
    emit cursorInfo({});
    clearReadouts();
    if (!d.active)
        return;
    QString text;
    if (d.roomEdge >= 0) {
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Resize room"), std::move(d.before), m_doc->project()));
        return;
    }
    if (d.wallEnd >= 0) {
        const Wall *was = d.before.wall(d.hit.id), *now = m_doc->project().wall(d.hit.id);
        const bool along = was && now && std::abs(crossZ((was->end - was->start).normalized(), (now->end - now->start).normalized())) < 1e-6;
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, along ? tr("Stretch wall") : tr("Move wall end"), std::move(d.before),
                                                     m_doc->project()));
        selectOnly(d.hit.id);
        return;
    }
    switch (d.hit.kind) {
    case HitKind::Corner: text = tr("Move corner"); break;
    case HitKind::Wall: text = d.walls.size() > 1 ? tr("Move walls") : tr("Move wall"); break;
    case HitKind::DeckEdge: text = tr("Resize %1").arg(outdoorKindName(m_doc->project().deck(d.hit.id)->kind).toLower()); break;
    case HitKind::Deck: text = tr("Move %1").arg(outdoorKindName(m_doc->project().deck(d.hit.id)->kind).toLower()); break;
    case HitKind::Stair: text = tr("Move stairs"); break;
    case HitKind::Annotation:
        switch (m_doc->project().annotation(d.hit.id)->kind) {
        case AnnotationKind::Note: text = tr("Move note"); break;
        case AnnotationKind::Point: text = tr("Move point"); break;
        case AnnotationKind::Revision: text = tr("Move revision cloud"); break;
        case AnnotationKind::Dimension: text = tr("Move dimension"); break;
        }
        break;
    case HitKind::Fixture: text = tr("Move %1").arg(fixtureSpec(m_doc->project().fixture(d.hit.id)->kind).name.toLower()); break;
    case HitKind::Opening:
        text = (d.hit.edge >= 0 ? tr("Resize %1") : tr("Slide %1")).arg(m_doc->project().opening(d.hit.id)->kind == OpeningKind::Door ? tr("door") : tr("window"));
        break;
    case HitKind::FoundationPost: text = tr("Move post"); break;
    case HitKind::FoundationBeam: text = tr("Move girder"); break;
    case HitKind::FoundationBeamEnd: text = tr("Stretch girder"); break;
    case HitKind::Landscape: text = tr("Move planting"); break;
    case HitKind::FloorBeam: text = tr("Move beam"); break;
    case HitKind::FloorBeamEnd: text = tr("Stretch beam"); break;
    case HitKind::None: return;
    }
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, text, std::move(d.before), m_doc->project()));
}

void PlanView::selectIds(const std::vector<Id> &ids)
{
    m_scene->clearSelection();
    for (QGraphicsItem *item : m_scene->items())
        if (const auto id = item->data(kIdRole).toULongLong(); id && std::find(ids.begin(), ids.end(), id) != ids.end())
            item->setSelected(true);
}

void PlanView::selectSimilar()
{
    const auto picked = m_scene->selectedIds();
    if (picked.empty()) {
        explainClick(tr("Select a wall, door, window, cabinet or room first, then Select similar adds everything like it."));
        return;
    }
    const auto ids = similarItems(m_doc->project(), picked);
    selectIds(ids);
    emit hintChanged(tr("Selected %1. Change them all at once in Details.").arg(describeItems(m_doc->project(), ids)));
}

void PlanView::applyEdit(const QString &undoText, const std::function<void(Project &)> &change)
{
    Project before = m_doc->project();
    change(m_doc->project());
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, undoText, std::move(before), m_doc->project()));
}

// ----------------------------------------------------------------- selection edits

void PlanView::copySelection()
{
    const Selection sel = gather(m_doc->project(), m_scene->selectedIds());
    // Doors and windows picked on their own (not with their walls) copy as openings to place on any wall.
    std::vector<Opening> openings;
    for (Id id : m_scene->selectedIds())
        if (const Opening *o = m_doc->project().opening(id))
            if (std::none_of(sel.walls.begin(), sel.walls.end(), [&](const Wall &w) { return w.id == o->wallId; }))
                openings.push_back(*o);
    if (sel.empty() && !openings.empty()) {
        m_openingClip = openings.front();
        m_clipboard = {};
        emit hintChanged(tr("Copied the %1. Paste, then click a wall to put copies in.")
                             .arg(openings.front().kind == OpeningKind::Door ? tr("door") : tr("window")));
        return;
    }
    m_openingClip.reset();
    if (sel.empty()) {
        explainClick(tr("Select rooms or walls to copy. A room brings its walls, doors and windows."));
        return;
    }
    m_clipboard = sel;
    m_pasteCount = 0;
    emit hintChanged(tr("Copied. Paste puts the copy beside the original."));
}

void PlanView::paste()
{
    if (m_openingClip) {
        const Opening clip = *m_openingClip;
        setTool(clip.kind == OpeningKind::Door ? Tool::Door : Tool::Window);
        m_openingTemplate = clip;
        emit hintChanged(tr("Click a wall to put in a copy of the %1 (same style and size). Each click adds another; Esc or Space stops.")
                             .arg(clip.kind == OpeningKind::Door ? tr("door") : tr("window")));
        // If the mouse is already on a wall, the first copy goes right there.
        const QPoint at = viewport()->mapFromGlobal(QCursor::pos());
        if (viewport()->rect().contains(at)) {
            const Vec2 p = toModel(mapToScene(at));
            if (openingAt(p))
                placeOpening(p);
            else
                showOpeningPreview(p);
        }
        return;
    }
    if (m_clipboard.empty()) {
        explainClick(tr("Nothing has been copied yet. Select something and Copy (Cmd+C) first."));
        return;
    }
    // Each paste lands one step further to the right, with a 3' gap.
    const Bounds b = bounds(m_clipboard);
    ++m_pasteCount;
    const Vec2 shift{(b.width() + units::feet(3)) * m_pasteCount, 0};
    std::vector<Id> added;
    applyEdit(tr("Paste"), [&](Project &p) {
        added = insertCopy(p, m_clipboard, translateBy(shift));
        // Copies get their own names: "Room 3" stays in the numbering, "Bedroom" becomes "Bedroom 2".
        static const QRegularExpression numbered(QStringLiteral(R"(^Room \d+$)"));
        for (Id id : added) {
            const Room *r = p.room(id);
            if (!r)
                continue;
            Room renamed = *r;
            if (numbered.match(r->name).hasMatch()) {
                renamed.name = QStringLiteral("Room %1").arg(p.rooms().size());
            } else {
                int n = 2;
                auto taken = [&p](const QString &name) {
                    return std::any_of(p.rooms().begin(), p.rooms().end(), [&](const Room &x) { return x.name == name; });
                };
                while (taken(QStringLiteral("%1 %2").arg(r->name).arg(n)))
                    ++n;
                renamed.name = QStringLiteral("%1 %2").arg(r->name).arg(n);
            }
            p.replaceRoom(renamed);
        }
    });
    selectIds(added);
}

void PlanView::duplicateSelection()
{
    const Selection sel = gather(m_doc->project(), m_scene->selectedIds());
    if (sel.empty()) {
        copySelection();
        if (m_openingClip)
            paste();
        return;
    }
    m_clipboard = sel;
    m_pasteCount = 0;
    paste();
}

void PlanView::mirrorSelection(bool leftRight)
{
    const Selection sel = gather(m_doc->project(), m_scene->selectedIds());
    if (sel.empty()) {
        explainClick(tr("Select what to mirror first. Select all (Cmd+A) flips the whole plan."));
        return;
    }
    const Vec2 c = bounds(sel).center();
    const auto ids = m_scene->selectedIds();
    applyEdit(leftRight ? tr("Mirror left to right") : tr("Mirror top to bottom"), [&](Project &p) {
        transformInPlace(p, sel, leftRight ? mirrorLeftRight(c.x) : mirrorTopBottom(c.y), true);
    });
    selectIds(ids);
}

void PlanView::rotateSelection(bool clockwise)
{
    if (m_tool == Tool::Preset) {
        m_presetTurned = !m_presetTurned;
        showPresetPreview(snap(mapFromGlobal(QCursor::pos()).toPointF(), nullptr).point);
        return;
    }
    const Selection sel = gather(m_doc->project(), m_scene->selectedIds());
    if (sel.empty()) {
        explainClick(tr("Select what to rotate first. Select all (Cmd+A) turns the whole plan."));
        return;
    }
    const Vec2 c = snapToGrid(bounds(sel).center(), m_doc->project().defaults.gridSpacing);
    const auto ids = m_scene->selectedIds();
    applyEdit(clockwise ? tr("Rotate clockwise") : tr("Rotate counterclockwise"),
              [&](Project &p) { transformInPlace(p, sel, rotateQuarter(c, clockwise)); });
    selectIds(ids);
}

void PlanView::nudgeSelection(Vec2 delta)
{
    const Selection sel = gather(m_doc->project(), m_scene->selectedIds());
    if (sel.empty())
        return;
    const auto ids = m_scene->selectedIds();
    applyEdit(tr("Move"), [&](Project &p) { transformInPlace(p, sel, translateBy(delta)); });
    selectIds(ids);
}

void PlanView::updateHoverCursor(QPointF viewPos)
{
    if (m_scene->mode() == PlanMode::Foundation) {
        const FoundationHit h = hitFoundation(foundationPlan(m_doc->project()), toModel(mapToScene(viewPos.toPoint())),
                                              kSnapPixels / transform().m11());
        viewport()->setCursor(h.kind == FoundationHit::BeamEnd ? Qt::SizeAllCursor
                              : h.kind != FoundationHit::None  ? Qt::OpenHandCursor
                                                               : Qt::ArrowCursor);
        return;
    }
    if (const auto ids = m_scene->selectedIds(); ids.size() == 1 && wallEndHandleAt(ids.front(), toModel(mapToScene(viewPos.toPoint()))) >= 0) {
        viewport()->setCursor(Qt::SizeAllCursor);
        return;
    }
    const Hit hit = hitTest(m_doc->project(), toModel(mapToScene(viewPos.toPoint())), kSnapPixels / transform().m11());
    switch (hit.kind) {
    case HitKind::DeckEdge: {
        const Deck *dk = m_doc->project().deck(hit.id);
        const Vec2 e = dk->boundary[(size_t(hit.edge) + 1) % dk->boundary.size()] - dk->boundary[size_t(hit.edge)];
        viewport()->setCursor(std::abs(e.x) > std::abs(e.y) ? Qt::SizeVerCursor : Qt::SizeHorCursor);
        break;
    }
    case HitKind::Deck:
    case HitKind::Corner: viewport()->setCursor(Qt::SizeAllCursor); break;
    case HitKind::Wall:
    case HitKind::Stair:
    case HitKind::Fixture:
    case HitKind::Annotation: viewport()->setCursor(Qt::OpenHandCursor); break;
    case HitKind::Opening: {
        if (hit.edge < 0) {
            viewport()->setCursor(Qt::OpenHandCursor);
            break;
        }
        // A jamb: drag it to make the door or window wider or narrower.
        const Opening *o = m_doc->project().opening(hit.id);
        const Wall *w = o ? m_doc->project().wall(o->wallId) : nullptr;
        const Vec2 e = w ? w->end - w->start : Vec2{1, 0};
        viewport()->setCursor(std::abs(e.x) >= std::abs(e.y) ? Qt::SizeHorCursor : Qt::SizeVerCursor);
        break;
    }
    case HitKind::FoundationPost:
    case HitKind::FoundationBeam:
    case HitKind::FoundationBeamEnd: viewport()->setCursor(Qt::ArrowCursor); break;
    case HitKind::FloorBeam: viewport()->setCursor(Qt::OpenHandCursor); break;
    case HitKind::FloorBeamEnd: viewport()->setCursor(Qt::SizeAllCursor); break;
    case HitKind::None: {
        // A side of a room: drag it to resize the room (and whatever shares that side).
        Id room = 0;
        int edge = -1;
        if (roomEdgeUnder(toModel(mapToScene(viewPos.toPoint())), &room, &edge)) {
            const Room *r = m_doc->project().room(room);
            const Vec2 e = r->boundary[(size_t(edge) + 1) % r->boundary.size()] - r->boundary[size_t(edge)];
            viewport()->setCursor(std::abs(e.x) > std::abs(e.y) ? Qt::SizeVerCursor : Qt::SizeHorCursor);
        } else {
            viewport()->setCursor(Qt::ArrowCursor);
        }
        break;
    }
    }
}

// ----------------------------------------------------------------- typed lengths

bool PlanView::acceptsTyping() const
{
    return (isDrawingTool() && m_anchor.has_value() && !m_dimEnd) || (m_tool == Tool::SplitRoom && m_splitRoom) ||
           (m_tool == Tool::BumpOut && m_bumpWall) || (m_tool == Tool::SplitWall && m_splitWall);
}

double PlanView::dimensionOffset(const Vec2 &cursor) const
{
    const Vec2 left = (*m_dimEnd - *m_anchor).normalized().perpendicular();
    const double offset = dot(cursor - *m_anchor, left);
    return m_snapOn ? std::round(offset / units::inches(3)) * units::inches(3) : offset;
}

void PlanView::startPointToPoint(bool copy)
{
    const std::vector<Id> ids = m_scene->selectedIds();
    if (gather(m_doc->project(), ids).empty()) {
        emit cursorInfo(tr("Select what to move first"));
        return;
    }
    setTool(Tool::MovePoints);
    m_moveIds = ids;
    m_moveCopy = copy;
    emit hintChanged(hintForTool());
}

void PlanView::startDetailCallout(const QString &detailId)
{
    m_noteLeaderWas = m_noteLeader;
    setTool(Tool::Note);
    m_noteLeader = true;
    m_pendingDetail = detailId;
    emit hintChanged(tr("Click what detail %1 shows, then where its bubble goes. Esc cancels.").arg(detailId));
}

void PlanView::setNoteLeader(bool on)
{
    m_noteLeader = on;
    if (m_tool == Tool::Note)
        cancelTool();
}

void PlanView::addNote(const Vec2 &at, const QString &text, std::optional<Vec2> tip)
{
    const QString words = text.trimmed();
    if (words.isEmpty())
        return;
    Annotation note = m_doc->project().makeNote(at, words);
    if (tip && distance(*tip, at) > 1.0) {
        note.leader = true;
        note.end = *tip;
        attachLeader(m_doc->project(), note);
    }
    applyEdit(tr("Add note"), [&](Project &p) { p.addAnnotation(note); });
}

bool PlanView::isTypingKey(const QKeyEvent *event) const
{
    if (!acceptsTyping() || (event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier)))
        return false;
    const QString t = event->text();
    if (t.size() != 1)
        return false;
    const QChar c = t.at(0);
    if (typesLengthAndAngle() && m_angleField)
        return QStringLiteral("0123456789.-").contains(c);  // the angle, in degrees
    // Space only counts once typing has started; otherwise it pans.
    if (c == QLatin1Char(' '))
        return !m_typed.isEmpty();
    static const QString allowed = QStringLiteral("0123456789.'\"/-xXbymcfitn×");
    if (allowed.contains(c))
        return true;
    // An angle after the length: 12' 6" < 45 (degrees, counter-clockwise from the right, like CAD).
    return drawsLines() && (!m_typed.isEmpty() || typesLengthAndAngle()) &&
           (c == QLatin1Char('<') || c == QLatin1Char('@') || c == QLatin1Char(','));
}

std::optional<Vec2> PlanView::typedPoint() const
{
    if (!m_anchor || m_typed.trimmed().isEmpty())
        return std::nullopt;
    // A curve's last step: a typed radius or turn, the mouse picking the side.
    if (isWallTool() && m_arcSecond)
        return pendingArc(m_cursor) ? std::optional<Vec2>(m_cursor) : std::nullopt;
    const auto system = m_doc->project().unitSystem;
    const Vec2 a = *m_anchor;
    if (drawsLines()) {
        const auto [lengthText, angle] = splitTypedAngle(m_typed);
        // Only an angle typed (Tab, then the angle): the length follows the mouse along it.
        const bool noLength = lengthText.trimmed().isEmpty();
        const auto len = noLength ? std::nullopt : units::parseLength(lengthText, system);
        if (!noLength && (!len || *len <= 0))
            return std::nullopt;
        if (noLength && !angle)
            return std::nullopt;
        Vec2 dir = (m_cursor - a).normalized();
        if (dir.length() == 0.0)
            dir = {1, 0};
        if (angle) {
            if (std::isnan(*angle))
                return std::nullopt;  // an angle that isn't a number
            const double r = *angle * M_PI / 180.0;
            dir = {std::cos(r), std::sin(r)};
        }
        if (noLength) {
            double along = dot(m_cursor - a, dir);
            if (gridSnapOn()) {
                const double grid = m_doc->project().defaults.gridSpacing;
                along = std::round(along / grid) * grid;
            }
            if (along <= 0.5)
                return std::nullopt;
            return a + dir * along;
        }
        return a + dir * *len;
    }
    if (isRectTool()) {
        const auto size = units::parseSize(m_typed, system);
        if (!size)
            return std::nullopt;
        // The room grows toward the mouse.
        const double sx = m_cursor.x >= a.x ? 1.0 : -1.0;
        const double sy = m_cursor.y >= a.y ? 1.0 : -1.0;
        return a + Vec2{sx * size->first, sy * size->second};
    }
    return std::nullopt;
}

Vec2 PlanView::effectivePoint() const { return typedPoint().value_or(m_cursor); }

// "12' 6\" < 45" → {"12' 6\"", 45}; no angle → {text, nullopt}; a bad angle → NaN.
std::pair<QString, std::optional<double>> PlanView::splitTypedAngle(const QString &text)
{
    const qsizetype at = text.indexOf(QRegularExpression(QStringLiteral("[<@,]")));
    if (at < 0)
        return {text, std::nullopt};
    const QString angleText = text.mid(at + 1).trimmed();
    if (angleText.isEmpty())
        return {text.left(at), std::nullopt};  // still typing
    bool ok = false;
    const double deg = angleText.toDouble(&ok);
    return {text.left(at), ok ? deg : std::nan("")};
}

void PlanView::setTyped(const QString &text)
{
    m_typed = text;
    if (text.isEmpty())
        m_angleField = false;
    updateEntryLabel();
    if (m_tool == Tool::SplitRoom)
        updateSplitPreview(m_cursor);
    else if (m_tool == Tool::SplitWall)
        updateWallSplitPreview(m_cursor);
    else if (m_tool == Tool::BumpOut)
        updateBumpPreview(m_cursor);
    else if (m_anchor)
        updatePreview(effectivePoint());
}

void PlanView::updateEntryLabel()
{
    if (typesLengthAndAngle()) {
        showLengthAngleBox();  // planviewentry.cpp
        return;
    }
    if (m_typed.isEmpty()) {
        m_entry->hide();
        return;
    }
    const bool split = m_tool == Tool::SplitRoom, bump = m_tool == Tool::BumpOut;
    bool bumpOk = false;
    const QString bumpWhat = bump ? bumpEntryText(&bumpOk) : QString();
    const bool ok = bump ? bumpOk : (split || m_tool == Tool::SplitWall) ? units::parseLength(m_typed, m_doc->project().unitSystem).has_value() : typedPoint().has_value();
    const QString what = m_tool == Tool::SplitWall ? (m_splitFromEnd ? tr("From the end") : tr("From the start"))
                         : bump ? bumpWhat : split ? tr("From the side") : isRectTool() ? tr("Size") : (isWallTool() && m_arcSecond) ? (m_wallShape == WallShape::Arc ? tr("Radius") : tr("Turn °"))
                         : (isWallTool() && m_wallShape == WallShape::ArcFromCentre) ? tr("Radius < angle")
                         : drawsLines() ? tr("Length < angle") : tr("Length");
    m_entry->setText(ok ? QStringLiteral("%1: %2").arg(what, m_typed)
                        : QStringLiteral("%1: %2  <span style='color:#b91c1c'>?</span>").arg(what, m_typed.toHtmlEscaped()));
    m_entry->setTextFormat(ok ? Qt::PlainText : Qt::RichText);
    m_entry->adjustSize();
    placeEntryBox();
    m_entry->show();
}

bool PlanView::event(QEvent *event)
{
    // Tab while drawing a line switches the typing box between length and angle
    // (rather than moving the keyboard focus out of the plan).
    if ((event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride) && typesLengthAndAngle()) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab) {
            if (event->type() == QEvent::KeyPress)
                switchTypingField();
            event->accept();
            return true;
        }
    }
    // While drawing, let digits and unit letters reach keyPressEvent instead
    // of triggering single-key tool shortcuts (N for window, and so on).
    if (event->type() == QEvent::ShortcutOverride) {
        auto *key = static_cast<QKeyEvent *>(event);
        const bool editKey = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter ||
                             key->key() == Qt::Key_Backspace || key->key() == Qt::Key_Escape;
        // Backspace removes the last custom-room corner rather than deleting the selection.
        const bool editing = editKey && acceptsTyping() && (!m_typed.isEmpty() || isPolygonTool());
        if (isTypingKey(key) || editing) {
            event->accept();
            return true;
        }
        // R turns what is being placed (rather than picking the Room tool).
        if (key->key() == Qt::Key_R && !(key->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier)) &&
            (m_tool == Tool::Fixture || m_tool == Tool::Preset)) {
            event->accept();
            return true;
        }
    }
    return QGraphicsView::event(event);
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

    if (m_drag) {
        updateDrag(event);
        return;
    }
    if (m_foundationTool == 2 && m_beamStart && m_beamPreview) {
        m_beamPreview->setLine(QLineF(toScene(*m_beamStart), mapToScene(event->pos())));
        return;
    }
    if (m_tool == Tool::Select && !(event->buttons() & Qt::LeftButton))
        updateHoverCursor(event->position());

    if (m_tool == Tool::TraceScale || m_tool == Tool::TraceMove) {
        m_cursor = toModel(mapToScene(event->pos()));
        if (m_anchor)
            updatePreview(m_cursor);
        return;
    }
    if (isDrawingTool()) {
        const SnapResult s = snap(event->position(), angleAnchor());
        if (!m_snapMarker) {
            m_snapMarker = m_scene->addEllipse(-4, -4, 8, 8, QPen(theme().selection), Qt::NoBrush);
            m_snapMarker->setFlag(QGraphicsItem::ItemIgnoresTransformations);
            m_snapMarker->setZValue(60);
            m_snapMarker->setData(kKindRole, QStringLiteral("preview"));
        }
        m_snapMarker->setVisible(true);
        m_snapMarker->setPos(toScene(s.point));
        // Filled on a point (an end, a middle, a face corner, a door or window edge); hollow elsewhere.
        const bool onPoint = s.kind == SnapKind::Endpoint || s.kind == SnapKind::Midpoint || s.kind == SnapKind::Opening;
        m_snapMarker->setBrush(onPoint ? QBrush(theme().selection) : Qt::NoBrush);
        m_snapMarker->setToolTip(QString::fromLatin1(snapKindName(s.kind)));
        showCornerGuide();  // planviewguides.cpp
        showSnapLabel(s.kind);
        m_cursor = s.point;
        if (m_tool == Tool::Measure && m_measureStart && !m_measureEnd)
            showMeasure(*m_measureStart, m_cursor);
        if (m_anchor) {
            updatePreview(effectivePoint());
            updateEntryLabel();
        }
        else {
            emit cursorInfo({});
            if (m_entry->isVisible() && m_typed.isEmpty())
                m_entry->hide();
        }
    } else if (m_snapMarker) {
        m_snapMarker->setVisible(false);
    }
    if (!isDrawingTool() && m_guideLines)
        m_guideLines->setVisible(false);
    if (m_tool == Tool::Fixture)
        showFixturePreview(toModel(mapToScene(event->pos())));
    if (m_tool == Tool::Door || m_tool == Tool::Window)
        showOpeningPreview(toModel(mapToScene(event->pos())));
    if (m_tool == Tool::Preset)
        showPresetPreview(snap(event->position(), nullptr).point);
    if (m_tool == Tool::SplitRoom)
        updateSplitPreview(toModel(mapToScene(event->pos())));
    if (m_tool == Tool::SplitWall) {
        m_cursor = toModel(mapToScene(event->pos()));
        updateWallSplitPreview(m_cursor);  // planviewsplit.cpp
        if (!m_typed.isEmpty())
            updateEntryLabel();
    }
    if (m_tool == Tool::BumpOut)
        updateBumpPreview(toModel(mapToScene(event->pos())));
    QGraphicsView::mouseMoveEvent(event);
}

void PlanView::mouseReleaseEvent(QMouseEvent *event)
{
    // Stairs can also be dragged out: press where the bottom step starts, let go
    // in the direction it climbs.
    if (m_tool == Tool::Stairs && m_anchor && event->button() == Qt::LeftButton &&
        (event->pos() - m_lastPressPos).manhattanLength() > 12) {
        mousePressEvent(event);
        return;
    }
    if (m_drag && event->button() == Qt::LeftButton) {
        endDrag();
        return;
    }
    if (m_panning) {
        m_panning = false;
        viewport()->setCursor(m_spaceDown ? Qt::OpenHandCursor
                                          : (m_tool == Tool::Select ? Qt::ArrowCursor : Qt::CrossCursor));
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
    // The section cut dragged across the house: it moves square to its line.
    for (QGraphicsItem *item : m_scene->items())
        if (item->data(kAutoDimRole).toString() == QLatin1String("section") && item->pos() != QPointF()) {
            const QPointF moved = item->pos();
            const SectionCut cut = defaultSectionCut(m_doc->project());
            if (!cut.valid())
                break;
            const Vec2 look = (cut.b - cut.a).normalized().perpendicular();
            const double by = dot(Vec2{moved.x(), -moved.y()}, look);
            applyEdit(tr("Move section cut"), [&](Project &p) {
                p.sectionCutSet = true;
                p.sectionCutA = cut.a + look * by;
                p.sectionCutB = cut.b + look * by;
            });
            emit cursorInfo(tr("Moved the section cut %1").arg(units::formatLength(std::abs(by), m_doc->project().unitSystem)));
            break;
        }
}

void PlanView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (isWallTool()) {
        cancelTool();
        return;
    }
    if (isPolygonTool()) {
        finishCustomRoom();
        return;
    }
    if (m_tool == Tool::Select && event->button() == Qt::LeftButton) {
        const Vec2 at = toModel(mapToScene(event->position().toPoint()));
        if (editInPlaceAt(event->position().toPoint()) || editRoomAt(at))
            return;
    }
    // A quick second click on a two-click tool (stairs, rooms, dimensions...)
    // comes as a double click: treat it as the click it is, not swallow it.
    if (m_tool != Tool::Select && event->button() == Qt::LeftButton) {
        mousePressEvent(event);
        return;
    }
    QGraphicsView::mouseDoubleClickEvent(event);
}

// Double-click inside a room, or inside walls that close all the way around,
// to name the room, set its type and show or hide its label.
bool PlanView::editRoomAt(Vec2 at)
{
    Project &proj = m_doc->project();
    const Id level = proj.activeLevel();
    const Room *hit = nullptr;
    for (const Room &r : proj.rooms())
        if (r.level == level && r.boundary.size() >= 3 && containsPoint(r.boundary, at)
            && (!hit || std::abs(r.area()) < std::abs(hit->area())))
            hit = &r;
    std::optional<Polygon> enclosed;
    if (!hit) {
        enclosed = enclosedArea(proj, level, at);
        if (!enclosed)
            return false;
    }
    Room room = hit ? *hit : proj.makeRoom(*enclosed);

    QDialog dialog(this);
    dialog.setWindowTitle(hit ? tr("Room") : tr("New room"));
    auto *form = new QFormLayout(&dialog);
    auto *name = new QLineEdit(room.name, &dialog);
    form->addRow(tr("Name"), name);
    auto *type = new QComboBox(&dialog);
    const RoomType current = room.type == RoomType::Unset && hit ? roomTypeOf(room) : room.type;
    type->addItem(tr("(not set)"), int(RoomType::Unset));
    for (int i = 1; i <= int(kLastRoomType); ++i)
        type->addItem(roomTypeName(RoomType(i)), i);
    type->setCurrentIndex(std::max(0, type->findData(int(current))));
    form->addRow(tr("Type"), type);
    auto *base = new QComboBox(&dialog);
    base->addItem(tr("Automatic (slab for garages and porches)"), int(RoomFloor::Auto));
    base->addItem(tr("House floor"), int(RoomFloor::House));
    base->addItem(tr("Concrete slab, stepped down"), int(RoomFloor::Slab));
    base->setCurrentIndex(std::max(0, base->findData(int(room.floorKind))));
    form->addRow(tr("Built on"), base);
    auto *label = new QCheckBox(tr("Show the room's label on the plan"), &dialog);
    label->setChecked(room.showLabel);
    form->addRow(QString(), label);
    // Picking a type names an unnamed room after it.
    connect(type, &QComboBox::activated, &dialog, [name, type, base, room] {
        const auto t = RoomType(type->currentData().toInt());
        if (t != RoomType::Unset && (name->text().trimmed().isEmpty() || name->text() == room.name))
            name->setText(roomTypeName(t));
        Q_UNUSED(base);
    });
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    name->setFocus();
    name->selectAll();
    if (dialog.exec() != QDialog::Accepted)
        return true;

    const auto t = RoomType(type->currentData().toInt());
    if (t != room.type && t != RoomType::Unset)
        room.floor = usualFloorForType(t);
    room.type = t;
    room.name = name->text().trimmed();
    room.floorKind = RoomFloor(base->currentData().toInt());
    room.showLabel = label->isChecked();
    if (hit)
        applyEdit(tr("Edit room"), [&](Project &p) { p.replaceRoom(room); });
    else
        applyEdit(tr("Add room"), [&](Project &p) { p.addRoom(room); });
    return true;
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
    if (m_scene->selectedItems().isEmpty()) {
        explainClick(tr("Nothing is selected. Click something (or drag a box around things) first, then Delete."));
        return;
    }
    // Automatic dimensions: a wall's is hidden; an outside string's turns the
    // floor's outside dimensions into dimension lines, less the deleted one.
    QStringList autoDims;
    std::vector<Id> hideLayers;
    for (QGraphicsItem *item : m_scene->selectedItems()) {
        const QString key = item->data(kAutoDimRole).toString();
        if (key == QLatin1String("section"))
            hideLayers.push_back(m_doc->project().sectionMarkLayer());
        else if (key == QLatin1String("roofnote"))
            hideLayers.push_back(m_doc->project().roofNoteLayer());
        else if (!key.isEmpty())
            autoDims << key;
    }
    if (!hideLayers.empty()) {
        // Section marks and roof notes are not drawn objects: deleting one hides its layer.
        applyEdit(tr("Hide on plan"), [&](Project &p) {
            for (Id id : hideLayers)
                p.setLayerVisible(id, false);
        });
        emit cursorInfo(tr("Hidden. Turn it back on in the Layers list."));
    }
    if (!autoDims.isEmpty()) {
        applyEdit(tr("Delete dimension"), [&](Project &p) {
            const Id level = p.activeLevel();
            bool placedNow = false;
            for (const QString &key : autoDims) {
                if (key.startsWith(QLatin1String("wall:"))) {
                    if (const Wall *w = p.wall(key.mid(5).toULongLong())) {
                        Wall c = *w;
                        c.hideDimension = true;
                        p.replaceWall(c);
                    }
                    continue;
                }
                const QStringList v = key.mid(4).split(QLatin1Char(','));
                if (v.size() != 4)
                    continue;
                const Vec2 a{v[0].toDouble(), v[1].toDouble()}, b{v[2].toDouble(), v[3].toDouble()};
                if (!placedNow) {
                    placeExteriorDimensions(p, level);
                    placedNow = true;
                }
                for (const Annotation &an : p.annotations())
                    if (an.level == level && an.autoExterior && distance(an.start, a) < 1.0 && distance(an.end, b) < 1.0) {
                        p.removeAnnotation(an.id);
                        break;
                    }
            }
        });
        emit cursorInfo(tr("Deleted %n dimension(s)", nullptr, int(autoDims.size())));
    }
    auto ids = m_scene->selectedIds();
    // Posts and girders under the floor.
    std::vector<Id> supports;
    for (Id id : ids)
        if (foundationBeam(m_doc->project(), id) || foundationPost(m_doc->project(), id))
            supports.push_back(id);
    // Beams over the floor.
    std::vector<Id> beams;
    for (Id id : ids)
        if (floorBeam(m_doc->project(), id))
            beams.push_back(id);
    if (!beams.empty()) {
        applyEdit(tr("Delete beam"), [&](Project &p) {
            for (Id id : beams)
                removeFloorBeam(p, id);
        });
        std::erase_if(ids, [&](Id id) { return std::find(beams.begin(), beams.end(), id) != beams.end(); });
    }
    // Trees, shrubs and landscape lights on the site plan.
    std::vector<Id> plants;
    for (Id id : ids)
        if (landscapeItem(m_doc->project(), id))
            plants.push_back(id);
    if (!plants.empty()) {
        applyEdit(tr("Delete planting"), [&](Project &p) {
            for (Id id : plants)
                removeLandscapeItem(p, id);
        });
        ids.erase(std::remove_if(ids.begin(), ids.end(), [&](Id id) { return std::find(plants.begin(), plants.end(), id) != plants.end(); }),
                  ids.end());
    }
    if (!supports.empty()) {
        applyEdit(tr("Delete foundation support"), [&](Project &p) {
            for (Id id : supports)
                removeFoundationSupport(p, id);
        });
        ids.erase(std::remove_if(ids.begin(), ids.end(), [&](Id id) { return std::find(supports.begin(), supports.end(), id) != supports.end(); }),
                  ids.end());
    }
    if (ids.empty())
        return;
    // A curved wall goes as a whole.
    for (Id id : std::vector<Id>(ids))
        if (const Wall *w = m_doc->project().wall(id); w && w->curve)
            for (Id f : wallAndCurve(m_doc->project(), id))
                if (std::find(ids.begin(), ids.end(), f) == ids.end())
                    ids.push_back(f);
    auto *cmd = new DeleteCommand(m_doc, ids);
    if (cmd->isEmpty()) {
        delete cmd;
        return;
    }
    m_doc->undoStack()->push(cmd);
}

void PlanView::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_R && (m_tool == Tool::Fixture || m_tool == Tool::Preset) &&
        !(event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier))) {
        const bool back = event->modifiers() & Qt::ShiftModifier;
        if (m_tool == Tool::Preset) {
            rotateSelection(!back);
        } else {
            m_fixtureTurns = (m_fixtureTurns + (back ? 3 : 1)) % 4;
            showFixturePreview(snap(mapFromGlobal(QCursor::pos()).toPointF(), nullptr).point);
            emit cursorInfo(tr("Turned %1°").arg(m_fixtureTurns * 90));
        }
        return;
    }
    if (isTypingKey(event)) {
        if (typesLengthAndAngle()) {
            const QChar c = event->text().at(0);
            if (c == QLatin1Char('<') || c == QLatin1Char('@') || c == QLatin1Char(',')) {
                m_angleField = true;  // "12' < 45" still works: the angle box takes over
                setTypedParts(typedLengthPart(), typedAnglePart());
            } else if (m_angleField) {
                setTypedParts(typedLengthPart(), typedAnglePart() + c);
            } else {
                setTypedParts(typedLengthPart() + c, typedAnglePart());
            }
            return;
        }
        setTyped(m_typed + event->text());
        return;
    }
    if (typesLengthAndAngle() && !m_typed.isEmpty() && event->key() == Qt::Key_Backspace) {
        // Backspace takes from the box being typed in; from an empty angle, back to the length.
        if (m_angleField && typedAnglePart().isEmpty()) {
            m_angleField = false;
            setTypedParts(typedLengthPart(), {});
        } else if (m_angleField) {
            setTypedParts(typedLengthPart(), typedAnglePart().chopped(1));
        } else if (!typedLengthPart().isEmpty()) {
            setTypedParts(typedLengthPart().chopped(1), typedAnglePart());
        }
        return;
    }
    if ((m_tool == Tool::SplitRoom || m_tool == Tool::BumpOut || m_tool == Tool::SplitWall) && !m_typed.isEmpty()) {
        switch (event->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (m_tool == Tool::SplitWall)
                commitWallSplit();
            else if (m_tool == Tool::BumpOut)
                commitBump();
            else
                commitSplit(units::parseLength(m_typed, m_doc->project().unitSystem));
            return;
        case Qt::Key_Backspace:
            setTyped(m_typed.chopped(1));
            return;
        case Qt::Key_Escape:
            setTyped({});
            return;
        default:
            break;
        }
    }
    // C closes a run of walls back to where it started (square, when it is nearly).
    if (isWallTool() && m_anchor && m_chainStart && m_chainWalls.size() >= 2 && m_typed.isEmpty() &&
        event->key() == Qt::Key_C && !(event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier))) {
        commitPoint(*m_chainStart);
        return;
    }
    // Enter with nothing in hand repeats the last command, like CAD.
    if (m_tool == Tool::Select && !m_drag && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
        !(event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier))) {
        emit repeatRequested();
        return;
    }
    if (acceptsTyping() && !m_typed.isEmpty()) {
        switch (event->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (const auto p = typedPoint())
                commitPoint(*p);
            else
                emit hintChanged(isRectTool() ? tr("Type a size like 12 x 14 or 12' 6\" x 14', then Return.")
                                                      : tr("Type a length like 12, 12' 6\" or 3.5m, then Return."));
            return;
        case Qt::Key_Backspace:
            setTyped(m_typed.chopped(1));
            return;
        case Qt::Key_Escape:
            setTyped({});
            return;
        default:
            break;
        }
    }
    if (isPolygonTool() && m_anchor && m_typed.isEmpty()) {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            finishCustomRoom();
            return;
        }
        if (event->key() == Qt::Key_Backspace) {
            m_points.pop_back();
            if (m_points.empty())
                m_anchor.reset();
            else
                m_anchor = m_points.back();
            emit hintChanged(hintForTool());
            updatePreview(effectivePoint());
            return;
        }
    }
    if (m_tool == Tool::BumpOut && m_bumpWall && event->key() == Qt::Key_Escape) {
        cancelBump();
        return;
    }
    if (m_siteTool && event->key() == Qt::Key_Escape) {
        startSiteTool(0);
        emit hintChanged(hintForTool());
        return;
    }
    if (m_foundationTool && event->key() == Qt::Key_Escape) {
        stopFoundationTool();
        emit hintChanged(hintForTool());
        return;
    }
    switch (event->key()) {
    case Qt::Key_Escape:
        if (m_tool == Tool::Measure && m_measureStart) {
            clearMeasure();  // a second Esc goes back to Select
            emit hintChanged(hintForTool());
            return;
        }
        if (m_anchor)
            cancelTool();
        else if (m_tool == Tool::Fixture || m_tool == Tool::Note || m_tool == Tool::Dimension || m_tool == Tool::Point || m_tool == Tool::Measure ||
                 m_tool == Tool::TraceScale || m_tool == Tool::TraceMove || m_tool == Tool::SplitWall)
            setTool(Tool::Select);
        else if (m_anchor)
            cancelTool();
        else
            m_scene->clearSelection();
        return;
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        deleteSelection();
        return;
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_Down:
        if (m_tool == Tool::Select && !m_scene->selectedIds().empty()) {
            // Arrow keys move the selection one grid step; Shift moves a foot.
            const double step = (event->modifiers() & Qt::ShiftModifier) ? units::feet(1)
                                                                            : m_doc->project().defaults.gridSpacing;
            const int k = event->key();
            nudgeSelection({k == Qt::Key_Left ? -step : k == Qt::Key_Right ? step : 0.0,
                            k == Qt::Key_Down ? -step : k == Qt::Key_Up ? step : 0.0});
            return;
        }
        QGraphicsView::keyPressEvent(event);
        return;
    case Qt::Key_Space:
        if (!event->isAutoRepeat()) {
            m_spaceDown = true;
            m_spacePanned = false;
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
        // A space typed into a size ("36 x 28") isn't a tap of Space: it was never pressed as one.
        if (!m_spaceDown)
            return;
        m_spaceDown = false;
        if (!m_spacePanned && !m_panning && m_tool != Tool::Select) {
            setTool(Tool::Select);  // a tap of Space: back to Select
            return;
        }
        if (!m_spacePanned && !m_panning && m_tool == Tool::Select && !m_drag) {
            viewport()->setCursor(Qt::ArrowCursor);
            emit repeatRequested();  // a tap of Space in Select: the last command again
            return;
        }
        viewport()->setCursor(m_tool == Tool::Select ? Qt::ArrowCursor : Qt::CrossCursor);
        return;
    }
    QGraphicsView::keyReleaseEvent(event);
}

namespace {

// Escape in the box typed into a temporary dimension: give up on it.
class EscapeCloses : public QObject {
public:
    explicit EscapeCloses(QObject *parent) : QObject(parent) {}
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            watched->setObjectName(QStringLiteral("cancelled"));
            return true;
        }
        return QObject::eventFilter(watched, event);
    }
};

// The size on a temporary dimension: a filled tag that reads as something to click.
class SpanTag : public QGraphicsItem {
public:
    explicit SpanTag(const QString &text) : m_text(text) { setFlag(ItemIgnoresTransformations); }
    QRectF boundingRect() const override { return {-46, -10, 92, 20}; }
    void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        p->setBrush(theme().selection);
        QFont f = p->font();
        f.setPointSizeF(10.5);
        f.setBold(true);
        p->setFont(f);
        const double w = std::min(90.0, QFontMetricsF(f).horizontalAdvance(m_text) + 14);
        const QRectF r(-w / 2, -9, w, 18);
        p->drawRoundedRect(r, 4, 4);
        p->setPen(theme().paper);
        p->drawText(r, Qt::AlignCenter, m_text);
    }

private:
    QString m_text;
};

} // namespace

void PlanView::scheduleSpanDims()
{
    if (m_spanQueued)
        return;
    m_spanQueued = true;
    QTimer::singleShot(0, this, [this] {
        m_spanQueued = false;
        updateSpanDims();
    });
}

void PlanView::addSpanDim(Vec2 a, Vec2 b, Vec2 side, double value, const QString &what, const SpanDim &base)
{
    const Project &proj = m_doc->project();
    QPen pen(theme().selection, 1.2);
    pen.setCosmetic(true);
    const Vec2 n = (b - a).normalized();
    QPainterPath path;
    // Short extension lines back to what is measured, then the line with ticks.
    const Vec2 a2 = a + side, b2 = b + side;
    const Vec2 back = side.normalized() * units::inches(4);
    for (auto [from, to] : {std::pair{a, a2}, std::pair{b, b2}}) {
        path.moveTo(toScene(from + back));
        path.lineTo(toScene(to + back));
    }
    path.moveTo(toScene(a2));
    path.lineTo(toScene(b2));
    const Vec2 tick = (n + n.perpendicular()).normalized() * 60.0;
    for (Vec2 e : {a2, b2}) {
        path.moveTo(toScene(e - tick));
        path.lineTo(toScene(e + tick));
    }
    auto *line = m_scene->addPath(path, pen);
    line->setZValue(60);
    line->setAcceptedMouseButtons(Qt::NoButton);
    m_spanItems.push_back(line);
    auto *tag = new SpanTag(units::formatLength(value, proj.unitSystem));
    const Vec2 at = (a2 + b2) * 0.5;
    tag->setPos(toScene(at));
    tag->setZValue(61);
    tag->setAcceptedMouseButtons(Qt::NoButton);
    tag->setToolTip(what);
    m_scene->addItem(tag);
    m_spanItems.push_back(tag);
    SpanDim d = base;
    d.value = value;
    d.label = at;
    d.what = what;
    m_spanDims.push_back(d);
}

void PlanView::updateSpanDims()
{
    for (QGraphicsItem *item : m_spanItems) {
        m_scene->removeItem(item);
        delete item;
    }
    m_spanItems.clear();
    m_spanDims.clear();
    m_spanWall = 0;
    updateQuickTools();
    if (m_tool != Tool::Select || m_scene->mode() != PlanMode::Floor)
        return;
    const auto ids = m_scene->selectedIds();
    if (ids.size() != 1)
        return;
    const Project &proj = m_doc->project();
    if (const Opening *o = proj.opening(ids.front())) {
        // A door or window: its rough opening to the wall faces either side.
        const Wall *wall = proj.wall(o->wallId);
        if (!wall || wall->length() < 1.0)
            return;
        m_spanWall = wall->id;
        const OpeningBounds bounds = openingBounds(proj, *o);
        const Vec2 dir = (wall->end - wall->start).normalized();
        Vec2 n = dir.perpendicular();
        // On the room side of the wall (inside for an outside wall).
        const Vec2 mid = wall->start + dir * o->offset;
        auto inRoom = [&](Vec2 pt) {
            return std::any_of(proj.rooms().begin(), proj.rooms().end(),
                               [&](const Room &r) { return proj.onActiveLevel(r) && containsPoint(r.boundary, pt); });
        };
        if (!inRoom(mid + n * (wall->thickness / 2 + units::inches(12))) && inRoom(mid - n * (wall->thickness / 2 + units::inches(12))))
            n = n * -1.0;
        const Vec2 face = n * dimensionFaceOffset(proj, *wall);
        const Vec2 side = n * (wall->thickness / 2 - dimensionFaceOffset(proj, *wall) + units::inches(16));
        const QString kind = o->kind == OpeningKind::Door ? tr("door") : tr("window");
        SpanDim base;
        base.opening = o->id;
        const bool framing = proj.planDims.face == DimensionFace::Framing;
        if (bounds.roStart - bounds.before > 0.5) {
            base.before = true;
            addSpanDim(wall->start + dir * bounds.before + face, wall->start + dir * bounds.roStart + face, side,
                       bounds.roStart - bounds.before, framing ? tr("Stud face to the %1's rough opening").arg(kind)
                                                              : tr("Wall face to the %1's rough opening").arg(kind), base);
        }
        if (bounds.after - bounds.roEnd > 0.5) {
            base.before = false;
            addSpanDim(wall->start + dir * bounds.roEnd + face, wall->start + dir * bounds.after + face, side,
                       bounds.after - bounds.roEnd, framing ? tr("The %1's rough opening to the stud face").arg(kind)
                                                            : tr("The %1's rough opening to the wall face").arg(kind), base);
        }
        return;
    }
    const Wall *wall = proj.wall(ids.front());
    if (!wall)
        return;
    m_spanWall = wall->id;
    if (!wall->curve && proj.onActiveLevel(*wall)) {
        // End handles: drag one to stretch or shorten the wall along its line.
        for (Vec2 e : {wall->start, wall->end}) {
            auto *grip = new QGraphicsRectItem(-5.5, -5.5, 11, 11);
            QPen pen(theme().paper, 1.5);
            pen.setCosmetic(true);
            grip->setPen(pen);
            grip->setBrush(theme().selection);
            grip->setFlag(QGraphicsItem::ItemIgnoresTransformations);
            grip->setAcceptedMouseButtons(Qt::NoButton);
            grip->setPos(toScene(e));
            grip->setZValue(62);
            grip->setData(kKindRole, QStringLiteral("wallHandle"));
            grip->setToolTip(tr("Drag to stretch or shorten the wall; pull clearly off its line to angle it"));
            m_scene->addItem(grip);
            m_spanItems.push_back(grip);
        }
    }
    const Vec2 ds = (wall->end - wall->start).normalized();
    const Vec2 mid = (wall->start + wall->end) * 0.5;
    const std::vector<WallSpan> spans = wallSpans(proj, wall->id);
    const double hs = dimensionFaceOffset(proj, *wall);
    for (const WallSpan &span : spans) {
        const Wall *across = proj.wall(span.across);
        const Wall *other = proj.wall(span.other);
        if (!across || !other)
            continue;
        const double ho = dimensionFaceOffset(proj, *other);
        const Vec2 n = (span.to - span.from).normalized();
        // Inside sizes go on the side of the crossing wall toward the middle of the
        // selected wall; outside sizes go on the far side.
        Vec2 side = ds * (dot(mid - span.from, ds) >= 0 ? 1.0 : -1.0);
        if (dot(mid - span.from, ds) == 0)
            side = ds;
        const double inset = across->thickness / 2 + units::inches(20);
        // Across the building past an inside wall, only the outside size means much.
        const bool pastInside = span.exterior && std::any_of(spans.begin(), spans.end(), [&](const WallSpan &x) {
            return x.across == span.across && x.centre < span.centre && dot(x.to - x.from, n) > 0;
        });
        SpanDim base;
        base.span = span;
        const bool framing = proj.planDims.face == DimensionFace::Framing;
        if (!pastInside)
            addSpanDim(span.from + n * hs, span.to - n * ho, side * inset, span.centre - hs - ho,
                       framing ? tr("Inside, stud face to stud face") : tr("Inside, face to face"), base);
        if (span.exterior) {
            side = side * -1.0;
            addSpanDim(span.from - n * hs, span.to + n * ho, side * (across->thickness / 2 + units::inches(12)),
                       span.centre + hs + ho, framing ? tr("Outside of the studs to outside") : tr("Outside to outside"), base);
        }
    }
}

void PlanView::applySpanValue(const SpanDim &dim, Id wallId, double value)
{
    const double delta = value - dim.value;
    if (std::abs(delta) < 0.5)
        return;
    if (dim.opening) {
        // Slide the door or window along its wall so this distance comes out as typed.
        const Id id = dim.opening;
        applyEdit(tr("Move by dimension"), [&](Project &p) {
            const Opening *o = p.opening(id);
            const Wall *w = o ? p.wall(o->wallId) : nullptr;
            if (!o || !w)
                return;
            Opening next = *o;
            const double half = o->width / 2;
            next.offset = std::clamp(o->offset + (dim.before ? delta : -delta), half, std::max(half, w->length() - half));
            p.replaceOpening(next);
        });
        return;
    }
    applyEdit(tr("Resize"), [&](Project &p) { growWallSpan(p, wallId, dim.span, delta); });
}

bool PlanView::editSpanAt(QPoint viewPos)
{
    for (const SpanDim &d : m_spanDims) {
        const QPoint at = mapFromScene(toScene(d.label));
        if (std::abs(at.x() - viewPos.x()) > 46 || std::abs(at.y() - viewPos.y()) > 11)
            continue;
        const Id wallId = m_spanWall;
        const SpanDim dim = d;
        const units::System system = m_doc->project().unitSystem;
        // Type the size right on the dimension; Return applies it, Escape or clicking away leaves it.
        delete m_spanEdit;
        m_spanEdit = new QLineEdit(units::formatLength(dim.value, system), viewport());
        m_spanEdit->setObjectName(QStringLiteral("spanEdit"));
        m_spanEdit->setToolTip(tr("%1. Type a size and press Return.").arg(dim.what));
        m_spanEdit->setAlignment(Qt::AlignCenter);
        m_spanEdit->setStyleSheet(QStringLiteral("QLineEdit { background: white; color: #1e1e1e; border: 2px solid %1; "
                                                 "border-radius: 4px; padding: 1px 4px; font-weight: bold; }")
                                      .arg(theme().selection.name()));
        m_spanEdit->resize(110, 24);
        m_spanEdit->move(at - QPoint(55, 12));
        m_spanEdit->selectAll();
        m_spanEdit->show();
        m_spanEdit->setFocus();
        QLineEdit *edit = m_spanEdit;
        edit->installEventFilter(new EscapeCloses(edit));
        auto close = [this, edit] {
            if (edit->property("done").toBool())
                return false;
            edit->setProperty("done", true);
            if (m_spanEdit == edit)
                m_spanEdit = nullptr;
            edit->hide();
            edit->deleteLater();
            setFocus();
            return true;
        };
        connect(edit, &QLineEdit::returnPressed, this, [this, edit, dim, wallId, system, close] {
            const auto value = units::parseLength(edit->text(), system);
            if (!close())
                return;
            if (value && *value > 0)
                applySpanValue(dim, wallId, *value);
            else
                emit hintChanged(tr("Type a size such as 3' 6\" or 42\"."));
        });
        // Escape, or focus going elsewhere, leaves it as it was.
        connect(edit, &QLineEdit::editingFinished, this, [edit, close] {
            if (!edit->hasFocus())
                close();
        });
        connect(edit, &QObject::objectNameChanged, this, [close](const QString &name) {
            if (name == QLatin1String("cancelled"))
                close();
        });
        return true;
    }
    return false;
}

std::optional<double> PlanView::nearestWallCentre(const Wall &wall, double offset) const
{
    const double tolerance = 1.5 * kSnapPixels / transform().m11();
    std::optional<double> best;
    for (double c : wallCentres(m_doc->project(), wall))
        if (std::abs(c - offset) <= tolerance && (!best || std::abs(c - offset) < std::abs(*best - offset)))
            best = c;
    return best;
}

bool PlanView::isWallCentre(const Wall &wall, double offset) const
{
    const auto centres = wallCentres(m_doc->project(), wall);
    return std::any_of(centres.begin(), centres.end(), [&](double c) { return std::abs(c - offset) < 1.0; });
}

// A centre line across the wall, with a small CL, where something lines up with a centre.
QPainterPath PlanView::centreMark(const Wall &wall, double offset) const
{
    const Vec2 dir = (wall.end - wall.start).normalized();
    const Vec2 n = dir.perpendicular();
    const Vec2 c = wall.start + dir * offset;
    const double reach = wall.thickness / 2 + units::inches(16);
    QPainterPath path;
    for (double t = -reach; t < reach; t += units::inches(5)) {  // dashed
        path.moveTo(toScene(c + n * t));
        path.lineTo(toScene(c + n * std::min(reach, t + units::inches(3))));
    }
    const double h = units::inches(7);
    path.addPath(PlanScene::modelText({QStringLiteral("CL")}, toScene(c + n * (reach + h * 1.4) - dir * h * 0.7), h));
    return path;
}

void PlanView::alignSelection(AlignEdge edge)
{
    const auto ids = m_scene->selectedIds();
    int moved = 0;
    applyEdit(tr("Align"), [&](Project &p) { moved = alignPieces(p, ids, edge); });
    selectIds(ids);
    if (!moved)
        emit hintChanged(ids.size() < 2 ? tr("Select two or more things to line up, then align them.")
                                        : tr("They're already lined up."));
}

void PlanView::distributeSelection(bool acrossX)
{
    const auto ids = m_scene->selectedIds();
    int moved = 0;
    applyEdit(tr("Space evenly"), [&](Project &p) { moved = distributePieces(p, ids, acrossX); });
    selectIds(ids);
    if (!moved)
        explainClick(tr("Select three or more things to space evenly; the first and last stay put."));
}

void PlanView::spaceSelection(bool acrossX)
{
    const auto ids = m_scene->selectedIds();
    if (ids.size() < 2) {
        explainClick(tr("Select two or more things to space apart."));
        return;
    }
    const Project &p = m_doc->project();
    bool ok = false;
    const QString text = QInputDialog::getText(this, tr("Space apart"),
                                               acrossX ? tr("Gap between each, left to right (such as 2' or 18\")")
                                                       : tr("Gap between each, bottom to top (such as 2' or 18\")"),
                                               QLineEdit::Normal, units::formatLength(units::inches(24), p.unitSystem), &ok);
    if (!ok)
        return;
    const auto gap = units::parseLength(text, p.unitSystem);
    if (!gap || *gap < 0) {
        emit hintChanged(tr("Type the gap as a length, such as 2' or 18\"."));
        return;
    }
    applyEdit(tr("Space apart"), [&](Project &q) { spacePieces(q, ids, acrossX, *gap); });
    selectIds(ids);
}

void PlanView::offsetSelectedWall()
{
    const Project &p = m_doc->project();
    const Wall *wall = nullptr;
    for (Id id : m_scene->selectedIds())
        if (const Wall *w = p.wall(id)) {
            if (wall) {
                wall = nullptr;
                break;
            }
            wall = w;
        }
    if (!wall) {
        explainClick(tr("Select one wall to offset."));
        return;
    }
    const Vec2 left = (wall->end - wall->start).normalized().perpendicular();
    auto side = [](Vec2 d) {
        return std::abs(d.x) >= std::abs(d.y) ? (d.x > 0 ? tr("To the right") : tr("To the left"))
                                              : (d.y > 0 ? tr("Up the plan") : tr("Down the plan"));
    };
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Offset wall"));
    auto *form = new QFormLayout(&dialog);
    auto *distance = new QLineEdit(units::formatLength(units::inches(36), p.unitSystem), &dialog);
    distance->setToolTip(tr("Such as 3' 6\" for a hall, or 30\" for a closet"));
    form->addRow(tr("Distance"), distance);
    auto *measure = new QComboBox(&dialog);
    measure->addItem(tr("Face to face (clear space between)"));
    measure->addItem(tr("Centre to centre"));
    form->addRow(tr("Measured"), measure);
    auto *where = new QComboBox(&dialog);
    where->addItem(side(left));
    where->addItem(side(left * -1.0));
    form->addRow(tr("Which side"), where);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const auto d = units::parseLength(distance->text(), p.unitSystem);
    if (!d || *d <= 0) {
        emit hintChanged(tr("Type the distance as a length, such as 3' 6\"."));
        return;
    }
    const double clear = measure->currentIndex() == 0 ? *d : *d - wall->thickness;
    if (clear < 0) {
        emit hintChanged(tr("That's less than the wall's own thickness."));
        return;
    }
    const Id source = wall->id;
    Id made = 0;
    applyEdit(tr("Offset wall"), [&](Project &q) { made = offsetWall(q, source, clear, where->currentIndex() == 0); });
    if (made)
        selectIds({made});
}

namespace {
// What is on one side of a wall, for naming its faces: "the Kitchen side",
// "the inside", "the outside", or a direction on the plan.
QString wallSideName(const Project &p, const Wall &w, bool left)
{
    const double len = w.length();
    if (len < 1)
        return {};
    const Vec2 n = ((w.end - w.start) * (1.0 / len)).perpendicular() * (left ? 1.0 : -1.0);
    const Vec2 at = (w.start + w.end) * 0.5 + n * (w.thickness / 2 + 100);
    const Room *room = nullptr;
    for (const Room &r : p.rooms())
        if (r.level == w.level && containsPoint(r.boundary, at)) {
            room = &r;
            break;
        }
    if (w.kind == WallKind::Exterior)
        return room ? PlanView::tr("the inside") : PlanView::tr("the outside");
    if (room && !room->name.isEmpty())
        return PlanView::tr("the %1 side").arg(room->name);
    return std::abs(n.x) > std::abs(n.y) ? (n.x > 0 ? PlanView::tr("the right side") : PlanView::tr("the left side"))
                                          : (n.y > 0 ? PlanView::tr("the top side") : PlanView::tr("the bottom side"));
}
} // namespace

void PlanView::lineUpWallFaces()
{
    const Project &p = m_doc->project();
    std::vector<Id> walls;
    for (Id id : m_scene->selectedIds())
        if (p.wall(id))
            walls.push_back(id);
    const auto fit = walls.size() == 2 ? faceAlignment(p, walls[0], walls[1]) : std::nullopt;
    if (!fit) {
        explainClick(tr("Select two walls that run the same way (Shift-click the second) to line up their faces."));
        return;
    }
    const Wall &mv = *p.wall(fit->moving), &tg = *p.wall(fit->target);
    const auto system = p.unitSystem;
    const QString thick = units::formatLength(mv.thickness, system);
    struct Choice {
        QString text;
        double shift;
    };
    std::vector<Choice> choices;
    auto moveText = [&](double s) {
        return std::abs(s) < 0.5 ? tr("already there") : tr("moves the %1 wall %2").arg(thick, units::formatLength(std::abs(s), system));
    };
    const QString leftName = wallSideName(p, tg, true), rightName = wallSideName(p, tg, false);
    choices.push_back({tr("Faces flush on %1 (%2)").arg(leftName == rightName ? leftName + tr(", left") : leftName, moveText(fit->leftShift)), fit->leftShift});
    choices.push_back({tr("Faces flush on %1 (%2)").arg(leftName == rightName ? rightName + tr(", right") : rightName, moveText(fit->rightShift)), fit->rightShift});
    choices.push_back({tr("Centre lines in line (%1)").arg(moveText(fit->centreShift)), fit->centreShift});
    // Start on the face that moves least; on a tie, the inside of an exterior wall.
    int pick = std::abs(fit->leftShift) <= std::abs(fit->rightShift) ? 0 : 1;
    if (std::abs(std::abs(fit->leftShift) - std::abs(fit->rightShift)) < 0.5 && tg.kind == WallKind::Exterior)
        pick = leftName == tr("the inside") ? 0 : rightName == tr("the inside") ? 1 : pick;

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Line up wall faces"));
    auto *form = new QFormLayout(&dialog);
    form->addRow(new QLabel(tr("The %1 wall moves sideways; the %2 wall stays put.")
                                .arg(thick, units::formatLength(tg.thickness, system)),
                            &dialog));
    auto *how = new QComboBox(&dialog);
    for (const Choice &c : choices)
        how->addItem(c.text);
    how->setCurrentIndex(pick);
    form->addRow(tr("Line up"), how);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const double shift = choices[size_t(how->currentIndex())].shift;
    const Vec2 n = (tg.end - tg.start).normalized().perpendicular();
    const Id moving = mv.id;
    const auto ids = m_scene->selectedIds();
    applyEdit(tr("Line up wall faces"), [&](Project &q) { moveWalls(q, {moving}, n * shift); });
    selectIds(ids);
}

void PlanView::centreSelectionBetweenWalls()
{
    const auto ids = m_scene->selectedIds();
    std::vector<Id> walls;
    for (Id id : ids)
        if (m_doc->project().wall(id))
            walls.push_back(id);
    if (!walls.empty()) {
        // Walls: the group slides sideways to the middle of the space it stands in.
        const auto shift = centreWallsShift(m_doc->project(), walls);
        if (!shift) {
            emit hintChanged(wallsParallel(m_doc->project(), walls)
                                 ? tr("There needs to be a wall running the same way on each side to centre between.")
                                 : tr("To centre walls, select walls that all run the same way."));
            return;
        }
        const Wall &first = *m_doc->project().wall(walls.front());
        const Vec2 n = (first.end - first.start).normalized().perpendicular();
        applyEdit(walls.size() > 1 ? tr("Centre walls between walls") : tr("Centre wall between walls"),
                  [&](Project &q) { moveWalls(q, walls, n * *shift); });
        selectIds(ids);
        return;
    }
    std::vector<Id> movable;
    for (Id id : ids) {
        const Project &p = m_doc->project();
        if (p.opening(id) || (p.fixture(id) && wallBehind(p, *p.fixture(id))))
            movable.push_back(id);
    }
    if (movable.empty()) {
        explainClick(tr("Select a door, window or cabinet on a wall first, then centre it between walls."));
        return;
    }
    applyEdit(tr("Centre between walls"), [&](Project &p) {
        for (Id id : movable)
            centreBetweenWalls(p, id);
    });
    selectIds(ids);
}
