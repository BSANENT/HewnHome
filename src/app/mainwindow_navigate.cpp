// Getting around the app: click something in 3D to select it on the plan,
// Show in 3D, Zoom to selection, Go to room, saved spots, one sidebar for the
// panels, the drawing windows as view tabs, and a tidier View menu.
#include "mainwindow.h"
#include "commands.h"
#include "dialogtab.h"
#include "detailsdialog.h"
#include "document.h"
#include "elevationsdialog.h"
#include "geometry.h"
#include "icons.h"
#include "interiorview.h"
#include "planscene.h"
#include "planview.h"
#include "plumbingdiagramview.h"
#include "sectionview.h"
#include "similar.h"
#include "units.h"
#include "wallframingview.h"

#include <QActionGroup>
#include <QComboBox>
#include <QStackedWidget>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QEvent>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QStatusBar>
#include <QTabBar>
#include <QTimer>
#include <QToolBar>
#include <QUndoStack>
#include <QVBoxLayout>

#include <cmath>

using namespace hewn;

namespace {

// The floor a height is on: the highest one at or below it (with a little give for slabs and finishes).
const Level *levelAtHeight(const Project &p, double z)
{
    const Level *level = p.levels().empty() ? nullptr : &p.levels().front();
    for (const Level &l : p.levels())
        if (l.elevation <= z + units::inches(2))
            level = &l;
    return level;
}

double levelElevation(const Project &p, Id id)
{
    const Level *l = p.level(id);
    return l ? l->elevation : 0.0;
}

double segmentDistance(Vec2 p, Vec2 a, Vec2 b)
{
    const Vec2 d = b - a;
    const double len2 = dot(d, d);
    const double t = len2 > 0 ? std::clamp(dot(p - a, d) / len2, 0.0, 1.0) : 0.0;
    return distance(p, a + d * t);
}

double polygonEdgeDistance(Vec2 p, const Polygon &poly)
{
    double best = 1e18;
    for (size_t i = 0; i < poly.size(); ++i)
        best = std::min(best, segmentDistance(p, poly[i], poly[(i + 1) % poly.size()]));
    return best;
}

// The middle of the outside walls on a floor (or of every wall), to tell outside from inside.
Vec2 houseMiddle(const Project &p, Id level)
{
    Vec2 sum;
    int n = 0;
    for (const Wall &w : p.walls())
        if (w.level == level && w.kind == WallKind::Exterior) {
            sum = sum + (w.start + w.end) * 0.5;
            ++n;
        }
    if (!n)
        for (const Wall &w : p.walls()) {
            sum = sum + (w.start + w.end) * 0.5;
            ++n;
        }
    return n ? sum * (1.0 / n) : Vec2{};
}

constexpr const char *kPanelKeys[] = {"details", "layers", "colours", "fixtures", "presets", "history", "checker"};

} // namespace

// ----------------------------------------------------------------- click in 3D, select on the plan

MainWindow::PlanTarget MainWindow::planTargetAt(const View3D::Pick &pick) const
{
    PlanTarget t;
    if (!pick.hit)
        return t;
    const Project &p = m_doc->project();
    const Vec2 pt{pick.point.x, pick.point.y};
    const double z = pick.point.z;
    const Surface s = pick.surface;
    t.surface = s;

    const bool wallish = s == Surface::Wall || s == Surface::Glass || s == Surface::Trim || s == Surface::Siding ||
                         s == Surface::Sheathing || s == Surface::Lumber;
    // A door or window: in its wall, between its jambs, from its bottom to its head.
    if (wallish) {
        double best = 1e18;
        for (const Opening &o : p.openings()) {
            const Wall *w = p.wall(o.wallId);
            if (!w || w->length() < 1)
                continue;
            const double z0 = levelElevation(p, w->level);
            const Vec2 d = (w->end - w->start) * (1.0 / w->length());
            const double along = dot(pt - w->start, d), across = std::abs(dot(pt - w->start, d.perpendicular()));
            const double bottom = z0 + openingBottom(o);
            if (across > w->thickness / 2 + units::inches(5) || along < o.offset - o.width / 2 - units::inches(4) ||
                along > o.offset + o.width / 2 + units::inches(4) || z < bottom - units::inches(4) || z > bottom + o.height + units::inches(8))
                continue;
            if (across < best) {
                best = across;
                t.ids = {o.id};
                t.level = w->level;
                t.at = w->start + d * o.offset;
                t.outside = w->kind == WallKind::Exterior;
                t.outward = d.perpendicular();
            }
        }
        if (!t.ids.empty())
            return t;
        // A wall: the nearest one the point is on, by its faces.
        for (const Wall &w : p.walls()) {
            if (w.divider || w.length() < 1)
                continue;
            const double z0 = levelElevation(p, w.level);
            if (z < z0 - units::inches(14) || z > z0 + w.height + units::inches(14))
                continue;
            const Vec2 d = (w.end - w.start) * (1.0 / w.length());
            const double along = dot(pt - w.start, d);
            if (along < -w.thickness || along > w.length() + w.thickness)
                continue;
            const double gap = std::abs(std::abs(dot(pt - w.start, d.perpendicular())) - w.thickness / 2);
            if (gap < best && gap < units::inches(4)) {
                best = gap;
                t.ids = {w.curve ? w.curve : w.id};
                t.level = w.level;
                t.at = w.start + d * std::clamp(along, 0.0, w.length());
                t.outside = w.kind == WallKind::Exterior;
                t.outward = d.perpendicular();
            }
        }
        if (!t.ids.empty())
            return t;
    }
    // Cabinets, counters, appliances, plumbing fixtures and furniture: the smallest footprint around the point.
    if (s == Surface::Cabinet || s == Surface::Counter || s == Surface::Appliance || s == Surface::Porcelain ||
        s == Surface::Furniture || s == Surface::Fabric || s == Surface::Glass || s == Surface::Wall) {
        double bestArea = 1e18;
        for (const Fixture &f : p.fixtures()) {
            const double z0 = levelElevation(p, f.level) + f.elevation;
            if (z < z0 - units::inches(3) || z > z0 + std::max(f.height, units::inches(4)) + units::inches(4))
                continue;
            const Vec2 face = f.facing;
            const double u = std::abs(dot(pt - f.position, face.perpendicular())), v = std::abs(dot(pt - f.position, face));
            if (u > f.width / 2 + units::inches(2) || v > f.depth / 2 + units::inches(3))
                continue;
            const double area = f.width * f.depth;
            if (area < bestArea) {
                bestArea = area;
                t.ids = {f.id};
                t.level = f.level;
                t.at = f.position;
                t.outside = false;
            }
        }
        if (!t.ids.empty())
            return t;
    }
    if (s == Surface::Stair) {
        double best = units::feet(4);
        for (const Stair &st : p.stairs()) {
            const double gap = segmentDistance(pt, st.start, st.start + st.direction * units::feet(14));
            if (gap < best) {
                best = gap;
                t.ids = {st.id};
                t.level = st.level;
                t.at = st.start;
            }
        }
        if (!t.ids.empty())
            return t;
    }
    if (s == Surface::Deck || s == Surface::Railing || s == Surface::Concrete || s == Surface::Lumber || s == Surface::Roof ||
        s == Surface::Fascia || s == Surface::Ceiling) {
        for (const Deck &dk : p.decks())
            if (dk.boundary.size() >= 3 && (containsPoint(dk.boundary, pt) || polygonEdgeDistance(pt, dk.boundary) < units::inches(10))) {
                t.ids = {dk.id};
                t.level = dk.level;
                t.at = centroid(dk.boundary);
                t.outside = true;
                t.outward = t.at - houseMiddle(p, dk.level);
                return t;
            }
    }
    // A floor or ceiling: the room it belongs to.
    if (s == Surface::Floor || s == Surface::Ceiling || s == Surface::Wall) {
        const Level *level = levelAtHeight(p, s == Surface::Ceiling ? z - units::feet(1) : z);
        const Vec3 at = s == Surface::Floor ? pick.point : pick.cameraSide;
        if (level)
            for (const Room &r : p.rooms())
                if (r.level == level->id && r.boundary.size() >= 3 && containsPoint(r.boundary, {at.x, at.y})) {
                    t.ids = {r.id};
                    t.level = r.level;
                    t.at = centroid(r.boundary);
                    return t;
                }
    }
    return t;
}

bool MainWindow::selectFromPick(const View3D::Pick &pick)
{
    const PlanTarget t = planTargetAt(pick);
    if (t.ids.empty()) {
        m_scene->clearSelection();
        if (pick.hit && (pick.surface == Surface::Roof || pick.surface == Surface::Fascia))
            statusBar()->showMessage(tr("That's the roof. Draw > Roof… changes it, and right-click it for colours."), 6000);
        else if (pick.hit && pick.surface == Surface::Concrete)
            statusBar()->showMessage(tr("That's the foundation. Right-click it to change the foundation."), 6000);
        return false;
    }
    Project &p = m_doc->project();
    if (t.level && t.level != p.activeLevel()) {
        p.setActiveLevel(t.level);
        m_doc->notifyChanged();  // switching floors is not an edit
    }
    if (m_scene->mode() != PlanMode::Floor)
        setPlanMode(PlanMode::Floor);
    if (m_view->tool() != Tool::Select)
        m_view->setTool(Tool::Select);
    m_view->focusOn(t.at, t.ids);
    if (m_scene->selectedIds().empty())
        return false;
    showPanel(QStringLiteral("details"));
    statusBar()->showMessage(tr("Selected %1 on the plan. Change it in Details.").arg(describeItems(p, m_scene->selectedIds())), 6000);
    return true;
}

// ----------------------------------------------------------------- Show in 3D and Zoom to selection

QRectF MainWindow::selectionSceneRect() const
{
    QRectF r;
    for (QGraphicsItem *item : m_scene->selectedItems())
        if (!(item->flags() & QGraphicsItem::ItemIgnoresTransformations))
            r |= item->sceneBoundingRect();
    return r;
}

void MainWindow::frame3dOn(QRectF sceneRect, bool outside, Vec2 outward)
{
    const Project &p = m_doc->project();
    if (m_view3d->isWalking())
        m_view3d->setWalking(false);
    const Vec2 c = toModel(sceneRect.center());
    const double size = std::max({sceneRect.width(), sceneRect.height(), units::feet(4)});
    const double z = levelElevation(p, p.activeLevel()) + units::feet(outside ? 5 : 3);
    const std::vector<double> pose = m_view3d->cameraPose();
    float yaw = float(pose[3]), pitch;
    float dist = float(std::max(8.0, size / 1000.0 * 1.9 + 4.0));
    if (outside) {
        // From outside, a little off square, so the face and a corner show.
        if (std::hypot(outward.x, outward.y) > 1e-6) {
            Vec2 n = outward * (1.0 / std::hypot(outward.x, outward.y));
            if (dot(c - houseMiddle(p, p.activeLevel()), n) < 0)
                n = n * -1.0;
            yaw = float(qRadiansToDegrees(std::atan2(n.y, n.x))) - 20.0f;
        }
        pitch = 14.0f;
        dist += 4.0f;
    } else {
        // Inside: from above with the roof and ceilings off, to see into the room.
        pitch = 55.0f;
        if (m_view3d->surfaceShown(Surface::Roof))
            m_view3d->hideSurface(Surface::Roof);
        if (m_view3d->surfaceShown(Surface::Ceiling))
            m_view3d->hideSurface(Surface::Ceiling);
        statusBar()->showMessage(tr("Roof and ceilings hidden to see inside. View > 3D > Show everything in 3D brings them back."), 8000);
    }
    m_view3d->setOrbit(QVector3D(float(c.x), float(c.y), float(z)) * 0.001f, yaw, pitch, dist);
}

void MainWindow::showSelectionIn3d()
{
    const QRectF r = selectionSceneRect();
    if (r.isEmpty() && r.isNull()) {
        m_view->explainClick(tr("Select something on the plan first, then Show in 3D turns the 3D view to face it."));
        return;
    }
    const QString tab = m_viewTabs->tabData(m_viewTabs->currentIndex()).toString();
    if (tab != QLatin1String("plan3d") && tab != QLatin1String("3d"))
        openViewTab(QStringLiteral("plan3d"));
    // Outside things are seen from outside; the rest from above, through the roof.
    const Project &p = m_doc->project();
    bool outside = false;
    Vec2 outward;
    for (Id id : m_scene->selectedIds()) {
        if (const Wall *w = p.wall(id); w && w->kind == WallKind::Exterior) {
            outside = true;
            outward = (w->end - w->start).perpendicular();
        } else if (const Opening *o = p.opening(id)) {
            if (const Wall *ow = p.wall(o->wallId); ow && ow->kind == WallKind::Exterior) {
                outside = true;
                outward = (ow->end - ow->start).perpendicular();
            }
        } else {
            for (const Deck &d : p.decks())
                if (d.id == id) {
                    outside = true;
                    outward = centroid(d.boundary) - houseMiddle(p, d.level);
                }
        }
    }
    frame3dOn(r, outside, outward);
}

void MainWindow::zoomToSelection()
{
    QRectF r = selectionSceneRect();
    if (r.isNull()) {
        m_view->explainClick(tr("Select something first, then Zoom to selection fills the window with it. Ctrl+0 shows the whole plan."));
        return;
    }
    // Not closer than a 14' square, with room around it.
    const double minSize = units::feet(14);
    if (r.width() < minSize)
        r.adjust(-(minSize - r.width()) / 2, 0, (minSize - r.width()) / 2, 0);
    if (r.height() < minSize)
        r.adjust(0, -(minSize - r.height()) / 2, 0, (minSize - r.height()) / 2);
    const double margin = units::feet(4);
    if (m_view->isVisible())
        m_view->fitInView(r.adjusted(-margin, -margin, margin, margin), Qt::KeepAspectRatio);
    if (m_view3dPane->isVisible())
        showSelectionIn3d();
}

void MainWindow::goToRoom(Id roomId)
{
    Project &p = m_doc->project();
    const Room *room = p.room(roomId);
    if (!room)
        return;
    if (room->level != p.activeLevel()) {
        p.setActiveLevel(room->level);
        m_doc->notifyChanged();
    }
    if (m_scene->mode() != PlanMode::Floor)
        setPlanMode(PlanMode::Floor);
    m_view->setTool(Tool::Select);
    m_view->focusOn(centroid(p.room(roomId)->boundary), {roomId});
    const QString tab = m_viewTabs->tabData(m_viewTabs->currentIndex()).toString();
    if (tab != QLatin1String("plan3d") && tab != QLatin1String("plan") && tab != QLatin1String("3d"))
        openViewTab(QStringLiteral("plan"));
    zoomToSelection();
    showPanel(QStringLiteral("details"));
}

void MainWindow::fillGoToRoomMenu()
{
    if (!m_roomMenu)
        return;
    m_roomMenu->clear();
    const Project &p = m_doc->project();
    for (const Level &l : p.levels()) {
        std::vector<const Room *> rooms;
        for (const Room &r : p.rooms())
            if (r.level == l.id && r.boundary.size() >= 3)
                rooms.push_back(&r);
        if (rooms.empty())
            continue;
        if (p.levels().size() > 1) {
            if (!m_roomMenu->isEmpty())
                m_roomMenu->addSeparator();
            m_roomMenu->addAction(l.name)->setEnabled(false);  // a heading (Mac menus drop section titles)
        }
        std::sort(rooms.begin(), rooms.end(), [](const Room *a, const Room *b) { return a->name.localeAwareCompare(b->name) < 0; });
        for (const Room *r : rooms) {
            const Id id = r->id;
            QAction *a = m_roomMenu->addAction(r->name.isEmpty() ? tr("Room") : r->name, this, [this, id] { goToRoom(id); });
            a->setToolTip(tr("%1 on %2").arg(units::formatArea(std::abs(area(r->boundary)), p.unitSystem), l.name));
        }
    }
    if (m_roomMenu->isEmpty())
        m_roomMenu->addAction(tr("No rooms yet"))->setEnabled(false);
}

// ----------------------------------------------------------------- saved spots

void MainWindow::saveSpot(const QString &name)
{
    const QString kind = m_viewTabs->tabData(m_viewTabs->currentIndex()).toString();
    SavedSpot spot;
    spot.name = name;
    const bool plan = m_view->isVisible(), three = m_view3dPane->isVisible();
    if (!plan && !three) {
        statusBar()->showMessage(tr("Saved spots keep a plan zoom or a 3D view. Go to the plan or 3D first."), 6000);
        return;
    }
    if (plan) {
        spot.plan = true;
        spot.level = m_doc->project().activeLevel();
        spot.show = m_viewKey;
        spot.centre = toModel(m_view->mapToScene(m_view->viewport()->rect().center()));
        spot.zoom = m_view->transform().m11();
    }
    if (three && !m_view3d->isWalking())
        spot.camera = m_view3d->cameraPose();
    Q_UNUSED(kind);
    Project before = m_doc->project();
    auto &spots = m_doc->project().savedSpots;
    auto same = std::find_if(spots.begin(), spots.end(), [&](const SavedSpot &s) { return s.name.compare(name, Qt::CaseInsensitive) == 0; });
    if (same != spots.end())
        *same = spot;  // saving under the same name moves it
    else
        spots.push_back(spot);
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Save spot %1").arg(name), std::move(before), m_doc->project()));
    statusBar()->showMessage(tr("Saved “%1”. View > Saved spots goes back to it.").arg(name), 6000);
}

void MainWindow::goToSpot(int index)
{
    Project &p = m_doc->project();
    if (index < 0 || index >= int(p.savedSpots.size()))
        return;
    const SavedSpot spot = p.savedSpots[size_t(index)];
    const bool cam = spot.camera.size() == 6;
    const QString tab = m_viewTabs->tabData(m_viewTabs->currentIndex()).toString();
    if (spot.plan && cam)
        openViewTab(QStringLiteral("plan3d"));
    else if (spot.plan && tab != QLatin1String("plan3d"))
        openViewTab(QStringLiteral("plan"));
    else if (cam && tab != QLatin1String("plan3d"))
        openViewTab(QStringLiteral("3d"));
    if (spot.plan) {
        if (p.level(spot.level) && spot.level != p.activeLevel()) {
            p.setActiveLevel(spot.level);
            m_doc->notifyChanged();
        }
        if (!spot.show.isEmpty() && spot.show != m_viewKey && m_planMode && m_planMode->findData(spot.show) >= 0) {
            m_planMode->setCurrentIndex(m_planMode->findData(spot.show));
            showView(spot.show);
        }
        // The tab may have just changed the plan's width: place it once laid out.
        const double zoom = spot.zoom;
        const QPointF centre = toScene(spot.centre);
        auto place = [this, zoom, centre] {
            if (zoom > 1e-6) {
                m_view->resetTransform();
                m_view->scale(zoom, zoom);
            }
            m_view->centerOn(centre);
        };
        place();
        QTimer::singleShot(0, this, place);
        QTimer::singleShot(30, this, place);
    }
    if (cam) {
        if (m_view3d->isWalking())
            m_view3d->setWalking(false);
        const auto &c = spot.camera;
        m_view3d->setOrbit(QVector3D(float(c[0]), float(c[1]), float(c[2])), float(c[3]), float(c[4]), float(c[5]));
    }
    statusBar()->showMessage(tr("Back at “%1”").arg(spot.name), 4000);
}

void MainWindow::fillSpotsMenu()
{
    if (!m_spotsMenu)
        return;
    for (QAction *a : m_spotActions)
        m_spotsMenu->removeAction(a);
    qDeleteAll(m_spotActions);
    m_spotActions.clear();
    const auto &spots = m_doc->project().savedSpots;
    for (size_t i = 0; i < spots.size(); ++i) {
        const SavedSpot &s = spots[i];
        const QString where = s.plan && s.camera.size() == 6 ? tr("plan and 3D") : s.plan ? tr("plan") : tr("3D");
        auto *a = new QAction(toolIcon(QStringLiteral("spot")), QStringLiteral("%1  (%2)").arg(s.name, where), m_spotsMenu);
        if (i < 9)
            a->setShortcut(QKeySequence(Qt::ALT | Qt::Key(Qt::Key_1 + int(i))));
        const int index = int(i);
        connect(a, &QAction::triggered, this, [this, index] { goToSpot(index); });
        m_spotsMenu->insertAction(m_spotsEnd, a);
        m_spotActions << a;
    }
    if (spots.empty()) {
        auto *none = new QAction(tr("No spots saved yet"), m_spotsMenu);
        none->setEnabled(false);
        m_spotsMenu->insertAction(m_spotsEnd, none);
        m_spotActions << none;
    }
    m_manageSpots->setEnabled(!spots.empty());
}

void MainWindow::manageSpots()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Saved spots"));
    dialog.setObjectName(QStringLiteral("savedSpotsDialog"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *row = new QHBoxLayout;
    auto *list = new QListWidget(&dialog);
    for (const SavedSpot &s : m_doc->project().savedSpots)
        list->addItem(s.name);
    list->setCurrentRow(0);
    row->addWidget(list, 1);
    auto *side = new QVBoxLayout;
    auto *go = new QPushButton(tr("Go there"), &dialog);
    auto *rename = new QPushButton(tr("Rename…"), &dialog);
    auto *up = new QPushButton(tr("Move up"), &dialog);
    auto *remove = new QPushButton(tr("Delete"), &dialog);
    for (QPushButton *b : {go, rename, up, remove})
        side->addWidget(b);
    side->addStretch(1);
    row->addLayout(side);
    layout->addLayout(row);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    auto edit = [this](const QString &undo, const std::function<void(std::vector<SavedSpot> &)> &change) {
        Project before = m_doc->project();
        change(m_doc->project().savedSpots);
        m_doc->notifyChanged();
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, undo, std::move(before), m_doc->project()));
    };
    connect(go, &QPushButton::clicked, &dialog, [this, list, &dialog] {
        const int i = list->currentRow();
        dialog.accept();
        goToSpot(i);
    });
    connect(list, &QListWidget::itemDoubleClicked, go, &QPushButton::click);
    connect(rename, &QPushButton::clicked, &dialog, [this, list, edit, &dialog] {
        const int i = list->currentRow();
        if (i < 0)
            return;
        bool ok = false;
        const QString name = QInputDialog::getText(&dialog, tr("Rename spot"), tr("Name"), QLineEdit::Normal, list->item(i)->text(), &ok).trimmed();
        if (!ok || name.isEmpty())
            return;
        edit(tr("Rename spot"), [i, name](std::vector<SavedSpot> &s) { s[size_t(i)].name = name; });
        list->item(i)->setText(name);
    });
    connect(up, &QPushButton::clicked, &dialog, [list, edit, this] {
        const int i = list->currentRow();
        if (i <= 0)
            return;
        edit(tr("Move spot"), [i](std::vector<SavedSpot> &s) { std::swap(s[size_t(i)], s[size_t(i - 1)]); });
        list->insertItem(i - 1, list->takeItem(i));
        list->setCurrentRow(i - 1);
    });
    connect(remove, &QPushButton::clicked, &dialog, [list, edit, this] {
        const int i = list->currentRow();
        if (i < 0)
            return;
        edit(tr("Delete spot"), [i](std::vector<SavedSpot> &s) { s.erase(s.begin() + i); });
        delete list->takeItem(i);
    });
    dialog.resize(420, 300);
    dialog.exec();
}

// ----------------------------------------------------------------- one sidebar for the panels

QDockWidget *MainWindow::panelDock(const QString &key) const
{
    const auto it = m_panels.find(key);
    return it != m_panels.end() ? it->second : nullptr;
}

QString MainWindow::panelShowing() const
{
    for (const auto &[key, dock] : m_panels)
        if (dock && dock->isVisible())
            return key;
    return {};
}

void MainWindow::showPanel(const QString &key)
{
    QDockWidget *dock = panelDock(key);
    if (dock) {
        dock->show();  // the event filter hides the others
        dock->raise();
    } else {
        m_sidebarBusy = true;
        for (const auto &[k, d] : m_panels)
            if (d)
                d->hide();
        m_sidebarBusy = false;
        panelChanged(QString());
    }
}

void MainWindow::panelChanged(const QString &key)
{
    for (QAction *a : m_panelGroup->actions())
        a->setChecked(a->data().toString() == key && !key.isEmpty());
    if (m_restoringPanel || m_barnMode || !m_viewTabs)
        return;
    const QString view = m_viewTabs->tabData(m_viewTabs->currentIndex()).toString();
    QSettings().setValue(QStringLiteral("panels/") + view, key.isEmpty() ? QStringLiteral("none") : key);
}

QString MainWindow::panelForView(const QString &view) const
{
    const QString saved = QSettings().value(QStringLiteral("panels/") + view).toString();
    if (saved == QLatin1String("none"))
        return {};
    if (!saved.isEmpty() && m_panels.count(saved))
        return saved;
    // The plan set and the drawing windows have room to spare without one.
    if (view == QLatin1String("layout") || view.startsWith(QLatin1String("win:")))
        return {};
    return QStringLiteral("details");
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    // A panel that needs more room than the column has widens it once, and the column
    // stays that wide from then on rather than narrowing again for the next selection.
    if (event->type() == QEvent::Resize && !m_barnMode)
        for (const auto &[key, dock] : m_panels)
            if (dock == watched && dock->isVisible() && !dock->isFloating() && dock->widget() &&
                dock->widget()->minimumSizeHint().width() > dock->widget()->width() - 1 && dock->width() > dock->minimumWidth() &&
                dock->width() < 520) {
                // Only when what it holds pushed it wider; a column dragged wider by hand can still be dragged back.
                const int grown = dock->width();
                for (const auto &[k, d] : m_panels)
                    d->setMinimumWidth(grown);
                break;
            }
    if ((event->type() == QEvent::Show || event->type() == QEvent::Hide) && !m_sidebarBusy && !m_barnMode) {
        for (const auto &[key, dock] : m_panels) {
            if (dock != watched)
                continue;
            if (event->type() == QEvent::Show) {
                // One panel at a time, in the one column.
                m_sidebarBusy = true;
                for (const auto &[k, other] : m_panels)
                    if (other && other != dock && other->isVisible())
                        other->hide();
                m_sidebarBusy = false;
                panelChanged(key);
            } else if (panelShowing().isEmpty()) {
                panelChanged(QString());
            }
            break;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::createSidebar()
{
    // Every panel, found by its title, goes in the right-hand column.
    const std::pair<const char *, QString> titles[] = {
        {"details", tr("Details")},  {"layers", tr("Layers")},         {"colours", tr("Colours")},
        {"fixtures", tr("Cabinets and fixtures")}, {"presets", tr("Room presets")}, {"history", tr("Undo history")},
        {"checker", tr("Plan checker")}};
    for (QDockWidget *d : findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly))
        for (const auto &[key, title] : titles)
            if (d->windowTitle() == title)
                m_panels[QString::fromLatin1(key)] = d;
    for (const auto &[key, dock] : m_panels) {
        if (dockWidgetArea(dock) != Qt::RightDockWidgetArea) {
            removeDockWidget(dock);
            addDockWidget(Qt::RightDockWidgetArea, dock);
        }
        if (dock->objectName().isEmpty())
            dock->setObjectName(key + QStringLiteral("Dock"));
        dock->setFeatures(dock->features() | QDockWidget::DockWidgetClosable);
        dock->installEventFilter(this);
    }
    // One steady column: as wide as the widest panel wants (within reason), whichever is
    // showing and whatever Details holds, so the plan beside it doesn't jump on every click.
    int columnWidth = 400;
    for (const auto &[key, dock] : m_panels)
        if (dock->widget())
            columnWidth = std::max(columnWidth, std::min(dock->widget()->sizeHint().width(), 440));
    for (const auto &[key, dock] : m_panels)
        dock->setMinimumWidth(columnWidth);
    // Layers had a short list to leave room for Details below it; now it has the column.
    if (QDockWidget *layers = panelDock(QStringLiteral("layers"))) {
        layers->widget()->setMaximumHeight(QWIDGETSIZE_MAX);
        if (m_layers)
            m_layers->setMaximumHeight(QWIDGETSIZE_MAX);
    }

    m_sidebar = new QToolBar(tr("Panels"), this);
    m_sidebar->setObjectName(QStringLiteral("panelSidebar"));
    m_sidebar->setOrientation(Qt::Vertical);
    m_sidebar->setMovable(false);
    m_sidebar->setFloatable(false);
    m_sidebar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    m_sidebar->setIconSize(QSize(22, 22));
    m_sidebar->setStyleSheet(QStringLiteral("QToolBar#panelSidebar { spacing: 2px; } QToolButton { font-size: 10px; padding: 3px 1px; min-width: 52px; }"));
    addToolBar(Qt::RightToolBarArea, m_sidebar);
    m_panelGroup = new QActionGroup(this);
    m_panelGroup->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    const struct {
        const char *key, *icon;
        QString label, tip;
    } buttons[] = {
        {"details", "details", tr("Details"), tr("Details: change what's selected")},
        {"layers", "layers", tr("Layers"), tr("Layers: show, hide and lock, and layer sets")},
        {"colours", "finishes", tr("Colours"), tr("Colours: pick a colour and paint it on in 3D or on an elevation")},
        {"fixtures", "cabinets", tr("Cabinets"), tr("Cabinets and fixtures to place")},
        {"presets", "room", tr("Rooms"), tr("Ready-made rooms to drop in")},
        {"history", "history", tr("History"), tr("Undo history: click a step to go back to it")},
        {"checker", "checker", tr("Checker"), tr("Plan checker: things to look at before printing")},
    };
    for (const auto &b : buttons) {
        const QString key = QString::fromLatin1(b.key);
        if (!panelDock(key))
            continue;
        QAction *a = m_sidebar->addAction(toolIcon(QString::fromLatin1(b.icon)), b.label);
        a->setCheckable(true);
        a->setData(key);
        a->setToolTip(tr("%1. Click again to close the panel and give the drawing the room.").arg(b.tip));
        a->setObjectName(QStringLiteral("panel_") + key);
        m_panelGroup->addAction(a);
        connect(a, &QAction::triggered, this, [this, key](bool on) { showPanel(on ? key : QString()); });
    }
    // Each view tab keeps the panel it last had.
    connect(m_viewTabs, &QTabBar::currentChanged, this, [this](int index) {
        if (index < 0 || m_barnMode)
            return;
        const QString want = panelForView(m_viewTabs->tabData(index).toString());
        m_restoringPanel = true;
        showPanel(want);
        m_restoringPanel = false;
        panelChanged(want);
    });
    // Picking Select again after placing cabinets or a ready room brings Details back.
    connect(m_view, &PlanView::toolChanged, this, [this](Tool now) {
        const QString showing = panelShowing();
        if (now == Tool::Select && (showing == QLatin1String("fixtures") || showing == QLatin1String("presets")))
            QTimer::singleShot(0, this, [this] { showPanel(QStringLiteral("details")); });
    });
    m_restoringPanel = true;
    showPanel(panelForView(m_viewTabs->tabData(m_viewTabs->currentIndex()).toString()));
    m_restoringPanel = false;
    panelChanged(panelShowing());
}

// ----------------------------------------------------------------- drawing windows as tabs

QString MainWindow::windowTabTitle(const QString &kind) const
{
    if (kind == QLatin1String("win:elevations"))
        return tr("Elevations");
    if (kind == QLatin1String("win:sections"))
        return tr("Sections");
    if (kind == QLatin1String("win:interior"))
        return tr("Interior elevations");
    if (kind == QLatin1String("win:framing"))
        return tr("Wall framing");
    if (kind == QLatin1String("win:plumbing"))
        return tr("Plumbing risers");
    if (kind == QLatin1String("win:details"))
        return tr("Construction details");
    if (kind == QLatin1String("win:schedules"))
        return tr("Schedules");
    return kind.mid(4);
}

QWidget *MainWindow::makeWindowTab(const QString &kind)
{
    DialogTab::Factory make;
    bool live = false;
    if (kind == QLatin1String("win:elevations"))
        make = [this](QWidget *parent) -> QDialog * { return new ElevationsDialog(m_doc->project(), displayName(), parent); };
    else if (kind == QLatin1String("win:sections"))
        make = [this](QWidget *parent) -> QDialog * { return new SectionsDialog(m_doc->project(), displayName(), parent); };
    else if (kind == QLatin1String("win:interior"))
        make = [this](QWidget *parent) -> QDialog * { return new InteriorElevationsDialog(m_doc->project(), displayName(), parent); };
    else if (kind == QLatin1String("win:framing"))
        make = [this](QWidget *parent) -> QDialog * {
            const Id wall = m_framingWall;
            m_framingWall = 0;  // once: after that the list keeps its own pick
            return new WallFramingDialog(m_doc->project(), displayName(), wall, parent);
        };
    else if (kind == QLatin1String("win:plumbing"))
        make = [this](QWidget *parent) -> QDialog * { return new PlumbingDiagramDialog(m_doc->project(), displayName(), parent); };
    else if (kind == QLatin1String("win:details")) {
        make = [this](QWidget *parent) -> QDialog * { return new DetailsDialog(m_doc, parent); };
        live = true;
    } else if (kind == QLatin1String("win:schedules"))
        make = [this](QWidget *parent) { return makeSchedulesWindow(parent); };
    else
        return nullptr;
    auto *tab = new DialogTab(m_doc, make, live, m_viewStack);
    tab->setObjectName(kind);
    return tab;
}

void MainWindow::showWallFraming(Id wall)
{
    m_framingWall = wall;
    const QString kind = QStringLiteral("win:framing");
    if (auto it = m_drawingPages.find(kind); it != m_drawingPages.end() && wall)
        static_cast<DialogTab *>(it->second)->rebuild();
    openViewTab(kind);
}

// ----------------------------------------------------------------- shorter menus

// The View menu grew one item at a time. Here it is sorted into a few groups,
// each a submenu, so the top of it is short. The actions themselves are the same
// ones (same shortcuts, same Ctrl+K entries), just moved. Anything not listed stays
// at the top level, where a new item will be seen.
void MainWindow::tidyViewMenu()
{
    if (!m_viewMenu)
        return;
    const auto plain = [](QString t) { return t.remove(QLatin1Char('&')).remove(QStringLiteral("…")).trimmed(); };
    struct Group {
        QString title;
        QStringList items;  // action texts (plain), or submenu titles
    };
    const std::vector<Group> groups = {
        {tr("&Zoom and go to"), {tr("Zoom in"), tr("Zoom out"), tr("Fit plan to window"), tr("Zoom to selection"), tr("Go to room"),
                                  tr("Saved spots")}},
        {tr("&Drawings"), {tr("Elevations"), tr("Sections"), tr("Interior elevations"), tr("Wall framing elevations"),
                           tr("Plumbing riser diagrams"), tr("Door and window schedules"), tr("Construction details"), tr("Story pole")}},
        {tr("&3D"), {tr("3D"), tr("3D shows"), tr("Show ground in 3D"), tr("Walk through"), tr("Sun"),
                     tr("Save 3D picture"), tr("Use this 3D view for the plan set cover"), tr("Show everything in 3D"),
                     tr("Show in 3D"), tr("3D preview in the plan corner")}},
        {tr("&Show on the plan"), {tr("Plan dimensions"), tr("Show switch wiring"), tr("Bearing walls"), tr("Header sizes on the plan"),
                                   tr("Clearance zones"), tr("Span checks on the plan"), tr("Dark plan"), tr("Metric units (metres)")}},
        {tr("P&anels"), {tr("Undo history"), tr("Colours and paint"), tr("Plan checker"), tr("Problems on the plan"), tr("Show Steps")}},
    };
    std::map<QString, QMenu *> menus;
    std::map<QString, QString> groupOf;
    for (const Group &g : groups)
        for (const QString &item : g.items)
            groupOf[item] = g.title;
    const QList<QAction *> all = m_viewMenu->actions();
    QList<QAction *> keep;
    for (QAction *a : all) {
        const QString text = plain(a->text());
        auto it = groupOf.find(text);
        if (a->isSeparator() || it == groupOf.end()) {
            keep << a;
            continue;
        }
        QMenu *&menu = menus[it->second];
        if (!menu)
            menu = new QMenu(it->second, m_viewMenu);
        m_viewMenu->removeAction(a);
        menu->addAction(a);
    }
    // The groups first, in order, then whatever is left; no doubled or trailing separators.
    for (QAction *a : keep)
        m_viewMenu->removeAction(a);
    for (const Group &g : groups)
        if (QMenu *menu = menus[g.title]) {
            menu->setToolTipsVisible(true);
            m_viewMenu->addMenu(menu);
        }
    bool lastSep = false;
    QList<QAction *> rest;
    for (QAction *a : keep) {
        if (a->isSeparator() && (lastSep || rest.isEmpty()))
            continue;
        rest << a;
        lastSep = a->isSeparator();
    }
    while (!rest.isEmpty() && rest.back()->isSeparator())
        rest.removeLast();
    if (!rest.isEmpty())
        m_viewMenu->addSeparator();
    for (QAction *a : rest)
        m_viewMenu->addAction(a);
}

// ----------------------------------------------------------------- set up

void MainWindow::createNavigationTools()
{
    // Click something in 3D: it is selected on the plan, with its Details.
    connect(m_view3d, &View3D::clicked, this, [this](const View3D::Pick &pick, QPoint) { selectFromPick(pick); });

    QAction *zoomSel = new QAction(tr("Zoom to selection"), this);
    zoomSel->setShortcut(QKeySequence(Qt::Key_Z));
    zoomSel->setShortcutContext(Qt::WindowShortcut);
    zoomSel->setToolTip(tr("Fill the plan (and turn the 3D) to what's selected"));
    connect(zoomSel, &QAction::triggered, this, &MainWindow::zoomToSelection);
    addShortcutToTip(zoomSel);
    QAction *in3d = new QAction(toolIcon(QStringLiteral("view3d")), tr("Show in 3D"), this);
    in3d->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_Z));
    in3d->setShortcutContext(Qt::WindowShortcut);
    in3d->setToolTip(tr("Turn the 3D view to face what's selected on the plan"));
    connect(in3d, &QAction::triggered, this, &MainWindow::showSelectionIn3d);
    addShortcutToTip(in3d);

    m_roomMenu = new QMenu(tr("Go to room"), this);
    m_roomMenu->setToolTipsVisible(true);
    connect(m_roomMenu, &QMenu::aboutToShow, this, &MainWindow::fillGoToRoomMenu);

    m_spotsMenu = new QMenu(tr("Saved spots"), this);
    m_spotsMenu->setToolTipsVisible(true);
    QAction *save = m_spotsMenu->addAction(toolIcon(QStringLiteral("spot")), tr("Save this spot…"), this, [this] {
        bool ok = false;
        const QString suggestion = m_view3dPane->isVisible() && !m_view->isVisible() ? tr("3D view %1").arg(m_doc->project().savedSpots.size() + 1)
                                                                                     : tr("Spot %1").arg(m_doc->project().savedSpots.size() + 1);
        const QString name = QInputDialog::getText(this, tr("Save this spot"),
                                                   tr("A name for this zoom and 3D view, such as Kitchen close-up"), QLineEdit::Normal,
                                                   suggestion, &ok).trimmed();
        if (ok && !name.isEmpty())
            saveSpot(name);
    });
    save->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_B));
    save->setToolTip(tr("Remember the plan's floor and zoom and the 3D camera, to come back to (Alt+1 to Alt+9)"));
    m_spotsMenu->addSeparator();
    m_spotsEnd = m_spotsMenu->addSeparator();
    m_manageSpots = m_spotsMenu->addAction(tr("Rename or delete spots…"), this, &MainWindow::manageSpots);
    fillSpotsMenu();
    // Kept current, so Ctrl+K finds the spots by name, and their keys work without opening the menu.
    auto *spotsTimer = new QTimer(this);
    spotsTimer->setSingleShot(true);
    spotsTimer->setInterval(200);
    connect(spotsTimer, &QTimer::timeout, this, [this] {
        fillSpotsMenu();
        fillGoToRoomMenu();
    });
    connect(m_doc, &Document::changed, spotsTimer, qOverload<>(&QTimer::start));
    fillGoToRoomMenu();

    if (m_viewMenu) {
        m_viewMenu->insertAction(m_viewMenu->actions().value(3), zoomSel);
        m_viewMenu->insertMenu(m_viewMenu->actions().value(4), m_roomMenu);
        m_viewMenu->insertMenu(m_viewMenu->actions().value(5), m_spotsMenu);
        m_viewMenu->addAction(in3d);
    }

    createSidebar();
    tidyViewMenu();
}
