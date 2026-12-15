// PlanView's drafting helpers: live distance readouts, resizing rooms by their
// sides, splitting a room at a typed distance, doors between rooms, closing a
// run of walls, smart guides for doors and windows, evenly spaced openings and
// wall join cleanup. The model work is in core/drafting.
#include "planview.h"

#include "commands.h"
#include "document.h"
#include "drafting.h"
#include "finishes.h"
#include "planscene.h"
#include "stairs.h"
#include "theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGraphicsPathItem>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>

using namespace hewn;

namespace {
constexpr double kPick = 12.0;  // pixels

QPen previewPen(double width = 1.5, Qt::PenStyle style = Qt::SolidLine)
{
    QPen pen(theme().selection, width, style);
    pen.setCosmetic(true);
    return pen;
}
} // namespace

// ----------------------------------------------------------------- readouts

void PlanView::clearReadouts()
{
    for (QGraphicsItem *item : m_readoutItems)
        delete item;
    m_readoutItems.clear();
}

void PlanView::showReadouts(const Polygon &outline, const std::vector<Id> &ignore)
{
    clearReadouts();
    const Project &p = m_doc->project();
    for (const Readout &r : distanceReadouts(p, p.activeLevel(), outline, ignore, units::feet(40))) {
        QGraphicsItemGroup *g = PlanScene::makeDimension(r.from, r.to, 0, units::formatLength(r.length(), p.unitSystem));
        g->setData(kKindRole, QStringLiteral("preview"));
        g->setZValue(55);
        m_scene->addItem(g);
        m_readoutItems.push_back(g);
    }
}

void PlanView::showDragReadouts()
{
    if (!m_drag || !m_drag->active)
        return;
    const Project &p = m_doc->project();
    const Hit &hit = m_drag->hit;
    if (m_drag->roomEdge >= 0) {
        // From the side being moved out to the next walls past it.
        const Room *r = p.room(hit.id);
        if (!r)
            return;
        const size_t n = r->boundary.size();
        const Vec2 a = r->boundary[size_t(m_drag->roomEdge)], b = r->boundary[(size_t(m_drag->roomEdge) + 1) % n];
        std::vector<Id> ignore;
        for (const Wall &w : p.walls())
            if (w.level == r->level && (distance(closestPointOnSegment(w.start, a, b), w.start) < 1.0 ||
                                        distance(closestPointOnSegment(w.end, a, b), w.end) < 1.0))
                ignore.push_back(w.id);
        showReadouts({a, b}, ignore);
        return;
    }
    switch (hit.kind) {
    case HitKind::Fixture:
        if (const Fixture *f = p.fixture(hit.id))
            showReadouts(f->outline(), {});
        break;
    case HitKind::Deck:
    case HitKind::DeckEdge:
        if (const Deck *d = p.deck(hit.id))
            showReadouts(d->boundary, {});
        break;
    case HitKind::Stair:
        if (const Stair *s = p.stair(hit.id)) {
            Polygon all;
            for (const StairStep &step : layoutStair(p, *s).steps)
                all.insert(all.end(), step.footprint.begin(), step.footprint.end());
            showReadouts(all, {});
        }
        break;
    case HitKind::Wall:
        clearReadouts();  // a selected wall shows its spans to the walls either side already
        break;
    case HitKind::Corner: {
        std::vector<Id> ignore;
        Vec2 at = hit.point;
        for (const Wall &w : p.allWalls())
            if (w.id == hit.id)
                at = distance(w.start, hit.point) < distance(w.end, hit.point) ? w.start : w.end;
        for (const WallEnd &we : wallEndsAt(p, at, 1.0))
            ignore.push_back(we.wall);
        showReadouts({at}, ignore);
        break;
    }
    case HitKind::Opening:
        if (const Opening *o = p.opening(hit.id))
            if (const Wall *w = p.wall(o->wallId)) {
                QPainterPath guide;
                if (guidedOffset(*w, *o, o->offset, &guide)) {
                    clearReadouts();
                    auto *item = m_scene->addPath(guide, previewPen(1.0, Qt::DashLine));
                    item->setZValue(55);
                    item->setData(kKindRole, QStringLiteral("preview"));
                    m_readoutItems.push_back(item);
                } else {
                    clearReadouts();
                }
            }
        break;
    default:
        clearReadouts();
        break;
    }
}

// ----------------------------------------------------------------- smart guides

std::optional<double> PlanView::guidedOffset(const Wall &wall, const Opening &o, double offset, QPainterPath *guide) const
{
    if (!m_snapOn)
        return std::nullopt;
    const auto g = openingGuide(m_doc->project(), wall, o, offset, kPick / transform().m11());
    if (!g)
        return std::nullopt;
    if (guide) {
        guide->moveTo(toScene(g->from));
        guide->lineTo(toScene(g->to));
        const double r = 4.0 / transform().m11();
        guide->addEllipse(toScene(g->from), r, r);
    }
    return g->offset;
}

// ----------------------------------------------------------------- room sides

bool PlanView::roomEdgeUnder(Vec2 p, Id *room, int *edge) const
{
    const Project &proj = m_doc->project();
    if (!proj.isLayerVisible(proj.roomLayer()))
        return false;
    const double tol = kPick / transform().m11();
    for (const Room &r : proj.rooms()) {
        if (!proj.onActiveLevel(r))
            continue;
        const int e = roomEdgeAt(r, p, tol);
        if (e >= 0) {
            *room = r.id;
            *edge = e;
            return true;
        }
    }
    return false;
}

bool PlanView::beginRoomEdgeDrag(QMouseEvent *event)
{
    const Vec2 p = toModel(mapToScene(event->pos()));
    Id room = 0;
    int edge = -1;
    if (!roomEdgeUnder(p, &room, &edge))
        return false;
    selectOnly(room);
    Hit hit;
    hit.id = room;
    m_drag = Drag{hit, p, event->pos(), m_doc->project(), false, edge};
    return true;
}

// ----------------------------------------------------------------- split room

QString PlanView::draftingHint() const
{
    if (m_tool == Tool::SplitRoom)
        return m_splitRoom ? tr("Move toward the side to measure from, type a distance like 10' 6\" and press Return, or click. "
                                "The new wall's centre goes that far from the side.")
                           : tr("Split room: point inside a room, near the side to measure from.");
    if (m_tool == Tool::ConnectRooms)
        return m_connectFirst ? tr("Now click the room next door. A door goes in the wall they share.")
                              : tr("Connect rooms: click a room, then the room next door, for a door between them.");
    return {};
}

void PlanView::updateSplitPreview(Vec2 p)
{
    m_cursor = p;
    clearPreview();
    const Project &proj = m_doc->project();
    const Room *room = nullptr;
    for (const Room &r : proj.rooms())
        if (proj.onActiveLevel(r) && containsPoint(r.boundary, p) && (!room || r.area() < room->area()))
            room = &r;
    if (!room) {
        m_splitRoom = 0;
        emit cursorInfo({});
        emit hintChanged(draftingHint());
        return;
    }
    // The side nearest the pointer is the one measured from, unless a distance is typed
    // (then it stays on the side picked before typing).
    int edge = m_splitEdge;
    if (m_typed.isEmpty() || room->id != m_splitRoom) {
        double best = 1e18;
        const size_t n = room->boundary.size();
        for (size_t i = 0; i < n; ++i) {
            const double d = distance(p, closestPointOnSegment(p, room->boundary[i], room->boundary[(i + 1) % n]));
            if (d < best)
                best = d, edge = int(i);
        }
    }
    const bool changed = m_splitRoom != room->id;
    m_splitRoom = room->id;
    m_splitEdge = edge;
    const size_t n = room->boundary.size();
    const Vec2 a = room->boundary[size_t(edge)], b = room->boundary[(size_t(edge) + 1) % n];
    // Measured like the dimension strings: from the outside face of an exterior wall.
    const double face = sideMeasureOffset(proj, room->id, edge);
    double shown = std::abs(dot(p - a, (b - a).normalized().perpendicular())) + face;
    if (m_snapOn)
        shown = std::round(shown / units::inches(1)) * units::inches(1);
    if (!m_typed.isEmpty())
        if (const auto typed = units::parseLength(m_typed, proj.unitSystem))
            shown = *typed;
    const double dist = shown - face;
    m_splitDistance = shown;
    // Show the wall it would make and the distance to the side.
    Project trial = proj;
    const auto wall = splitRoomAt(trial, room->id, edge, dist);
    QPainterPath path;
    if (wall) {
        QPolygonF poly;
        for (Vec2 v : trial.wall(*wall)->outline())
            poly << toScene(v);
        path.addPolygon(poly);
        path.closeSubpath();
        const Vec2 mid = (trial.wall(*wall)->start + trial.wall(*wall)->end) * 0.5;
        const Vec2 foot = closestPointOnSegment(mid, a, b) + (mid - closestPointOnSegment(mid, a, b)).normalized() * -face;
        m_previewDim = PlanScene::makeDimension(foot, mid, 0, units::formatLength(shown, proj.unitSystem));
        m_previewDim->setData(kKindRole, QStringLiteral("preview"));
        m_scene->addItem(m_previewDim);
        const Room *bigger = nullptr, *smaller = nullptr;
        for (const Room &r : trial.rooms())
            if (r.id == room->id)
                bigger = &r;
            else if (!proj.room(r.id))
                smaller = &r;
        if (bigger && smaller)
            emit cursorInfo(tr("%1 %2 · %3 and %4").arg(units::formatLength(shown, proj.unitSystem),
                                                       face > 0 ? tr("from the outside face") : tr("from the side"),
                                                                 units::formatArea(bigger->area(), proj.unitSystem),
                                                                 units::formatArea(smaller->area(), proj.unitSystem)));
    }
    m_preview = m_scene->addPath(path, previewPen(2.0, Qt::DashLine),
                                 QColor(theme().selection.red(), theme().selection.green(), theme().selection.blue(), 60));
    m_preview->setZValue(50);
    m_preview->setData(kKindRole, QStringLiteral("preview"));
    if (changed)
        emit hintChanged(draftingHint());
}

void PlanView::commitSplit(std::optional<double> typed)
{
    if (!m_splitRoom || m_splitEdge < 0)
        return;
    const Id room = m_splitRoom;
    const int edge = m_splitEdge;
    const double shown = typed.value_or(m_splitDistance);
    const double dist = shown - sideMeasureOffset(m_doc->project(), room, edge);
    Project trial = m_doc->project();
    if (!splitRoomAt(trial, room, edge, dist)) {
        emit hintChanged(tr("That distance doesn't land inside the room. Try a smaller one."));
        return;
    }
    setTyped({});
    clearPreview();
    applyEdit(tr("Split room"), [&](Project &p) { splitRoomAt(p, room, edge, dist); });
    emit cursorInfo(tr("Split %1 from the side").arg(units::formatLength(shown, m_doc->project().unitSystem)));
}

// ----------------------------------------------------------------- connect rooms

void PlanView::connectRoomsClick(Vec2 p)
{
    const Project &proj = m_doc->project();
    const Room *room = nullptr;
    for (const Room &r : proj.rooms())
        if (proj.onActiveLevel(r) && containsPoint(r.boundary, p) && (!room || r.area() < room->area()))
            room = &r;
    if (!room)
        return;
    if (!m_connectFirst || m_connectFirst == room->id) {
        m_connectFirst = room->id;
        selectOnly(room->id);
        emit hintChanged(draftingHint());
        return;
    }
    const Id a = m_connectFirst, b = room->id;
    m_connectFirst = 0;
    Project trial = proj;
    if (!sharedWall(trial, a, b)) {
        emit hintChanged(tr("Those rooms don't share a wall. Click a room, then one right next to it."));
        return;
    }
    const auto door = addDoorBetween(trial, a, b);
    if (!door) {
        explainClick(tr("There's no room for a door in the wall they share, or one is already there."));
        return;
    }
    std::optional<Id> made;
    applyEdit(tr("Add door between rooms"), [&](Project &q) { made = addDoorBetween(q, a, b); });
    if (made)
        selectOnly(*made);
    emit hintChanged(tr("Door added. Click two more rooms to connect them, or Space to stop."));
}

// ----------------------------------------------------------------- closing walls

void PlanView::updateClosingGhost()
{
    delete m_closingGhost;
    m_closingGhost = nullptr;
    if (!isWallTool() || m_chainWalls.size() < 2 || !m_anchor)
        return;
    std::vector<Id> run = m_chainWalls;
    const auto s = suggestClosingWall(m_doc->project(), run);
    if (!s)
        return;
    QPainterPath path;
    path.moveTo(toScene(*m_anchor));
    path.lineTo(toScene(s->to));
    if (s->squaredCorner) {
        path.moveTo(toScene(*s->squaredCorner));
        path.addEllipse(toScene(*s->squaredCorner), 4.0 / transform().m11(), 4.0 / transform().m11());
    }
    QPen pen(theme().selection, 1.0, Qt::DotLine);
    pen.setCosmetic(true);
    m_closingGhost = m_scene->addPath(path, pen);
    m_closingGhost->setZValue(44);
    m_closingGhost->setData(kKindRole, QStringLiteral("preview"));
    emit hintChanged(tr("Click to end this wall, or press C to close the outline back to its start%1. Type a length and Return, Esc to stop.")
                         .arg(s->squaredCorner ? tr(" (squared up)") : QString()));
}

// ----------------------------------------------------------------- whole-floor edits

void PlanView::cleanupWallJoinsOnFloor()
{
    const Id level = m_doc->project().activeLevel();
    const JoinReport dry = findJoinProblems(m_doc->project(), level);
    if (dry.total() == 0) {
        emit cursorInfo(tr("Wall joins are already clean on this floor"));
        return;
    }
    applyEdit(tr("Clean up wall joins"), [&](Project &p) { cleanupWallJoins(p, level); });
    emit cursorInfo(dry.summary());
}

void PlanView::spaceOpeningsOnSelectedWall()
{
    const Project &proj = m_doc->project();
    const Wall *wall = nullptr;
    for (Id id : m_scene->selectedIds())
        if (const Wall *w = proj.wall(id))
            wall = w;
        else if (const Opening *o = proj.opening(id))
            wall = proj.wall(o->wallId);
    if (!wall) {
        explainClick(tr("Select a wall (or a door or window in it) first, then Space evenly on a wall."));
        return;
    }
    const Id wallId = wall->id;
    // Start from a window already on the wall, if there is one.
    Opening like = m_doc->project().makeOpening(wallId, OpeningKind::Window, 0);
    like.windowStyle = m_windowStyle;
    like.width = typicalWidth(m_windowStyle);
    int existing = 0;
    for (const Opening &o : proj.openings())
        if (o.wallId == wallId && o.kind == OpeningKind::Window) {
            like = o;
            ++existing;
        }

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Space evenly on a wall"));
    auto *form = new QFormLayout(&dialog);
    auto *kind = new QComboBox(&dialog);
    kind->addItem(tr("Windows"), int(OpeningKind::Window));
    kind->addItem(tr("Doors"), int(OpeningKind::Door));
    auto *style = new QComboBox(&dialog);
    auto fillStyles = [&] {
        style->clear();
        if (kind->currentData().toInt() == int(OpeningKind::Window)) {
            for (WindowStyle s : windowStyleOrder())
                style->addItem(windowStyleName(s), int(s));
            style->setCurrentIndex(std::max(0, style->findData(int(like.windowStyle))));
        } else {
            for (DoorStyle s : doorStyleOrder())
                style->addItem(doorStyleName(s), int(s));
        }
    };
    fillStyles();
    auto *count = new QSpinBox(&dialog);
    count->setRange(1, 20);
    count->setValue(std::max(2, existing));
    auto *width = new QLineEdit(units::formatLength(like.width, proj.unitSystem), &dialog);
    auto *height = new QLineEdit(units::formatLength(like.height, proj.unitSystem), &dialog);
    auto *replace = new QCheckBox(tr("Replace the ones on this wall"), &dialog);
    replace->setChecked(true);
    auto *result = new QLabel(&dialog);
    result->setStyleSheet(QStringLiteral("color: %1;").arg(theme().mutedText.name()));
    form->addRow(tr("Put in:"), kind);
    form->addRow(tr("Style:"), style);
    form->addRow(tr("How many:"), count);
    form->addRow(tr("Width:"), width);
    form->addRow(tr("Height:"), height);
    form->addRow(QString(), replace);
    form->addRow(QString(), result);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    auto build = [&]() -> std::optional<Opening> {
        Opening o = like;
        o.kind = OpeningKind(kind->currentData().toInt());
        if (o.kind == OpeningKind::Window)
            o.windowStyle = WindowStyle(style->currentData().toInt());
        else {
            const DoorStyle st = DoorStyle(style->currentData().toInt());
            if (like.kind != OpeningKind::Door || like.doorStyle != st)
                hewn::setDoorStyle(o, st, proj.defaults);  // the sill a pass-through or niche needs; the size is typed below
        }
        const auto w = units::parseLength(width->text(), proj.unitSystem), h = units::parseLength(height->text(), proj.unitSystem);
        if (!w || !h || *w <= 0 || *h <= 0)
            return std::nullopt;
        o.width = *w;
        o.height = *h;
        return o;
    };
    auto preview = [&] {
        const auto o = build();
        Project trial = m_doc->project();
        const auto ids = o ? spaceOpeningsEvenly(trial, wallId, count->value(), *o, replace->isChecked()) : std::vector<Id>{};
        if (ids.size() >= 2) {
            const Opening *a = trial.opening(ids[0]), *b = trial.opening(ids[1]);
            result->setText(tr("%1 between each, centres %2 apart")
                                .arg(units::formatLength(b->offset - a->offset - b->width, proj.unitSystem),
                                     units::formatLength(b->offset - a->offset, proj.unitSystem)));
        } else if (ids.size() == 1) {
            result->setText(tr("Centred on the wall"));
        } else {
            result->setText(tr("They don't fit on this %1 wall").arg(units::formatLength(proj.wall(wallId)->length(), proj.unitSystem)));
        }
        buttons->button(QDialogButtonBox::Ok)->setEnabled(!ids.empty());
    };
    connect(kind, &QComboBox::currentIndexChanged, &dialog, [&] {
        fillStyles();
        if (kind->currentData().toInt() == int(OpeningKind::Door)) {
            width->setText(units::formatLength(m_doc->project().defaults.doorWidth, proj.unitSystem));
            height->setText(units::formatLength(m_doc->project().defaults.doorHeight, proj.unitSystem));
        }
        preview();
    });
    connect(count, &QSpinBox::valueChanged, &dialog, preview);
    connect(width, &QLineEdit::textChanged, &dialog, preview);
    connect(height, &QLineEdit::textChanged, &dialog, preview);
    connect(replace, &QCheckBox::toggled, &dialog, preview);
    preview();
    if (dialog.exec() != QDialog::Accepted)
        return;
    const auto o = build();
    if (!o)
        return;
    const int n = count->value();
    const bool rep = replace->isChecked();
    std::vector<Id> made;
    applyEdit(tr("Space %n opening(s) evenly", nullptr, n), [&](Project &p) { made = spaceOpeningsEvenly(p, wallId, n, *o, rep); });
    selectIds(made);
}

void PlanView::focusOn(Vec2 at, const std::vector<Id> &ids)
{
    // Moves only when it is off screen, so the plan doesn't jump about under a click in 3D.
    const QRectF shown = mapToScene(viewport()->rect().adjusted(30, 30, -30, -30)).boundingRect();
    if (!shown.contains(toScene(at)))
        centerOn(toScene(at));
    selectIds(ids);
}
