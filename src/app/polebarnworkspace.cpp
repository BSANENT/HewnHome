#include "polebarnworkspace.h"
#include "document.h"
#include "icons.h"
#include "polebarnmesh.h"
#include "view3d.h"
#include <QActionGroup>
#include <QKeyEvent>
#include <QMenu>
#include "pdfexport.h"
#include "theme.h"

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDate>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabBar>
#include <QTableWidget>
#include <QToolBar>
#include <QUndoCommand>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <cmath>

using hewn::Mesh;
using hewn::MeshOptions;
using hewn::RoofingKind;
using hewn::SidingKind;
namespace units = hewn::units;
using namespace hewn::barn;
using hewn::units::feet;
using hewn::units::inches;

namespace {
Opening defaultOpening(OpeningKind kind, double eave)
{
    Opening o;
    o.kind = kind;
    switch (kind) {
    case OpeningKind::Overhead: o.width = feet(10); o.height = std::min(feet(10), eave - feet(2)); break;
    case OpeningKind::Sliding: o.width = feet(12); o.height = std::min(feet(10), eave - feet(2)); break;
    case OpeningKind::WalkDoor: o.width = inches(36); o.height = inches(80); break;
    case OpeningKind::Window: o.width = inches(36); o.height = inches(36); o.sill = inches(48); break;
    }
    return o;
}
OpeningKind kindFor(BarnTool t)
{
    switch (t) {
    case BarnTool::Overhead: return OpeningKind::Overhead;
    case BarnTool::Sliding: return OpeningKind::Sliding;
    case BarnTool::WalkDoor: return OpeningKind::WalkDoor;
    default: return OpeningKind::Window;
    }
}
double snapInch(double mm) { return std::round(mm / units::kMmPerInch) * units::kMmPerInch; }

// Walk doors and windows on a sidewall snap to the middle of a bay when near it,
// so they sit between posts.
double snapToBay(const PoleBarn &b, const Opening &o, double offset)
{
    if (isEndwall(o.wall) || o.kind == OpeningKind::Overhead || o.kind == OpeningKind::Sliding)
        return offset;
    const BarnLayout l = hewn::barn::layout(b);
    const double bay = l.sidewallPostSpacing;
    if (o.width > bay - inches(8))
        return offset;
    const double centre = offset + o.width / 2;
    const double mid = (std::floor(centre / bay) + 0.5) * bay;
    return std::abs(centre - mid) < inches(10) ? mid - o.width / 2 : offset;
}
} // namespace

// ---------------------------------------------------------------- LengthEdit

LengthEdit::LengthEdit(QWidget *parent) : QLineEdit(parent)
{
    setMaximumWidth(110);
    connect(this, &QLineEdit::editingFinished, this, [this] {
        const auto v = units::parseLength(text());
        if (!v || *v < 0) {
            setValue(m_value);
            return;
        }
        if (std::abs(*v - m_value) < 0.01) {
            setValue(m_value);
            return;
        }
        m_value = *v;
        setText(units::formatLength(m_value));
        emit committed(m_value);
    });
}

void LengthEdit::setValue(double mm)
{
    m_value = mm;
    setText(units::formatLength(mm));
}

// ---------------------------------------------------------------- BarnCanvas

BarnCanvas::BarnCanvas(PoleBarnWorkspace *ws, QWidget *parent) : QWidget(parent), m_ws(ws)
{
    setMinimumSize(300, 240);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
}

void BarnCanvas::setDrawing(barnview::Drawing d)
{
    m_drawing = d;
    m_preview.reset();
    resetView();
}

void BarnCanvas::resetView()
{
    m_zoom = 1;
    m_pan = {};
    update();
}

QPointF BarnCanvas::toModel(QPointF pos) const
{
    const QPointF c = QRectF(rect()).center();
    const QPointF painter = (pos - c - m_pan) / m_zoom + c;
    return m_map.toModel(painter);
}

std::optional<Opening> BarnCanvas::placing(QPointF pos) const
{
    if (m_ws->tool() == BarnTool::Select || !barnview::isEditable(m_drawing))
        return std::nullopt;
    const PoleBarn &b = m_ws->barn();
    const barnview::WallSpot spot = barnview::wallSpotAt(m_drawing, b, toModel(pos));
    if (!spot.valid || (m_drawing == barnview::Drawing::Plan && spot.distance > feet(5)))
        return std::nullopt;
    Opening o = defaultOpening(kindFor(m_ws->tool()), b.eaveHeight);
    o.wall = spot.wall;
    const double wl = wallLength(b, o.wall);
    o.width = std::min(o.width, wl);
    o.offset = snapToBay(b, o, snapInch(std::clamp(spot.along - o.width / 2, 0.0, wl - o.width)));
    if (o.kind == OpeningKind::Window && m_drawing != barnview::Drawing::Plan)
        o.sill = snapInch(std::clamp(spot.height - o.height / 2, inches(12), std::max(inches(12), b.eaveHeight - o.height - inches(12))));
    return o;
}

void BarnCanvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const barnview::Style st = barnview::Style::screen();
    p.fillRect(rect(), st.paper);
    p.translate(QRectF(rect()).center() + m_pan);
    p.scale(m_zoom, m_zoom);
    p.translate(-QRectF(rect()).center());
    PoleBarn b = m_ws->barn();
    int sel = m_ws->selected();
    if (m_preview) {
        b.openings.push_back(*m_preview);
        sel = int(b.openings.size()) - 1;
    }
    m_map = barnview::paintDrawing(p, QRectF(rect()).adjusted(16, 16, -16, -16), m_drawing, b, st, 0, sel);
    if (barnview::isEditable(m_drawing)) {
        p.resetTransform();
        p.setPen(st.faint);
        QFont f = p.font();
        f.setPointSizeF(9);
        p.setFont(f);
        const QString hint = m_ws->tool() == BarnTool::Select
                                 ? tr("Click a door or window to select it; drag it along the wall or onto another; drag its ends to resize. Delete removes it.")
                                 : tr("Click a wall to place it. Esc to stop.");
        p.drawText(QRectF(rect()).adjusted(12, 0, -12, -8), Qt::AlignBottom | Qt::AlignLeft, hint);
    }
}

void BarnCanvas::wheelEvent(QWheelEvent *e)
{
    const double f = std::pow(1.0015, e->angleDelta().y());
    const QPointF c = QRectF(rect()).center();
    const QPointF at = e->position();
    const QPointF model = (at - c - m_pan) / m_zoom;
    m_zoom = std::clamp(m_zoom * f, 0.2, 40.0);
    m_pan = at - c - model * m_zoom;
    update();
}

void BarnCanvas::mousePressEvent(QMouseEvent *e)
{
    m_last = e->position();
    if (e->button() != Qt::LeftButton || !barnview::isEditable(m_drawing)) {
        m_panning = true;
        return;
    }
    if (auto o = placing(e->position())) {
        const Opening add = *o;
        m_ws->change(tr("Add %1").arg(openingKindName(add.kind).toLower()), [add](PoleBarn &b) { b.openings.push_back(add); });
        m_ws->select(int(m_ws->barn().openings.size()) - 1);
        m_preview.reset();
        return;
    }
    const double tol = 8 / (m_map.s * m_zoom);
    const barnview::OpeningHit hit = barnview::openingAt(m_drawing, m_ws->barn(), toModel(e->position()), tol);
    if (hit.index < 0) {
        m_ws->select(-1);
        m_panning = true;
        return;
    }
    m_ws->select(hit.index);
    m_drag = hit.index;
    m_grip = hit.grip;
    m_before = m_ws->barn();
    const Opening &o = m_before.openings[size_t(hit.index)];
    const barnview::WallSpot spot = barnview::wallSpotAt(m_drawing, m_before, toModel(e->position()));
    m_grabOffset = spot.along - o.offset;
    m_grabHeight = spot.height - o.sill;
}

void BarnCanvas::mouseMoveEvent(QMouseEvent *e)
{
    if (m_panning) {
        m_pan += e->position() - m_last;
        m_last = e->position();
        update();
        return;
    }
    if (m_drag >= 0) {
        const barnview::WallSpot spot = barnview::wallSpotAt(m_drawing, m_before, toModel(e->position()));
        if (!spot.valid)
            return;
        PoleBarn next = m_before;
        Opening &o = next.openings[size_t(m_drag)];
        const double minW = inches(12);
        switch (m_grip) {
        case barnview::Grip::Body: {
            if (spot.wall != o.wall)
                o.wall = spot.wall;
            const double wl = wallLength(next, o.wall);
            o.width = std::min(o.width, wl);
            o.offset = snapToBay(next, o, snapInch(std::clamp(spot.along - (spot.wall == m_before.openings[size_t(m_drag)].wall ? m_grabOffset : o.width / 2), 0.0, wl - o.width)));
            if (o.kind == OpeningKind::Window && m_drawing != barnview::Drawing::Plan)
                o.sill = snapInch(std::clamp(spot.height - m_grabHeight, 0.0, std::max(0.0, next.eaveHeight - o.height)));
            break;
        }
        case barnview::Grip::Left: {
            if (spot.wall != o.wall)
                break;
            const double right = o.offset + o.width;
            o.offset = snapInch(std::clamp(spot.along, 0.0, right - minW));
            o.width = right - o.offset;
            break;
        }
        case barnview::Grip::Right:
            if (spot.wall != o.wall)
                break;
            o.width = snapInch(std::clamp(spot.along - o.offset, minW, wallLength(next, o.wall) - o.offset));
            break;
        case barnview::Grip::None: break;
        }
        m_ws->preview(next);
        return;
    }
    // Hover: a preview of what a click would place, or a cursor that says what a drag does.
    const auto pv = placing(e->position());
    if (pv.has_value() != m_preview.has_value() || (pv && (pv->offset != m_preview->offset || pv->wall != m_preview->wall || pv->sill != m_preview->sill))) {
        m_preview = pv;
        update();
    }
    if (m_ws->tool() == BarnTool::Select && barnview::isEditable(m_drawing)) {
        const barnview::OpeningHit hit = barnview::openingAt(m_drawing, m_ws->barn(), toModel(e->position()), 8 / (m_map.s * m_zoom));
        setCursor(hit.grip == barnview::Grip::Left || hit.grip == barnview::Grip::Right ? Qt::SizeHorCursor
                  : hit.grip == barnview::Grip::Body                                    ? Qt::SizeAllCursor
                                                                                         : Qt::ArrowCursor);
    } else {
        setCursor(m_ws->tool() == BarnTool::Select ? Qt::ArrowCursor : Qt::CrossCursor);
    }
}

void BarnCanvas::mouseReleaseEvent(QMouseEvent *)
{
    m_panning = false;
    if (m_drag >= 0) {
        const int i = m_drag;
        m_drag = -1;
        m_ws->commit(m_before, m_grip == barnview::Grip::Body ? tr("Move %1").arg(openingKindName(m_before.openings[size_t(i)].kind).toLower())
                                                              : tr("Resize %1").arg(openingKindName(m_before.openings[size_t(i)].kind).toLower()));
    }
}

void BarnCanvas::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (barnview::openingAt(m_drawing, m_ws->barn(), toModel(e->position()), 8 / (m_map.s * m_zoom)).index < 0)
        resetView();
}

void BarnCanvas::leaveEvent(QEvent *)
{
    if (m_preview) {
        m_preview.reset();
        update();
    }
}

// ---------------------------------------------------------------- Undo

namespace {
class BarnEdit : public QUndoCommand {
public:
    BarnEdit(PoleBarnWorkspace *w, PoleBarn before, PoleBarn after, const QString &text)
        : QUndoCommand(text), m_w(w), m_before(std::move(before)), m_after(std::move(after))
    {
    }
    void undo() override { m_w->setBarn(m_before); }
    void redo() override { m_w->setBarn(m_after); }

private:
    PoleBarnWorkspace *m_w;
    PoleBarn m_before, m_after;
};

const barnview::Drawing kDrawings[] = {barnview::Drawing::Plan, barnview::Drawing::Elevations, barnview::Drawing::WallFraming,
                                       barnview::Drawing::RoofFraming, barnview::Drawing::Section};
} // namespace

// ---------------------------------------------------------------- Workspace

PoleBarnWorkspace::PoleBarnWorkspace(QWidget *parent) : QWidget(parent), m_barn(defaultBarn())
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    m_bar = new QToolBar(tr("Pole barn"));
    m_bar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    m_bar->setIconSize(QSize(24, 24));
    v->addWidget(m_bar);

    auto *split = new QSplitter(Qt::Horizontal);
    auto *scroll = new QScrollArea;
    scroll->setWidget(buildSettings());
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMinimumWidth(320);
    split->addWidget(scroll);

    auto *mid = new QWidget;
    auto *mv = new QVBoxLayout(mid);
    mv->setContentsMargins(0, 0, 0, 0);
    mv->setSpacing(0);
    m_tabs = new QTabBar;
    for (barnview::Drawing d : kDrawings)
        m_tabs->addTab(barnview::drawingTitle(d));
    m_tabs->addTab(tr("Materials"));
    mv->addWidget(m_tabs);
    m_stack = new QStackedWidget;
    m_canvas = new BarnCanvas(this);
    m_stack->addWidget(m_canvas);
    m_materials = new QTableWidget(0, 5);
    m_materials->setHorizontalHeaderLabels({tr("Section"), tr("Item"), tr("Qty"), tr("Unit"), tr("Note")});
    m_materials->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_materials->verticalHeader()->hide();
    m_materials->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_materials->setAlternatingRowColors(true);
    m_stack->addWidget(m_materials);
    mv->addWidget(m_stack, 1);
    split->addWidget(mid);

    m_doc3d = new Document(this);
    m_doc3d->project().exterior.roofing = RoofingKind::StandingSeamMetal;
    m_doc3d->project().exterior.siding = SidingKind::BoardAndBatten;
    m_view3d = new View3D(m_doc3d);
    m_view3d->setToolTip(tr("Drag to turn the barn, right-drag to move, scroll to zoom, double-click to reset"));
    m_view3d->setMeshSource([this](const MeshOptions &o) { return barnMesh(m_barn, o); });
    split->addWidget(m_view3d);
    split->setStretchFactor(1, 3);
    split->setStretchFactor(2, 2);
    split->setSizes({330, 700, 520});
    v->addWidget(split, 1);

    connect(m_tabs, &QTabBar::currentChanged, this, [this](int i) {
        if (i < int(std::size(kDrawings))) {
            m_stack->setCurrentIndex(0);
            m_canvas->setDrawing(kDrawings[i]);
        } else {
            m_stack->setCurrentIndex(1);
        }
    });
    connect(&m_undo, &QUndoStack::cleanChanged, this, &PoleBarnWorkspace::titleChanged);

    buildActions();
    setBarn(m_barn);
    m_view3d->resetCamera();
}

QString PoleBarnWorkspace::displayName() const
{
    return m_path.isEmpty() ? m_barn.name : QFileInfo(m_path).completeBaseName();
}

void PoleBarnWorkspace::buildActions()
{
    auto shortcut = [this](QAction *a, const QKeySequence &k) {
        a->setShortcut(k);
        m_shortcutActions << a;
        m_savedShortcuts.push_back({k});
    };
    QAction *house = new QAction(toolIcon(QStringLiteral("room")), tr("House"), this);
    house->setToolTip(tr("Close the pole barn and start a house plan (a window holds one or the other)"));
    connect(house, &QAction::triggered, this, &PoleBarnWorkspace::houseRequested);
    QAction *newProject = new QAction(tr("&New project…"), this);
    shortcut(newProject, QKeySequence::New);
    newProject->setToolTip(tr("Start a house plan or a pole barn: pick a starting point, size and foundation"));
    connect(newProject, &QAction::triggered, this, &PoleBarnWorkspace::newProjectRequested);
    QAction *newA = new QAction(tr("New &pole barn"), this);
    connect(newA, &QAction::triggered, this, &PoleBarnWorkspace::newBarn);
    QAction *openA = new QAction(tr("&Open…"), this);
    shortcut(openA, QKeySequence::Open);
    connect(openA, &QAction::triggered, this, &PoleBarnWorkspace::openDialog);
    QAction *saveA = new QAction(tr("&Save"), this);
    shortcut(saveA, QKeySequence::Save);
    connect(saveA, &QAction::triggered, this, [this] { save(); });
    QAction *saveAsA = new QAction(tr("Save &as…"), this);
    shortcut(saveAsA, QKeySequence::SaveAs);
    connect(saveAsA, &QAction::triggered, this, [this] { saveAs(); });
    QAction *pdf = new QAction(toolIcon(QStringLiteral("annotate")), tr("Plan set"), this);
    pdf->setToolTip(tr("Export the plan set as one PDF: plan, elevations, framing, section and materials"));
    shortcut(pdf, QKeySequence(Qt::CTRL | Qt::Key_P));
    connect(pdf, &QAction::triggered, this, &PoleBarnWorkspace::exportPdfDialog);
    QAction *csv = new QAction(toolIcon(QStringLiteral("costs")), tr("Materials"), this);
    csv->setToolTip(tr("Save the materials list as a spreadsheet (CSV)"));
    connect(csv, &QAction::triggered, this, &PoleBarnWorkspace::exportCsv);
    QAction *undo = m_undo.createUndoAction(this, tr("&Undo"));
    shortcut(undo, QKeySequence::Undo);
    QAction *redo = m_undo.createRedoAction(this, tr("&Redo"));
    shortcut(redo, QKeySequence::Redo);
    QAction *del = new QAction(tr("&Delete"), this);
    connect(del, &QAction::triggered, this, [this] {
        if (m_selected >= 0) {
            const int i = m_selected;
            select(-1);
            change(tr("Remove opening"), [i](PoleBarn &b) { b.openings.erase(b.openings.begin() + i); });
        }
    });

    QMenu *file = new QMenu(tr("&File"), this);
    file->addAction(newProject);
    file->addAction(newA);
    file->addAction(openA);
    file->addAction(saveA);
    file->addAction(saveAsA);
    file->addSeparator();
    file->addAction(tr("Export plan &set (PDF)…"), this, &PoleBarnWorkspace::exportPdfDialog);
    file->addAction(tr("Export &materials (CSV)…"), this, &PoleBarnWorkspace::exportCsv);
    file->addSeparator();
    file->addAction(tr("New &house plan"), this, &PoleBarnWorkspace::houseRequested);
    QMenu *edit = new QMenu(tr("&Edit"), this);
    edit->addAction(undo);
    edit->addAction(redo);
    edit->addSeparator();
    edit->addAction(del);
    m_menus = {file, edit};

    // Tools
    m_toolGroup = new QActionGroup(this);
    struct T { BarnTool tool; QString name, icon, tip; Qt::Key key; };
    const T tools[] = {{BarnTool::Select, tr("Select"), QStringLiteral("select"), tr("Select, drag and resize doors and windows (V)"), Qt::Key_V},
                       {BarnTool::Overhead, tr("Overhead"), QStringLiteral("door"), tr("Place an overhead door: click a wall"), Qt::Key_O},
                       {BarnTool::Sliding, tr("Slider"), QStringLiteral("door"), tr("Place a sliding door: click a wall"), Qt::Key_L},
                       {BarnTool::WalkDoor, tr("Walk door"), QStringLiteral("door"), tr("Place a walk door: click a wall (D)"), Qt::Key_D},
                       {BarnTool::Window, tr("Window"), QStringLiteral("window"), tr("Place a window: click a wall (N)"), Qt::Key_N}};
    m_bar->addAction(house);
    m_bar->addSeparator();
    for (const T &t : tools) {
        QAction *a = m_bar->addAction(toolIcon(t.icon), t.name);
        a->setToolTip(t.tip);
        a->setCheckable(true);
        a->setChecked(t.tool == BarnTool::Select);
        a->setData(int(t.tool));
        m_toolGroup->addAction(a);
        shortcut(a, QKeySequence(t.key));
        connect(a, &QAction::triggered, this, [this, tool = t.tool] { setTool(tool); });
    }
    m_bar->addSeparator();
    // Short names on the bar (the menu items say what they undo).
    QAction *undoBar = m_bar->addAction(tr("Undo"), &m_undo, &QUndoStack::undo);
    QAction *redoBar = m_bar->addAction(tr("Redo"), &m_undo, &QUndoStack::redo);
    undoBar->setEnabled(false);
    redoBar->setEnabled(false);
    connect(&m_undo, &QUndoStack::canUndoChanged, undoBar, &QAction::setEnabled);
    connect(&m_undo, &QUndoStack::canRedoChanged, redoBar, &QAction::setEnabled);
    m_bar->addSeparator();
    QAction *framing = m_bar->addAction(toolIcon(QStringLiteral("wall")), tr("Framing"));
    framing->setCheckable(true);
    framing->setToolTip(tr("Show the framing in 3D: posts, girts, carriers, trusses and purlins"));
    connect(framing, &QAction::toggled, this, [this](bool on) {
        MeshOptions o = m_view3d->meshOptions();
        o.framing = on;
        m_view3d->setMeshOptions(o);
    });
    QAction *show3d = m_bar->addAction(toolIcon(QStringLiteral("view3d")), tr("3D"));
    show3d->setCheckable(true);
    show3d->setChecked(true);
    show3d->setToolTip(tr("Show or hide the 3D view"));
    connect(show3d, &QAction::toggled, m_view3d, &QWidget::setVisible);
    m_bar->addSeparator();
    m_bar->addAction(pdf);
    m_bar->addAction(csv);
}

void PoleBarnWorkspace::setShortcutsActive(bool on)
{
    for (int i = 0; i < m_shortcutActions.size(); ++i)
        m_shortcutActions[i]->setShortcuts(on ? m_savedShortcuts[size_t(i)] : QList<QKeySequence>{});
}

void PoleBarnWorkspace::setTool(BarnTool t)
{
    m_tool = t;
    for (QAction *a : m_toolGroup->actions())
        if (a->data().toInt() == int(t))
            a->setChecked(true);
    m_canvas->update();
}

void PoleBarnWorkspace::select(int opening)
{
    if (opening >= int(m_barn.openings.size()))
        opening = -1;
    m_selected = opening;
    refreshDetails();
    if (m_openings) {
        m_openings->clearSelection();
        if (opening >= 0) {
            m_openings->setSelectionMode(QAbstractItemView::SingleSelection);
            m_openings->selectRow(opening);
        }
    }
    m_canvas->update();
}

void PoleBarnWorkspace::keyPressEvent(QKeyEvent *e)
{
    if ((e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) && m_selected >= 0) {
        const int i = m_selected;
        select(-1);
        change(tr("Remove opening"), [i](PoleBarn &b) { b.openings.erase(b.openings.begin() + i); });
        return;
    }
    if (e->key() == Qt::Key_Escape || e->key() == Qt::Key_Space) {
        setTool(BarnTool::Select);
        if (e->key() == Qt::Key_Escape)
            select(-1);
        return;
    }
    QWidget::keyPressEvent(e);
}

void PoleBarnWorkspace::newBarn()
{
    if (!maybeSave())
        return;
    clearToNew();
}

void PoleBarnWorkspace::clearToNew(const PoleBarn &barn)
{
    m_path.clear();
    m_undo.clear();
    select(-1);
    setBarn(barn);
    m_view3d->resetCamera();
    emit titleChanged();
}

void PoleBarnWorkspace::openDialog()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Open"),
                                                      QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
                                                      tr("HewnHome pole barns and plans (*.hewnbarn *.hewn);;HewnHome pole barn (*.hewnbarn)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QLatin1String(".hewnbarn"), Qt::CaseInsensitive)) {
        emit houseFileRequested(path);  // the window asks about this barn, switches to a house plan and opens it
        return;
    }
    if (maybeSave())
        openFile(path);
}

QWidget *PoleBarnWorkspace::buildSettings()
{
    auto *panel = new QWidget;
    auto *v = new QVBoxLayout(panel);
    v->setContentsMargins(10, 10, 10, 10);
    v->setSpacing(10);

    m_summary = new QLabel;
    m_summary->setWordWrap(true);
    QFont sf = m_summary->font();
    sf.setBold(true);
    m_summary->setFont(sf);
    v->addWidget(m_summary);

    // ---- The selected door or window
    {
        m_details = new QGroupBox;
        auto *f = new QFormLayout(m_details);
        f->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        auto cur = [this]() -> Opening & { return m_barn.openings[size_t(m_selected)]; };
        auto edit = [this](const QString &what, std::function<void(Opening &)> fn) {
            const int i = m_selected;
            if (i < 0)
                return;
            change(what, [&](PoleBarn &b) { fn(b.openings[size_t(i)]); });
        };
        auto *kind = new QComboBox;
        for (int i = 0; i <= int(kLastOpeningKind); ++i)
            kind->addItem(openingKindName(OpeningKind(i)));
        f->addRow(tr("Kind"), kind);
        m_detailRefreshers.push_back([kind, cur] { kind->setCurrentIndex(int(cur().kind)); });
        connect(kind, &QComboBox::activated, this, [edit](int i) { edit(tr("Change opening"), [i](Opening &o) { o.kind = OpeningKind(i); }); });
        auto *wall = new QComboBox;
        for (Wall w : {Wall::Front, Wall::Back, Wall::Left, Wall::Right})
            wall->addItem(wallName(w));
        f->addRow(tr("Wall"), wall);
        m_detailRefreshers.push_back([wall, cur] { wall->setCurrentIndex(int(cur().wall)); });
        connect(wall, &QComboBox::activated, this, [this, edit](int i) {
            edit(tr("Move opening"), [this, i](Opening &o) {
                o.wall = Wall(i);
                o.offset = std::clamp(o.offset, 0.0, std::max(0.0, wallLength(m_barn, o.wall) - o.width));
            });
        });
        const std::pair<QString, double Opening::*> fields[] = {{tr("From left corner"), &Opening::offset},
                                                                {tr("Width"), &Opening::width},
                                                                {tr("Height"), &Opening::height},
                                                                {tr("Sill height"), &Opening::sill}};
        for (const auto &[label, field] : fields) {
            auto *e = new LengthEdit;
            f->addRow(label, e);
            const bool sill = field == &Opening::sill;
            m_detailRefreshers.push_back([e, cur, field = field, sill, f] {
                e->setValue(cur().*field);
                f->setRowVisible(e, !sill || cur().kind == OpeningKind::Window);
            });
            connect(e, &LengthEdit::committed, this, [edit, field = field](double mm) {
                edit(tr("Change opening"), [&](Opening &o) { o.*field = mm; });
            });
        }
        auto *row = new QWidget;
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        auto *centre = new QPushButton(tr("Center on wall"));
        auto *del = new QPushButton(tr("Delete"));
        h->addWidget(centre);
        h->addWidget(del);
        f->addRow(QString(), row);
        connect(centre, &QPushButton::clicked, this, [this, edit] {
            edit(tr("Center opening"), [this](Opening &o) { o.offset = std::max(0.0, (wallLength(m_barn, o.wall) - o.width) / 2); });
        });
        connect(del, &QPushButton::clicked, this, [this] {
            const int i = m_selected;
            select(-1);
            change(tr("Remove opening"), [i](PoleBarn &b) { b.openings.erase(b.openings.begin() + i); });
        });
        m_details->hide();
        v->addWidget(m_details);
    }

    auto group = [&](const QString &title) {
        auto *g = new QGroupBox(title);
        auto *f = new QFormLayout(g);
        f->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        v->addWidget(g);
        return f;
    };
    // Field helpers: each registers a refresher that shows the current value.
    auto length = [&](QFormLayout *f, const QString &label, double PoleBarn::*field, const QString &tip = {}) {
        auto *e = new LengthEdit;
        e->setToolTip(tip);
        f->addRow(label, e);
        m_refreshers.push_back([this, e, field] { e->setValue(m_barn.*field); });
        connect(e, &LengthEdit::committed, this, [this, field, label](double mm) {
            change(tr("Change %1").arg(label.toLower()), [&](PoleBarn &b) { b.*field = mm; });
        });
        return e;
    };
    auto combo = [&](QFormLayout *f, const QString &label, const QStringList &items, std::function<int(const PoleBarn &)> get,
                     std::function<void(PoleBarn &, int)> set) {
        auto *c = new QComboBox;
        c->addItems(items);
        f->addRow(label, c);
        m_refreshers.push_back([this, c, get] { c->setCurrentIndex(get(m_barn)); });
        connect(c, &QComboBox::activated, this, [this, set, label](int i) {
            change(tr("Change %1").arg(label.toLower()), [&](PoleBarn &b) { set(b, i); });
        });
        return c;
    };
    auto check = [&](QFormLayout *f, const QString &label, bool PoleBarn::*field) {
        auto *c = new QCheckBox(label);
        f->addRow(QString(), c);
        m_refreshers.push_back([this, c, field] { c->setChecked(m_barn.*field); });
        connect(c, &QCheckBox::clicked, this, [this, field, label](bool on) {
            change(label, [&](PoleBarn &b) { b.*field = on; });
        });
        return c;
    };
    auto text = [&](QFormLayout *f, const QString &label, QString PoleBarn::*field) {
        auto *e = new QLineEdit;
        e->setMaximumWidth(160);
        f->addRow(label, e);
        m_refreshers.push_back([this, e, field] { e->setText(m_barn.*field); });
        connect(e, &QLineEdit::editingFinished, this, [this, e, field, label] {
            if (e->text() != m_barn.*field)
                change(tr("Change %1").arg(label.toLower()), [&](PoleBarn &b) { b.*field = e->text(); });
        });
        return e;
    };

    // ---- Building
    QFormLayout *f = group(tr("Building"));
    text(f, tr("Name"), &PoleBarn::name);
    length(f, tr("Width (truss span)"), &PoleBarn::width, tr("Outside of post to outside of post, across the trusses"));
    length(f, tr("Length"), &PoleBarn::length, tr("Along the eaves, outside of posts"));
    length(f, tr("Eave height"), &PoleBarn::eaveHeight, tr("Top of slab to the bottom of the truss heel"));
    {
        auto *pitch = new QDoubleSpinBox;
        pitch->setRange(1, 12);
        pitch->setSingleStep(0.5);
        pitch->setSuffix(tr(" in 12"));
        pitch->setKeyboardTracking(false);
        f->addRow(tr("Roof pitch"), pitch);
        m_refreshers.push_back([this, pitch] { pitch->setValue(m_barn.pitch); });
        connect(pitch, &QDoubleSpinBox::valueChanged, this, [this](double p) {
            if (!m_refreshing && std::abs(p - m_barn.pitch) > 1e-6)
                change(tr("Change roof pitch"), [&](PoleBarn &b) { b.pitch = p; });
        });
    }
    length(f, tr("Eave overhang"), &PoleBarn::eaveOverhang);
    length(f, tr("Gable overhang"), &PoleBarn::gableOverhang);

    // ---- Posts
    f = group(tr("Posts and footings"));
    length(f, tr("Sidewall post spacing"), &PoleBarn::baySpacing, tr("Bay width, on centre"));
    length(f, tr("Endwall post spacing"), &PoleBarn::endwallPostSpacing, tr("At most; posts are spread evenly"));
    QStringList sizes;
    for (int i = 0; i <= int(kLastPostSize); ++i)
        sizes << postSizeName(PostSize(i));
    combo(f, tr("Post"), sizes, [](const PoleBarn &b) { return int(b.postSize); }, [](PoleBarn &b, int i) { b.postSize = PostSize(i); });
    combo(f, tr("Set on"), {tr("Embedded in the ground"), tr("Brackets on concrete piers")},
          [](const PoleBarn &b) { return int(b.mount); }, [](PoleBarn &b, int i) { b.mount = PostMount(i); });
    length(f, tr("Hole depth"), &PoleBarn::holeDepth, tr("Grade to the bottom of the hole; below frost"));
    length(f, tr("Hole diameter"), &PoleBarn::holeDiameter);
    combo(f, tr("Footing"), {tr("Precast pad"), tr("Poured concrete")}, [](const PoleBarn &b) { return int(b.footing); },
          [](PoleBarn &b, int i) { b.footing = Footing(i); });
    length(f, tr("Footing thickness"), &PoleBarn::footingThickness);
    length(f, tr("Concrete collar"), &PoleBarn::collarHeight, tr("Uplift collar around the bottom of the post; 0 for none"));
    length(f, tr("Pier diameter"), &PoleBarn::pierDiameter, tr("For posts on brackets"));

    // ---- Walls
    f = group(tr("Walls"));
    combo(f, tr("Girts"), {QStringLiteral("2x4"), QStringLiteral("2x6")}, [](const PoleBarn &b) { return int(b.girtSize); },
          [](PoleBarn &b, int i) { b.girtSize = GirtSize(i); });
    combo(f, tr("Girts set"), {tr("Flat, outside the posts"), tr("Bookshelf, on edge between")},
          [](const PoleBarn &b) { return int(b.girtMount); }, [](PoleBarn &b, int i) { b.girtMount = GirtMount(i); });
    length(f, tr("Girt spacing"), &PoleBarn::girtSpacing);
    check(f, tr("Two rows of splash board"), &PoleBarn::doubleSplash);
    length(f, tr("Wainscot height"), &PoleBarn::wainscotHeight, tr("0 for no wainscot"));
    check(f, tr("Knee braces"), &PoleBarn::kneeBraces);

    // ---- Roof
    f = group(tr("Roof framing"));
    {
        auto *row = new QWidget;
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        auto *a = new QPushButton(tr("System A"));
        a->setToolTip(tr("Trusses 4' apart on doubled carriers, 8' bays, 2x4 purlins flat at 24\""));
        auto *bb = new QPushButton(tr("System B"));
        bb->setToolTip(tr("A truss at every post, 2x6 purlins on edge in hangers at 24\""));
        h->addWidget(a);
        h->addWidget(bb);
        f->addRow(tr("Start from"), row);
        connect(a, &QPushButton::clicked, this, [this] { change(tr("Roof system A"), [](PoleBarn &b) { applyRoofSystemA(b); }); });
        connect(bb, &QPushButton::clicked, this, [this] { change(tr("Roof system B"), [](PoleBarn &b) { applyRoofSystemB(b); }); });
    }
    combo(f, tr("Trusses"), {tr("At every post"), tr("On truss carriers")}, [](const PoleBarn &b) { return int(b.bearing); },
          [](PoleBarn &b, int i) { b.bearing = TrussBearing(i); });
    length(f, tr("Truss spacing"), &PoleBarn::trussSpacing, tr("On carriers"));
    combo(f, tr("Purlins"), {tr("On edge"), tr("Flat")}, [](const PoleBarn &b) { return int(b.purlinMount); },
          [](PoleBarn &b, int i) { b.purlinMount = PurlinMount(i); });
    combo(f, tr("Purlin size"), {tr("Suggest"), QStringLiteral("2x4"), QStringLiteral("2x6"), QStringLiteral("2x8")},
          [](const PoleBarn &b) { return int(b.purlinSize); }, [](PoleBarn &b, int i) { b.purlinSize = PurlinSize(i); });
    length(f, tr("Purlin spacing"), &PoleBarn::purlinSpacing);
    combo(f, tr("Under the steel"), {tr("Nothing"), tr("Drip stop"), tr("Faced blanket")},
          [](const PoleBarn &b) { return int(b.condensation); }, [](PoleBarn &b, int i) { b.condensation = Condensation(i); });

    // ---- Lean-tos and porches
    {
        auto *g = new QGroupBox(tr("Lean-tos and porches"));
        auto *gv = new QVBoxLayout(g);
        m_addOnsLayout = new QVBoxLayout;
        m_addOnsLayout->setContentsMargins(0, 0, 0, 0);
        gv->addLayout(m_addOnsLayout);
        auto *row = new QWidget;
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        auto *leanTo = new QPushButton(tr("Add lean-to"));
        leanTo->setToolTip(tr("A shed roof on posts against a wall, open or enclosed"));
        auto *porch = new QPushButton(tr("Add gable porch"));
        porch->setToolTip(tr("Carry the main roof out past an endwall on posts"));
        h->addWidget(leanTo);
        h->addWidget(porch);
        h->addStretch(1);
        gv->addWidget(row);
        connect(leanTo, &QPushButton::clicked, this, [this] {
            change(tr("Add lean-to"), [](PoleBarn &b) {
                // The first wall without one: the back sidewall, then the front, then the endwalls.
                AddOn a;
                a.wall = Wall::Back;
                for (Wall w : {Wall::Back, Wall::Front, Wall::Left, Wall::Right}) {
                    const bool used = std::any_of(b.addOns.begin(), b.addOns.end(), [w](const AddOn &x) { return x.wall == w; });
                    if (!used) {
                        a.wall = w;
                        break;
                    }
                }
                a.depth = isEndwall(a.wall) ? std::min(feet(12), b.length / 2) : feet(12);
                b.addOns.push_back(a);
            });
        });
        connect(porch, &QPushButton::clicked, this, [this] {
            change(tr("Add gable porch"), [](PoleBarn &b) {
                AddOn a;
                a.kind = AddOnKind::GablePorch;
                const bool leftUsed = std::any_of(b.addOns.begin(), b.addOns.end(), [](const AddOn &x) { return x.wall == Wall::Left; });
                a.wall = leftUsed ? Wall::Right : Wall::Left;
                a.depth = std::max(feet(4), std::round(b.baySpacing / feet(1)) * feet(1));
                b.addOns.push_back(a);
            });
        });
        v->addWidget(g);
    }

    // ---- Insulation
    f = group(tr("Insulation and liner"));
    combo(f, tr("Walls"), {tr("None"), tr("Faced batts"), tr("Closed-cell spray foam")}, [](const PoleBarn &b) { return int(b.wallInsulation); },
          [](PoleBarn &b, int i) { b.wallInsulation = WallInsulation(i); });
    combo(f, tr("Ceiling"), {tr("None"), tr("Blown, on a steel liner"), tr("Batts, on a steel liner")},
          [](const PoleBarn &b) { return int(b.ceilingInsulation); }, [](PoleBarn &b, int i) { b.ceilingInsulation = CeilingInsulation(i); });
    check(f, tr("Steel liner inside the walls"), &PoleBarn::wallLiner);
    length(f, tr("Liner height"), &PoleBarn::linerHeight, tr("0 for full height"));

    // ---- Floor
    f = group(tr("Floor"));
    check(f, tr("Concrete slab"), &PoleBarn::slab);
    length(f, tr("Slab thickness"), &PoleBarn::slabThickness);

    // ---- Colours
    f = group(tr("Steel colours"));
    auto colour = [&](const QString &label, unsigned Colors::*field) {
        auto *b = new QPushButton;
        b->setFixedSize(64, 22);
        f->addRow(label, b);
        m_refreshers.push_back([this, b, field] {
            b->setStyleSheet(QStringLiteral("background:#%1;border:1px solid #555;").arg(m_barn.colors.*field, 6, 16, QLatin1Char('0')));
        });
        connect(b, &QPushButton::clicked, this, [this, field, label] {
            const QColor c = QColorDialog::getColor(QColor(QRgb(m_barn.colors.*field)), this, label);
            if (c.isValid())
                change(tr("Change %1 colour").arg(label.toLower()), [&](PoleBarn &b) { b.colors.*field = c.rgb() & 0xffffff; });
        });
    };
    colour(tr("Roof"), &Colors::roof);
    colour(tr("Walls"), &Colors::walls);
    colour(tr("Trim"), &Colors::trim);
    colour(tr("Wainscot"), &Colors::wainscot);

    // ---- Openings
    {
        auto *g = new QGroupBox(tr("Doors and windows"));
        auto *gv = new QVBoxLayout(g);
        m_openings = new QTableWidget(0, 7);
        m_openings->setHorizontalHeaderLabels({tr("Kind"), tr("Wall"), tr("From left"), tr("Width"), tr("Height"), tr("Sill"), QString()});
        m_openings->verticalHeader()->hide();
        m_openings->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        m_openings->setMinimumHeight(170);
        m_openings->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_openings->setSelectionMode(QAbstractItemView::SingleSelection);
        connect(m_openings, &QTableWidget::cellClicked, this, [this](int r, int) { select(r); });
        gv->addWidget(m_openings);
        auto *hint = new QLabel(tr("Pick Overhead, Slider, Walk door or Window on the bar above and click a wall on the plan or an elevation. "
                                   "\"From left\" is from the left corner as you stand outside facing that wall."));
        hint->setWordWrap(true);
        hint->setStyleSheet(QStringLiteral("color:%1;").arg(theme().mutedText.name()));
        gv->addWidget(hint);
        v->addWidget(g);
    }

    // ---- Design loads
    f = group(tr("Design loads (for the notes)"));
    text(f, tr("Ground snow"), &PoleBarn::groundSnow);
    text(f, tr("Wind speed"), &PoleBarn::windSpeed);
    text(f, tr("Exposure"), &PoleBarn::exposure);
    text(f, tr("Soil bearing"), &PoleBarn::soilBearing);
    length(f, tr("Frost depth"), &PoleBarn::frostDepth);

    m_warnings = new QLabel;
    m_warnings->setWordWrap(true);
    m_warnings->setStyleSheet(QStringLiteral("color:%1;").arg(theme().selection.name()));
    v->addWidget(m_warnings);
    v->addStretch(1);
    return panel;
}

void PoleBarnWorkspace::refreshAddOns()
{
    QString shape;
    for (const AddOn &a : m_barn.addOns)
        shape += a.kind == AddOnKind::LeanTo ? QLatin1Char('l') : QLatin1Char('p');
    if (shape == m_addOnsShape && m_addOnsList) {
        m_refreshing = true;
        for (auto &r : m_addOnRefreshers)
            r();
        m_refreshing = false;
        return;
    }
    m_addOnsShape = shape;
    m_addOnRefreshers.clear();
    if (m_addOnsList) {
        m_addOnsList->hide();
        m_addOnsList->deleteLater();
    }
    m_addOnsList = new QWidget;
    auto *v = new QVBoxLayout(m_addOnsList);
    v->setContentsMargins(0, 0, 0, 0);
    if (m_barn.addOns.empty()) {
        auto *none = new QLabel(tr("None yet. A lean-to adds a shed roof along a wall; a gable porch carries the roof out past an endwall."));
        none->setWordWrap(true);
        none->setStyleSheet(QStringLiteral("color:%1;").arg(theme().mutedText.name()));
        v->addWidget(none);
    }
    for (int i = 0; i < int(m_barn.addOns.size()); ++i) {
        const bool lean = m_barn.addOns[size_t(i)].kind == AddOnKind::LeanTo;
        auto *box = new QGroupBox(QStringLiteral("%1 %2").arg(addOnKindName(m_barn.addOns[size_t(i)].kind)).arg(i + 1));
        box->setFlat(true);
        auto *f = new QFormLayout(box);
        f->setContentsMargins(0, 6, 0, 0);
        f->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        auto cur = [this, i]() -> const AddOn & { return m_barn.addOns[size_t(i)]; };
        auto edit = [this, i](const QString &what, std::function<void(AddOn &)> fn) {
            change(what, [&](PoleBarn &b) {
                if (i < int(b.addOns.size()))
                    fn(b.addOns[size_t(i)]);
            });
        };
        auto *wall = new QComboBox;
        const std::vector<Wall> walls = lean ? std::vector<Wall>{Wall::Front, Wall::Back, Wall::Left, Wall::Right} : std::vector<Wall>{Wall::Left, Wall::Right};
        for (Wall w : walls)
            wall->addItem(wallName(w), int(w));
        f->addRow(tr("Wall"), wall);
        m_addOnRefreshers.push_back([wall, cur] { wall->setCurrentIndex(std::max(0, wall->findData(int(cur().wall)))); });
        connect(wall, &QComboBox::activated, this, [edit, wall](int idx) {
            const Wall w = Wall(wall->itemData(idx).toInt());
            edit(tr("Move add-on"), [w](AddOn &a) {
                a.wall = w;
                a.from = 0;
                a.to = 0;
            });
        });
        auto lengthRow = [&](const QString &label, double AddOn::*field, const QString &tip, std::function<double(const AddOn &)> shown = {}) {
            auto *e = new LengthEdit;
            e->setToolTip(tip);
            f->addRow(label, e);
            m_addOnRefreshers.push_back([e, cur, field, shown] { e->setValue(shown ? shown(cur()) : cur().*field); });
            connect(e, &LengthEdit::committed, this, [edit, field, label](double mm) {
                edit(tr("Change %1").arg(label.toLower()), [&](AddOn &a) { a.*field = std::max(0.0, mm); });
            });
            return e;
        };
        lengthRow(tr("Depth"), &AddOn::depth, tr("Out from the wall to the outside of the posts"));
        if (lean) {
            const int at = i;
            auto geo = [this, at]() {
                const auto gs = addOnGeometry(m_barn);
                return at < int(gs.size()) ? gs[size_t(at)] : AddOnGeometry{};
            };
            lengthRow(tr("From"), &AddOn::from, tr("Along the wall from its left corner, seen from outside"));
            lengthRow(tr("To"), &AddOn::to, tr("Along the wall; the far corner for the whole wall"), [geo](const AddOn &) { return geo().to; });
            lengthRow(tr("Height at wall"), &AddOn::highHeight, tr("Slab to the underside of the rafters at the wall; 0 for 6\" under the main eave"),
                      [geo](const AddOn &) { return geo().high; });
            auto *pitch = new QDoubleSpinBox;
            pitch->setRange(0.5, 6);
            pitch->setSingleStep(0.5);
            pitch->setSuffix(tr(" in 12"));
            pitch->setKeyboardTracking(false);
            f->addRow(tr("Pitch"), pitch);
            m_addOnRefreshers.push_back([pitch, cur] { pitch->setValue(cur().pitch); });
            connect(pitch, &QDoubleSpinBox::valueChanged, this, [this, edit](double p) {
                if (!m_refreshing)
                    edit(tr("Change lean-to pitch"), [p](AddOn &a) { a.pitch = p; });
            });
            lengthRow(tr("Overhang"), &AddOn::overhang, tr("Past the outer posts"));
            auto *enclosed = new QCheckBox(tr("Enclosed with steel walls"));
            f->addRow(QString(), enclosed);
            m_addOnRefreshers.push_back([enclosed, cur] { enclosed->setChecked(cur().enclosed); });
            connect(enclosed, &QCheckBox::clicked, this, [edit](bool on) { edit(tr("Enclose lean-to"), [on](AddOn &a) { a.enclosed = on; }); });
        }
        auto *slab = new QCheckBox(tr("Concrete slab under it"));
        f->addRow(QString(), slab);
        m_addOnRefreshers.push_back([slab, cur] { slab->setChecked(cur().slab); });
        connect(slab, &QCheckBox::clicked, this, [edit](bool on) { edit(tr("Change add-on slab"), [on](AddOn &a) { a.slab = on; }); });
        auto *del = new QPushButton(tr("Remove"));
        f->addRow(QString(), del);
        connect(del, &QPushButton::clicked, this, [this, i] {
            change(tr("Remove add-on"), [i](PoleBarn &b) {
                if (i < int(b.addOns.size()))
                    b.addOns.erase(b.addOns.begin() + i);
            });
        });
        v->addWidget(box);
    }
    m_addOnsLayout->addWidget(m_addOnsList);
    m_refreshing = true;
    for (auto &r : m_addOnRefreshers)
        r();
    m_refreshing = false;
}

void PoleBarnWorkspace::refreshOpenings()
{
    m_openings->setRowCount(int(m_barn.openings.size()));
    QStringList kinds, walls;
    for (int i = 0; i <= int(kLastOpeningKind); ++i)
        kinds << openingKindName(OpeningKind(i));
    for (Wall w : {Wall::Front, Wall::Back, Wall::Left, Wall::Right})
        walls << wallName(w);
    for (int r = 0; r < int(m_barn.openings.size()); ++r) {
        const Opening &o = m_barn.openings[size_t(r)];
        auto *kind = new QComboBox;
        kind->addItems(kinds);
        kind->setCurrentIndex(int(o.kind));
        connect(kind, &QComboBox::activated, this, [this, r](int i) {
            change(tr("Change opening"), [&](PoleBarn &b) { b.openings[size_t(r)].kind = OpeningKind(i); });
        });
        m_openings->setCellWidget(r, 0, kind);
        auto *wall = new QComboBox;
        wall->addItems(walls);
        wall->setCurrentIndex(int(o.wall));
        connect(wall, &QComboBox::activated, this, [this, r](int i) {
            change(tr("Move opening"), [&](PoleBarn &b) {
                Opening &x = b.openings[size_t(r)];
                x.wall = Wall(i);
                x.offset = std::clamp(x.offset, 0.0, std::max(0.0, wallLength(b, x.wall) - x.width));
            });
        });
        m_openings->setCellWidget(r, 1, wall);
        double Opening::*fields[] = {&Opening::offset, &Opening::width, &Opening::height, &Opening::sill};
        for (int c = 0; c < 4; ++c) {
            auto *e = new LengthEdit;
            e->setMaximumWidth(76);
            e->setValue(o.*fields[c]);
            e->setEnabled(c != 3 || o.kind == OpeningKind::Window);
            connect(e, &LengthEdit::committed, this, [this, r, field = fields[c]](double mm) {
                change(tr("Change opening"), [&](PoleBarn &b) { b.openings[size_t(r)].*field = mm; });
            });
            m_openings->setCellWidget(r, 2 + c, e);
        }
        auto *del = new QPushButton(QStringLiteral("✕"));
        del->setToolTip(tr("Remove"));
        del->setFixedWidth(28);
        connect(del, &QPushButton::clicked, this, [this, r] {
            change(tr("Remove opening"), [&](PoleBarn &b) { b.openings.erase(b.openings.begin() + r); });
        });
        m_openings->setCellWidget(r, 6, del);
    }
}

void PoleBarnWorkspace::refreshMaterials()
{
    const auto lines = materials(m_barn);
    m_materials->setRowCount(int(lines.size()));
    QString last;
    for (int r = 0; r < int(lines.size()); ++r) {
        const MaterialLine &m = lines[size_t(r)];
        auto *sec = new QTableWidgetItem(m.section == last ? QString() : m.section);
        if (m.section != last) {
            QFont f = sec->font();
            f.setBold(true);
            sec->setFont(f);
        }
        last = m.section;
        m_materials->setItem(r, 0, sec);
        m_materials->setItem(r, 1, new QTableWidgetItem(m.item));
        const bool whole = std::abs(m.quantity - std::round(m.quantity)) < 1e-6;
        auto *q = new QTableWidgetItem(whole ? QString::number(qint64(std::round(m.quantity))) : QString::number(m.quantity, 'f', 1));
        q->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_materials->setItem(r, 2, q);
        m_materials->setItem(r, 3, new QTableWidgetItem(m.unit));
        m_materials->setItem(r, 4, new QTableWidgetItem(m.note));
    }
    m_materials->resizeColumnToContents(0);
    m_materials->resizeColumnToContents(2);
    m_materials->resizeColumnToContents(3);
}

void PoleBarnWorkspace::refreshDetails()
{
    const bool on = m_selected >= 0 && m_selected < int(m_barn.openings.size());
    m_details->setVisible(on);
    if (!on)
        return;
    m_refreshing = true;
    m_details->setTitle(tr("Selected: %1").arg(openingKindName(m_barn.openings[size_t(m_selected)].kind)));
    for (auto &r : m_detailRefreshers)
        r();
    m_refreshing = false;
}

void PoleBarnWorkspace::refresh()
{
    if (m_selected >= int(m_barn.openings.size()))
        m_selected = -1;
    m_refreshing = true;
    for (auto &r : m_refreshers)
        r();
    m_refreshing = false;
    refreshOpenings();
    refreshAddOns();
    refreshDetails();
    refreshMaterials();
    m_canvas->update();
    m_view3d->markDirty();
    const BarnLayout l = hewn::barn::layout(m_barn);
    m_summary->setText(tr("%1 x %2 x %3 eave · %4 sq ft · %5 posts · %6 trusses")
                           .arg(units::formatLength(m_barn.width), units::formatLength(m_barn.length), units::formatLength(m_barn.eaveHeight))
                           .arg(int(std::round(m_barn.width * m_barn.length / std::pow(units::kMmPerFoot, 2))))
                           .arg(l.posts.size())
                           .arg(l.trussCount));
    m_warnings->setText(l.warnings.isEmpty() ? QString() : QStringLiteral("⚠ ") + l.warnings.join(QStringLiteral("\n⚠ ")));
    emit titleChanged();
}

void PoleBarnWorkspace::setBarn(const PoleBarn &barn)
{
    m_barn = barn;
    refresh();
}

namespace {
PoleBarn sane(PoleBarn next)
{
    next.width = std::max(next.width, feet(4));
    next.length = std::max(next.length, feet(4));
    next.eaveHeight = std::max(next.eaveHeight, feet(4));
    next.baySpacing = std::max(next.baySpacing, feet(2));
    next.endwallPostSpacing = std::max(next.endwallPostSpacing, feet(2));
    next.trussSpacing = std::max(next.trussSpacing, feet(1));
    next.girtSpacing = std::max(next.girtSpacing, inches(12));
    next.purlinSpacing = std::max(next.purlinSpacing, inches(12));
    for (Opening &o : next.openings) {
        o.width = std::max(o.width, inches(12));
        o.height = std::max(o.height, inches(12));
    }
    for (AddOn &a : next.addOns) {
        a.depth = std::clamp(a.depth, feet(2), feet(40));
        a.pitch = std::clamp(a.pitch, 0.5, 12.0);
        if (a.kind == AddOnKind::GablePorch && !isEndwall(a.wall))
            a.wall = Wall::Left;
    }
    return next;
}
} // namespace

void PoleBarnWorkspace::change(const QString &what, const std::function<void(PoleBarn &)> &edit)
{
    if (m_refreshing)
        return;
    PoleBarn next = m_barn;
    edit(next);
    m_undo.push(new BarnEdit(this, m_barn, sane(next), what));
}

void PoleBarnWorkspace::preview(const PoleBarn &barn)
{
    m_barn = barn;
    m_canvas->update();
    m_view3d->markDirty();
    refreshDetails();
}

void PoleBarnWorkspace::commit(const PoleBarn &before, const QString &what)
{
    const QByteArray a = toJson(before), b = toJson(m_barn);
    if (a == b)
        return;
    m_undo.push(new BarnEdit(this, before, sane(m_barn), what));
}

bool PoleBarnWorkspace::maybeSave()
{
    if (m_undo.isClean())
        return true;
    const auto r = QMessageBox::question(this, tr("Pole Barn"), tr("Save changes to the pole barn %1?").arg(displayName()),
                                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (r == QMessageBox::Cancel)
        return false;
    if (r == QMessageBox::Save)
        return save();
    return true;
}

bool PoleBarnWorkspace::openFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Open pole barn"), tr("Could not open %1.").arg(QFileInfo(path).fileName()));
        return false;
    }
    PoleBarn b;
    QString error;
    if (!fromJson(f.readAll(), &b, &error)) {
        QMessageBox::warning(this, tr("Open pole barn"), error);
        return false;
    }
    m_path = path;
    m_undo.clear();
    m_selected = -1;
    setBarn(b);
    m_view3d->resetCamera();
    return true;
}

bool PoleBarnWorkspace::save()
{
    if (m_path.isEmpty())
        return saveAs();
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly) || f.write(toJson(m_barn)) < 0 || !f.commit()) {
        QMessageBox::warning(this, tr("Save"), tr("Could not save %1.").arg(QFileInfo(m_path).fileName()));
        return false;
    }
    m_undo.setClean();
    refresh();
    return true;
}

bool PoleBarnWorkspace::saveAs()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Save pole barn"),
                                                QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') +
                                                    m_barn.name + QStringLiteral(".hewnbarn"),
                                                tr("HewnHome pole barn (*.hewnbarn)"));
    if (path.isEmpty())
        return false;
    if (!path.endsWith(QLatin1String(".hewnbarn"), Qt::CaseInsensitive))
        path += QStringLiteral(".hewnbarn");
    m_path = path;
    return save();
}


void PoleBarnWorkspace::exportCsv()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Export materials"),
                                                QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') +
                                                    displayName() + tr(" materials.csv"),
                                                tr("Spreadsheet (*.csv)"));
    if (path.isEmpty())
        return;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, tr("Export materials"), tr("Could not write %1.").arg(path));
        return;
    }
    auto q = [](QString s) { return QLatin1Char('"') + s.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"'); };
    QByteArray out = "Section,Item,Quantity,Unit,Note\n";
    for (const MaterialLine &m : materials(m_barn))
        out += QStringLiteral("%1,%2,%3,%4,%5\n").arg(q(m.section), q(m.item), QString::number(m.quantity, 'g', 6), q(m.unit), q(m.note)).toUtf8();
    f.write(out);
    f.commit();
}

void PoleBarnWorkspace::exportPdfDialog()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Export plan set"),
                                                QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') +
                                                    displayName() + tr(" plans.pdf"),
                                                tr("PDF (*.pdf)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
        path += QStringLiteral(".pdf");
    QString error;
    if (!exportPdf(m_barn, path, &error))
        QMessageBox::warning(this, tr("Export plan set"), error);

}

bool PoleBarnWorkspace::exportPdf(const PoleBarn &barn, const QString &path, QString *error)
{
    QPdfWriter pdf(path);
    pdf.setResolution(72);
    pdf.setPageLayout(QPageLayout(QPageSize(QPageSize::Tabloid), QPageLayout::Landscape, QMarginsF(36, 36, 36, 36)));
    pdf.setTitle(barn.name);
    pdf.setCreator(QStringLiteral("HewnHome"));
    QPainter p;
    if (!p.begin(&pdf)) {
        if (error)
            *error = QObject::tr("Could not write %1.").arg(path);
        return false;
    }
    const QRectF page = pdf.pageLayout().paintRectPoints();
    const QRectF printable(0, 0, page.width(), page.height());
    const barnview::Style st = barnview::Style::print();
    const auto scales = drawingScales(units::System::Imperial);
    const QString date = QDate::currentDate().toString(Qt::ISODate);
    const QString size = QStringLiteral("%1 x %2").arg(units::formatLength(barn.width), units::formatLength(barn.length));
    bool first = true;
    auto newPage = [&] {
        if (!first)
            pdf.newPage();
        first = false;
    };
    auto block = [&](const QString &sheet, const QString &name, const QString &scale) {
        paintTitleBlock(p, printable, {QObject::tr("Project"), QObject::tr("Sheet"), QObject::tr("Scale"), QObject::tr("Building / date")},
                        {barn.name, QStringLiteral("%1  %2").arg(sheet, name), scale, QStringLiteral("%1  ·  %2").arg(size, date)});
    };
    struct Sheet { barnview::Drawing d; QString number; };
    const Sheet sheets[] = {{barnview::Drawing::Plan, QStringLiteral("A-1")}, {barnview::Drawing::Elevations, QStringLiteral("A-2")},
                            {barnview::Drawing::WallFraming, QStringLiteral("S-1")}, {barnview::Drawing::RoofFraming, QStringLiteral("S-2")},
                            {barnview::Drawing::Section, QStringLiteral("S-3")}};
    for (const Sheet &s : sheets) {
        newPage();
        QRectF area = printable.adjusted(0, 0, 0, -kTitleBlockHeight - 8);
        if (s.d == barnview::Drawing::Plan) {
            // General notes down the right side.
            const double notesW = 220;
            const QRectF notes(area.right() - notesW, area.top(), notesW, area.height());
            area.setRight(notes.left() - 12);
            QFont f = p.font();
            f.setPointSizeF(9);
            f.setBold(true);
            p.setFont(f);
            p.setPen(st.ink);
            p.drawText(notes.topLeft() + QPointF(0, 12), QObject::tr("GENERAL NOTES"));
            f.setPointSizeF(7.5);
            f.setBold(false);
            p.setFont(f);
            double y = notes.top() + 22;
            int n = 1;
            for (const QString &line : barnview::generalNotes(barn)) {
                const QRectF r(notes.left(), y, notes.width(), 400);
                const QRectF used = p.boundingRect(r, Qt::TextWordWrap, QStringLiteral("%1. %2").arg(n).arg(line));
                p.drawText(r, Qt::TextWordWrap, QStringLiteral("%1. %2").arg(n++).arg(line));
                y += used.height() + 6;
            }
            for (const QString &w : hewn::barn::layout(barn).warnings) {
                const QRectF r(notes.left(), y, notes.width(), 400);
                p.setPen(st.accent);
                const QRectF used = p.boundingRect(r, Qt::TextWordWrap, QStringLiteral("! ") + w);
                p.drawText(r, Qt::TextWordWrap, QStringLiteral("! ") + w);
                y += used.height() + 4;
            }
        }
        const QSizeF ext = barnview::drawingExtent(s.d, barn);
        const DrawingScale *chosen = &scales.back();
        for (const DrawingScale &sc : scales)
            if (ext.width() * sc.ptPerMm <= area.width() && ext.height() * sc.ptPerMm <= area.height()) {
                chosen = &sc;
                break;
            }
        barnview::paintDrawing(p, area, s.d, barn, st, chosen->ptPerMm);
        block(s.number, barnview::drawingTitle(s.d), chosen->label);
    }

    // Materials, as many sheets as it takes.
    const auto lines = materials(barn);
    const double rowH = 13;
    const QRectF area = printable.adjusted(0, 0, 0, -kTitleBlockHeight - 8);
    const double cols[] = {0, 150, 560, 620, 690};  // section, item, qty, unit, note
    size_t i = 0;
    int sheetNo = 1;
    while (i < lines.size()) {
        newPage();
        QFont f = p.font();
        f.setPointSizeF(11);
        f.setBold(true);
        p.setFont(f);
        p.setPen(st.ink);
        p.drawText(QPointF(area.left(), area.top() + 14), QObject::tr("MATERIALS LIST"));
        f.setPointSizeF(7.5);
        p.setFont(f);
        double y = area.top() + 36;
        const QStringList heads{QObject::tr("SECTION"), QObject::tr("ITEM"), QObject::tr("QTY"), QObject::tr("UNIT"), QObject::tr("NOTE")};
        for (int c = 0; c < 5; ++c)
            p.drawText(QPointF(area.left() + cols[c], y), heads[c]);
        p.drawLine(QPointF(area.left(), y + 4), QPointF(area.right(), y + 4));
        y += rowH + 4;
        f.setBold(false);
        p.setFont(f);
        QString last = i > 0 ? lines[i - 1].section : QString();
        while (i < lines.size() && y < area.bottom() - rowH) {
            const MaterialLine &m = lines[i];
            if (m.section != last) {
                QFont b = f;
                b.setBold(true);
                p.setFont(b);
                p.drawText(QPointF(area.left(), y), m.section);
                p.setFont(f);
                last = m.section;
            }
            const bool whole = std::abs(m.quantity - std::round(m.quantity)) < 1e-6;
            p.drawText(QPointF(area.left() + cols[1], y), m.item);
            p.drawText(QRectF(area.left() + cols[2], y - 10, 50, 12), Qt::AlignRight,
                       whole ? QString::number(qint64(std::round(m.quantity))) : QString::number(m.quantity, 'f', 1));
            p.drawText(QPointF(area.left() + cols[3], y), m.unit);
            p.drawText(QPointF(area.left() + cols[4], y), m.note);
            p.setPen(QPen(QColor(0, 0, 0, 30), 0.5));
            p.drawLine(QPointF(area.left() + cols[1], y + 3), QPointF(area.right(), y + 3));
            p.setPen(st.ink);
            y += rowH;
            ++i;
        }
        block(QStringLiteral("M-%1").arg(sheetNo++), QObject::tr("Materials"), QObject::tr("None"));
    }
    p.end();
    return true;
}
