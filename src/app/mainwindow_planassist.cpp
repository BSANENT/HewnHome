// MainWindow's plan helpers: the Bump-out tool, kitchen and bath layouts,
// windows for a whole side, 2x6 plumbing walls, one-click annotation, the
// bearing wall, header and clearance overlays, and the check before printing.
// The model work is in core/planassist.
#include "mainwindow.h"
#include "icons.h"

#include "beams.h"
#include "checkerpanel.h"
#include "commands.h"
#include "document.h"
#include "finishes.h"
#include "planassist.h"
#include "planscene.h"
#include "planview.h"

#include <QAction>
#include <QActionGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>

using namespace hewn;

namespace {

QMenu *menuNamed(QMenuBar *bar, const QString &title)
{
    for (QAction *a : bar->actions())
        if (a->menu() && a->text() == title)
            return a->menu();
    return nullptr;
}

// One undo step around a change made straight to the project.
template <typename F>
void snapshotEdit(Document *doc, const QString &text, F change)
{
    Project before = doc->project();
    change(doc->project());
    doc->notifyChanged();
    doc->undoStack()->push(new SnapshotCommand(doc, text, std::move(before), doc->project()));
}

} // namespace

const Room *MainWindow::roomForLayout(RoomType want) const
{
    const Project &p = m_doc->project();
    // The selected room, else the only room of that type on this floor.
    for (Id id : m_scene->selectedIds())
        if (const Room *r = p.room(id))
            return r;
    const Room *only = nullptr;
    int count = 0;
    for (const Room &r : p.rooms())
        if (p.onActiveLevel(r) && roomTypeOf(r) == want)
            only = &r, ++count;
    return count == 1 ? only : nullptr;
}

void MainWindow::createPlanAssistTools()
{
    QMenu *draw = menuNamed(menuBar(), tr("&Draw"));

    // --- Bump-out: click a wall, pull it out (or in).
    auto *bump = new QAction(tr("Bump-out"), this);
    bump->setCheckable(true);
    bump->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_B));
    bump->setShortcutContext(Qt::WindowShortcut);
    bump->setToolTip(tr("Click a wall and pull a stretch of it out for a bay or bump, or in for a box-in; type 8' x 2' for an exact size (Shift+B)"));
    connect(bump, &QAction::triggered, this, [this] { m_view->setBumpCurve(0); });
    bump->setIcon(toolIcon(QStringLiteral("bumpout")));
    addAction(bump);
    // --- Curved bay: the same, bowed out in a curve (a bow window or a rounded bay).
    auto *bay = new QAction(tr("Curved bay"), this);
    bay->setCheckable(true);
    bay->setToolTip(tr("Click an outside wall and pull a stretch of it out in a curve: a bow window or a rounded bay. "
                       "Type 10' x 2' for the width and how far out. Set flat sections for a bow in Details."));
    connect(bay, &QAction::triggered, this, [this] { m_view->setBumpCurve(-1); });
    bay->setIcon(toolIcon(QStringLiteral("curvedbay")));
    draw->addAction(bay);
    auto checkBumps = [this, bump, bay](Tool t) {
        bump->setChecked(t == Tool::BumpOut && m_view->bumpCurve() == 0);
        bay->setChecked(t == Tool::BumpOut && m_view->bumpCurve() != 0);
    };
    connect(m_view, &PlanView::toolChanged, this, checkBumps);
    connect(bump, &QAction::triggered, this, [checkBumps] { checkBumps(Tool::BumpOut); });
    connect(bay, &QAction::triggered, this, [checkBumps] { checkBumps(Tool::BumpOut); });
    // --- Beam: a beam in the floor above (or the ceiling), on walls or posts.
    auto *beam = new QAction(tr("Beam"), this);
    beam->setCheckable(true);
    beam->setShortcut(QKeySequence(Qt::Key_B));
    beam->setShortcutContext(Qt::WindowShortcut);
    beam->setToolTip(tr("Draw a beam in the floor above (or the ceiling) to carry joists that span too far: click its ends. "
                        "It is sized from its load, free ends get posts, and posts are carried down to footings (B)"));
    connect(beam, &QAction::triggered, this, [this] { m_view->setBeamFlush(m_view->beamFlush()); });
    beam->setIcon(toolIcon(QStringLiteral("beam")));
    addAction(beam);
    draw->addAction(beam);
    auto *beamKinds = new QActionGroup(this);
    auto *dropped = new QAction(tr("Dropped"), beamKinds);
    dropped->setCheckable(true);
    dropped->setChecked(true);
    dropped->setToolTip(tr("The joists sit on top of the beam; it shows below the ceiling"));
    connect(dropped, &QAction::triggered, this, [this] { m_view->setBeamFlush(false); });
    dropped->setIcon(toolIcon(QStringLiteral("beam-dropped")));
    auto *flush = new QAction(tr("Flush"), beamKinds);
    flush->setCheckable(true);
    flush->setToolTip(tr("The beam's top is level with the joists', which hang on it in joist hangers"));
    connect(flush, &QAction::triggered, this, [this] { m_view->setBeamFlush(true); });
    flush->setIcon(toolIcon(QStringLiteral("beam-flush")));
    auto *autoBeams = new QAction(tr("Beams where joists span too far"), this);
    autoBeams->setToolTip(tr("Put beams under the floor above wherever its joists would span further than 2x10s reach, "
                             "on the line of a wall where there is one"));
    connect(autoBeams, &QAction::triggered, this, [this] {
        const Id level = m_doc->project().activeLevel();
        Project trial = m_doc->project();
        const int n = addBeamsForLongSpans(trial, level);
        if (!n) {
            statusBar()->showMessage(tr("The joists over this floor all reach from wall to wall"), 4000);
            return;
        }
        snapshotEdit(m_doc, tr("Add beams"), [&](Project &p) { addBeamsForLongSpans(p, level); });
        statusBar()->showMessage(tr("%n beam(s) added", nullptr, n), 4000);
    });
    autoBeams->setIcon(toolIcon(QStringLiteral("beam-auto")));
    autoBeams->setIconText(tr("Auto beams"));
    draw->addAction(autoBeams);
    auto checkBeam = [this, beam, dropped, flush](Tool t) {
        beam->setChecked(t == Tool::Beam);
        (m_view->beamFlush() ? flush : dropped)->setChecked(true);
    };
    connect(m_view, &PlanView::toolChanged, this, checkBeam);
    m_options[Tool::Wall].push_back(nullptr);
    m_options[Tool::Wall].push_back(bump);
    m_options[Tool::Wall].push_back(bay);
    m_options[Tool::Wall].push_back(beam);
    m_options[Tool::BumpOut] = m_options[Tool::Wall];
    m_options[Tool::Beam] = {beam, nullptr, dropped, flush, nullptr, autoBeams};

    // --- Kitchen and bath layouts.
    auto *kitchen = new QAction(tr("Kitchen layout…"), this);
    kitchen->setToolTip(tr("Lay out cabinets and appliances in the selected kitchen: one wall, galley, L or U, with an island when it fits"));
    connect(kitchen, &QAction::triggered, this, &MainWindow::kitchenLayout);
    kitchen->setIcon(toolIcon(QStringLiteral("layout-kitchen")));
    auto *bath = new QAction(tr("Bath layout…"), this);
    bath->setToolTip(tr("Lay out the tub or shower, toilet and vanity for the selected bath's size (5x8, 8x10 and so on) with code clearances"));
    connect(bath, &QAction::triggered, this, &MainWindow::bathLayout);
    bath->setIcon(toolIcon(QStringLiteral("layout-bath")));
    m_options[Tool::Fixture].push_back(nullptr);
    m_options[Tool::Fixture].push_back(kitchen);
    m_options[Tool::Fixture].push_back(bath);

    // --- Windows by side.
    auto *sideWindows = new QAction(tr("Windows on a side…"), this);
    sideWindows->setToolTip(tr("Set the style, size and grids for every window on the front, back or a side in one go"));
    connect(sideWindows, &QAction::triggered, this, &MainWindow::windowsOnASide);

    // --- Plumbing walls.
    auto *plumbing = new QAction(tr("Make plumbing walls 2x6"), this);
    plumbing->setToolTip(tr("Every 2x4 wall with a toilet, tub, shower or sink against it on this floor becomes 2x6 for the drain and vent"));
    connect(plumbing, &QAction::triggered, this, [this] {
        const Id level = m_doc->project().activeLevel();
        const size_t n = thinPlumbingWalls(m_doc->project(), level).size();
        if (!n) {
            statusBar()->showMessage(tr("No 2x4 plumbing walls on this floor"), 4000);
            return;
        }
        snapshotEdit(m_doc, tr("Make plumbing walls 2x6"), [&](Project &p) { thickenPlumbingWalls(p, level); });
        statusBar()->showMessage(tr("%n wall(s) made 2x6", nullptr, int(n)), 4000);
    });
    auto *autoPlumbing = new QAction(tr("2x6 plumbing walls as fixtures go in"), this);
    autoPlumbing->setCheckable(true);
    autoPlumbing->setChecked(QSettings().value(QStringLiteral("autoPlumbingWalls"), true).toBool());
    autoPlumbing->setToolTip(tr("Placing a toilet, tub, shower or sink against a 2x4 interior wall makes it 2x6"));
    m_view->setAutoPlumbingWalls(autoPlumbing->isChecked());
    connect(autoPlumbing, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(QStringLiteral("autoPlumbingWalls"), on);
        m_view->setAutoPlumbingWalls(on);
    });

    // --- One-click annotate.
    auto *annotate = new QAction(toolIcon(QStringLiteral("annotate-plan")), tr("Annotate plan"), this);
    annotate->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_A));
    annotate->setToolTip(tr("Room names and sizes, door and window tags and the outside dimension strings, all at once (Ctrl+Alt+A)"));
    connect(annotate, &QAction::triggered, this, [this] {
        AnnotateReport rep;
        snapshotEdit(m_doc, tr("Annotate plan"), [&](Project &p) { rep = annotatePlan(p, p.activeLevel()); });
        statusBar()->showMessage(tr("Annotated: %1").arg(rep.summary()), 6000);
    });
    addAction(annotate);
    m_options[Tool::Dimension].push_back(nullptr);
    m_options[Tool::Dimension].push_back(annotate);
    m_options[Tool::Note] = m_options[Tool::Dimension];
    m_options[Tool::Point] = m_options[Tool::Dimension];

    auto *printCheck = new QAction(tr("Check before printing…"), this);
    printCheck->setToolTip(tr("Missing tags and labels, undimensioned walls, bedrooms without egress or smoke alarms"));
    connect(printCheck, &QAction::triggered, this, [this] {
        if (checkBeforePrint(false))
            statusBar()->showMessage(tr("Ready to print: nothing missing"), 5000);
    });

    if (draw) {
        draw->addSeparator();
        draw->addAction(bump);
        QMenu *helpers = draw->addMenu(tr("Plan helpers"));
        helpers->addAction(kitchen);
        helpers->addAction(bath);
        helpers->addAction(sideWindows);
        helpers->addSeparator();
        helpers->addAction(plumbing);
        helpers->addAction(autoPlumbing);
        helpers->addSeparator();
        helpers->addAction(annotate);
        helpers->addAction(printCheck);
    }

    // --- Overlays on the plan.
    auto overlay = [this](const QString &text, const QString &key, const QString &tip, bool on = false) {
        auto *a = new QAction(text, this);
        a->setCheckable(true);
        a->setChecked(QSettings().value(key, on).toBool());
        a->setToolTip(tip);
        connect(a, &QAction::toggled, this, [this, key](bool on) {
            QSettings().setValue(key, on);
            applyPlanOverlays();
        });
        if (m_viewMenu)
            m_viewMenu->addAction(a);
        return a;
    };
    if (m_viewMenu)
        m_viewMenu->addSeparator();
    m_bearingAction = overlay(tr("Bearing walls"), QStringLiteral("overlayBearing"),
                              tr("Hatch the walls that carry the floor or roof above, worked out from the joists, rafters and trusses"));
    m_headersAction = overlay(tr("Header sizes on the plan"), QStringLiteral("overlayHeaders"),
                              tr("Tag every door and window with its header; PF marks one that needs a portal frame for bracing"));
    m_clearanceAction = overlay(tr("Clearance zones"), QStringLiteral("overlayClearances"),
                                tr("The clear floor each fixture needs: 21\" in front of a toilet, 30\" x 48\" at a tub, 42\" kitchen aisles. "
                                   "They always show while placing cabinets and fixtures"));
    m_spansAction = overlay(tr("Span checks on the plan"), QStringLiteral("overlaySpans"),
                            tr("Joist, rafter and girder spans against the IRC span tables for the lumber and snow load in Project Info, "
                               "and any header too small for what it carries, in red"), true);
    connect(m_view, &PlanView::toolChanged, this, [this](Tool) { applyPlanOverlays(); });
    applyPlanOverlays();
    createLibraryTools();
}

void MainWindow::applyPlanOverlays()
{
    int flags = 0;
    if (m_bearingAction && m_bearingAction->isChecked())
        flags |= PlanScene::BearingWalls;
    if (m_headersAction && m_headersAction->isChecked())
        flags |= PlanScene::HeaderTags;
    if (m_spansAction && m_spansAction->isChecked())
        flags |= PlanScene::SpanChecks;
    if ((m_clearanceAction && m_clearanceAction->isChecked()) || m_view->tool() == Tool::Fixture)
        flags |= PlanScene::Clearances;
    if (flags == m_scene->overlays())
        return;
    m_scene->setOverlays(flags);
    refresh();
}

void MainWindow::kitchenLayout()
{
    const Room *room = roomForLayout(RoomType::Kitchen);
    if (!room) {
        QMessageBox::information(this, tr("Kitchen layout"), tr("Select the kitchen room first (click inside it in Select)."));
        return;
    }
    const Id roomId = room->id;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Kitchen layout"));
    auto *form = new QFormLayout(&dialog);
    auto *intro = new QLabel(tr("Lays out base and wall cabinets, the sink (under a window when there is one), dishwasher, range "
                               "with a hood and refrigerator in <b>%1</b>. Kitchen cabinets already in the room are replaced.")
                                .arg(room->name.toHtmlEscaped()),
                             &dialog);
    intro->setWordWrap(true);
    intro->setMinimumWidth(420);
    form->addRow(intro);
    auto *shape = new QComboBox(&dialog);
    for (KitchenShape s : {KitchenShape::OneWall, KitchenShape::Galley, KitchenShape::LShape, KitchenShape::UShape})
        shape->addItem(kitchenShapeName(s), int(s));
    shape->setCurrentIndex(2);
    form->addRow(tr("Shape"), shape);
    auto *island = new QCheckBox(tr("Island, with 42\" aisles"), &dialog);
    island->setChecked(true);
    form->addRow(QString(), island);
    auto *preview = new QLabel(&dialog);
    preview->setWordWrap(true);
    form->addRow(preview);
    auto run = [this, roomId, shape, island](Project &p) {
        return generateKitchen(p, roomId, KitchenShape(shape->currentData().toInt()), island->isChecked());
    };
    auto update = [this, run, preview] {
        Project trial = m_doc->project();
        const LayoutResult r = run(trial);
        preview->setText(r.notes.join(QStringLiteral("\n")));
    };
    connect(shape, &QComboBox::currentIndexChanged, &dialog, update);
    connect(island, &QCheckBox::toggled, &dialog, update);
    update();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Lay out"));
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    Project trial = m_doc->project();
    const LayoutResult r = run(trial);
    if (!r.ok) {
        QMessageBox::information(this, tr("Kitchen layout"), r.notes.join(QStringLiteral("\n")));
        return;
    }
    snapshotEdit(m_doc, tr("Kitchen layout"), [&](Project &p) { run(p); });
    statusBar()->showMessage(r.notes.join(QStringLiteral("  ")), 10000);
}

void MainWindow::bathLayout()
{
    const Room *room = roomForLayout(RoomType::Bathroom);
    if (!room) {
        QMessageBox::information(this, tr("Bath layout"), tr("Select the bathroom first (click inside it in Select)."));
        return;
    }
    const Id roomId = room->id;
    Project trial = m_doc->project();
    const LayoutResult r = generateBath(trial, roomId);
    if (!r.ok) {
        QMessageBox::information(this, tr("Bath layout"), r.notes.join(QStringLiteral("\n")));
        return;
    }
    const auto answer = QMessageBox::question(this, tr("Bath layout"),
                                              tr("%1\n\nBath fixtures already in %2 are replaced.").arg(r.notes.join(QStringLiteral("\n")), room->name),
                                              QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Ok);
    if (answer != QMessageBox::Ok)
        return;
    snapshotEdit(m_doc, tr("Bath layout"), [&](Project &p) { generateBath(p, roomId); });
}

void MainWindow::windowsOnASide()
{
    const Project &p = m_doc->project();
    const auto system = p.unitSystem;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Windows on a side"));
    auto *form = new QFormLayout(&dialog);
    auto *side = new QComboBox(&dialog);
    for (HouseSide s : {HouseSide::Front, HouseSide::Back, HouseSide::Left, HouseSide::Right})
        side->addItem(tr("%1 (%n window(s))", nullptr, int(windowsOnSide(p, s).size())).arg(houseSideName(s)), int(s));
    form->addRow(tr("Side"), side);
    auto *style = new QComboBox(&dialog);
    for (WindowStyle s : {WindowStyle::DoubleHung, WindowStyle::SingleHung, WindowStyle::Casement, WindowStyle::Sliding,
                          WindowStyle::Awning, WindowStyle::Fixed, WindowStyle::ArchTop})
        style->addItem(windowStyleName(s), int(s));
    form->addRow(tr("Style"), style);
    auto *width = new QLineEdit(units::formatLength(units::inches(36), system), &dialog);
    auto *height = new QLineEdit(units::formatLength(units::inches(60), system), &dialog);
    form->addRow(tr("Width"), width);
    form->addRow(tr("Height"), height);
    auto *resize = new QCheckBox(tr("Change the size too (each keeps its head height and centre)"), &dialog);
    resize->setChecked(true);
    form->addRow(QString(), resize);
    auto *grids = new QCheckBox(tr("Grids (grilles dividing the glass)"), &dialog);
    form->addRow(QString(), grids);
    // Start from the first window on the side picked.
    auto fill = [&, side, style, width, height, grids] {
        const auto ids = windowsOnSide(m_doc->project(), HouseSide(side->currentData().toInt()));
        if (ids.empty())
            return;
        const Opening &o = *m_doc->project().opening(ids.front());
        style->setCurrentIndex(std::max(0, style->findData(int(o.windowStyle))));
        width->setText(units::formatLength(o.width, system));
        height->setText(units::formatLength(o.height, system));
        grids->setChecked(o.grids);
    };
    connect(side, &QComboBox::currentIndexChanged, &dialog, fill);
    fill();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Apply to the side"));
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    Opening like;
    like.kind = OpeningKind::Window;
    like.windowStyle = WindowStyle(style->currentData().toInt());
    like.grids = grids->isChecked();
    const auto w = units::parseLength(width->text(), system), h = units::parseLength(height->text(), system);
    if (resize->isChecked() && (!w || !h || *w < units::inches(12) || *h < units::inches(12))) {
        QMessageBox::information(this, tr("Windows on a side"), tr("Type a width and height like 3' or 36\"."));
        return;
    }
    like.width = w.value_or(0);
    like.height = h.value_or(0);
    const HouseSide s = HouseSide(side->currentData().toInt());
    int n = 0;
    snapshotEdit(m_doc, tr("Windows on the %1").arg(houseSideName(s).toLower()),
                 [&](Project &pr) { n = applyWindowsToSide(pr, s, like, resize->isChecked()); });
    statusBar()->showMessage(tr("%n window(s) changed on the %1", nullptr, n).arg(houseSideName(s).toLower()), 5000);
}

bool MainWindow::checkBeforePrint(bool printing)
{
    const Project &p = m_doc->project();
    std::vector<PlanIssue> issues = printChecks(p);
    for (const PlanIssue &i : checkPlan(p))
        if (!i.warning && std::none_of(issues.begin(), issues.end(), [&](const PlanIssue &j) { return j.text == i.text; }))
            issues.push_back(i);
    if (issues.empty())
        return true;
    QStringList lines;
    for (size_t k = 0; k < issues.size() && k < 10; ++k)
        lines << QStringLiteral("• ") + issues[k].text;
    if (issues.size() > 10)
        lines << tr("…and %n more", nullptr, int(issues.size() - 10));
    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(tr("Check before printing"));
    box.setText(tr("%n thing(s) to look at before this plan goes out:", nullptr, int(issues.size())));
    box.setInformativeText(lines.join(QLatin1Char('\n')));
    QPushButton *show = box.addButton(tr("Show in the checker"), QMessageBox::AcceptRole);
    QPushButton *anyway = printing ? box.addButton(tr("Print anyway"), QMessageBox::DestructiveRole) : nullptr;
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(show);
    box.exec();
    if (box.clickedButton() == show) {
        m_checker->show();
        m_checker->raise();
        m_checker->refreshNow();
        return false;
    }
    return anyway && box.clickedButton() == anyway;
}
