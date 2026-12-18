#include "mainwindow.h"
#include "checkerpanel.h"
#include "recentprojects.h"
#include "layersets.h"
#include "contractordialogs.h"
#include <QStackedWidget>
#include <QTabBar>
#include "drawingtab.h"
#include "layouttab.h"
#include "projectinfodialog.h"
#include "sitesurvey.h"
#include "electricaldialog.h"
#include "wizarddialog.h"
#include "annotations.h"
#include "grading.h"
#include "landscape.h"
#include "presentationwindow.h"
#include <QDate>
#include "polebarnworkspace.h"

#include "cabinets.h"
#include "storypole.h"
#include "decks.h"
#include "catalog.h"
#include "schedule.h"
#include "layoutpaint.h"
#include "layout.h"
#include "interior.h"
#include "details.h"
#include "planset.h"
#include "planset.h"
#include "plansetdialog.h"
#include "finishesdialog.h"
#include "paintpanel.h"
#include "floorcopydialog.h"

#include "autosave.h"
#include "commands.h"
#include "document.h"
#include "elevationsdialog.h"
#include "sectionview.h"
#include "interiorview.h"
#include "wallframingview.h"
#include "plumbingdiagramview.h"
#include "trussorderdialog.h"
#include "takeoffdialogs.h"
#include "dxfexport.h"
#include "materialsdialog.h"
#include "pdfexport.h"
#include "planscene.h"
#include "planview.h"
#include "fixtures.h"
#include "roof.h"
#include "bonusroom.h"
#include "detailsdialog.h"
#include "commandpalette.h"
#include "plandims.h"
#include "templates.h"
#include "presets.h"
#include "foundation.h"
#include "newprojectdialog.h"
#include "terrain.h"
#include "planimport.h"
#include "sketchimport.h"
#include "trace.h"
#include "site.h"
#include "stepbar.h"
#include "propertiespanel.h"
#include "view3d.h"
#include "theme.h"

#include <QAction>
#include <map>
#include <QUndoView>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QDockWidget>
#include <QInputDialog>
#include <QLineEdit>
#include <QSettings>
#include <numbers>
#include <QSignalBlocker>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeySequence>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QSplitter>
#include <QStatusBar>
#include <QTimer>
#include <QColorDialog>
#include <QShortcut>
#include <QMenu>
#include <QPixmap>
#include <QIcon>
#include "icons.h"
#include <QHBoxLayout>
#include <QTextBrowser>
#include <QTabWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QStyle>
#include <QTreeWidget>
#include <QRegularExpression>
#include <QToolBar>
#include <QResizeEvent>
#include <QWidgetAction>
#include <QToolButton>
#include <QUndoStack>

using namespace hewn;

// Product catalogs the user added, loaded at start.
static QString catalogFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/catalogs");
}

static void loadSavedCatalogs()
{
    const QDir dir(catalogFolder());
    for (const QString &name : dir.entryList({QStringLiteral("*.json")}, QDir::Files)) {
        QFile f(dir.filePath(name));
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QJsonDocument json = QJsonDocument::fromJson(f.readAll());
        addCatalogProducts(json.isArray() ? json.array() : json.object().value("products").toArray());
    }
}

#ifndef HEWN_VERSION
#define HEWN_VERSION "dev"
#endif
#ifndef HEWN_COMMIT
#define HEWN_COMMIT ""
#endif
#ifndef HEWN_COMMIT_DATE
#define HEWN_COMMIT_DATE ""
#endif
#ifndef HEWN_RUN
#define HEWN_RUN ""
#endif

// "v0.1.0 · build 57 · ff794eb · 2026-12-12"
QString buildVersionText()
{
    QStringList parts{QStringLiteral("v%1").arg(QStringLiteral(HEWN_VERSION))};
    if (const QString run = QStringLiteral(HEWN_RUN); !run.isEmpty())
        parts << QObject::tr("build %1").arg(run);
    if (const QString c = QStringLiteral(HEWN_COMMIT); !c.isEmpty())
        parts << c;
    if (const QString d = QStringLiteral(HEWN_COMMIT_DATE); !d.isEmpty())
        parts << d;
    return parts.join(QStringLiteral(" \u00b7 "));
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setDarkPlan(QSettings().value(QStringLiteral("darkPlan"), true).toBool());
    loadSavedCatalogs();
    m_doc = new Document(this);
    m_autosave = new Autosave(m_doc, this);
    m_scene = new PlanScene(this);
    m_view = new PlanView(m_doc, m_scene, this);
    m_view3d = new View3D(m_doc, this);
    // Plan and 3D side by side; the 3D side starts hidden.
    m_split = new QSplitter(Qt::Horizontal, this);
    m_split->addWidget(m_view);
    // The 3D side: a bar of view toggles above the 3D view.
    m_view3dPane = new QWidget(this);
    auto *paneLayout = new QVBoxLayout(m_view3dPane);
    paneLayout->setContentsMargins(0, 0, 0, 0);
    paneLayout->setSpacing(0);
    m_view3dBar = new QToolBar(tr("3D view"), m_view3dPane);
    m_view3dBar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_view3dBar->setObjectName(QStringLiteral("view3dBar"));
    paneLayout->addWidget(m_view3dBar);
    paneLayout->addWidget(m_view3d, 1);
    m_split->addWidget(m_view3dPane);
    m_split->setStretchFactor(0, 1);
    m_split->setStretchFactor(1, 1);
    createViewTabs();

    m_hint = new QLabel(this);
    m_cursorInfo = new QLabel(this);
    m_totals = new QLabel(this);
    m_cursorInfo->setContentsMargins(0, 0, 12, 0);
    m_totals->setContentsMargins(12, 0, 4, 0);
    statusBar()->addWidget(m_hint, 1);
    statusBar()->addPermanentWidget(m_cursorInfo);
    statusBar()->addPermanentWidget(m_totals);

    connect(m_view, &PlanView::hintChanged, m_hint, &QLabel::setText);
    connect(m_view, &PlanView::contextMenuRequested, this, &MainWindow::showPlanMenu);
    connect(m_view, &PlanView::cursorInfo, m_cursorInfo, &QLabel::setText);
    connect(m_doc, &Document::changed, this, &MainWindow::refresh);
    connect(m_doc->undoStack(), &QUndoStack::cleanChanged, this, &MainWindow::updateTitle);

    createActions();
    // Dark or light plan, always in reach, and which build this is.
    auto *darkButton = new QToolButton(this);
    darkButton->setDefaultAction(m_darkAction);
    darkButton->setAutoRaise(true);
    statusBar()->addPermanentWidget(darkButton);
    auto *version = new QLabel(buildVersionText(), this);
    version->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;").arg(theme().mutedText.name()));
    version->setContentsMargins(8, 0, 6, 0);
    version->setToolTip(tr("HewnHome version, build number and commit"));
    statusBar()->addPermanentWidget(version);
    createLayersPanel();
    createFixturePanel();
    createStepBar();
    createFloorControls();  // on the step bar's row, where there is room
    createSnapControls();
    createToolbarMenus();
    addJobMenu(this, m_doc);  // energy, bid, change orders, job folder
    createDraftingTools();
    createPlanAssistTools();
    createSplitJoinTools();
    createEaseTools();
    setMetric(QSettings().value(QStringLiteral("metric"), false).toBool(), false);
    refresh();
    m_view->setTool(Tool::Room);
    resize(1280, 820);
}

void MainWindow::createActions()
{
    // ---- File
    QMenu *file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&New project…"), QKeySequence::New, this, [this] { newProject(); })
        ->setToolTip(tr("Start a house plan or a pole barn: pick a starting point, size, floors and foundation"));
    file->addAction(tr("New &blank plan"), this, &MainWindow::newPlan);
    file->addAction(tr("New house from a &brief…"), this, &MainWindow::newFromBrief)
        ->setToolTip(tr("Size, floors, bedrooms, baths and garage in; a whole first plan out"));
    file->addAction(tr("New from &template…"), this, &MainWindow::newFromTemplate)
        ->setToolTip(tr("Start from a finished ranch, two-story, garage or backyard cottage"));
    file->addAction(tr("New plan from a p&icture…"), this, &MainWindow::importFloorPlanPicture)
        ->setToolTip(tr("Turn a floor plan picture, scan or PDF into walls, doors, windows and rooms you can edit"));
    // Pole barns (post-frame) are their own kind of project: starting one closes the house plan.
    file->addAction(tr("New &pole barn"), this, [this] { switchProjectType(true); })
        ->setToolTip(tr("Close this house plan and start a post-frame building: posts, girts, trusses, purlins and steel, with its own plans, 3D and materials"));
    file->addAction(tr("&Open…"), QKeySequence::Open, this, &MainWindow::open);
    file->addAction(tr("&Save"), QKeySequence::Save, this, &MainWindow::save);
    file->addAction(tr("Save &as…"), QKeySequence::SaveAs, this, &MainWindow::saveAs);
    file->addSeparator();
    QAction *pdf = file->addAction(tr("&Export plan as PDF…"), this, &MainWindow::exportPdf);
    pdf->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_P));
    QAction *materials = file->addAction(tr("&Materials and costs…"), this, [this] {
        MaterialsDialog dialog(m_doc, displayName(), this);
        dialog.exec();
    });
    materials->setToolTip(tr("Materials list and cost estimate for this plan"));
    file->addAction(tr("&Truss order…"), this, [this] {
        TrussOrderDialog dialog(m_doc->project(), displayName(), this);
        dialog.exec();
    })->setToolTip(tr("Every truss on the roof by mark, with spans, pitches, heels and overhangs, to send the truss maker"));
    file->addAction(tr("Stud packs and c&ut lists…"), this, [this] {
        StudPacksDialog dialog(m_doc->project(), displayName(), this);
        dialog.exec();
    })->setToolTip(tr("Each wall's framing as a pack with its cut list, panels for a panel shop, and the stock to order"));
    file->addAction(tr("Takeoff by &phase…"), this, [this] {
        PhasedTakeoffDialog dialog(m_doc, displayName(), this);
        dialog.exec();
    })->setToolTip(tr("Materials and costs by phase (foundation, framing, dry-in, finish), with a draw schedule"));
    file->addAction(tr("Export p&lot plan…"), this, [this] {
        if (sitePlan(m_doc->project()).empty()) {
            showBanner(tr("Draw the first floor's exterior walls first."), false, tr("Plot plan"));
            return;
        }
        QString path = QFileDialog::getSaveFileName(this, tr("Export plot plan"),
                                                    QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) +
                                                        QLatin1Char('/') + displayName() + tr(" plot plan.pdf"),
                                                    tr("PDF (*.pdf)"));
        if (path.isEmpty())
            return;
        if (!path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
            path += QStringLiteral(".pdf");
        // One sheet: the site plan, with the plan set's paper and title block.
        Project sheet = m_doc->project();
        sheet.site.placed = true;
        sheet.planSet.sheets = {PlanSheet{SheetKind::Site, 0, true, -1, QString()}};
        QString error;
        if (!::exportPlanSet(m_scene, sheet, displayName(), path, &error))
            QMessageBox::warning(this, tr("Could not export plot plan"), error);
        else
            statusBar()->showMessage(tr("Saved %1").arg(QFileInfo(path).fileName()), 5000);
        m_scene->rebuild(m_doc->project());
    })->setToolTip(tr("The plot plan on its own sheet for a permit: lot lines, setbacks, easements, the house and its distances"));
    file->addAction(tr("Project &information…"), this, [this] { editProjectInfo(m_doc, this); })
        ->setToolTip(tr("Owner, address, permits, code and design loads, team and revisions: shown on the cover and in the title block"));
    QAction *planSet = file->addAction(tr("Plan &set"), this, &MainWindow::exportPlanSet);
    planSet->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P));
    planSet->setToolTip(tr("The plan set, sheet by sheet at paper size: page through it, move and resize the drawings, edit the title block and notes, "
                           "add, remove and reorder sheets, and export exactly what is shown as one PDF"));
    file->addAction(tr("Plan set se&ttings…"), this, [this] {
        if (LayoutTab *tab = planSetTab())
            tab->editPlanSetSettings();
    })->setToolTip(tr("Paper, title block, general notes, and which sheets go in the plan set, in what order and at what scale"));
    QAction *send = file->addAction(tr("Send to plan set…"), this, &MainWindow::sendToPlanSet);
    send->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L));
    send->setToolTip(tr("Put the drawing you are looking at (or any other: a plan, the 3D view, an elevation, a section, a schedule, "
                        "a detail, the materials list) on a sheet of the plan set, new or existing"));
    file->addAction(tr("Export for &CAD (DXF)…"), this, [this] {
        QSettings settings;
        const QString dir = settings.value("exportDir", QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).toString();
        const QString path = QFileDialog::getSaveFileName(this, tr("Export for CAD"), dir + QLatin1Char('/') + displayName() + QStringLiteral(".dxf"),
                                                          tr("AutoCAD DXF (*.dxf)"));
        if (path.isEmpty())
            return;
        settings.setValue("exportDir", QFileInfo(path).absolutePath());
        QString error;
        if (!exportPlanDxf(m_scene, m_doc->project(), path, &error)) {
            QMessageBox::warning(this, tr("Export for CAD"), error);
            return;
        }
        statusBar()->showMessage(tr("Saved %1. AutoCAD opens it and can save it as DWG.").arg(QFileInfo(path).fileName()), 10000);
    })->setToolTip(tr("Floor plans for AutoCAD, DraftSight, LibreCAD and other CAD programs, on standard layers"));
    file->addSeparator();
    file->addAction(tr("Add product &catalog…"), this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Add product catalog"),
                                                          QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                                          tr("Product catalog (*.json)"));
        if (path.isEmpty())
            return;
        QFile f(path);
        const QJsonDocument json = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()) : QJsonDocument();
        const QJsonArray products = json.isArray() ? json.array() : json.object().value("products").toArray();
        QString error;
        const int added = addCatalogProducts(products, &error);
        if (added == 0) {
            QMessageBox::warning(this, tr("Add product catalog"),
                                 tr("No products were found in that file. %1").arg(error));
            return;
        }
        // Keep a copy so it loads every time.
        QDir().mkpath(catalogFolder());
        QFile::remove(catalogFolder() + QLatin1Char('/') + QFileInfo(path).fileName());
        QFile::copy(path, catalogFolder() + QLatin1Char('/') + QFileInfo(path).fileName());
        statusBar()->showMessage(tr("Added %n product(s). Pick them in Finishes…", nullptr, added), 8000);
    })->setToolTip(tr("Load siding and roofing products from a JSON catalog file: names, sizes, coverage, prices and colours"));
    file->addSeparator();
    file->addAction(tr("&Quit"), QKeySequence::Quit, qApp, &QApplication::closeAllWindows);

    // ---- Edit
    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    QAction *palette = edit->addAction(tr("Find a command…"), QKeySequence(Qt::CTRL | Qt::Key_K), this, [this] {
        CommandPalette dialog(menuBar(), findChildren<QAction *>(), this);
        dialog.exec();
    });
    palette->setToolTip(tr("Type part of any command's name and press Return"));
    edit->addSeparator();
    QAction *undo = m_doc->undoStack()->createUndoAction(this, tr("&Undo"));
    undo->setShortcut(QKeySequence::Undo);
    QAction *redo = m_doc->undoStack()->createRedoAction(this, tr("&Redo"));
    redo->setShortcut(QKeySequence::Redo);
    edit->addAction(undo);
    edit->addAction(redo);
    edit->addSeparator();
    QAction *del = edit->addAction(tr("&Delete"), m_view, &PlanView::deleteSelection);
    del->setShortcut(QKeySequence::Delete);
    edit->addAction(tr("Select &all"), QKeySequence::SelectAll, this, [this] {
        for (QGraphicsItem *item : m_scene->items())
            if (item->flags() & QGraphicsItem::ItemIsSelectable)
                item->setSelected(true);
    });
    {
        QAction *similar = edit->addAction(tr("Select similar"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A), this, [this] {
            m_view->selectSimilar();
        });
        similar->setToolTip(tr("Add everything on this floor like what is selected: walls of the same type and thickness, "
                               "doors and windows of the same style and size, cabinets of the same kind and width, rooms of the same type"));
    }
    edit->addSeparator();
    edit->addAction(tr("&Copy"), QKeySequence::Copy, m_view, &PlanView::copySelection);
    edit->addAction(tr("&Paste"), QKeySequence::Paste, m_view, &PlanView::paste);
    edit->addAction(tr("D&uplicate"), QKeySequence(Qt::CTRL | Qt::Key_D), m_view, &PlanView::duplicateSelection);
    edit->addSeparator();
    {
        QAction *mv = edit->addAction(tr("Move point to point"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_M), this,
                                      [this] { m_view->startPointToPoint(false); });
        mv->setToolTip(tr("Pick a base point, then where it goes: the selection moves exactly that far"));
        edit->addAction(tr("Copy point to point"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_C), this,
                        [this] { m_view->startPointToPoint(true); });
    }
    {
        QAction *centre = edit->addAction(tr("Center between walls"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C), this,
                                          [this] { m_view->centreSelectionBetweenWalls(); });
        centre->setToolTip(tr("Slide the selected door, window or cabinet to the middle of its wall, between the walls on either side; "
                              "or slide the selected walls to the middle of the space between the walls on either side"));
        QAction *faces = edit->addAction(tr("Line up wall faces…"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_L), this,
                                         [this] { m_view->lineUpWallFaces(); });
        faces->setToolTip(tr("Two walls that run the same way: move the thinner one so a face is flush with the other's, "
                             "such as a 2x4 flush with the inside of a 2x6"));
        QAction *match = edit->addAction(tr("Match properties"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Y), this,
                                         [this] { m_view->setTool(Tool::MatchProperties); });
        match->setToolTip(tr("Eyedropper: click a wall, door or window, then click others to give them its type, thickness, "
                             "height and held face, or its style and size. Alt-click picks something else to copy; Esc stops."));
    }
    {
        QMenu *align = edit->addMenu(tr("Align and space"));
        align->setToolTipsVisible(true);
        struct A {
            QString text;
            AlignEdge edge;
        };
        for (const A &a : std::vector<A>{{tr("Align left edges"), AlignEdge::Left},
                                         {tr("Align centres, left to right"), AlignEdge::CentreX},
                                         {tr("Align right edges"), AlignEdge::Right},
                                         {tr("Align top edges"), AlignEdge::Top},
                                         {tr("Align centres, top to bottom"), AlignEdge::CentreY},
                                         {tr("Align bottom edges"), AlignEdge::Bottom}}) {
            const AlignEdge e = a.edge;
            align->addAction(a.text, this, [this, e] { m_view->alignSelection(e); });
            if (e == AlignEdge::Right)
                align->addSeparator();
        }
        align->addSeparator();
        align->addAction(tr("Space evenly left to right"), this, [this] { m_view->distributeSelection(true); })
            ->setToolTip(tr("Equal gaps between three or more things; the outer two stay put"));
        align->addAction(tr("Space evenly top to bottom"), this, [this] { m_view->distributeSelection(false); });
        align->addAction(tr("Space apart left to right…"), this, [this] { m_view->spaceSelection(true); })
            ->setToolTip(tr("A gap you type between each, starting from the leftmost"));
        align->addAction(tr("Space apart top to bottom…"), this, [this] { m_view->spaceSelection(false); });
        QAction *offset = edit->addAction(tr("Offset wall…"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_O), this,
                                          [this] { m_view->offsetSelectedWall(); });
        offset->setToolTip(tr("A parallel copy of the selected wall a set distance away, such as a 3' 6\" hall"));
    }
    edit->addAction(tr("Mirror left to right"), this, [this] { m_view->mirrorSelection(true); });
    edit->addAction(tr("Mirror top to bottom"), this, [this] { m_view->mirrorSelection(false); });
    edit->addAction(tr("Rotate 90° clockwise"), QKeySequence(Qt::CTRL | Qt::Key_R), this, [this] { m_view->rotateSelection(true); });
    edit->addAction(tr("Rotate 90° counterclockwise"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R), this, [this] { m_view->rotateSelection(false); });

    // ---- Tools: one button per kind of thing, with its versions on the bar below.
    auto *tools = new QActionGroup(this);
    QToolBar *bar = m_toolsBar = addToolBar(tr("Tools"));
    bar->setObjectName(QStringLiteral("toolsBar"));
    bar->setMovable(false);
    bar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    QMenu *toolMenu = menuBar()->addMenu(tr("&Draw"));
    toolMenu->setToolTipsVisible(true);

    // A main tool: checked while any of `owns` is the active tool.
    auto mainTool = [&](const QString &label, const QString &tip, std::function<void()> pick, std::vector<Tool> owns) {
        QAction *a = tools->addAction(label);
        a->setCheckable(true);
        a->setToolTip(tip);
        connect(a, &QAction::triggered, this, pick);
        connect(m_view, &PlanView::toolChanged, a, [a, owns](Tool now) {
            a->setChecked(std::find(owns.begin(), owns.end(), now) != owns.end());
        });
        bar->addAction(a);
        return a;
    };
    // A version of a tool, for the options bar and the Draw menu.
    auto option = [this](QActionGroup *group, const QString &label, const QString &tip, QKeySequence key,
                         std::function<void()> pick) {
        QAction *a = group->addAction(label);
        a->setCheckable(true);
        a->setToolTip(tip);
        if (!key.isEmpty()) {
            a->setShortcut(key);
            a->setShortcutContext(Qt::WindowShortcut);
            addAction(a);  // keeps the shortcut working when the action is not on a bar
        }
        connect(a, &QAction::triggered, this, pick);
        return a;
    };

    // Select
    QAction *selectTool = mainTool(tr("Select"), tr("Pick, move and change things (V, or tap Space)"),
                                   [this] { m_view->setTool(Tool::Select); }, {Tool::Select});
    selectTool->setShortcut(QKeySequence(Qt::Key_V));
    toolMenu->addAction(selectTool);
    toolMenu->addSeparator();

    // Walls: one tool, several wall types.
    auto *wallTypes = new QActionGroup(this);
    QMenu *wallMenu = toolMenu->addMenu(tr("Wall"));
    for (int i = 0; i < int(PlanView::wallTypes().size()); ++i) {
        const auto &type = PlanView::wallTypes()[size_t(i)];
        const QKeySequence key = i == 0 ? QKeySequence(Qt::Key_W) : i == 2 ? QKeySequence(Qt::Key_I) : QKeySequence();
        QAction *a = option(wallTypes, type.name,
                            type.divider ? tr("An invisible wall that splits an open space, like a kitchen open to the living room, into two rooms. "
                                              "Dashed on the plan; never built, priced or shown in 3D. Hide the Room dividers layer to leave them off prints.")
                            : type.kind == WallKind::Exterior ? tr("Exterior wall with sheathing and siding") : tr("Interior wall, drywall both sides"),
                            key, [this, i] { m_view->setWallType(i); });
        a->setChecked(i == 0);
        static const char *wallIcons[] = {"wall-ext", "wall-ext4", "wall-int", "wall-plumb", "wall-half", "wall-divider"};
        static const char *wallShort[] = {QT_TR_NOOP("Exterior 2x6"), QT_TR_NOOP("Exterior 2x4"), QT_TR_NOOP("Interior"),
                                          QT_TR_NOOP("Plumbing 2x6"), QT_TR_NOOP("Half wall"), QT_TR_NOOP("Divider")};
        if (i < 6) {
            a->setIcon(toolIcon(QLatin1String(wallIcons[i])));
            a->setIconText(tr(wallShort[i]));
        }
        if (i == 0) a->setProperty("hotkey", QStringLiteral("W"));
        if (i == 2) a->setProperty("hotkey", QStringLiteral("I"));
        wallMenu->addAction(a);
    }
    m_options[Tool::Wall] = wallTypes->actions();
    // Straight walls, or curves by three points or from a centre (planviewcurves.cpp).
    {
        auto *shapes = new QActionGroup(this);
        wallMenu->addSeparator();
        const std::tuple<PlanView::WallShape, QString, QString> kinds[] = {
            {PlanView::WallShape::Straight, tr("Straight"), tr("Straight walls, click to click; type a length and angle like 12' < 45")},
            {PlanView::WallShape::Arc, tr("Curve"), tr("A curved wall: click its two ends, then a point on the curve (or type a radius)")},
            {PlanView::WallShape::ArcFromCentre, tr("Curve from centre"),
             tr("A curved wall: click the centre, then where it starts (or type the radius), then where it ends (or type the turn, like 90)")},
        };
        m_options[Tool::Wall].push_back(nullptr);
        for (const auto &[shape, label, tip] : kinds) {
            QAction *a = option(shapes, label, tip, QKeySequence(), [this, shape = shape] { m_view->setWallShape(shape); });
            a->setChecked(shape == PlanView::WallShape::Straight);
            a->setIcon(toolIcon(shape == PlanView::WallShape::Straight ? QStringLiteral("wallshape-straight")
                                : shape == PlanView::WallShape::Arc  ? QStringLiteral("wallshape-arc")
                                                                     : QStringLiteral("wallshape-centre")));
            if (shape == PlanView::WallShape::ArcFromCentre)
                a->setIconText(tr("From centre"));
            a->setProperty("iconOnly", true);  // the wall bar is long; the drawings say it, the hover card names it
            wallMenu->addAction(a);
            m_options[Tool::Wall].push_back(a);
        }
    }
    mainTool(tr("Wall"), tr("Draw walls; pick the wall type on the bar below (W exterior, I interior)"),
             [this] { m_view->setWallType(m_view->wallType()); }, {Tool::Wall, Tool::InsideWall});

    // Rooms: rectangle, any shape, or a ready-made room.
    auto *roomKinds = new QActionGroup(this);
    QMenu *roomMenu = toolMenu->addMenu(tr("Room"));
    QAction *rectRoom = option(roomKinds, tr("Rectangle"), tr("Click two corners, or type a size like 12 x 14 (R)"),
                               QKeySequence(Qt::Key_R), [this] { m_view->setTool(Tool::Room); });
    QAction *anyRoom = option(roomKinds, tr("Any shape"), tr("Click each corner of a room of any shape (P)"),
                              QKeySequence(Qt::Key_P), [this] { m_view->setTool(Tool::CustomRoom); });
    QAction *presets = option(roomKinds, tr("Ready-made room"),
                              tr("Bedrooms, baths, kitchen, living and more, with fixtures and furniture (G)"), QKeySequence(Qt::Key_G), [this] {
                                  m_presetDock->show();
                                  const int row = m_presetList->currentRow();
                                  if (row < 0 || !(m_presetList->item(row)->flags() & Qt::ItemIsEnabled))
                                      m_presetList->setCurrentRow(1);
                                  m_view->setRoomPreset(m_presetList->currentItem()->data(Qt::UserRole).toInt());
                              });
    QAction *closetRoom = option(roomKinds, tr("Closet"),
                                 tr("Click two corners for a closet with walls, a door, and a shelf and rod sized to the space: a reach-in under 4' 6\" deep, a walk-in deeper"),
                                 QKeySequence(), [this] { m_view->startClosetTool(); });
    closetRoom->setObjectName(QStringLiteral("closetTool"));
    closetRoom->setIcon(toolIcon(QStringLiteral("room-closet")));
    rectRoom->setChecked(true);
    rectRoom->setIcon(toolIcon(QStringLiteral("room-rect")));
    anyRoom->setIcon(toolIcon(QStringLiteral("room-any")));
    presets->setIcon(toolIcon(QStringLiteral("room-preset")));
    presets->setIconText(tr("Ready-made"));
    QAction *buildWalls = new QAction(tr("Build walls around rooms"), this);
    buildWalls->setCheckable(true);
    buildWalls->setChecked(m_view->buildWallsForRooms());
    buildWalls->setToolTip(tr("When on, drawing a room also builds the walls around it"));
    buildWalls->setIcon(toolIcon(QStringLiteral("room-walls")));
    buildWalls->setIconText(tr("Build walls"));
    connect(buildWalls, &QAction::toggled, m_view, &PlanView::setBuildWallsForRooms);
    for (QAction *a : {rectRoom, anyRoom, presets, closetRoom})
        roomMenu->addAction(a);
    roomMenu->addSeparator();
    roomMenu->addAction(buildWalls);
    m_options[Tool::Room] = {rectRoom, anyRoom, presets, closetRoom, nullptr, buildWalls};
    m_options[Tool::CustomRoom] = m_options[Tool::Room];
    m_options[Tool::Preset] = m_options[Tool::Room];
    connect(m_view, &PlanView::toolChanged, this, [this, rectRoom, anyRoom, presets, closetRoom](Tool now) {
        if (now == Tool::Room) (m_view->closetTool() ? closetRoom : rectRoom)->setChecked(true);
        if (now == Tool::CustomRoom) anyRoom->setChecked(true);
        if (now == Tool::Preset) presets->setChecked(true);
    });
    QAction *roomTool = mainTool(tr("Room"), tr("Draw rooms; walls go up around them (R). Other shapes and ready-made rooms are on the bar below."),
             [this, roomKinds] {
                 if (QAction *a = roomKinds->checkedAction()) a->trigger();
                 else m_view->setTool(Tool::Room);
             },
             {Tool::Room, Tool::CustomRoom, Tool::Preset});

    // Doors and windows: each tool with its styles.
    auto *doorStyles = new QActionGroup(this);
    QMenu *doorMenu = toolMenu->addMenu(tr("Door"));
    // Icon and short name for each style, in enum order.
    static const char *doorIcons[] = {"door-hinged", "door-double",   "door-sliding",  "door-pocket",      "door-bifold",
                                      "door-garage", "door-cased",    "door-passthrough", "door-niche",    "door-barn",
                                      "door-doublebarn", "door-dutch", "door-entry",    "door-multislide", "door-folding",
                                      "door-doublepocket"};
    static const char *doorShort[] = {QT_TR_NOOP("Hinged"),   QT_TR_NOOP("Double"),      QT_TR_NOOP("Sliding"),
                                      QT_TR_NOOP("Pocket"),   QT_TR_NOOP("Bifold"),      QT_TR_NOOP("Garage"),
                                      QT_TR_NOOP("Cased"),    QT_TR_NOOP("Pass-through"), QT_TR_NOOP("Niche"),
                                      QT_TR_NOOP("Barn"),     QT_TR_NOOP("Double barn"), QT_TR_NOOP("Dutch"),
                                      QT_TR_NOOP("Entry"),    QT_TR_NOOP("Multi-slide"), QT_TR_NOOP("Folding"),
                                      QT_TR_NOOP("Double pocket")};
    static_assert(std::size(doorIcons) == size_t(kLastDoorStyle) + 1 && std::size(doorShort) == std::size(doorIcons));
    std::map<DoorStyle, QAction *> doorActions;
    for (DoorStyle st : doorStyleOrder()) {
        const int i = int(st);
        QAction *a = option(doorStyles, doorStyleName(st),
                            isDoorless(st) ? tr("%1, %2 wide: one click in a wall").arg(doorStyleName(st), units::formatLength(typicalWidth(st), units::System::Imperial))
                                           : tr("%1 door, %2 wide").arg(doorStyleName(st), units::formatLength(typicalWidth(st), units::System::Imperial)),
                            st == DoorStyle::Hinged ? QKeySequence(Qt::Key_D) : QKeySequence(), [this, st] { m_view->setDoorStyle(st); });
        a->setChecked(st == DoorStyle::Hinged);
        a->setIcon(toolIcon(QLatin1String(doorIcons[i])));
        a->setIconText(tr(doorShort[i]));
        doorMenu->addAction(a);
        doorActions[st] = a;
    }
    m_options[Tool::Door] = doorStyles->actions();
    mainTool(tr("Door"), tr("Put doors in walls; pick the style on the bar below (D)"),
             [this] { m_view->setDoorStyle(m_view->doorStyle()); }, {Tool::Door});

    auto *windowStyles = new QActionGroup(this);
    QMenu *windowMenu = toolMenu->addMenu(tr("Window"));
    static const char *windowIcons[] = {"window-fixed", "window-sliding", "window-casement", "window-doublehung", "window-awning",
                                        "window-hopper", "window-singlehung", "window-archtop", "window-round"};
    static const char *windowShort[] = {QT_TR_NOOP("Fixed"),  QT_TR_NOOP("Sliding"),     QT_TR_NOOP("Casement"),
                                        QT_TR_NOOP("Double hung"), QT_TR_NOOP("Awning"), QT_TR_NOOP("Hopper"),
                                        QT_TR_NOOP("Single hung"), QT_TR_NOOP("Arch top"), QT_TR_NOOP("Round")};
    static_assert(std::size(windowIcons) == size_t(kLastWindowStyle) + 1 && std::size(windowShort) == std::size(windowIcons));
    std::map<WindowStyle, QAction *> windowActions;
    for (WindowStyle st : windowStyleOrder()) {
        const int i = int(st);
        QAction *a = option(windowStyles, windowStyleName(st),
                            tr("%1 window, %2 wide").arg(windowStyleName(st), units::formatLength(typicalWidth(st), units::System::Imperial)),
                            st == WindowStyle::Fixed ? QKeySequence(Qt::Key_N) : QKeySequence(), [this, st] { m_view->setWindowStyle(st); });
        a->setChecked(st == m_view->windowStyle());
        a->setIcon(toolIcon(QLatin1String(windowIcons[i])));
        a->setIconText(tr(windowShort[i]));
        windowMenu->addAction(a);
        windowActions[st] = a;
    }
    m_options[Tool::Window] = windowStyles->actions();
    // N picks the window tool with the current style, not the first style.
    windowStyles->actions().front()->setShortcut({});
    QAction *windowTool = mainTool(tr("Window"), tr("Put windows in walls; pick the style on the bar below (N)"),
                                   [this] { m_view->setWindowStyle(m_view->windowStyle()); }, {Tool::Window});
    windowTool->setShortcut(QKeySequence(Qt::Key_N));
    doorStyles->actions().front()->setShortcut({});
    QAction *doorTool = tools->actions().at(tools->actions().size() - 2);
    doorTool->setShortcut(QKeySequence(Qt::Key_D));
    for (QAction *a : wallTypes->actions())
        a->setShortcut({});
    QAction *wallTool = tools->actions().at(1);
    wallTool->setShortcut(QKeySequence(Qt::Key_W));
    QAction *insideKey = new QAction(this);
    insideKey->setShortcut(QKeySequence(Qt::Key_I));
    connect(insideKey, &QAction::triggered, this, [this] { m_view->setWallType(2); });
    addAction(insideKey);
    connect(m_view, &PlanView::toolChanged, this, [this, wallTypes, doorActions, windowActions](Tool) {
        wallTypes->actions().at(m_view->wallType())->setChecked(true);
        doorActions.at(m_view->doorStyle())->setChecked(true);
        windowActions.at(m_view->windowStyle())->setChecked(true);
    });

    QAction *stairs = mainTool(tr("Stairs"), tr("Click the bottom step, then the way up; risers fit the floor height (S)"),
                               [this] { m_view->setTool(Tool::Stairs); }, {Tool::Stairs});
    stairs->setShortcut(QKeySequence(Qt::Key_S));
    {
        auto *shapes = new QActionGroup(this);
        struct Kind {
            StairShape shape;
            QString label;
            const char *icon;
        };
        const Kind kinds[] = {
            {StairShape::Straight, tr("Straight"), "stair-straight"}, {StairShape::StraightLanding, tr("Straight + landing"), "stair-landing"},
            {StairShape::LTurnLeft, tr("L left"), "stair-l"},         {StairShape::LTurnRight, tr("L right"), "stair-l-r"},
            {StairShape::WinderLeft, tr("Winder left"), "stair-winder"}, {StairShape::WinderRight, tr("Winder right"), "stair-winder-r"},
            {StairShape::UTurnLeft, tr("U left"), "stair-u"},         {StairShape::UTurnRight, tr("U right"), "stair-u-r"}};
        for (const Kind &k : kinds) {
            QAction *a = option(shapes, k.label, shapeName(k.shape), QKeySequence(), [this, shape = k.shape] {
                m_view->setStairShape(shape);
                m_view->setTool(Tool::Stairs);
            });
            a->setChecked(k.shape == StairShape::Straight);
            a->setIcon(toolIcon(QLatin1String(k.icon)));
            if (k.shape == StairShape::StraightLanding)
                a->setIconText(tr("Landing"));
        }
        m_options[Tool::Stairs] = shapes->actions();
    }
    QAction *fixtures = mainTool(tr("Cabinets"), tr("Kitchen cabinets, appliances, bath and laundry fixtures, outlets, switches and lights (F)"),
                                 [this] {
                                     m_fixtureDock->show();
                                     m_view->setFixtureKind(m_view->fixtureKind());
                                 },
                                 {Tool::Fixture});
    fixtures->setShortcut(QKeySequence(Qt::Key_F));
    // Outdoor: decks and porches, patios, sidewalks and driveways.
    auto *outdoorKinds = new QActionGroup(this);
    for (int i = 0; i <= int(kLastOutdoorKind); ++i) {
        const auto k = OutdoorKind(i);
        static const char *tips[] = {QT_TR_NOOP("Wood deck or porch on posts; railings on the open sides"),
                                     QT_TR_NOOP("Concrete patio at grade, 4\" on gravel"),
                                     QT_TR_NOOP("Concrete pavers on sand and gravel"),
                                     QT_TR_NOOP("Concrete sidewalk or path, 4\" with control joints every 5'"),
                                     QT_TR_NOOP("Concrete driveway, 5\" with rebar"),
                                     QT_TR_NOOP("Shed, detached garage or shop: its footprint on the site plan and a simple box in 3D")};
        QAction *a = option(outdoorKinds, outdoorKindName(k), tr(tips[i]), QKeySequence(),
                            [this, k] { m_view->setOutdoor(k, m_view->outdoorAnyShape()); });
        a->setChecked(i == 0);
        static const char *outdoorIcons[] = {"outdoor-deck", "outdoor-patio", "outdoor-pavers", "outdoor-walk", "outdoor-driveway", "outdoor-shed"};
        static const char *outdoorShort[] = {QT_TR_NOOP("Deck"), QT_TR_NOOP("Patio"), QT_TR_NOOP("Pavers"),
                                             QT_TR_NOOP("Sidewalk"), QT_TR_NOOP("Driveway"), QT_TR_NOOP("Shed")};
        if (i < 6) {
            a->setIcon(toolIcon(QLatin1String(outdoorIcons[i])));
            a->setIconText(tr(outdoorShort[i]));
        }
    }
    auto *outdoorShapes = new QActionGroup(this);
    QAction *outdoorRect = option(outdoorShapes, tr("Rectangle"), tr("Click two corners, or type a size"), QKeySequence(),
                                  [this] { m_view->setOutdoor(m_view->outdoorKind(), false); });
    QAction *outdoorAny = option(outdoorShapes, tr("Any shape"), tr("Click each corner, for angled walks and curved patios"), QKeySequence(),
                                 [this] { m_view->setOutdoor(m_view->outdoorKind(), true); });
    outdoorRect->setChecked(true);
    outdoorRect->setIcon(toolIcon(QStringLiteral("shape-rect")));
    outdoorAny->setIcon(toolIcon(QStringLiteral("shape-any")));
    m_options[Tool::Deck] = outdoorKinds->actions();
    m_options[Tool::Deck] << nullptr << outdoorRect << outdoorAny;
    m_options[Tool::OutdoorShape] = m_options[Tool::Deck];
    connect(m_view, &PlanView::toolChanged, this, [this, outdoorKinds, outdoorRect, outdoorAny](Tool) {
        outdoorKinds->actions().at(int(m_view->outdoorKind()))->setChecked(true);
        (m_view->outdoorAnyShape() ? outdoorAny : outdoorRect)->setChecked(true);
    });
    QAction *deck = mainTool(tr("Outdoor"), tr("Decks and porches, patios, sidewalks and driveways; pick which on the bar below (K)"),
                             [this] { m_view->setOutdoor(m_view->outdoorKind(), m_view->outdoorAnyShape()); },
                             {Tool::Deck, Tool::OutdoorShape});
    deck->setShortcut(QKeySequence(Qt::Key_K));

    // Hand-drawn roof planes, by slope.
    auto *roofPitches = new QActionGroup(this);
    for (int pitch : {2, 3, 4, 6, 8, 10, 12}) {
        QAction *a = option(roofPitches, tr("%1 in 12").arg(pitch),
                            pitch <= 3 ? tr("Low slope, for sheds, porches and lean-tos") : tr("Plane rising %1\" for each foot").arg(pitch),
                            QKeySequence(), [this, pitch] { m_view->setRoofPlanePitch(pitch); });
        a->setChecked(pitch == 4);
        a->setData(pitch);
        a->setIcon(toolIcon(QStringLiteral("pitch-%1").arg(pitch)));
    }
    m_options[Tool::RoofPlane] = roofPitches->actions();
    QAction *roofPlane = mainTool(tr("Roof plane"),
                                  tr("Draw a roof plane by its corners: the first side is the eave it slopes up from. "
                                     "It joins the automatic roof, or makes a roof on its own (O)"),
                                  [this] { m_view->setRoofPlanePitch(m_view->roofPlanePitch()); }, {Tool::RoofPlane});
    roofPlane->setShortcut(QKeySequence(Qt::Key_O));

    // Notes and dimensions share one Annotate tool.
    auto *annotateKinds = new QActionGroup(this);
    QAction *dimension = option(annotateKinds, tr("Dimension"), tr("Measure between any two points and show it on the plan (M)"),
                                QKeySequence(Qt::Key_M), [this] { m_view->setTool(Tool::Dimension); });
    QAction *note = option(annotateKinds, tr("Note"), tr("Write a note on the plan, like \"New 200 A panel\" (T)"),
                           QKeySequence(Qt::Key_T), [this] {
                               m_view->setNoteLeader(false);
                               m_view->setTool(Tool::Note);
                           });
    QAction *leader = option(annotateKinds, tr("Arrow note"),
                             tr("A note with an arrow: click where the arrow points, click where the words go, "
                                "then type. Drag the arrow's tip or the words to move either one later (Shift+T)"),
                             QKeySequence(Qt::SHIFT | Qt::Key_T), [this] {
                                 m_view->setNoteLeader(true);
                                 m_view->setTool(Tool::Note);
                             });
    QAction *point = option(annotateKinds, tr("Reference point"),
                            tr("Place a point to measure to: a mark on a wall, a cabinet's centre line, any spot. "
                               "Dimensions to it follow it when things move (Shift+M)"),
                            QKeySequence(Qt::SHIFT | Qt::Key_M), [this] { m_view->setTool(Tool::Point); });
    QAction *measure = option(annotateKinds, tr("Tape measure"),
                              tr("Measure between two points without adding anything to the plan: the length, how far across "
                                 "and up, and the angle. Snaps like the other tools (Q)"),
                              QKeySequence(Qt::Key_Q), [this] { m_view->setTool(Tool::Measure); });
    measure->setIcon(toolIcon(QStringLiteral("measure")));
    measure->setIconText(tr("Measure"));
    dimension->setChecked(true);
    dimension->setIcon(toolIcon(QStringLiteral("dimension")));
    note->setIcon(toolIcon(QStringLiteral("note")));
    leader->setIcon(toolIcon(QStringLiteral("leader")));
    point->setIcon(toolIcon(QStringLiteral("refpoint")));
    point->setIconText(tr("Point"));
    auto *autoDims = new QAction(tr("Auto exterior dimensions"), this);
    autoDims->setToolTip(tr("Place this floor's outside dimension strings as dimension lines you can move, "
                            "relabel or delete. Click again after changing walls to place them fresh"));
    connect(autoDims, &QAction::triggered, this, [this] { placeExteriorDims(true); });
    autoDims->setIcon(toolIcon(QStringLiteral("autodims")));
    autoDims->setIconText(tr("Auto dimensions"));
    auto *callout = new QAction(tr("Detail callout"), this);
    callout->setToolTip(tr("A bubble pointing to a construction detail, with its number and sheet kept up to date"));
    callout->setIcon(toolIcon(QStringLiteral("callout")));
    connect(callout, &QAction::triggered, this, [this] {
        const Project &p = m_doc->project();
        QStringList ids = detailsOnSheets(p);
        for (const QString &id : drawnDetails())
            if (!ids.contains(id))
                ids << id;
        QStringList items;
        for (const QString &id : ids) {
            const DetailInfo *info = detailInfo(id);
            const DetailRef ref = detailRef(p, id);
            items << QStringLiteral("%1  %2%3").arg(id, info ? info->title : QString(),
                                                    ref.sheet.isEmpty() ? QString() : QStringLiteral("  (%1/%2)").arg(ref.number).arg(ref.sheet));
        }
        bool ok = false;
        const QString pick = QInputDialog::getItem(this, tr("Detail callout"),
                                                   tr("Which detail? Ones not on the plan set yet are added to it."), items, 0, false, &ok);
        if (ok && !pick.isEmpty())
            m_view->startDetailCallout(pick.section(QLatin1Char(' '), 0, 0));
    });
    m_options[Tool::Dimension] = {dimension, note, leader, point, measure, autoDims, callout};
    m_options[Tool::Note] = m_options[Tool::Dimension];
    m_options[Tool::Point] = m_options[Tool::Dimension];
    m_options[Tool::Measure] = m_options[Tool::Dimension];
    connect(m_view, &PlanView::toolChanged, this, [dimension, note, point, measure](Tool now) {
        if (now == Tool::Dimension) dimension->setChecked(true);
        if (now == Tool::Note) note->setChecked(true);
        if (now == Tool::Point) point->setChecked(true);
        if (now == Tool::Measure) measure->setChecked(true);
    });
    QAction *annotateTool = mainTool(tr("Annotate"), tr("Dimensions (M), reference points (Shift+M), notes (T) and the tape measure (Q)"),
             [this, annotateKinds] { annotateKinds->checkedAction()->trigger(); }, {Tool::Dimension, Tool::Note, Tool::Point, Tool::Measure});
    toolMenu->addAction(stairs);
    toolMenu->addAction(fixtures);
    toolMenu->addAction(deck);
    toolMenu->addAction(roofPlane);
    toolMenu->addAction(dimension);
    toolMenu->addAction(note);

    QAction *cameraTool = mainTool(tr("Elevation"),
                                   tr("Elevation camera: click where to stand, then the way to look. From inside the house, "
                                      "everything behind you is cut away (E)"),
                                   [this] { m_view->setTool(Tool::ElevationCamera); }, {Tool::ElevationCamera});
    cameraTool->setShortcut(QKeySequence(Qt::Key_E));
    toolMenu->addAction(cameraTool);
    connect(m_view, &PlanView::elevationRequested, this, [this](Vec2 at, Vec2 look) {
        ElevationCamera camera;
        camera.look = look;
        // Standing outside every wall, the whole house is seen; inside, it is cut at the viewer.
        const Polygon outline = exteriorOutline(m_doc->project(), m_doc->project().activeLevel());
        if (outline.size() >= 3 && containsPoint(outline, at))
            camera.at = at;
        else {
            for (const Wall &w : m_doc->project().walls())
                if (dot(w.start - at, look) < 0 || dot(w.end - at, look) < 0) {
                    camera.at = at;  // walls behind the viewer: cut them away
                    break;
                }
        }
        CameraElevationDialog dialog(m_doc->project(), camera,
                                     tr("Elevation looking %1").arg(PlanView::compassWord(look)), this);
        dialog.exec();
        m_view->setTool(Tool::Select);
    });

    bar->addSeparator();
    QAction *show3d = m_show3d = bar->addAction(tr("3D"));
    show3d->setCheckable(true);
    show3d->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_3));
    show3d->setToolTip(tr("Show the house in 3D beside the plan"));
    connect(show3d, &QAction::toggled, this, [this](bool on) {
        if (m_switchingTabs)
            return;
        // The 3D button moves between the Plan + 3D and Plan tabs.
        const QString now = m_viewTabs->tabData(m_viewTabs->currentIndex()).toString();
        if (on && now != QLatin1String("3d"))
            openViewTab(QStringLiteral("plan3d"));
        else if (!on && now != QLatin1String("plan"))
            openViewTab(QStringLiteral("plan"));
    });

    QAction *roofAction = bar->addAction(tr("Roof…"));
    roofAction->setToolTip(tr("Put a roof on the house and choose its style and slope"));
    connect(roofAction, &QAction::triggered, this, &MainWindow::editRoof);
    QAction *foundationAction = bar->addAction(tr("Foundation…"));
    foundationAction->setToolTip(tr("Slab floor, or a framed floor (joists and subfloor) over a crawlspace or basement, with footing, wall and slab sizes"));
    connect(foundationAction, &QAction::triggered, this, &MainWindow::editFoundation);
    QAction *finishAction = bar->addAction(tr("Finishes…"));
    finishAction->setToolTip(tr("Choose siding, roofing and trim, and their colours"));
    connect(finishAction, &QAction::triggered, this, &MainWindow::editFinishes);
    toolMenu->addSeparator();
    toolMenu->addAction(roofAction);
    toolMenu->addAction(finishAction);
    materials->setIconText(tr("Costs"));
    bar->addAction(materials);

    // Lay the bar out in groups, each tool with an icon and its name under it.
    roofAction->setIconText(tr("Roof"));
    foundationAction->setIconText(tr("Foundation"));
    finishAction->setIconText(tr("Finishes"));
    fixtures->setIconText(tr("Cabinets"));
    QAction *poleBarn = new QAction(tr("Pole Barn"), this);
    poleBarn->setToolTip(tr("Close this house plan and start a pole barn (a window holds one or the other)"));
    connect(poleBarn, &QAction::triggered, this, [this] { switchProjectType(true); });
    roofPlane->setIconText(tr("Roof Plane"));
    const std::vector<std::pair<QAction *, const char *>> icons = {
        {selectTool, "select"}, {wallTool, "wall"},         {roomTool, "room"},         {doorTool, "door"},
        {windowTool, "window"}, {stairs, "stairs"},         {fixtures, "cabinets"},     {roofAction, "roof"},
        {roofPlane, "roofplane"}, {foundationAction, "foundation"}, {deck, "outdoor"}, {annotateTool, "annotate"},
        {finishAction, "finishes"}, {materials, "costs"},  {show3d, "view3d"}, {cameraTool, "camera"}, {poleBarn, "polebarn"}};
    for (const auto &[a, name] : icons)
        a->setIcon(toolIcon(QLatin1String(name)));
    // Tooltips name the hotkey, so the icon alone is enough to learn the tool.
    for (QAction *a : bar->actions())
        if (!a->shortcut().isEmpty() && !a->toolTip().contains(QLatin1Char('(')))
            a->setToolTip(a->toolTip() + QStringLiteral(" (%1)").arg(a->shortcut().toString(QKeySequence::NativeText)));
    bar->clear();
    const std::vector<std::vector<QAction *>> groups = {
        {selectTool},
        {wallTool, roomTool},                     // walls and rooms
        {doorTool, windowTool},                   // openings
        {stairs},                                 // levels
        {fixtures},                               // kitchen and bath
        {roofAction, roofPlane},                  // roof
        {foundationAction, deck},                 // foundation and site
        {annotateTool},                           // dimensions and notes
        {finishAction, materials},                // finishes and costs
        {cameraTool, show3d},                     // views
        {poleBarn}};                              // the Pole Barn section
    for (size_t g = 0; g < groups.size(); ++g) {
        if (g > 0)
            bar->addSeparator();
        for (QAction *a : groups[g])
            bar->addAction(a);
    }
    bar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    bar->setIconSize(QSize(24, 24));

    // The options bar: the active tool's versions, and Snap.
    addToolBarBreak();
    m_optionsBar = addToolBar(tr("Tool options"));
    m_optionsBar->setMovable(false);
    // Each version has its icon with a short name beside it; the full name, what it
    // does and its hotkey are on the hover card.
    m_optionsBar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_optionsBar->setIconSize(QSize(18, 18));
    m_optionsBar->setObjectName(QStringLiteral("optionsBar"));
    m_snapAction = new QAction(tr("Snap"), this);
    m_snapAction->setCheckable(true);
    m_snapAction->setChecked(true);
    m_snapAction->setToolTip(tr("Snap to the grid, wall ends and 15° angles"));
    m_snapAction->setIcon(toolIcon(QStringLiteral("snap")));
    m_snapAction->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_G));
    addAction(m_snapAction);
    connect(m_snapAction, &QAction::toggled, m_view, &PlanView::setSnappingEnabled);
    {
        QMenu *rev = toolMenu->addMenu(tr("Revisions"));
        rev->addAction(tr("New revision…"), this, &MainWindow::newRevision)
            ->setToolTip(tr("Adds the next revision with today's date to the revision table and title block"));
        rev->addAction(tr("Cloud around the selection"), this, [this] { addRevisionCloud(std::nullopt); })
            ->setToolTip(tr("Draws a revision cloud with the current revision's delta around what is selected"));
    }
    toolMenu->addSeparator();
    toolMenu->addAction(m_snapAction);
    toolMenu->addAction(buildWalls);
    connect(m_view, &PlanView::toolChanged, this, &MainWindow::updateOptionsBar);

    // ---- View
    QMenu *view = m_viewMenu = menuBar()->addMenu(tr("&View"));
    view->addAction(tr("Zoom &in"), QKeySequence::ZoomIn, this, [this] { m_view->zoomBy(1.25); });
    view->addAction(tr("Zoom &out"), QKeySequence::ZoomOut, this, [this] { m_view->zoomBy(0.8); });
    QAction *fit = view->addAction(tr("&Fit plan to window"), this, [this] { m_view->zoomToFit(); });
    fit->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_0));
    view->addSeparator();
    m_metric = view->addAction(tr("&Metric units (metres)"));
    m_metric->setCheckable(true);
    m_metric->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_M));
    m_metric->setIconText(tr("Metric"));
    m_metric->setIcon(toolIcon(QStringLiteral("metric")));
    m_metric->setToolTip(tr("Show and type lengths in metres and millimetres, with metric drawing scales"));
    connect(m_metric, &QAction::triggered, this, [this](bool on) { setMetric(on, true); });
    m_wiringAction = view->addAction(tr("Show switch &wiring"));
    m_wiringAction->setCheckable(true);
    m_wiringAction->setToolTip(tr("Dashed arcs from each switch to the lights and fans it turns on"));
    connect(m_wiringAction, &QAction::toggled, this, [this](bool on) {
        m_scene->setShowWiring(on);
        refresh();
    });
    view->addAction(tr("&Present to client…"), this, [this] {
        auto *w = new PresentationWindow(m_doc, this);
        w->showFullScreen();
    })->setToolTip(tr("The house full screen in 3D: switch between outside looks and colours, camera views, a turntable and a walk inside"));
    QAction *dark = m_darkAction = view->addAction(tr("&Dark plan"));
    dark->setCheckable(true);
    dark->setChecked(theme().darkPlan);
    dark->setIcon(toolIcon(QStringLiteral("darkplan")));
    dark->setIconText(tr("Dark plan"));
    dark->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D));
    dark->setToolTip(tr("Draw on a dark background, easier on the eyes. Printing and PDFs stay on white paper."));
    connect(dark, &QAction::toggled, this, &MainWindow::setDarkPlanColours);
    QAction *elevations = view->addAction(tr("&Elevations…"), this, [this] {
        ElevationsDialog dialog(m_doc->project(), displayName(), this);
        dialog.exec();
    });
    elevations->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_E));
    elevations->setToolTip(tr("Front, back and side views of the house"));
    QAction *sections = view->addAction(tr("&Sections…"), this, [this] {
        SectionsDialog dialog(m_doc->project(), displayName(), this);
        dialog.exec();
    });
    sections->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E));
    sections->setToolTip(tr("A cut through the house, and a wall from footing to roof"));
    // Dimension strings around the plan, each tier on or off.
    QMenu *strings = view->addMenu(tr("Plan &dimensions"));
    struct DimItem {
        QString text;
        bool PlanDimensionSettings::*field;
    };
    for (const DimItem &it : std::vector<DimItem>{{tr("Dimension strings around the outside"), &PlanDimensionSettings::on},
                                                  {tr("Window and door centres"), &PlanDimensionSettings::openings},
                                                  {tr("Corners, jogs and interior walls"), &PlanDimensionSettings::walls},
                                                  {tr("Overall"), &PlanDimensionSettings::overall}}) {
        QAction *a = strings->addAction(it.text);
        a->setCheckable(true);
        const auto field = it.field;
        connect(strings, &QMenu::aboutToShow, a, [this, a, field] { a->setChecked(m_doc->project().planDims.*field); });
        connect(a, &QAction::triggered, this, [this, field, a](bool on) {
            Project before = m_doc->project();
            m_doc->project().planDims.*field = on;
            m_doc->notifyChanged();
            m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Change %1").arg(a->text().toLower()), std::move(before),
                                                         m_doc->project()));
        });
        if (field == &PlanDimensionSettings::on)
            strings->addSeparator();
    }
    // What every automatic dimension measures to: never a wall's centre line.
    strings->addSeparator();
    for (const auto &[text, face, tip] :
         std::vector<std::tuple<QString, DimensionFace, QString>>{
             {tr("Measure to framing (stud faces)"), DimensionFace::Framing,
              tr("Outside of the studs on exterior walls, one stud face on interior walls: the sizes a framer lays out")},
             {tr("Measure to finished faces"), DimensionFace::Finish,
              tr("Outside of the sheathing on exterior walls, drywall face on interior walls")}}) {
        QAction *a = strings->addAction(text);
        a->setCheckable(true);
        a->setToolTip(tip);
        a->setObjectName(face == DimensionFace::Framing ? QStringLiteral("dimFaceFraming") : QStringLiteral("dimFaceFinish"));
        const DimensionFace f = face;
        connect(strings, &QMenu::aboutToShow, a, [this, a, f] { a->setChecked(m_doc->project().planDims.face == f); });
        connect(a, &QAction::triggered, this, [this, f, text] {
            if (m_doc->project().planDims.face == f)
                return;
            Project before = m_doc->project();
            m_doc->project().planDims.face = f;
            m_doc->notifyChanged();
            m_doc->undoStack()->push(new SnapshotCommand(m_doc, text, std::move(before), m_doc->project()));
        });
    }
    strings->setToolTipsVisible(true);
    strings->addSeparator();
    strings->addAction(tr("Place on this floor as dimension lines"), this, [this] { placeExteriorDims(true); })
        ->setToolTip(tr("Turns this floor's outside strings into dimension lines you can move, relabel or delete"));
    QAction *backToAuto = strings->addAction(tr("Back to automatic on this floor"), this, [this] { placeExteriorDims(false); });
    connect(strings, &QMenu::aboutToShow, backToAuto, [this, backToAuto] {
        const Level *l = m_doc->project().level(m_doc->project().activeLevel());
        backToAuto->setEnabled(l && l->placedExteriorDims);
    });
    view->addAction(tr("Construction &details…"), this, [this] {
        DetailsDialog dialog(m_doc, this);
        dialog.exec();
    })->setToolTip(tr("Standard permit details (footings, sills, headers, portal frames, deck ledgers, stairs) drawn for this plan"));
    QAction *pole = view->addAction(tr("Story &pole…"), this, &MainWindow::editStoryPole);
    pole->setToolTip(tr("Every height on the job, from the footing to the ridge, beside the elevations and sections"));
    view->addAction(tr("&Interior elevations…"), this, [this] {
        InteriorElevationsDialog dialog(m_doc->project(), displayName(), this);
        dialog.exec();
    })->setToolTip(tr("Each wall with cabinets, appliances or fixtures, seen from inside the room"));
    view->addAction(tr("&Wall framing elevations…"), this, [this] {
        WallFramingDialog dialog(m_doc->project(), displayName(), 0, this);
        dialog.exec();
    })->setToolTip(tr("Every wall's studs, plates, headers, cripples, backers and fire blocking, with a cut list"));
    view->addAction(tr("&Plumbing riser diagrams…"), this, [this] {
        PlumbingDiagramDialog dialog(m_doc->project(), displayName(), this);
        dialog.exec();
    })->setToolTip(tr("Drain, waste and vent, and hot and cold water isometrics generated from the fixtures, sized with fixture units"));
    view->addAction(tr("Door and window &schedules…"), this, [this] {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Door and window schedules"));
        auto *layout = new QVBoxLayout(&dialog);
        auto *browser = new QTextBrowser(&dialog);
        browser->setHtml(schedulesHtml(m_doc->project(), displayName()).replace(QStringLiteral("</body>"),
                                                                                  scheduleHtml(m_doc->project(), QStringLiteral("order"))
                                                                                      .remove(QRegularExpression(QStringLiteral("</?(html|body)[^>]*>"))) +
                                                                                      QStringLiteral("</body>")));
        layout->addWidget(browser);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
        QPushButton *csv = buttons->addButton(tr("Save as spreadsheet…"), QDialogButtonBox::ActionRole);
        connect(csv, &QPushButton::clicked, &dialog, [this, &dialog] {
            const QString path = QFileDialog::getSaveFileName(&dialog, tr("Save schedules"),
                QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') + displayName() +
                    tr(" schedules.csv"), tr("Spreadsheet (*.csv)"));
            if (path.isEmpty())
                return;
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(schedulesCsv(m_doc->project()).toUtf8()) < 0)
                QMessageBox::warning(&dialog, tr("Save schedules"), tr("The file could not be saved."));
        });
        QPushButton *order = buttons->addButton(tr("Save window and door order…"), QDialogButtonBox::ActionRole);
        order->setToolTip(tr("By supplier, with handing and rough openings, as a spreadsheet to send"));
        connect(order, &QPushButton::clicked, &dialog, [this, &dialog] {
            const QString path = QFileDialog::getSaveFileName(&dialog, tr("Save window and door order"),
                QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') + displayName() +
                    tr(" window and door order.csv"), tr("Spreadsheet (*.csv)"));
            if (path.isEmpty())
                return;
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(openingOrderCsv(m_doc->project()).toUtf8()) < 0)
                QMessageBox::warning(&dialog, tr("Save window and door order"), tr("The file could not be saved."));
        });
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        layout->addWidget(buttons);
        dialog.resize(980, 620);
        dialog.exec();
    })->setToolTip(tr("Every door and window by type and size, with the marks shown on the plan, where it goes, its header and code notes"));

    // ---- 3D: walkthrough, sun and pictures
    view->addSeparator();
    view->addAction(show3d);
    // 3D view modes: the finished house or its framing, and parts to leave off.
    QMenu *view3dMenu = view->addMenu(tr("3D shows"));
    auto *modes = new QActionGroup(this);
    QAction *finished = view3dMenu->addAction(tr("Finished house"));
    QAction *framingView = view3dMenu->addAction(tr("Framing"));
    for (QAction *a : {finished, framingView}) {
        a->setCheckable(true);
        modes->addAction(a);
    }
    finished->setChecked(true);
    finished->setToolTip(tr("The finished house: walls, siding, roof, floors, cabinets and furniture"));
    finished->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_1));
    framingView->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_2));
    framingView->setToolTip(tr("Studs, plates, headers, floor joists, rafters or trusses, on the foundation"));
    view3dMenu->addSeparator();
    QAction *showRoof = view3dMenu->addAction(tr("Roof"));
    QAction *showSiding = view3dMenu->addAction(tr("Siding and trim (off: sheathing)"));
    QAction *showFurniture = view3dMenu->addAction(tr("Cabinets, fixtures and furniture"));
    QAction *showSubfloor = view3dMenu->addAction(tr("Subfloor (off: see the floor joists)"));
    showSubfloor->setIconText(tr("Subfloor"));
    showSubfloor->setToolTip(tr("Show the subfloor over a crawlspace or basement, or take it off to see the joists"));
    for (QAction *a : {showRoof, showSiding, showFurniture, showSubfloor}) {
        a->setCheckable(true);
        a->setChecked(true);
    }
    showRoof->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_R));
    showRoof->setToolTip(tr("Show the roof, or take it off to look inside"));
    showSiding->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_S));
    showSiding->setToolTip(tr("Show siding and trim, or take them off to see the sheathing"));
    showFurniture->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_F));
    showFurniture->setToolTip(tr("Show cabinets, fixtures and furniture"));
    finished->setIconText(tr("Finished"));
    framingView->setIconText(tr("Framing"));
    showSiding->setIconText(tr("Siding"));
    showFurniture->setIconText(tr("Furniture"));
    auto apply3d = [this, show3d, framingView, showRoof, showSiding, showFurniture, showSubfloor] {
        MeshOptions o;
        o.framing = framingView->isChecked();
        o.roof = showRoof->isChecked();
        o.siding = showSiding->isChecked();
        o.furniture = showFurniture->isChecked();
        o.subfloor = showSubfloor->isChecked();
        if (!show3d->isChecked())
            show3d->setChecked(true);
        m_view3d->setMeshOptions(o);
    };
    for (QAction *a : {finished, framingView, showRoof, showSiding, showFurniture, showSubfloor})
        connect(a, &QAction::triggered, this, apply3d);
    QAction *ground = view->addAction(tr("Show &ground in 3D"));
    ground->setIconText(tr("Ground"));
    ground->setCheckable(true);
    ground->setChecked(true);
    ground->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_G));
    ground->setToolTip(tr("Hide the ground to see footings, foundation walls and the floor framing below grade"));
    connect(ground, &QAction::toggled, this, [this, show3d](bool on) {
        if (!on && !show3d->isChecked())
            show3d->setChecked(true);
        m_view3d->setShowGround(on);
    });
    QAction *walk = view->addAction(tr("&Walk through"));
    walk->setIconText(tr("Walk"));
    walk->setCheckable(true);
    walk->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_W));
    walk->setToolTip(tr("Walk around the house at eye height: W A S D or the arrows to move, drag to look, Esc to stop"));
    connect(walk, &QAction::toggled, this, [this, show3d](bool on) {
        if (on && !show3d->isChecked())
            show3d->setChecked(true);
        m_view3d->setWalking(on);
        if (on) {
            m_view3d->setFocus();
            statusBar()->showMessage(tr("Walking: W A S D or arrows to move, Shift to hurry, drag to look, "
                                        "Page Up/Down for other floors, Esc to stop"), 8000);
        }
    });
    connect(m_view3d, &View3D::walkingChanged, walk, [walk](bool on) {
        QSignalBlocker block(walk);
        walk->setChecked(on);
    });
    connect(show3d, &QAction::toggled, walk, [walk](bool on) {
        if (!on && walk->isChecked())
            walk->setChecked(false);
    });

    QMenu *sun = view->addMenu(tr("S&un"));
    auto *sunGroup = new QActionGroup(sun);
    const struct { const char *name; double hour; } times[] = {
        {QT_TR_NOOP("Morning (8 am)"), 8.0},  {QT_TR_NOOP("Late morning (10 am)"), 10.0},
        {QT_TR_NOOP("Noon"), 12.0},           {QT_TR_NOOP("Afternoon (3 pm)"), 15.0},
        {QT_TR_NOOP("Evening (6 pm)"), 18.0},
    };
    for (const auto &t : times) {
        QAction *a = sun->addAction(tr(t.name));
        a->setCheckable(true);
        a->setChecked(qFuzzyCompare(t.hour, m_view3d->sunHour()));
        sunGroup->addAction(a);
        const double hour = t.hour;
        connect(a, &QAction::triggered, this, [this, show3d, hour] {
            if (!show3d->isChecked())
                show3d->setChecked(true);
            m_view3d->setSunHour(hour);
        });
    }
    sun->setToolTip(tr("Where the sun is, for the shadows in 3D. North is set in Site and lot."));

    QAction *savePicture = view->addAction(tr("Save 3D &picture…"), this, [this, show3d] {
        if (!show3d->isChecked()) {
            show3d->setChecked(true);
            QApplication::processEvents();
        }
        const QString start = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + "/" +
                              displayName() + " 3D.png";
        const QString path = QFileDialog::getSaveFileName(this, tr("Save 3D picture"), start,
                                                          tr("PNG picture (*.png);;JPEG picture (*.jpg)"));
        if (path.isEmpty())
            return;
        const QImage image = m_view3d->renderImage(2.0);
        if (image.isNull() || !image.save(path))
            QMessageBox::warning(this, tr("Save 3D picture"), tr("The picture could not be saved."));
        else
            statusBar()->showMessage(tr("Saved %1").arg(QFileInfo(path).fileName()), 5000);
    });
    savePicture->setToolTip(tr("Save the 3D view as a large picture, at twice the window's size"));
    savePicture->setIconText(tr("Save picture…"));
    QAction *coverView = view->addAction(tr("Use this 3D view for the plan set &cover"), this, [this, show3d] {
        if (!show3d->isChecked()) {
            show3d->setChecked(true);
            QApplication::processEvents();
        }
        Project before = m_doc->project();
        m_doc->project().planSet.coverCamera = m_view3d->cameraPose();
        m_doc->notifyChanged();
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Choose the cover picture"), std::move(before), m_doc->project()));
        statusBar()->showMessage(tr("The plan set's cover picture will be taken from this angle."), 5000);
    });
    coverView->setToolTip(tr("Take the plan set's cover picture from where the 3D view looks now"));
    coverView->setIconText(tr("Cover view"));

    // The 3D view's own bar: every 3D toggle, visible and showing whether it is on.
    QToolBar *bar3d = m_view3dBar;
    bar3d->addAction(finished);
    bar3d->addAction(framingView);
    bar3d->addSeparator();
    bar3d->addAction(showRoof);
    bar3d->addAction(showSiding);
    bar3d->addAction(showFurniture);
    bar3d->addAction(showSubfloor);
    bar3d->addAction(ground);
    bar3d->addSeparator();
    bar3d->addAction(walk);
    auto *sunButton = new QToolButton(bar3d);
    sunButton->setText(tr("Sun"));
    sunButton->setToolTip(sun->toolTip());
    sunButton->setMenu(sun);
    sunButton->setPopupMode(QToolButton::InstantPopup);
    bar3d->addWidget(sunButton);
    bar3d->addAction(savePicture);
    bar3d->addAction(coverView);
    bar3d->addSeparator();

    // Colours: pick one in the Colours panel (or pick it up with the eyedropper) and paint it on.
    m_eyedropper = new QAction(tr("Pick up colour"), this);
    m_eyedropper->setCheckable(true);
    m_eyedropper->setIcon(toolIcon(QStringLiteral("eyedropper")));
    m_eyedropper->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_I));
    m_eyedropper->setToolTip(tr("Eyedropper: click anything in 3D to pick up its colour, then click other parts to paint it on. "
                                "Right-click any part to choose its colour."));
    m_paint = new QAction(tr("Paint"), this);
    m_paint->setCheckable(true);
    m_paint->setIcon(toolIcon(QStringLiteral("finishes")));
    m_paint->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_P));
    m_paint->setToolTip(tr("Paint: pick a colour in the Colours panel, then click siding, trim, the roof, walls or floors "
                           "in 3D or on an elevation. Esc stops."));
    view3dMenu->addSeparator();
    view3dMenu->addAction(m_paint);
    view3dMenu->addAction(m_eyedropper);
    bar3d->addAction(m_paint);
    bar3d->addAction(m_eyedropper);
    if (auto *button = qobject_cast<QToolButton *>(bar3d->widgetForAction(m_paint)))
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    if (auto *button = qobject_cast<QToolButton *>(bar3d->widgetForAction(m_eyedropper)))
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    connect(m_eyedropper, &QAction::triggered, this, [this, show3d](bool on) {
        if (on && !show3d->isChecked() && !elevationTabShowing())
            show3d->setChecked(true);
        m_view3d->setColorTool(on ? View3D::ColorTool::Eyedropper : View3D::ColorTool::Off);
        if (on)
            statusBar()->showMessage(tr("Click a part to pick up its colour"), 6000);
    });
    connect(m_paint, &QAction::triggered, this, &MainWindow::setPainting);
    connect(m_view3d, &View3D::colorToolChanged, this, [this](View3D::ColorTool tool) {
        m_eyedropper->setChecked(tool == View3D::ColorTool::Eyedropper);
        m_paint->setChecked(tool == View3D::ColorTool::Paint);
        if (m_paintPanel)
            m_paintPanel->setPainting(tool == View3D::ColorTool::Paint);
    });
    m_view3d->setHoverText([this](const View3D::Pick &pick) { return paintHoverText(pick); });
    createPaintPanel();
    connect(m_view3d, &View3D::surfaceClicked, this, &MainWindow::surfaceClicked);

    // Tooltips name the shortcut, so the buttons teach the hotkeys.
    for (QAction *a : {show3d, m_snapAction, m_metric, m_darkAction, elevations, sections, finished, framingView,
                       showRoof, showSiding, showFurniture, ground, walk, m_eyedropper, m_paint})
        addShortcutToTip(a);
}

const Room *MainWindow::roomAt(const View3D::Pick &pick) const
{
    const Project &p = m_doc->project();
    // The floor it is on: the highest one at or a little above the point (slab rooms step down).
    const Level *level = nullptr;
    for (const Level &l : p.levels())
        if (l.elevation <= pick.point.z + units::inches(24))
            level = &l;
    if (!level)
        return nullptr;
    const Vec3 at = pick.surface == Surface::Floor ? pick.point : pick.cameraSide;
    for (const Room &r : p.rooms())
        if (r.level == level->id && containsPoint(r.boundary, {at.x, at.y}))
            return &r;
    return nullptr;
}

QString MainWindow::surfaceTargetName(const View3D::Pick &pick) const
{
    const Room *room = (pick.surface == Surface::Floor || pick.surface == Surface::Wall) ? roomAt(pick) : nullptr;
    const QString name = room ? (room->name.isEmpty() ? tr("Room") : room->name) : QString();
    if (room && pick.surface == Surface::Floor)
        return tr("%1 floor").arg(name);
    if (room && pick.surface == Surface::Wall)
        return tr("%1 walls").arg(name);
    if (pick.surface == Surface::Fascia)
        return surfaceLabel(Surface::Trim);
    return surfaceLabel(pick.surface);
}

std::pair<Id, int> MainWindow::wallSideAt(const View3D::Pick &pick) const
{
    if (pick.surface != Surface::Wall || std::abs(pick.normal.z) > 0.3)
        return {0, 0};
    const Project &p = m_doc->project();
    const Vec2 pt{pick.point.x, pick.point.y}, n{pick.normal.x, pick.normal.y};
    Id best = 0;
    double bestGap = units::inches(3);
    for (const Wall &w : p.walls()) {
        const Level *l = p.level(w.level);
        const double z0 = l ? l->elevation : 0.0;
        if (pick.point.z < z0 - units::feet(2) || pick.point.z > z0 + w.height + units::inches(6))
            continue;
        const double len = w.length();
        if (len < 1)
            continue;
        const Vec2 d = (w.end - w.start) * (1.0 / len);
        if (std::abs(dot(n, d)) > 0.2)
            continue;
        const double along = dot(pt - w.start, d);
        if (along < -w.thickness || along > len + w.thickness)
            continue;
        const double gap = std::abs(std::abs(dot(pt - w.start, d.perpendicular())) - w.thickness / 2);
        if (gap < bestGap) {
            bestGap = gap;
            best = w.id;
        }
    }
    if (!best)
        return {0, 0};
    return {best, wallSideFacing(*p.wall(best), n)};
}

void MainWindow::setSurfaceColour(const View3D::Pick &pick, std::optional<unsigned> rgb, bool wholeRoom)
{
    Project before = m_doc->project();
    Project &p = m_doc->project();
    const ExteriorFinish defaults;
    const Room *room = (pick.surface == Surface::Floor || pick.surface == Surface::Wall) ? roomAt(pick) : nullptr;
    const auto [wallId, side] = room && !wholeRoom ? wallSideAt(pick) : std::pair<Id, int>{0, 0};
    if (wallId) {
        // Just this side of this wall, such as an accent wall.
        Wall w = *p.wall(wallId);
        WallSide &sd = w.sides[side];
        sd.color = rgb ? (*rgb == room->wallColor && sd.finish == WallFinish::Paint ? 0u : *rgb) : 0u;
        p.replaceWall(w);
        m_doc->notifyChanged();
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Paint wall"), std::move(before), m_doc->project()));
        return;
    }
    if (room) {
        Room r = *room;
        if (pick.surface == Surface::Floor)
            r.floorColor = rgb.value_or(0);
        else
            r.wallColor = rgb.value_or(Room{}.wallColor);
        p.replaceRoom(r);
    } else {
        switch (pick.surface) {
        case Surface::Siding: p.exterior.sidingColor = rgb.value_or(defaults.sidingColor); break;
        case Surface::Roof: p.exterior.roofColor = rgb.value_or(defaults.roofColor); break;
        case Surface::Trim:
        case Surface::Fascia: p.exterior.trimColor = rgb.value_or(defaults.trimColor); break;
        default:
            if (rgb)
                p.exterior.partColors[surfaceKey(pick.surface)] = *rgb;
            else
                p.exterior.partColors.erase(surfaceKey(pick.surface));
        }
    }
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Colour of %1").arg(surfaceTargetName(pick).toLower()),
                                                 std::move(before), m_doc->project()));
}

void MainWindow::setPickedColour(unsigned rgb)
{
    m_pickedColour = rgb;
    QPixmap swatch(32, 32);
    swatch.fill(Qt::transparent);
    {
        QPainter p(&swatch);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(0, 0, 0, 120), 1.5));
        p.setBrush(QColor::fromRgb(QRgb(rgb)));
        p.drawRoundedRect(QRectF(3, 3, 26, 26), 6, 6);
    }
    m_paint->setIcon(QIcon(swatch));
    m_paint->setText(tr("Paint %1").arg(PaintPanel::colourName(rgb, &m_doc->project().exterior)));
    if (m_paintPanel)
        m_paintPanel->setColour(rgb);
}

bool MainWindow::elevationTabShowing() const
{
    return m_viewTabs && m_viewTabs->tabData(m_viewTabs->currentIndex()).toString().startsWith(QLatin1String("elev:"));
}

void MainWindow::setPainting(bool on)
{
    if (on) {
        // The first time, share the tall Details column so every swatch has room.
        if (!m_paintDock->property("placed").toBool()) {
            m_paintDock->setProperty("placed", true);
            for (QDockWidget *d : findChildren<QDockWidget *>())
                if (d != m_paintDock && d->windowTitle() == tr("Details") && dockWidgetArea(d) == Qt::RightDockWidgetArea)
                    tabifyDockWidget(d, m_paintDock);
        }
        m_paintDock->show();
        m_paintDock->raise();
        // Somewhere to paint: the elevation in front, or the 3D view.
        if (!elevationTabShowing() && m_show3d && !m_show3d->isChecked())
            m_show3d->setChecked(true);
        if (!m_pickedColour)
            statusBar()->showMessage(tr("Pick a colour in the Colours panel, then click the house to paint it"), 8000);
        else
            statusBar()->showMessage(tr("Click siding, trim, the roof, walls or floors to paint them %1. Esc stops.")
                                         .arg(PaintPanel::colourName(*m_pickedColour, &m_doc->project().exterior)), 8000);
    }
    m_view3d->setColorTool(on ? View3D::ColorTool::Paint : View3D::ColorTool::Off);
}

void MainWindow::createPaintPanel()
{
    m_paintDock = new QDockWidget(tr("Colours"), this);
    m_paintDock->setObjectName(QStringLiteral("paintDock"));
    m_paintDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetClosable |
                             QDockWidget::DockWidgetFloatable);
    m_paintPanel = new PaintPanel(m_paintDock);
    m_paintPanel->setFinish(m_doc->project().exterior);
    m_paintDock->setWidget(m_paintPanel);
    addDockWidget(Qt::RightDockWidgetArea, m_paintDock);
    m_paintDock->hide();
    QAction *showPanel = m_paintDock->toggleViewAction();
    showPanel->setText(tr("Colours and paint"));
    showPanel->setIcon(toolIcon(QStringLiteral("finishes")));
    showPanel->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_K));
    showPanel->setToolTip(tr("The colour picker for the paint tool: your house's colours, siding and roofing ranges, "
                             "trim and paint colours"));
    addShortcutToTip(showPanel);
    if (m_viewMenu)
        m_viewMenu->addAction(showPanel);

    connect(m_paintPanel, &PaintPanel::colourPicked, this, [this](unsigned rgb) {
        setPickedColour(rgb);
        setPainting(true);
    });
    connect(m_paintPanel, &PaintPanel::paintToggled, this, &MainWindow::setPainting);
    connect(m_paintPanel, &PaintPanel::eyedropperRequested, this, [this] {
        if (!elevationTabShowing() && m_show3d && !m_show3d->isChecked())
            m_show3d->setChecked(true);
        m_view3d->setColorTool(View3D::ColorTool::Eyedropper);
        statusBar()->showMessage(tr("Click a part to pick up its colour"), 6000);
    });
    connect(m_doc, &Document::changed, m_paintPanel, [this] { m_paintPanel->setFinish(m_doc->project().exterior); });
    connect(m_paintDock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        if (!visible && m_view3d->colorTool() == View3D::ColorTool::Paint && m_paintDock->isHidden())
            m_view3d->setColorTool(View3D::ColorTool::Off);
    });
}

QString MainWindow::paintHoverText(const View3D::Pick &pick) const
{
    const View3D::ColorTool tool = m_view3d->colorTool();
    QString name = surfaceTargetName(pick).toLower();
    if (tool == View3D::ColorTool::Eyedropper)
        return tr("Pick up the colour of the %1").arg(name);
    if (tool != View3D::ColorTool::Paint)
        return {};
    if (!m_pickedColour)
        return tr("Pick a colour in the Colours panel first");
    const bool wholeRoom = m_paintPanel && m_paintPanel->wholeRoom();
    if (!wholeRoom && wallSideAt(pick).first && roomAt(pick))
        name = tr("this wall of the %1").arg(name.endsWith(tr(" walls")) ? name.chopped(tr(" walls").size()) : name);
    return tr("Paint the %1 %2").arg(name, PaintPanel::colourName(*m_pickedColour, &m_doc->project().exterior));
}

void MainWindow::surfaceClicked(const View3D::Pick &pick, QPoint globalPos, bool menu)
{
    const QString name = surfaceTargetName(pick);
    if (!menu) {
        if (m_view3d->colorTool() == View3D::ColorTool::Eyedropper) {
            setPickedColour(pick.color);
            m_view3d->setColorTool(View3D::ColorTool::Paint);
            statusBar()->showMessage(tr("Picked %1 from %2. Click parts to paint it on; Esc stops.")
                                         .arg(QColor::fromRgb(QRgb(pick.color)).name(), name.toLower()), 8000);
        } else if (m_view3d->colorTool() == View3D::ColorTool::Paint && m_pickedColour) {
            setSurfaceColour(pick, *m_pickedColour, m_paintPanel && m_paintPanel->wholeRoom());
            if (m_paintPanel)
                m_paintPanel->addRecent(*m_pickedColour);
        } else if (m_view3d->colorTool() == View3D::ColorTool::Paint) {
            m_paintDock->show();
            statusBar()->showMessage(tr("Pick a colour in the Colours panel first"), 6000);
        }
        return;
    }
    QMenu popup(this);
    if (pick.surface == Surface::Concrete) {
        popup.addAction(tr("Change the foundation…"), this, &MainWindow::editFoundation);
        popup.addSeparator();
    }
    const bool oneWall = wallSideAt(pick).first && roomAt(pick);
    popup.addSection(oneWall ? tr("This wall (%1)").arg(name.toLower()) : name);
    popup.addAction(oneWall ? tr("Change colour of this wall…") : tr("Change colour…"), this, [this, pick, name] {
        const QColor c = QColorDialog::getColor(QColor::fromRgb(QRgb(pick.color)), this, tr("Colour of %1").arg(name.toLower()));
        if (c.isValid())
            setSurfaceColour(pick, unsigned(c.rgb() & 0xffffff));
    });
    if (oneWall)
        popup.addAction(tr("Change colour of all %1…").arg(name.toLower()), this, [this, pick, name] {
            const QColor c = QColorDialog::getColor(QColor::fromRgb(QRgb(pick.color)), this, tr("Colour of %1").arg(name.toLower()));
            if (c.isValid())
                setSurfaceColour(pick, unsigned(c.rgb() & 0xffffff), true);
        });
    popup.addAction(tr("Pick up this colour"), this, [this, pick] { setPickedColour(pick.color); });
    if (m_pickedColour) {
        QPixmap swatch(16, 16);
        swatch.fill(QColor::fromRgb(QRgb(*m_pickedColour)));
        popup.addAction(QIcon(swatch), tr("Paint with the picked colour"), this,
                        [this, pick] { setSurfaceColour(pick, *m_pickedColour); });
    }
    popup.addAction(toolIcon(QStringLiteral("finishes")), tr("Paint with a colour from the Colours panel…"), this,
                    [this] { setPainting(true); });
    popup.addSeparator();
    popup.addAction(oneWall ? tr("Back to the room's colour") : tr("Back to the usual colour"), this,
                    [this, pick] { setSurfaceColour(pick, std::nullopt); });
    add3dVisibility(popup, pick);
    popup.exec(globalPos);
}

void MainWindow::addShortcutToTip(QAction *a)
{
    if (a->shortcut().isEmpty())
        return;
    QString tip = a->toolTip();
    if (tip.isEmpty())
        tip = a->text().remove(QLatin1Char('&'));
    a->setToolTip(tr("%1 (%2)").arg(tip, a->shortcut().toString(QKeySequence::NativeText)));
}

void MainWindow::createFixturePanel()
{
    m_fixtureDock = new QDockWidget(tr("Cabinets and fixtures"), this);
    m_fixtureDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetClosable);
    m_fixtureList = new QListWidget(m_fixtureDock);
    QString group;
    for (const FixtureSpec &s : fixtureCatalog()) {
        if (s.group != group) {
            group = s.group;
            auto *heading = new QListWidgetItem(group, m_fixtureList);
            QFont f = heading->font();
            f.setBold(true);
            heading->setFont(f);
            heading->setFlags(Qt::NoItemFlags);
            heading->setForeground(palette().color(QPalette::WindowText));
        }
        auto *item = new QListWidgetItem(QStringLiteral("   %1").arg(s.name), m_fixtureList);
        item->setData(Qt::UserRole, int(s.kind));
        item->setToolTip(QStringLiteral("%1 x %2").arg(units::formatLength(s.width, m_doc->project().unitSystem),
                                                        units::formatLength(s.depth, m_doc->project().unitSystem)));
    }
    m_fixtureList->setMaximumWidth(190);
    m_fixtureDock->setWidget(m_fixtureList);
    addDockWidget(Qt::LeftDockWidgetArea, m_fixtureDock);
    m_fixtureDock->hide();

    // Ready-made rooms.
    m_presetDock = new QDockWidget(tr("Room presets"), this);
    m_presetDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetClosable);
    auto *presetPanel = new QWidget(m_presetDock);
    auto *presetLayout = new QVBoxLayout(presetPanel);
    presetLayout->setContentsMargins(0, 0, 0, 0);
    m_presetList = new QListWidget(presetPanel);
    QString presetGroup;
    for (size_t i = 0; i < roomPresets().size(); ++i) {
        const RoomPreset &r = roomPresets()[i];
        if (r.group != presetGroup) {
            presetGroup = r.group;
            auto *heading = new QListWidgetItem(presetGroup, m_presetList);
            QFont f = heading->font();
            f.setBold(true);
            heading->setFont(f);
            heading->setFlags(Qt::NoItemFlags);
            heading->setForeground(palette().color(QPalette::WindowText));
        }
        auto *item = new QListWidgetItem(QStringLiteral("   %1  %2' x %3'").arg(r.name).arg(r.width).arg(r.depth), m_presetList);
        item->setData(Qt::UserRole, int(i));
        QStringList contents;
        for (const PresetItem &it : r.items)
            contents << fixtureSpec(it.kind).name.toLower();
        item->setToolTip(contents.isEmpty() ? r.name : tr("%1 with %2").arg(r.name, contents.join(QStringLiteral(", "))));
    }
    presetLayout->addWidget(m_presetList, 1);
    auto *furnish = new QCheckBox(tr("Add furniture"), presetPanel);
    furnish->setChecked(true);
    furnish->setToolTip(tr("Beds, sofas, tables and desks come with the room. Cabinets and plumbing fixtures always do."));
    presetLayout->addWidget(furnish);
    connect(furnish, &QCheckBox::toggled, m_view, &PlanView::setFurnishPresets);
    presetPanel->setMaximumWidth(230);
    m_presetDock->setWidget(presetPanel);
    addDockWidget(Qt::LeftDockWidgetArea, m_presetDock);
    m_presetDock->hide();
    connect(m_presetList, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (item->flags() & Qt::ItemIsEnabled)
            m_view->setRoomPreset(item->data(Qt::UserRole).toInt());
    });
    connect(m_fixtureList, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (item->flags() & Qt::ItemIsEnabled)
            m_view->setFixtureKind(FixtureKind(item->data(Qt::UserRole).toInt()));
    });
    connect(m_view, &PlanView::toolChanged, this, [this](Tool now) {
        // Picking a drawing tool goes back to the floor plan, where drawing happens.
        if (now != Tool::Select && m_scene->mode() != PlanMode::Floor)
            setPlanMode(PlanMode::Floor);
        if (now != Tool::Fixture) {
            m_fixtureList->clearSelection();
            return;
        }
        for (int i = 0; i < m_fixtureList->count(); ++i) {
            QListWidgetItem *item = m_fixtureList->item(i);
            if ((item->flags() & Qt::ItemIsEnabled) && item->data(Qt::UserRole).toInt() == int(m_view->fixtureKind()))
                m_fixtureList->setCurrentItem(item);
        }
    });
}

void MainWindow::createLayersPanel()
{
    auto *dock = new QDockWidget(tr("Layers"), this);
    dock->setFeatures(QDockWidget::DockWidgetMovable);
    auto *box = new QWidget(dock);
    auto *column = new QVBoxLayout(box);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4);
    auto *setRow = new QHBoxLayout;
    m_layerSets = new QComboBox(box);
    m_layerSets->setToolTip(tr("Show a saved set of layers in one click"));
    setRow->addWidget(m_layerSets, 1);
    auto *saveSet = new QToolButton(box);
    saveSet->setText(tr("Save…"));
    saveSet->setToolTip(tr("Save the layers shown now as a set"));
    auto *dropSet = new QToolButton(box);
    dropSet->setText(tr("Delete"));
    dropSet->setToolTip(tr("Delete the chosen saved set"));
    setRow->addWidget(saveSet);
    setRow->addWidget(dropSet);
    column->addLayout(setRow);
    createViewLayerRow(box, column);
    m_layers = new QListWidget(box);
    m_layers->setMinimumHeight(215);
    m_layers->setMaximumHeight(215);  // a short list; leave the rest of the column for Details
    column->addWidget(m_layers);
    box->setMaximumHeight(287);
    dock->setWidget(box);
    addDockWidget(Qt::RightDockWidgetArea, dock);

    connect(m_layerSets, &QComboBox::activated, this, [this](int index) {
        const QString key = m_layerSets->itemData(index).toString();
        if (!key.isEmpty())  // not the "Layer set" heading
            useLayerSet(key);
    });
    connect(saveSet, &QToolButton::clicked, this, [this] {
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Save layer set"), tr("Name, such as Electrical or Client copy"),
                                                   QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || name.isEmpty())
            return;
        Project before = m_doc->project();
        std::vector<Id> hidden;
        for (const Layer &l : m_doc->project().layers())
            if (!l.visible)
                hidden.push_back(l.id);
        m_doc->project().layerSets[name.startsWith(QLatin1Char('*')) ? name.mid(1) : name] = hidden;
        m_doc->notifyChanged();
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Save layer set"), std::move(before), m_doc->project()));
        m_layerSets->setCurrentIndex(m_layerSets->findData(name));
    });
    connect(dropSet, &QToolButton::clicked, this, [this] {
        const QString name = m_layerSets->currentData().toString();
        if (name.isEmpty() || name.startsWith(QLatin1Char('*')) || !m_doc->project().layerSets.count(name)) {
            statusBar()->showMessage(tr("Pick one of your saved sets to delete. The built-in ones stay."), 6000);
            return;
        }
        Project before = m_doc->project();
        m_doc->project().layerSets.erase(name);
        m_doc->notifyChanged();
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Delete layer set"), std::move(before), m_doc->project()));
    });

    auto *history = new QDockWidget(tr("Undo history"), this);
    history->setObjectName(QStringLiteral("undoHistory"));
    auto *undoView = new QUndoView(m_doc->undoStack(), history);
    undoView->setEmptyLabel(tr("Opened"));
    undoView->setToolTip(tr("Click any step to go back to it; click a later one to redo"));
    history->setWidget(undoView);
    addDockWidget(Qt::RightDockWidgetArea, history);
    history->hide();
    m_undoHistory = history;
    QAction *showHistory = history->toggleViewAction();
    showHistory->setText(tr("&Undo history"));
    showHistory->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Z));
    showHistory->setToolTip(tr("Every change since the plan was opened; click one to go back to it"));
    m_viewMenu->insertAction(m_viewMenu->actions().value(3), showHistory);

    auto *props = new QDockWidget(tr("Details"), this);
    props->setFeatures(QDockWidget::DockWidgetMovable);
    props->setWidget(new PropertiesPanel(m_doc, m_scene, props));
    addDockWidget(Qt::RightDockWidgetArea, props);
    splitDockWidget(dock, props, Qt::Vertical);

    // Layer visibility is a view setting, so it is not part of undo history.
    connect(m_layers, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if (m_updatingLayers)
            return;
        m_doc->project().setLayerVisible(item->data(Qt::UserRole).toULongLong(), item->checkState() == Qt::Checked);
        m_scene->rebuild(m_doc->project());
    });
}

void MainWindow::floorEdit(const QString &undoText, const std::function<void(Project &)> &change)
{
    Project before = m_doc->project();
    change(m_doc->project());
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, undoText, std::move(before), m_doc->project()));
    m_view->zoomToFit();
}

void MainWindow::applyPlanMode(PlanMode mode)
{
    if (mode != PlanMode::Floor && m_view->tool() != Tool::Select)
        m_view->setTool(Tool::Select);
    if (mode != PlanMode::Foundation && m_view->foundationTool())
        m_view->startFoundationTool(0);
    if (mode != PlanMode::Site && m_view->siteTool())
        m_view->startSiteTool(0);
    m_scene->setMode(mode);
    m_scene->rebuild(m_doc->project());
    if (m_checker)
        m_view->setIssueMarkers(m_checker->issues());
    m_view->zoomToFit();
    refreshSendButton();
    if (mode == PlanMode::Framing)
        statusBar()->showMessage(tr("Studs, headers and joists worked out from this floor's walls. Pick another floor to see its framing."), 10000);
    if (mode == PlanMode::Site)
        statusBar()->showMessage(m_doc->project().site.placed
                                     ? tr("Floors > Site and lot… changes the lot, setbacks and where the house sits.")
                                     : tr("The lot shown is a placeholder. Floors > Site and lot… sets its real size and setbacks."),
                                 10000);
    if (mode == PlanMode::Foundation)
        statusBar()->showMessage(hasFramedFloor(m_doc->project().foundation.kind)
                                     ? tr("Click a post, pier or girder to move it or change it in Details; drag a girder's end to stretch it. Add more from the Foundation menu.")
                                     : tr("The foundation follows the first floor's exterior walls. Foundation… on the top bar (or right-click the concrete in 3D) changes its type and sizes."),
                                 10000);
}

void MainWindow::editFoundation()
{
    const Project &p = m_doc->project();
    FoundationSettings f = p.foundation;
    const bool metric = p.unitSystem == units::System::Metric;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Foundation"));
    auto *form = new QFormLayout(&dialog);
    auto *intro = new QLabel(tr("What the house sits on. The foundation plan, 3D view, sections, plan set and materials list follow these "
                                "choices. Check footing sizes and frost depth with your building department."),
                             &dialog);
    intro->setWordWrap(true);
    form->addRow(intro);
    auto *kind = new QComboBox(&dialog);
    for (FoundationKind k : {FoundationKind::Slab, FoundationKind::StemWallSlab, FoundationKind::Crawlspace, FoundationKind::Basement})
        kind->addItem(foundationKindName(k), int(k));
    kind->setCurrentIndex(kind->findData(int(f.kind)));
    form->addRow(tr("Type"), kind);
    struct Field {
        QDoubleSpinBox *spin;
        double k;
        double value() const { return spin->value() * k; }
    };
    auto length = [&](const QString &label, double mm, double loIn, double hiIn) {
        auto *spin = new QDoubleSpinBox(&dialog);
        const double k = metric ? 1.0 : units::kMmPerInch;
        spin->setDecimals(metric ? 0 : 1);
        spin->setRange(loIn * units::kMmPerInch / k, hiIn * units::kMmPerInch / k);
        spin->setSingleStep(metric ? 10 : 1);
        spin->setSuffix(metric ? QStringLiteral(" mm") : QStringLiteral(" in"));
        spin->setValue(mm / k);
        form->addRow(label, spin);
        return Field{spin, k};
    };
    const Field footingWidth = length(tr("Footing width"), f.footingWidth, 8, 48);
    const Field footingDepth = length(tr("Footing thickness"), f.footingDepth, 6, 24);
    const Field frost = length(tr("Frost depth (footings at least this deep)"), f.frostDepth, 6, 100);
    const Field wallThick = length(tr("Stem or basement wall thickness"), f.wallThickness, 6, 16);
    const Field wallHeight = length(tr("Foundation wall height (footing to top)"), f.wallHeight, 12, 144);
    const Field stem = length(tr("Top of wall above grade"), f.stemHeight, 4, 72);
    const Field basementHeight = length(tr("Basement wall height (footing to top)"), f.basementWallHeight, 48, 144);
    // A walkout basement: the side that opens to the yard, and the ground there.
    auto *walkout = new QComboBox(&dialog);
    for (int i = 0; i <= int(kLastWalkout); ++i)
        walkout->addItem(walkoutName(Walkout(i)), i);
    walkout->setCurrentIndex(walkout->findData(int(f.walkout)));
    walkout->setToolTip(tr("The side where the ground falls away to the basement floor, for a door to the yard. "
                           "The walls and footings step down with the grade."));
    const LotFall lot = lotFall(p);
    auto *walkoutRow = new QWidget(&dialog);
    auto *walkoutLayout = new QHBoxLayout(walkoutRow);
    walkoutLayout->setContentsMargins(0, 0, 0, 0);
    walkoutLayout->addWidget(walkout, 1);
    QPushButton *useLot = nullptr;
    if (lot.known && lot.low != Walkout::None) {
        useLot = new QPushButton(tr("Use the lot's low side"), walkoutRow);
        useLot->setToolTip(lot.text);
        walkoutLayout->addWidget(useLot);
        connect(useLot, &QPushButton::clicked, walkout, [walkout, lot] { walkout->setCurrentIndex(walkout->findData(int(lot.low))); });
    }
    form->addRow(tr("Walkout"), walkoutRow);
    const Field walkoutAbove = length(tr("Basement slab above grade at the walkout"), f.walkoutSlabAboveGrade, 0, 24);
    const Field slabThick = length(tr("Slab thickness"), f.slabThickness, 3, 8);
    const Field slabAbove = length(tr("Top of slab above grade"), f.slabAboveGrade, 0, 36);
    // The framed floor: joists, their spacing and the subfloor over them.
    auto *joists = new QComboBox(&dialog);
    for (int i = 0; i <= int(kLastFloorJoist); ++i)
        joists->addItem(floorJoistName(FloorJoist(i)), i);
    joists->setCurrentIndex(joists->findData(int(f.joist)));
    joists->setToolTip(tr("Sawn joists, or engineered I-joists for longer spans and flatter floors"));
    form->addRow(tr("Floor joists"), joists);
    auto *spacing = new QComboBox(&dialog);
    for (double in : {12.0, 16.0, 19.2, 24.0})
        spacing->addItem(in == 19.2 ? tr("19.2\" on centre") : tr("%1\" on centre").arg(in), units::inches(in));
    spacing->setCurrentIndex(std::max(0, spacing->findData(f.joistSpacing)));
    form->addRow(tr("Joist spacing"), spacing);
    auto *subfloor = new QComboBox(&dialog);
    for (double in : {0.75, 0.875, 1.125})
        subfloor->addItem(subfloorName(units::inches(in)) + tr(" plywood or OSB"), units::inches(in));
    subfloor->setCurrentIndex(std::max(0, subfloor->findData(f.subfloorThickness)));
    form->addRow(tr("Subfloor"), subfloor);
    auto *summary = new QLabel(&dialog);
    summary->setWordWrap(true);
    form->addRow(summary);
    auto read = [&] {
        FoundationSettings n = f;
        n.kind = FoundationKind(kind->currentData().toInt());
        n.footingWidth = footingWidth.value();
        n.footingDepth = footingDepth.value();
        n.frostDepth = frost.value();
        n.wallThickness = wallThick.value();
        n.stemHeight = stem.value();
        n.wallHeight = wallHeight.value();
        n.basementWallHeight = basementHeight.value();
        n.slabThickness = slabThick.value();
        n.slabAboveGrade = slabAbove.value();
        n.joist = FloorJoist(joists->currentData().toInt());
        n.joistSpacing = spacing->currentData().toDouble();
        n.subfloorThickness = subfloor->currentData().toDouble();
        n.walkout = Walkout(walkout->currentData().toInt());
        n.walkoutSlabAboveGrade = walkoutAbove.value();
        return n;
    };
    auto refresh = [&] {
        const FoundationSettings n = read();
        const bool framed = hasFramedFloor(n.kind), slabKind = isSlabFoundation(n.kind);
        auto show = [form](const Field &fl, bool on) {
            fl.spin->setVisible(on);
            if (QWidget *l = form->labelForField(fl.spin))
                l->setVisible(on);
        };
        show(frost, n.kind != FoundationKind::Basement);
        show(wallThick, n.kind != FoundationKind::Slab);
        show(wallHeight, n.kind == FoundationKind::StemWallSlab || n.kind == FoundationKind::Crawlspace);
        show(stem, framed);
        show(basementHeight, n.kind == FoundationKind::Basement);
        show(walkoutAbove, n.kind == FoundationKind::Basement && n.walkout != Walkout::None);
        walkoutRow->setVisible(n.kind == FoundationKind::Basement);
        if (QWidget *l = form->labelForField(walkoutRow))
            l->setVisible(n.kind == FoundationKind::Basement);
        show(slabThick, n.kind != FoundationKind::Crawlspace);
        show(slabAbove, slabKind);
        for (QWidget *wdg : {static_cast<QWidget *>(joists), static_cast<QWidget *>(spacing), static_cast<QWidget *>(subfloor)}) {
            wdg->setVisible(framed);
            if (QWidget *l = form->labelForField(wdg))
                l->setVisible(framed);
        }
        Project tmp;
        tmp.foundation = n;
        const FloorSystem fs = floorSystem(tmp);
        auto len = [&](double mm) { return units::formatLength(mm, p.unitSystem, 4); };
        QString text = tr("Finished floor %1 above grade.").arg(len(fs.aboveGrade()));
        if (framed)
            text += QLatin1Char(' ') + tr("%1 joists at %2 and %3 subfloor on a 2x6 sill, rim joist around the outside. "
                                          "Girders on piers or posts keep each joist span under %4.")
                                           .arg(floorJoistName(n.joist), len(n.joistSpacing), subfloorName(n.subfloorThickness),
                                                len(maxJoistSpan(n)));
        if (n.kind == FoundationKind::Crawlspace) {
            text += QLatin1Char(' ') + tr("Crawlspace %1 from the ground to the joists (codes want 18\").")
                                          .arg(len(fs.joistBottom - fs.crawlFloor));
            if (fs.crawlFloor < fs.grade - 1)
                text += QLatin1Char(' ') + tr("The inside is dug %1 below grade for it.").arg(len(fs.grade - fs.crawlFloor));
        }
        if (n.kind != FoundationKind::Slab && n.kind != FoundationKind::Basement) {
            text += QLatin1Char(' ') + tr("Footings bottom out %1 below grade.").arg(len(fs.grade - fs.footingBottom));
            if (fs.grade - fs.footingBottom < n.frostDepth - 1)
                text += QLatin1Char(' ') + tr("That is above the %1 frost depth: make the wall taller.").arg(len(n.frostDepth));
        }
        if (n.kind == FoundationKind::Basement)
            text += QLatin1Char(' ') + tr("Basement %1 from slab to joists.").arg(len(fs.joistBottom - fs.slabTop));
        if (n.kind == FoundationKind::Basement && n.walkout != Walkout::None) {
            Project withIt = p;
            withIt.foundation = n;
            if (const WalkoutInfo w = walkoutInfo(withIt); w.on)
                text += QLatin1Char(' ') + tr("The ground falls %1 across the house to the walkout; the walls and footings step down "
                                              "%2 times, with %3 of framed wall on the low concrete.")
                                               .arg(len(w.fall))
                                               .arg(w.steps)
                                               .arg(len(w.exposed));
            if (lot.known)
                text += QLatin1Char(' ') + lot.text;
            if (p.levels().front().elevation >= 0)
                text += QLatin1Char(' ') + tr("Add the basement floor (Floors > Add basement) to put a door and windows in the walkout wall.");
        } else if (n.kind == FoundationKind::Basement && lot.known && lot.fall > units::feet(4)) {
            text += QLatin1Char(' ') + lot.text + QLatin1Char(' ') + tr("A walkout could open the basement to that side.");
        }
        summary->setText(text);
        dialog.adjustSize();
    };
    connect(kind, &QComboBox::currentIndexChanged, &dialog, refresh);
    for (const Field *fl : {&footingWidth, &footingDepth, &frost, &wallThick, &wallHeight, &stem, &basementHeight, &walkoutAbove, &slabThick, &slabAbove})
        connect(fl->spin, &QDoubleSpinBox::valueChanged, &dialog, refresh);
    for (QComboBox *c : {joists, spacing, subfloor, walkout})
        connect(c, &QComboBox::currentIndexChanged, &dialog, refresh);
    refresh();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);
    if (dialog.exec() != QDialog::Accepted)
        return;
    f = read();
    if (f == p.foundation)
        return;
    Project before = m_doc->project();
    m_doc->project().foundation = f;
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Change foundation"), std::move(before), m_doc->project()));
}

void MainWindow::editSite()
{
    const Project &p = m_doc->project();
    if (sitePlan(p).empty()) {
        showBanner(tr("Draw the first floor's exterior walls first, so the house has a footprint to place on the lot."), false, tr("Site and lot"));
        return;
    }
    SiteSettings s = effectiveSite(p);
    const bool metric = p.unitSystem == units::System::Metric;
    const double unitMm = metric ? 1000.0 : units::feet(1);
    const QString unitName = metric ? tr("m") : tr("ft");
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Site and lot (plot plan)"));
    auto *outer = new QVBoxLayout(&dialog);
    auto *tabs = new QTabWidget(&dialog);
    outer->addWidget(tabs);

    // ---- Lot and setbacks
    auto *lotPage = new QWidget(tabs);
    auto *form = new QFormLayout(lotPage);
    auto *intro = new QLabel(tr("The lot from your survey or plat, your zoning setbacks, and where the house sits. "
                                "The street runs along the front (first) lot line."), lotPage);
    intro->setWordWrap(true);
    form->addRow(intro);
    auto length = [&](QFormLayout *f, const QString &label, double mm, double hiFeet) {
        auto *spin = new QDoubleSpinBox(f->parentWidget());
        spin->setDecimals(metric ? 2 : 1);
        spin->setRange(0, hiFeet * units::feet(1) / unitMm);
        spin->setSingleStep(metric ? 0.5 : 1);
        spin->setSuffix(QLatin1Char(' ') + unitName);
        spin->setValue(mm / unitMm);
        f->addRow(label, spin);
        return spin;
    };
    const Vec2 off = houseOffset(p, s);
    QDoubleSpinBox *width = length(form, tr("Lot width (along the street)"), s.lotWidth, 5000);
    QDoubleSpinBox *depth = length(form, tr("Lot depth"), s.lotDepth, 5000);
    QDoubleSpinBox *fromLeft = length(form, tr("House from the lot's front-left corner, across"), off.x, 5000);
    QDoubleSpinBox *fromFront = length(form, tr("House from the lot's front-left corner, back"), off.y, 5000);
    fromLeft->setToolTip(tr("Moves the house on the lot. Measured from the point of beginning, the front-left corner."));
    QDoubleSpinBox *front = length(form, tr("Front setback"), s.frontSetback, 500);
    QDoubleSpinBox *side = length(form, tr("Side setbacks"), s.sideSetback, 500);
    QDoubleSpinBox *rear = length(form, tr("Rear setback"), s.rearSetback, 500);
    auto *north = new QDoubleSpinBox(lotPage);
    north->setRange(-180, 180);
    north->setDecimals(1);
    north->setSuffix(QStringLiteral("°"));
    north->setValue(s.northAngle > 180 ? s.northAngle - 360 : s.northAngle);
    north->setToolTip(tr("0 means north is straight up the page; 90 means north is to the right"));
    form->addRow(tr("North, turned from straight up"), north);
    auto *street = new QLineEdit(s.street, lotPage);
    street->setPlaceholderText(tr("Street name"));
    form->addRow(tr("Street"), street);
    auto *driveway = new QCheckBox(tr("Draw a driveway from a garage door that faces the street"), lotPage);
    driveway->setChecked(s.driveway);
    form->addRow(driveway);
    tabs->addTab(lotPage, tr("Lot and setbacks"));

    // ---- Survey lot lines
    auto *surveyPage = new QWidget(tabs);
    auto *surveyLayout = new QVBoxLayout(surveyPage);
    auto *surveyIntro = new QLabel(tr("Type the lot lines as they read on the survey or legal description, starting at the "
                                      "front-left corner and going around the lot. Bearings like N 89°59'30\" E or N89-59-30E, "
                                      "or an azimuth like 89.99; distances in %1. Leave the table empty for a rectangular lot.")
                                       .arg(metric ? tr("metres") : tr("feet")),
                                   surveyPage);
    surveyIntro->setWordWrap(true);
    surveyLayout->addWidget(surveyIntro);
    auto *courses = new QTableWidget(0, 2, surveyPage);
    courses->setHorizontalHeaderLabels({tr("Bearing"), tr("Distance (%1)").arg(unitName)});
    courses->horizontalHeader()->setStretchLastSection(true);
    courses->setColumnWidth(0, 220);
    auto addCourse = [courses](const QString &bearing, const QString &dist) {
        const int r = courses->rowCount();
        courses->insertRow(r);
        courses->setItem(r, 0, new QTableWidgetItem(bearing));
        courses->setItem(r, 1, new QTableWidgetItem(dist));
    };
    for (const LotCourse &c : s.courses)
        addCourse(formatBearing(c.bearing), QString::number(c.distance / unitMm, 'f', 2));
    surveyLayout->addWidget(courses, 1);
    auto *courseButtons = new QHBoxLayout;
    auto *addRow = new QPushButton(tr("Add line"), surveyPage);
    auto *removeRow = new QPushButton(tr("Remove line"), surveyPage);
    auto *paste = new QPushButton(tr("Paste survey calls…"), surveyPage);
    paste->setToolTip(tr("Paste the legal description; every bearing followed by a distance becomes a lot line"));
    auto *fromRect = new QPushButton(tr("Start from the rectangle"), surveyPage);
    courseButtons->addWidget(addRow);
    courseButtons->addWidget(removeRow);
    courseButtons->addWidget(paste);
    courseButtons->addStretch();
    courseButtons->addWidget(fromRect);
    surveyLayout->addLayout(courseButtons);
    auto *closure = new QLabel(surveyPage);
    closure->setWordWrap(true);
    surveyLayout->addWidget(closure);
    tabs->addTab(surveyPage, tr("Survey lot lines"));
    auto readCourses = [=](bool *ok) {
        std::vector<LotCourse> out;
        *ok = true;
        for (int r = 0; r < courses->rowCount(); ++r) {
            const QString b = courses->item(r, 0) ? courses->item(r, 0)->text() : QString();
            const QString d = courses->item(r, 1) ? courses->item(r, 1)->text() : QString();
            if (b.trimmed().isEmpty() && d.trimmed().isEmpty())
                continue;
            const auto bearing = parseBearing(b);
            bool numberOk = false;
            const double dist = QString(d).remove(QLatin1Char('\'')).remove(QStringLiteral("ft")).trimmed().toDouble(&numberOk);
            if (!bearing || !numberOk || dist <= 0) {
                *ok = false;
                continue;
            }
            out.push_back({*bearing, dist * unitMm});
        }
        return out;
    };
    auto updateClosure = [=] {
        bool ok = true;
        SiteSettings probe = s;
        probe.northAngle = std::fmod(north->value() + 360.0, 360.0);
        probe.courses = readCourses(&ok);
        if (!ok) {
            closure->setText(tr("A line can't be read. Check its bearing (like N 45°30'00\" E) and distance."));
            return;
        }
        if (probe.courses.size() < 3) {
            closure->setText(tr("Rectangular lot (%1 x %2).").arg(width->text(), depth->text()));
            return;
        }
        double miss = 0;
        const Polygon lot = lotOutline(probe, &miss);
        closure->setText(tr("%1 lines, %2. The last line ends %3 from the start%4")
                             .arg(probe.courses.size())
                             .arg(units::formatArea(std::abs(area(lot)), p.unitSystem))
                             .arg(units::formatLength(miss, p.unitSystem))
                             .arg(miss < units::inches(2) ? tr(": it closes.") : tr(". Check the lines against the survey.")));
    };
    connect(courses, &QTableWidget::itemChanged, &dialog, updateClosure);
    connect(north, &QDoubleSpinBox::valueChanged, &dialog, updateClosure);
    connect(addRow, &QPushButton::clicked, &dialog, [=] { addCourse(QString(), QString()); });
    connect(removeRow, &QPushButton::clicked, &dialog, [=] {
        if (courses->currentRow() >= 0)
            courses->removeRow(courses->currentRow());
        updateClosure();
    });
    connect(fromRect, &QPushButton::clicked, &dialog, [=] {
        courses->setRowCount(0);
        const double w = width->value(), d = depth->value(), turn = north->value();
        // Around the rectangle anticlockwise on the page: along the street, up the right side, back, down the left.
        for (const auto &[az, dist] : {std::pair{90.0 - turn, w}, {0.0 - turn, d}, {270.0 - turn, w}, {180.0 - turn, d}})
            addCourse(formatBearing(az), QString::number(dist, 'f', 2));
        updateClosure();
    });
    connect(paste, &QPushButton::clicked, &dialog, [=, &dialog] {
        bool ok = false;
        const QString textIn = QInputDialog::getMultiLineText(&dialog, tr("Paste survey calls"),
                                                              tr("Paste the legal description or the survey's line table:"), QString(), &ok);
        if (!ok || textIn.trimmed().isEmpty())
            return;
        static const QRegularExpression call(
            QStringLiteral("([NS])\\s*(\\d+)\\s*[°dD\\-\\s]\\s*(\\d+)?\\s*['’\\-\\s]?\\s*(\\d+(?:\\.\\d+)?)?\\s*[\"”]?\\s*([EW])[^\\d]{0,40}?(\\d+(?:,\\d{3})*(?:\\.\\d+)?)"),
            QRegularExpression::CaseInsensitiveOption);
        int found = 0;
        auto it = call.globalMatch(textIn);
        while (it.hasNext()) {
            const auto m = it.next();
            const QString bearing = QStringLiteral("%1 %2 %3 %4 %5").arg(m.captured(1), m.captured(2), m.captured(3).isEmpty() ? QStringLiteral("0") : m.captured(3),
                                                                      m.captured(4).isEmpty() ? QStringLiteral("0") : m.captured(4), m.captured(5));
            if (!found)
                courses->setRowCount(0);
            addCourse(formatBearing(parseBearing(bearing).value_or(0)), QString(m.captured(6)).remove(QLatin1Char(',')));
            ++found;
        }
        if (!found)
            QMessageBox::information(&dialog, tr("Paste survey calls"),
                                     tr("No bearings and distances were found. They look like: N 89°59'30\" E 70.00 feet."));
        updateClosure();
    });
    updateClosure();

    // ---- Easements and utilities
    auto *easePage = new QWidget(tabs);
    auto *easeLayout = new QVBoxLayout(easePage);
    auto *easeIntro = new QLabel(tr("Easements along lot lines (line 1 is the front, then around the lot) and the service lines to show."), easePage);
    easeIntro->setWordWrap(true);
    easeLayout->addWidget(easeIntro);
    auto *easements = new QTableWidget(0, 3, easePage);
    easements->setHorizontalHeaderLabels({tr("Lot line"), tr("Width (%1)").arg(unitName), tr("Label")});
    easements->horizontalHeader()->setStretchLastSection(true);
    auto addEasement = [easements](int lineNo, double w, const QString &label) {
        const int r = easements->rowCount();
        easements->insertRow(r);
        easements->setItem(r, 0, new QTableWidgetItem(QString::number(lineNo)));
        easements->setItem(r, 1, new QTableWidgetItem(QString::number(w, 'f', 1)));
        easements->setItem(r, 2, new QTableWidgetItem(label));
    };
    for (const Easement &e : s.easements)
        addEasement(e.line + 1, e.width / unitMm, e.label);
    easeLayout->addWidget(easements, 1);
    auto *easeButtons = new QHBoxLayout;
    auto *addEase = new QPushButton(tr("Add easement"), easePage);
    auto *removeEase = new QPushButton(tr("Remove easement"), easePage);
    easeButtons->addWidget(addEase);
    easeButtons->addWidget(removeEase);
    easeButtons->addStretch();
    easeLayout->addLayout(easeButtons);
    connect(addEase, &QPushButton::clicked, &dialog, [=] {
        addEasement(3, metric ? 3 : 10, metric ? tr("3 m utility easement") : tr("10' utility easement"));
    });
    connect(removeEase, &QPushButton::clicked, &dialog, [=] {
        if (easements->currentRow() >= 0)
            easements->removeRow(easements->currentRow());
    });
    auto *water = new QCheckBox(tr("Water service"), easePage);
    auto *sewer = new QCheckBox(tr("Sewer"), easePage);
    auto *gas = new QCheckBox(tr("Gas"), easePage);
    auto *electric = new QCheckBox(tr("Electric"), easePage);
    water->setChecked(s.showWater);
    sewer->setChecked(s.showSewer);
    gas->setChecked(s.showGas);
    electric->setChecked(s.showElectric);
    auto *serviceRow = new QHBoxLayout;
    serviceRow->addWidget(new QLabel(tr("Show lines from the street:"), easePage));
    for (QCheckBox *c : {water, sewer, gas, electric})
        serviceRow->addWidget(c);
    serviceRow->addStretch();
    easeLayout->addLayout(serviceRow);
    tabs->addTab(easePage, tr("Easements and utilities"));

    // ---- Grades
    auto *gradePage = new QWidget(tabs);
    auto *gradeForm = new QFormLayout(gradePage);
    auto *gradeIntro = new QLabel(tr("Optional. Ground elevations at each lot corner, in order from the front-left corner, draw contour "
                                     "lines across the lot. Use the survey's numbers, or 100 for a made-up benchmark."), gradePage);
    gradeIntro->setWordWrap(true);
    gradeForm->addRow(gradeIntro);
    QStringList cornerText;
    for (double z : s.cornerElevations)
        cornerText << QString::number(z / unitMm, 'f', 2);
    auto *corners = new QLineEdit(cornerText.join(QStringLiteral(", ")), gradePage);
    corners->setPlaceholderText(tr("For example: 100.5, 101.2, 103.0, 102.4"));
    gradeForm->addRow(tr("Corner elevations (%1)").arg(unitName), corners);
    auto *interval = new QDoubleSpinBox(gradePage);
    interval->setRange(0.1, 50);
    interval->setDecimals(1);
    interval->setSuffix(QLatin1Char(' ') + unitName);
    interval->setValue(s.contourInterval / unitMm);
    gradeForm->addRow(tr("Contour every"), interval);
    auto *floorEl = new QLineEdit(s.floorElevation != 0 ? QString::number(s.floorElevation / unitMm, 'f', 2) : QString(), gradePage);
    floorEl->setPlaceholderText(tr("Not shown"));
    gradeForm->addRow(tr("Finished floor elevation (%1)").arg(unitName), floorEl);
    tabs->addTab(gradePage, tr("Grades"));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        bool ok = true;
        const auto read = readCourses(&ok);
        if (!ok) {
            tabs->setCurrentWidget(surveyPage);
            QMessageBox::information(&dialog, tr("Site and lot"), tr("A lot line can't be read. Check its bearing and distance."));
            return;
        }
        if (!read.empty() && read.size() < 3) {
            tabs->setCurrentWidget(surveyPage);
            QMessageBox::information(&dialog, tr("Site and lot"), tr("A surveyed lot needs at least three lines."));
            return;
        }
        dialog.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    outer->addWidget(buttons);
    dialog.resize(760, 560);
    if (dialog.exec() != QDialog::Accepted)
        return;
    s.placed = true;
    s.lotWidth = std::max(units::feet(10), width->value() * unitMm);
    s.lotDepth = std::max(units::feet(10), depth->value() * unitMm);
    s.lotCorner = lotCornerFor(p, {fromLeft->value() * unitMm, fromFront->value() * unitMm});
    s.frontSetback = front->value() * unitMm;
    s.sideSetback = side->value() * unitMm;
    s.rearSetback = rear->value() * unitMm;
    s.northAngle = std::fmod(north->value() + 360.0, 360.0);
    s.street = street->text().trimmed();
    s.driveway = driveway->isChecked();
    bool ok = true;
    s.courses = readCourses(&ok);
    s.easements.clear();
    for (int r = 0; r < easements->rowCount(); ++r) {
        const int lineNo = easements->item(r, 0) ? easements->item(r, 0)->text().toInt() : 0;
        const double w = easements->item(r, 1) ? easements->item(r, 1)->text().toDouble() : 0;
        if (lineNo >= 1 && w > 0)
            s.easements.push_back({lineNo - 1, w * unitMm, easements->item(r, 2) ? easements->item(r, 2)->text().trimmed() : QString()});
    }
    s.showWater = water->isChecked();
    s.showSewer = sewer->isChecked();
    s.showGas = gas->isChecked();
    s.showElectric = electric->isChecked();
    s.cornerElevations.clear();
    for (const QString &part : corners->text().split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts)) {
        bool good = false;
        const double z = part.toDouble(&good);
        if (good)
            s.cornerElevations.push_back(z * unitMm);
    }
    s.contourInterval = interval->value() * unitMm;
    s.floorElevation = floorEl->text().trimmed().isEmpty() ? 0.0 : floorEl->text().toDouble() * unitMm;
    if (s == p.site)
        return;
    Project before = m_doc->project();
    m_doc->project().site = s;
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Change site and lot"), std::move(before), m_doc->project()));
    setPlanMode(PlanMode::Site);
    const SitePlan plan = sitePlan(m_doc->project());
    QStringList warnings = plan.problems;
    if (!s.cornerElevations.empty() && s.cornerElevations.size() != plan.lot.size())
        warnings << tr("The lot has %1 corners but %2 elevations were typed, so no contours are drawn.")
                        .arg(plan.lot.size())
                        .arg(s.cornerElevations.size());
    if (!warnings.isEmpty())
        QMessageBox::warning(this, tr("Site and lot"), warnings.join(QLatin1Char('\n')));
}

void MainWindow::editFinishes()
{
    ExteriorFinish next = m_doc->project().exterior;
    if (!editExteriorFinish(this, next))
        return;
    Project before = m_doc->project();
    m_doc->project().exterior = next;
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Change exterior finishes"), std::move(before), m_doc->project()));
}

void MainWindow::editRoof()
{
    const Project &p = m_doc->project();
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Roof"));
    auto *form = new QFormLayout(&dialog);

    auto *on = new QCheckBox(tr("Put a roof on the house"), &dialog);
    on->setChecked(true);  // opening this dialog almost always means "I want a roof"
    form->addRow(on);

    auto *style = new QComboBox(&dialog);
    style->addItem(tr("Hip: slopes down on every side"), int(RoofStyle::Hip));
    style->addItem(tr("Gable: triangle wall at each end"), int(RoofStyle::Gable));
    style->addItem(tr("Shed: one slope, high at the back"), int(RoofStyle::Shed));
    style->addItem(tr("Flat: low-slope, with a band around the top"), int(RoofStyle::Flat));
    style->addItem(tr("Gambrel: barn roof, two slopes each side"), int(RoofStyle::Gambrel));
    style->addItem(tr("Mansard: steep sides, low slope on top"), int(RoofStyle::Mansard));
    style->addItem(tr("Dutch hip: hip with a small gable at the top"), int(RoofStyle::DutchHip));
    style->setCurrentIndex(std::max(0, style->findData(int(p.roof.style))));
    form->addRow(tr("Style"), style);

    auto *framing = new QComboBox(&dialog);
    framing->addItem(tr("Trusses, 24\" apart (gable-end trusses at the gables)"), int(RoofFraming::Trusses));
    framing->addItem(tr("Rafters, 16\" apart (framed gable walls)"), int(RoofFraming::Rafters));
    framing->setCurrentIndex(p.roof.framing == RoofFraming::Rafters ? 1 : 0);
    framing->setToolTip(tr("Factory trusses, or rafters and a ridge board cut on site"));
    form->addRow(tr("Framing"), framing);

    auto *pitch = new QComboBox(&dialog);
    for (int rise = 1; rise <= 12; ++rise)
    {
        const QString degrees = QStringLiteral(" (%1°)").arg(std::atan(rise / 12.0) * 180 / std::numbers::pi, 0, 'f', 1);
        pitch->addItem((rise == 4 ? tr("%1 in 12, low") : rise == 6 ? tr("%1 in 12, typical") : rise == 12 ? tr("%1 in 12, steep") : tr("%1 in 12")).arg(rise) + degrees,
                       rise);
    }
    pitch->setCurrentIndex(std::clamp(int(std::lround(p.roof.pitch)) - 1, 0, 11));
    pitch->setToolTip(tr("How many inches the roof rises for every 12 inches it runs. Sheds usually use 2 to 4; "
                         "gambrel and mansard use it for the upper slope."));
    form->addRow(tr("Slope"), pitch);

    auto *overhang = new QLineEdit(units::formatLength(p.roof.overhang, p.unitSystem), &dialog);
    overhang->setToolTip(tr("How far the eaves stick out past the walls, such as 12\" or 1' 6\""));
    form->addRow(tr("Overhang"), overhang);

    auto *turn = new QCheckBox(tr("Turn the ridge the other way"), &dialog);
    turn->setChecked(p.roof.turnRidge);
    turn->setToolTip(tr("Gable roofs: put the gables on the other pair of walls. To pick one wall, select it and tick "
                        "Gable end in Details."));
    form->addRow(tr("Gables"), turn);
    auto *eaveReturn = new QComboBox(&dialog);
    eaveReturn->addItem(tr("Flush eave"), int(EaveReturn::Flush));
    eaveReturn->addItem(tr("Bird box"), int(EaveReturn::BirdBox));
    eaveReturn->addItem(tr("Hip return"), int(EaveReturn::Hip));
    eaveReturn->setCurrentIndex(eaveReturn->findData(int(p.roof.eaveReturn)));
    eaveReturn->setToolTip(tr("Where a gable's rake meets the eave. Flush eave: the eave soffit runs out under the rake "
                              "and is closed square at the gable wall. Bird box: a boxed return under the rake. "
                              "Hip return: the eave turns the corner under a small hipped roof."));
    form->addRow(tr("Rake to eave"), eaveReturn);
    auto *gutters = new QCheckBox(tr("Gutters and downspouts"), &dialog);
    gutters->setChecked(p.roof.gutters);
    gutters->setToolTip(tr("Seamless K-style gutters on every level eave, sized for the roof they drain, "
                           "with downspouts at the corners and one for every 40' of gutter"));
    auto *rainfall = new QDoubleSpinBox(&dialog);
    rainfall->setRange(1, 15);
    rainfall->setDecimals(1);
    rainfall->setSingleStep(0.5);
    rainfall->setSuffix(tr(" in/hr"));
    rainfall->setValue(p.roof.rainfall);
    rainfall->setToolTip(tr("Design rainfall: the 5-minute, 10-year storm for your area (NOAA Atlas 14). 6 in/hr suits most of the US."));
    rainfall->setEnabled(p.roof.gutters);
    connect(gutters, &QCheckBox::toggled, rainfall, &QWidget::setEnabled);
    {
        auto *row = new QWidget(&dialog);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->addWidget(gutters);
        h->addWidget(new QLabel(tr("sized for"), row));
        h->addWidget(rainfall);
        h->addStretch(1);
        form->addRow(tr("Gutters"), row);
    }
    int marked = 0;
    for (const Wall &w : p.walls())
        marked += w.roofRole != RoofRole::Auto && w.kind == WallKind::Exterior;
    QCheckBox *clearGables = nullptr;
    if (marked) {
        clearGables = new QCheckBox(tr("Clear the roof settings on %n wall(s) (gable, hip or shed)", nullptr, marked), &dialog);
        form->addRow(clearGables);
    }

    const Id top = roofLevel(p);
    auto *note = new QLabel(&dialog);
    note->setWordWrap(true);
    if (!top) {
        note->setText(tr("Draw the exterior walls first. The roof is built on top of them."));
    } else {
        const Level *l = p.level(top);
        note->setText(tr("The roof sits on the exterior walls of “%1” and follows them as you change the plan.")
                          .arg(l ? l->name : QString()));
    }
    form->addRow(note);

    // Hand-drawn planes: slope and eave height for each.
    std::vector<std::pair<QComboBox *, QLineEdit *>> planeRows;
    for (size_t i = 0; i < p.roofPlanes.size(); ++i) {
        const CustomRoofPlane &plane = p.roofPlanes[i];
        auto *row = new QWidget(&dialog);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        auto *planePitch = new QComboBox(row);
        for (int rise = 1; rise <= 12; ++rise)
            planePitch->addItem(tr("%1 in 12").arg(rise), rise);
        planePitch->setCurrentIndex(std::clamp(int(std::lround(plane.pitch)) - 1, 0, 11));
        auto *eave = new QLineEdit(plane.baseHeight > 0 ? units::formatLength(plane.baseHeight, p.unitSystem) : QString(), row);
        eave->setPlaceholderText(tr("wall top"));
        eave->setToolTip(tr("Height of the low (eave) edge above its floor, such as 8' 6\". Leave empty for the top of the walls."));
        h->addWidget(planePitch);
        h->addWidget(new QLabel(tr("eave at"), row));
        h->addWidget(eave, 1);
        const Level *l = p.level(plane.level);
        form->addRow(tr("Drawn plane %1%2").arg(i + 1).arg(l ? QStringLiteral(" (%1)").arg(l->name) : QString()), row);
        planeRows.push_back({planePitch, eave});
    }

    // Dormers: kind, width and front wall height, or removed.
    struct DormerRow {
        QComboBox *kind;
        QLineEdit *width, *wall;
        QCheckBox *remove;
    };
    std::vector<DormerRow> dormerRows;
    for (size_t i = 0; i < p.dormers.size(); ++i) {
        const Dormer &d = p.dormers[i];
        auto *row = new QWidget(&dialog);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        auto *kind = new QComboBox(row);
        kind->addItem(tr("Gable"), int(DormerKind::Gable));
        kind->addItem(tr("Hip"), int(DormerKind::Hip));
        kind->addItem(tr("Shed"), int(DormerKind::Shed));
        kind->setCurrentIndex(kind->findData(int(d.kind)));
        auto *width = new QLineEdit(units::formatLength(d.width, p.unitSystem), row);
        width->setToolTip(tr("Width outside the cheek walls"));
        auto *wall = new QLineEdit(units::formatLength(d.wallHeight, p.unitSystem), row);
        wall->setToolTip(tr("Front wall height, from the roof up to the top plate"));
        auto *remove = new QCheckBox(tr("Remove"), row);
        h->addWidget(kind);
        h->addWidget(new QLabel(tr("wide"), row));
        h->addWidget(width, 1);
        h->addWidget(new QLabel(tr("wall"), row));
        h->addWidget(wall, 1);
        h->addWidget(remove);
        form->addRow(tr("Dormer %1").arg(i + 1), row);
        dormerRows.push_back({kind, width, wall, remove});
    }
    if (p.dormers.empty() && p.chimneys.empty()) {
        auto *hint = new QLabel(tr("To add a dormer or chimney, right-click the roof on the plan and choose Add dormer here or Add chimney here."), &dialog);
        hint->setWordWrap(true);
        form->addRow(hint);
    }

    // Chimneys: size across and along the slope, or removed.
    struct ChimneyRow {
        QLineEdit *width, *depth;
        QCheckBox *remove;
    };
    std::vector<ChimneyRow> chimneyRows;
    for (size_t i = 0; i < p.chimneys.size(); ++i) {
        const Chimney &c = p.chimneys[i];
        auto *row = new QWidget(&dialog);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        auto *width = new QLineEdit(units::formatLength(c.width, p.unitSystem), row);
        width->setToolTip(tr("Across the roof's slope. Wider than 2' 6\" gets a cricket on the uphill side."));
        auto *depth = new QLineEdit(units::formatLength(c.depth, p.unitSystem), row);
        depth->setToolTip(tr("Along the roof's slope"));
        auto *remove = new QCheckBox(tr("Remove"), row);
        h->addWidget(width, 1);
        h->addWidget(new QLabel(tr("by"), row));
        h->addWidget(depth, 1);
        h->addWidget(remove);
        form->addRow(tr("Chimney %1").arg(i + 1), row);
        chimneyRows.push_back({width, depth, remove});
    }

    QCheckBox *clearPlanes = nullptr;
    if (!p.roofPlanes.empty()) {
        clearPlanes = new QCheckBox(tr("Remove the %n hand-drawn roof plane(s)", nullptr, int(p.roofPlanes.size())), &dialog);
        clearPlanes->setToolTip(tr("Planes drawn with the Roof plane tool (O). Undo brings them back."));
        form->addRow(clearPlanes);
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (!units::parseLength(overhang->text(), p.unitSystem)) {
            QMessageBox::information(&dialog, tr("Roof"), tr("Type the overhang as a length, such as 12\" or 1' 6\"."));
            return;
        }
        for (const auto &[planePitch, eave] : planeRows)
            if (!eave->text().trimmed().isEmpty() && !units::parseLength(eave->text(), p.unitSystem)) {
                QMessageBox::information(&dialog, tr("Roof"), tr("Type the eave height as a length, such as 8' 6\", or leave it empty."));
                return;
            }
        dialog.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;

    RoofSettings next = p.roof;  // keeps what this dialog does not show (the bonus room)
    next.enabled = on->isChecked();
    next.style = RoofStyle(style->currentData().toInt());
    next.framing = RoofFraming(framing->currentData().toInt());
    next.pitch = pitch->currentData().toInt();
    next.overhang = std::clamp(*units::parseLength(overhang->text(), p.unitSystem), 0.0, units::feet(4));
    next.turnRidge = turn->isChecked();
    next.eaveReturn = EaveReturn(eaveReturn->currentData().toInt());
    next.gutters = gutters->isChecked();
    next.rainfall = rainfall->value();

    Project before = m_doc->project();
    m_doc->project().roof = next;
    if (clearGables && clearGables->isChecked())
        for (Wall w : std::vector<Wall>(m_doc->project().walls().begin(), m_doc->project().walls().end()))
            if (w.roofRole != RoofRole::Auto) {
                w.roofRole = RoofRole::Auto;
                m_doc->project().replaceWall(w);
            }
    for (size_t i = 0; i < planeRows.size() && i < m_doc->project().roofPlanes.size(); ++i) {
        CustomRoofPlane &plane = m_doc->project().roofPlanes[i];
        plane.pitch = planeRows[i].first->currentData().toInt();
        const QString text = planeRows[i].second->text().trimmed();
        plane.baseHeight = text.isEmpty() ? 0.0 : std::clamp(*units::parseLength(text, p.unitSystem), units::feet(2), units::feet(30));
    }
    if (clearPlanes && clearPlanes->isChecked())
        m_doc->project().roofPlanes.clear();
    {
        std::vector<Dormer> kept;
        for (size_t i = 0; i < m_doc->project().dormers.size(); ++i) {
            Dormer d = m_doc->project().dormers[i];
            if (i < dormerRows.size()) {
                const DormerRow &r = dormerRows[i];
                if (r.remove->isChecked())
                    continue;
                d.kind = DormerKind(r.kind->currentData().toInt());
                if (const auto w = units::parseLength(r.width->text(), p.unitSystem))
                    d.width = std::clamp(*w, units::feet(3), units::feet(40));
                if (const auto h = units::parseLength(r.wall->text(), p.unitSystem))
                    d.wallHeight = std::clamp(*h, units::feet(2), units::feet(10));
                d.windowWidth = std::min(d.windowWidth, d.width - units::inches(12));
            }
            kept.push_back(d);
        }
        m_doc->project().dormers = kept;
    }
    {
        std::vector<Chimney> kept;
        for (size_t i = 0; i < m_doc->project().chimneys.size(); ++i) {
            Chimney c = m_doc->project().chimneys[i];
            if (i < chimneyRows.size()) {
                const ChimneyRow &r = chimneyRows[i];
                if (r.remove->isChecked())
                    continue;
                if (const auto w = units::parseLength(r.width->text(), p.unitSystem))
                    c.width = std::clamp(*w, units::inches(12), units::feet(12));
                if (const auto d = units::parseLength(r.depth->text(), p.unitSystem))
                    c.depth = std::clamp(*d, units::inches(12), units::feet(12));
            }
            kept.push_back(c);
        }
        m_doc->project().chimneys = kept;
    }
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, next.enabled ? tr("Change roof") : tr("Remove roof"),
                                                 std::move(before), m_doc->project()));

    const RoofModel roof = buildRoof(m_doc->project());
    if (next.enabled && top && !roof.valid())
        showBanner(tr("The exterior walls don't close up yet, so there's no roof to build. "
                      "Join the walls into a loop and the roof will appear."), false, tr("Roof"));
}

void MainWindow::addDormer(Vec2 at, DormerKind kind, const QString &name)
{
    Project before = m_doc->project();
    Dormer d;
    d.id = m_doc->project().nextId();
    d.kind = kind;
    d.at = at;
    if (kind == DormerKind::Shed) {
        d.width = units::feet(12);
        d.windowWidth = units::feet(5);
    }
    m_doc->project().dormers.push_back(d);
    const RoofModel roof = buildRoof(m_doc->project());
    if (std::none_of(roof.dormers.begin(), roof.dormers.end(), [&](const RoofModel::DormerModel &m) { return m.id == d.id; })) {
        m_doc->project() = std::move(before);
        statusBar()->showMessage(tr("A dormer needs a sloped part of the roof with room above it. Try lower down the slope."), 8000);
        return;
    }
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Add %1").arg(name.toLower()), std::move(before), m_doc->project()));
    statusBar()->showMessage(tr("Added a %1. Change its size or remove it under Roof….").arg(name.toLower()), 8000);
}

void MainWindow::addChimney(Vec2 at)
{
    Project before = m_doc->project();
    Chimney c;
    c.id = m_doc->project().nextId();
    c.at = at;
    m_doc->project().chimneys.push_back(c);
    const RoofModel roof = buildRoof(m_doc->project());
    if (std::none_of(roof.chimneys.begin(), roof.chimneys.end(), [&](const RoofModel::ChimneyModel &m) { return m.id == c.id; })) {
        m_doc->project() = std::move(before);
        statusBar()->showMessage(tr("A chimney needs to come up through the roof. Try a point inside the roof outline."), 8000);
        return;
    }
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Add chimney"), std::move(before), m_doc->project()));
    statusBar()->showMessage(tr("Added a chimney. Change its size or remove it under Roof…."), 8000);
}

void MainWindow::showPlanMenu(QPoint globalPos, Vec2 at, bool selection)
{
    // The Edit menu's own actions, found by name, so shortcuts and behaviour match.
    auto find = [this](const QString &name) -> QAction * {
        for (QAction *a : findChildren<QAction *>())
            if (QString(a->text()).remove(QLatin1Char('&')) == name)
                return a;
        return nullptr;
    };
    QMenu menu(this);
    auto add = [&](const QString &name) {
        if (QAction *a = find(name))
            menu.addAction(a);
    };
    const Project &p = m_doc->project();
    if (selection) {
        add(tr("Copy"));
        add(tr("Duplicate"));
        add(tr("Delete"));
        add(tr("Select similar"));
        menu.addSeparator();
        add(tr("Move point to point"));
        add(tr("Center between walls"));
        add(tr("Match properties"));
        if (QAction *align = find(tr("Align and space")))
            menu.addMenu(align->menu());
        int walls = 0;
        for (Id id : m_scene->selectedIds())
            walls += p.wall(id) != nullptr;
        if (walls == 2)
            add(tr("Line up wall faces…"));
        addSplitJoinMenuItems(menu, at);
        if (walls == 1) {
            add(tr("Offset wall…"));
            Id wallId = 0;
            for (Id id : m_scene->selectedIds())
                if (p.wall(id))
                    wallId = id;
            menu.addAction(tr("Wall framing…"), this, [this, wallId] {
                WallFramingDialog dialog(m_doc->project(), displayName(), wallId, this);
                dialog.exec();
            });
        }
        add(tr("Rotate 90° clockwise"));
        add(tr("Mirror left to right"));
        menu.addSeparator();
    }
    add(tr("Paste"));
    const bool inRoom = std::any_of(p.rooms().begin(), p.rooms().end(),
                                    [&](const Room &r) { return r.level == p.activeLevel() && containsPoint(r.boundary, at); });
    menu.addAction(inRoom ? tr("Room name and type…") : tr("Make a room here…"), this, [this, at] { m_view->editRoomAt(at); });
    menu.addAction(tr("Note here…"), this, [this, at] {
        bool ok = false;
        const QString text = QInputDialog::getMultiLineText(this, tr("Add a note"), tr("Note:"), {}, &ok);
        if (ok)
            m_view->addNote(at, text, std::nullopt);
    });
    add(tr("Detail callout"));
    add(tr("Send to plan set…"));
    menu.addAction(m_scene->selectedIds().empty() ? tr("Revision cloud here") : tr("Revision cloud around the selection"), this,
                   [this, at] { addRevisionCloud(at); });
    // Dormers stand on a sloped part of the automatic roof.
    if (p.roof.enabled && p.roof.style != RoofStyle::Flat && roofLevel(p) == p.activeLevel()) {
        double z = 0;
        if (roofHeightAt(buildRoof(p), at, z)) {
            QMenu *dormer = menu.addMenu(tr("Add dormer here"));
            for (const auto &[kind, name] : {std::pair{DormerKind::Gable, tr("Gable dormer")}, std::pair{DormerKind::Hip, tr("Hip dormer")},
                                             std::pair{DormerKind::Shed, tr("Shed dormer")}})
                dormer->addAction(name, this, [this, at, kind, name] { addDormer(at, kind, name); });
            dormer->setToolTip(tr("The dormer's front wall faces down the roof at this point; change its size under Roof…"));
        }
        if (roofHeightAt(buildRoof(p), at, z))
            menu.addAction(tr("Add chimney here"), this, [this, at] { addChimney(at); });
    }
    menu.addSeparator();
    add(tr("Select all"));
    add(tr("Find a command…"));
    menu.exec(globalPos);
}

void MainWindow::placeExteriorDims(bool place)
{
    Project before = m_doc->project();
    const Id level = m_doc->project().activeLevel();
    if (!place) {
        unplaceExteriorDimensions(m_doc->project(), level);
        m_doc->notifyChanged();
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Automatic exterior dimensions"), std::move(before), m_doc->project()));
        statusBar()->showMessage(tr("This floor's outside dimensions are drawn automatically again."), 6000);
        return;
    }
    const int n = placeExteriorDimensions(m_doc->project(), level);
    if (!n) {
        m_doc->project() = std::move(before);
        statusBar()->showMessage(tr("This floor has no exterior walls to dimension yet."), 6000);
        return;
    }
    if (!m_doc->project().isLayerVisible(m_doc->project().dimensionLayer()))
        statusBar()->showMessage(tr("The Dimensions layer is hidden. Tick it in Layers to see them."), 8000);
    else
        statusBar()->showMessage(tr("Placed %n outside dimension(s). Drag a string to move it, or select one to relabel or delete it.", "", n), 8000);
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Auto exterior dimensions"), std::move(before), m_doc->project()));
}

void MainWindow::editBonusRoom()
{
    const Project &p = m_doc->project();
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Bonus room in the trusses"));
    auto *form = new QFormLayout(&dialog);
    auto *intro = new QLabel(tr("Frames a room into the roof over the top floor with room-in-attic trusses: "
                                "deep bottom chords for the floor, knee walls, a sloped ceiling up the top chords "
                                "and a flat ceiling on the collar ties. It needs a gable roof framed with trusses."),
                             &dialog);
    intro->setWordWrap(true);
    form->addRow(intro);

    const RoofSettings::BonusRoom &b = p.roof.bonus;
    auto *on = new QCheckBox(tr("Build a bonus room in the trusses"), &dialog);
    on->setChecked(true);
    form->addRow(on);
    auto *width = new QLineEdit(units::formatLength(b.width, p.unitSystem), &dialog);
    width->setToolTip(tr("Clear floor width, knee wall to knee wall"));
    form->addRow(tr("Room width"), width);
    auto *ceiling = new QLineEdit(units::formatLength(b.ceiling, p.unitSystem), &dialog);
    ceiling->setToolTip(tr("Height of the flat ceiling on the collar ties, from the bonus room floor"));
    form->addRow(tr("Flat ceiling"), ceiling);
    auto *start = new QLineEdit(units::formatLength(b.start, p.unitSystem), &dialog);
    start->setToolTip(tr("How far in from the first gable the room starts"));
    form->addRow(tr("Starts in from the gable"), start);
    auto *length = new QLineEdit(b.length > 0 ? units::formatLength(b.length, p.unitSystem) : QString(), &dialog);
    length->setPlaceholderText(tr("All the way to the other gable"));
    form->addRow(tr("Room length"), length);

    auto *notes = new QLabel(&dialog);
    notes->setWordWrap(true);
    notes->setMinimumWidth(420);
    notes->setTextFormat(Qt::PlainText);
    form->addRow(notes);

    auto read = [&](RoofSettings::BonusRoom &out) -> QString {
        out = b;
        out.enabled = on->isChecked();
        const auto w = units::parseLength(width->text(), p.unitSystem);
        const auto c = units::parseLength(ceiling->text(), p.unitSystem);
        const auto s = units::parseLength(start->text().trimmed().isEmpty() ? QStringLiteral("0") : start->text(), p.unitSystem);
        const QString lt = length->text().trimmed();
        const auto l = lt.isEmpty() ? std::optional<double>(0.0) : units::parseLength(lt, p.unitSystem);
        if (!w || !c || !s || !l)
            return tr("Type each size as a length, such as 12' or 7' 6\".");
        out.width = std::clamp(*w, units::feet(6), units::feet(30));
        out.ceiling = std::clamp(*c, units::feet(6), units::feet(12));
        out.start = std::max(0.0, *s);
        out.length = std::max(0.0, *l);
        return {};
    };
    auto refresh = [&] {
        RoofSettings::BonusRoom trial;
        const QString bad = read(trial);
        if (!bad.isEmpty()) {
            notes->setText(bad);
            return;
        }
        if (!trial.enabled) {
            notes->setText(bonusRoomLevel(p) ? tr("OK takes the bonus room out.") : QString());
            return;
        }
        Project copy = p;
        copy.roof.bonus = trial;
        const BonusRoomLayout layout = bonusRoomLayout(copy);
        notes->setText(layout.valid ? bonusRoomNotes(copy, layout).join(QStringLiteral("\n")) : layout.problem);
    };
    for (QLineEdit *e : {width, ceiling, start, length})
        connect(e, &QLineEdit::textChanged, &dialog, refresh);
    connect(on, &QCheckBox::toggled, &dialog, refresh);
    refresh();

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        RoofSettings::BonusRoom trial;
        const QString bad = read(trial);
        if (!bad.isEmpty()) {
            QMessageBox::information(&dialog, dialog.windowTitle(), bad);
            return;
        }
        if (trial.enabled) {
            Project copy = p;
            copy.roof.bonus = trial;
            const BonusRoomLayout layout = bonusRoomLayout(copy);
            if (!layout.valid) {
                QMessageBox::information(&dialog, dialog.windowTitle(), layout.problem);
                return;
            }
        }
        dialog.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;

    RoofSettings::BonusRoom next;
    read(next);
    if (!next.enabled && !bonusRoomLevel(p) && !p.roof.bonus.enabled)
        return;
    Project before = m_doc->project();
    m_doc->project().roof.bonus = next;
    QString problem;
    if (!applyBonusRoom(m_doc->project(), &problem)) {
        m_doc->project() = std::move(before);
        QMessageBox::information(this, dialog.windowTitle(), problem);
        return;
    }
    if (const Id level = bonusRoomLevel(m_doc->project()))
        m_doc->project().setActiveLevel(level);
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, next.enabled ? tr("Bonus room in the trusses") : tr("Remove bonus room"),
                                                 std::move(before), m_doc->project()));
}

void MainWindow::setDarkPlanColours(bool dark)
{
    QSettings().setValue(QStringLiteral("darkPlan"), dark);
    setDarkPlan(dark);
    m_scene->rebuild(m_doc->project());
    m_view->viewport()->update();
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    fitToolbars();
}

void MainWindow::fitToolbars()
{
    if (!m_toolsBar || !m_optionsBar)
        return;
    if (m_toolsBar->toolButtonStyle() == Qt::ToolButtonTextUnderIcon)
        m_toolsFullWidth = m_toolsBar->sizeHint().width();
    m_toolsBar->setToolButtonStyle(m_toolsFullWidth <= width() ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonIconOnly);
    // The options bar is rebuilt at each tool change, so it is measured with its labels each time.
    // When it is tight, the captions (the tool's name, "Floor", "Show") go first, then the labels.
    auto showCaptions = [this](bool on) {
        for (QAction *a : m_optionsBar->actions())
            if (a->property("caption").toBool())
                a->setVisible(on);
        if (m_viewControls)
            if (QWidget *box = m_viewControls->defaultWidget())
                for (QLabel *l : box->findChildren<QLabel *>(QStringLiteral("optionsCaption")))
                    l->setVisible(on);
    };
    m_optionsBar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    showCaptions(true);
    if (m_optionsBar->sizeHint().width() > width()) {
        showCaptions(false);
        if (m_optionsBar->sizeHint().width() > width())
            m_optionsBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    }
}

void MainWindow::updateOptionsBar(Tool tool)
{
    QToolBar *bar = m_optionsBar;
    bar->clear();
    static const std::map<Tool, const char *> names = {
        {Tool::Select, QT_TR_NOOP("Select")},    {Tool::Wall, QT_TR_NOOP("Wall type")},
        {Tool::InsideWall, QT_TR_NOOP("Wall type")}, {Tool::Room, QT_TR_NOOP("Room")},
        {Tool::CustomRoom, QT_TR_NOOP("Room")},  {Tool::Preset, QT_TR_NOOP("Room")},
        {Tool::Door, QT_TR_NOOP("Door style")},  {Tool::Window, QT_TR_NOOP("Window style")},
        {Tool::Stairs, QT_TR_NOOP("Stairs")},    {Tool::Fixture, QT_TR_NOOP("Cabinets and fixtures")},
        {Tool::Deck, QT_TR_NOOP("Outdoor")},     {Tool::OutdoorShape, QT_TR_NOOP("Outdoor")},        {Tool::Dimension, QT_TR_NOOP("Annotate")},
        {Tool::Note, QT_TR_NOOP("Annotate")},    {Tool::Point, QT_TR_NOOP("Annotate")},    {Tool::Measure, QT_TR_NOOP("Annotate")},    {Tool::RoofPlane, QT_TR_NOOP("Roof plane slope")},
        {Tool::BumpOut, QT_TR_NOOP("Wall type")},   {Tool::SplitRoom, QT_TR_NOOP("Room")},   {Tool::ConnectRooms, QT_TR_NOOP("Room")},
        {Tool::SplitWall, QT_TR_NOOP("Wall type")},
        {Tool::ElevationCamera, QT_TR_NOOP("Elevation camera")},
        {Tool::Beam, QT_TR_NOOP("Beam")},
    };
    auto label = [bar](const QString &text, bool strong) {
        auto *l = new QLabel(text, bar);
        l->setContentsMargins(8, 0, 10, 0);
        if (!strong)
            l->setStyleSheet(QStringLiteral("color: %1;").arg(theme().mutedText.name()));
        else
            l->setStyleSheet(QStringLiteral("font-weight: 600;"));
        bar->addWidget(l);
    };
    // The bar leads with the tool's own icon and name, so it reads as "this tool's versions".
    static const std::map<Tool, const char *> icons = {
        {Tool::Select, "select"},   {Tool::Wall, "wall"},        {Tool::InsideWall, "wall"},  {Tool::BumpOut, "wall"}, {Tool::SplitWall, "wall"},
        {Tool::Room, "room"},       {Tool::CustomRoom, "room"},  {Tool::Preset, "room"},      {Tool::SplitRoom, "room"},
        {Tool::ConnectRooms, "room"}, {Tool::Door, "door"},      {Tool::Window, "window"},    {Tool::Stairs, "stairs"},
        {Tool::Fixture, "cabinets"}, {Tool::Deck, "outdoor"},    {Tool::OutdoorShape, "outdoor"}, {Tool::Dimension, "annotate"},
        {Tool::Note, "annotate"},   {Tool::Point, "annotate"},   {Tool::Measure, "annotate"},   {Tool::RoofPlane, "roofplane"}, {Tool::ElevationCamera, "camera"},
        {Tool::Beam, "beam"}};
    const auto iconIt = icons.find(tool);
    if (iconIt != icons.end()) {
        auto *pic = new QLabel(bar);
        pic->setPixmap(toolIcon(QLatin1String(iconIt->second)).pixmap(QSize(18, 18)));
        pic->setContentsMargins(6, 0, 0, 0);
        bar->addWidget(pic);
    }
    if (auto it = names.find(tool); it != names.end()) {
        label(tr(it->second), true);
        bar->actions().constLast()->setProperty("caption", true);  // dropped first when the bar is tight
    }
    // Which hover-card animation the versions share: the parent tool's.
    static const std::map<std::string, const char *> demos = {
        {"wall", "wall"}, {"room", "room"}, {"door", "door"}, {"window", "window"}, {"stairs", "stairs"},
        {"outdoor", "outdoor"}, {"annotate", "annotate"}, {"roofplane", "roof"}};
    const char *demo = nullptr;
    if (iconIt != icons.end())
        if (auto d = demos.find(iconIt->second); d != demos.end())
            demo = d->second;
    const Tool key = tool == Tool::InsideWall ? Tool::Wall : tool;
    if (auto it = m_options.find(key); it != m_options.end()) {
        for (QAction *a : it->second) {
            if (a) {
                if (demo && !a->property("hoverDemo").isValid())
                    a->setProperty("hoverDemo", QLatin1String(demo));
                bar->addAction(a);
            } else {
                bar->addSeparator();
            }
        }
    } else {
        switch (tool) {
        case Tool::Select: label(tr("Click or drag to pick things. Tap Space from any tool to come back here."), false); break;
        case Tool::Fixture: {
            const FixtureSpec &spec = fixtureSpec(m_view->fixtureKind());
            if (spec.widths.empty() && spec.heights.empty()) {
                label(tr("Pick an item in the Cabinets and fixtures panel, then click to place it. R turns it."), false);
                break;
            }
            label(spec.name, false);
            const auto system = m_doc->project().unitSystem;
            auto sizeCombo = [&](const QString &name, const std::vector<double> &sizes, double current, double usual, bool width) {
                bar->addWidget(new QLabel(name, bar));
                auto *box = new QComboBox(bar);
                for (double v : sizes) {
                    box->addItem(units::formatInches(v, system), v);
                    if (std::abs(v - (current > 0 ? current : usual)) < 1)
                        box->setCurrentIndex(box->count() - 1);
                }
                bar->addWidget(box);
                connect(box, &QComboBox::activated, this, [this, box, width](int index) {
                    const double v = box->itemData(index).toDouble();
                    if (width)
                        m_view->setFixtureSize(v, m_view->fixtureHeight());
                    else
                        m_view->setFixtureSize(m_view->fixtureWidth(), v);
                });
            };
            if (!spec.widths.empty())
                sizeCombo(tr(" Width "), spec.widths, m_view->fixtureWidth(), spec.width, true);
            if (!spec.heights.empty())
                sizeCombo(tr("  Height "), spec.heights, m_view->fixtureHeight(), spec.height, false);
            if (isCabinet(spec.kind)) {
                bar->addWidget(new QLabel(tr("  Doors "), bar));
                auto *style = new QComboBox(bar);
                for (int i = 0; i <= int(kLastCabinetStyle); ++i)
                    style->addItem(cabinetStyleName(CabinetStyle(i)));
                style->setCurrentIndex(int(m_doc->project().defaults.cabinetDoors));
                bar->addWidget(style);
                connect(style, &QComboBox::activated, this, [this](int index) {
                    m_doc->project().defaults.cabinetDoors = CabinetStyle(index);  // a drawing default, not an edit
                });
            }
            label(tr("R turns it. Change any of it later in Details."), false);
            break;
        }
        case Tool::Deck: label(tr("Height and railing are in Details once it's placed."), false); break;
        default: break;
        }
    }
    auto *spacer = new QWidget(bar);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    bar->addWidget(spacer);
    if (m_viewControls) {
        bar->addAction(m_viewControls);
        bar->addSeparator();
    }
    // Plan settings, not tools: icons only, with their names on the hover card.
    // Snap and Ortho, with their arrows (mainwindow_snap.cpp).
    bar->addAction(m_snapControls ? static_cast<QAction *>(m_snapControls) : m_snapAction);
    for (QAction *a : {m_metric, m_darkAction}) {
        a->setProperty("iconOnly", true);
        bar->addAction(a);
    }
    for (QAction *a : bar->actions()) {
        if (!a->property("iconOnly").toBool())
            continue;
        if (auto *button = qobject_cast<QToolButton *>(bar->widgetForAction(a))) {
            // Kept icon-only when the bar's style changes.
            button->setToolButtonStyle(Qt::ToolButtonIconOnly);
            disconnect(bar, &QToolBar::toolButtonStyleChanged, button, nullptr);
            connect(bar, &QToolBar::toolButtonStyleChanged, button, [button] { button->setToolButtonStyle(Qt::ToolButtonIconOnly); });
        }
    }
    fitToolbars();
}

void MainWindow::createFloorControls()
{
    // Floor and Show sit at the right end of the options bar, so the tools bar
    // above keeps its room for the tools on a laptop screen.
    auto *box = new QWidget(this);
    auto *row = new QHBoxLayout(box);
    row->setContentsMargins(6, 0, 6, 0);
    row->setSpacing(6);
    auto *floorLabel = new QLabel(tr("Floor"), box);
    floorLabel->setStyleSheet(QStringLiteral("color: %1;").arg(theme().mutedText.name()));
    floorLabel->setObjectName(QStringLiteral("optionsCaption"));
    row->addWidget(floorLabel);
    m_floors = new QComboBox(box);
    m_floors->setMinimumContentsLength(9);
    m_floors->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_floors->setToolTip(tr("The floor you are drawing on. The floor below shows as faint outlines."));
    row->addWidget(m_floors);
    connect(m_floors, &QComboBox::activated, this, [this](int index) {
        m_doc->project().setActiveLevel(m_floors->itemData(index).toULongLong());
        m_doc->notifyChanged();  // switching floors is not an edit, so it is not in undo history
    });
    auto *showLabel = new QLabel(tr("Show"), box);
    showLabel->setStyleSheet(floorLabel->styleSheet());
    showLabel->setObjectName(QStringLiteral("optionsCaption"));
    row->addSpacing(6);
    row->addWidget(showLabel);
    m_planMode = new QComboBox(box);
    for (const hewn::PlanViewInfo &v : hewn::planViews())  // each view shows its own layer set (Layers panel)
        m_planMode->addItem(v.name, v.key);
    m_planMode->setToolTip(tr("Draw on the floor plan, or see the drawings worked out from it. Each view shows its own layers."));
    m_planMode->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_planMode->setMinimumContentsLength(11);
    row->addWidget(m_planMode);
    m_viewControls = new QWidgetAction(this);
    m_viewControls->setDefaultWidget(box);
    updateOptionsBar(m_view->tool());
    connect(m_planMode, &QComboBox::activated, this, [this](int index) { showView(m_planMode->itemData(index).toString()); });

    QMenu *menu = menuBar()->addMenu(tr("F&loors"));
    QAction *above = m_addFloorAbove = menu->addAction(tr("Add floor above, with the same exterior walls"), this, [this] {
        floorEdit(tr("Add floor"), [](Project &p) {
            const Id from = p.levels().back().id;
            const Id id = p.addLevelAbove();
            // Copy the top floor's exterior walls so the new floor starts with the house's shape.
            std::vector<Wall> copies;
            for (const Wall &w : p.walls())
                if (w.level == from && w.kind == WallKind::Exterior)
                    copies.push_back(w);
            for (Wall w : copies) {
                w.id = p.nextId();
                w.level = id;
                w.height = p.defaults.wallHeight;
                p.addWall(w);
            }
            p.setActiveLevel(id);
        });
    });
    above->setToolTip(tr("Starts the new floor with the exterior walls of the top floor"));
    menu->addAction(tr("Copy this floor up…"), this, [this] {
        if (copyFloorUpDialog(m_doc, this))
            m_view->zoomToFit();
    })->setToolTip(tr("A new floor above, started from this one: its outline, windows, and if you like its walls, rooms and baths"));
    menu->addAction(tr("Add empty floor above"), this, [this] {
        floorEdit(tr("Add floor"), [](Project &p) { p.setActiveLevel(p.addLevelAbove()); });
    });
    menu->addAction(tr("Add basement"), this, [this] {
        floorEdit(tr("Add basement"), [](Project &p) { p.setActiveLevel(p.addLevelBelow()); });
    });
    menu->addAction(tr("Add split level…"), this, [this] {
        const Project &p = m_doc->project();
        const Level *from = p.level(p.activeLevel());
        if (!from)
            return;
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Add split level"));
        auto *form = new QFormLayout(&dialog);
        auto *intro = new QLabel(tr("A split level is one wing of the house a half flight up or down from %1. Draw its walls where that "
                                    "wing goes. A lower level with nothing under it gets its own slab and footing and the ground falls "
                                    "toward it; an upper level over it needs nothing more. Stairs between them work out their own risers.")
                                     .arg(from->name),
                                 &dialog);
        intro->setWordWrap(true);
        form->addRow(intro);
        auto *way = new QComboBox(&dialog);
        way->addItem(tr("Down a half flight"), false);
        way->addItem(tr("Up a half flight"), true);
        form->addRow(tr("Where"), way);
        auto *rise = new QDoubleSpinBox(&dialog);
        const bool metric = p.unitSystem == units::System::Metric;
        const double k = metric ? 1.0 : units::kMmPerInch;
        rise->setDecimals(metric ? 0 : 1);
        rise->setRange(units::inches(24) / k, units::inches(96) / k);
        rise->setSuffix(metric ? QStringLiteral(" mm") : QStringLiteral(" in"));
        rise->setValue(splitRise(p, from->id) / k);
        rise->setToolTip(tr("Floor to floor between the two levels; half the storey height is usual"));
        form->addRow(tr("Floor to floor"), rise);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        form->addRow(buttons);
        if (dialog.exec() != QDialog::Accepted)
            return;
        const Id fromId = from->id;
        const bool up = way->currentData().toBool();
        const double r = rise->value() * k;
        floorEdit(tr("Add split level"), [fromId, up, r](Project &q) { q.setActiveLevel(addSplitLevel(q, fromId, up, r)); });
    })->setToolTip(tr("A wing a half flight up or down from this floor, with its own foundation where nothing is under it"));
    menu->addAction(tr("Bonus room in the trusses…"), this, &MainWindow::editBonusRoom)
        ->setToolTip(tr("A room framed into the roof trusses over the top floor: knee walls, sloped ceiling and collar ties"));
    menu->addSeparator();
    menu->addAction(tr("Site and lot…"), this, &MainWindow::editSite)
        ->setToolTip(tr("Lot size, setbacks, where the house sits and which way is north"));
    menu->addAction(tr("Show site plan"), this, [this] { setPlanMode(PlanMode::Site); });
    menu->addAction(tr("Import survey points…"), this, [this] {
        if (importSurveyFile(m_doc, this))
            setPlanMode(PlanMode::Site);
    })->setToolTip(tr("A surveyor's point file (CSV in PNEZD order, or DXF) for the ground and its contours"));
    menu->addAction(tr("Ground from USGS by address…"), this, [this] {
        if (lookupUsgsElevations(m_doc, this))
            setPlanMode(PlanMode::Site);
    })->setToolTip(tr("Looks up ground elevations over the lot from the USGS 3D Elevation Program (US addresses)"));
    menu->addAction(tr("Grades and floor height…"), this, [this] { editSiteGrades(m_doc, this); })
        ->setToolTip(tr("Ground at the house corners, a benchmark, and a suggested finished floor elevation"));
    menu->addAction(tr("Clear survey"), this, [this] { clearSurvey(m_doc, this); });
    auto siteEdit = [this](const QString &undoText, const std::function<void(Project &)> &change) {
        Project before = m_doc->project();
        change(m_doc->project());
        m_doc->notifyChanged();
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, undoText, std::move(before), m_doc->project()));
        setPlanMode(PlanMode::Site);
    };
    auto *drainage = menu->addAction(tr("Show drainage and driveway slope"));
    drainage->setCheckable(true);
    drainage->setToolTip(tr("Arrows falling 5% away from the house on the site plan, checked against the grades, and the driveway's slope"));
    connect(menu, &QMenu::aboutToShow, drainage, [this, drainage] { drainage->setChecked(m_doc->project().site.showDrainage); });
    connect(drainage, &QAction::triggered, this, [siteEdit](bool on) {
        siteEdit(on ? tr("Show drainage") : tr("Hide drainage"), [on](Project &p) { p.site.showDrainage = on; });
    });
    menu->addAction(tr("Add swales on the uphill side"), this, [this, siteEdit] {
        const SitePlan plan = sitePlan(m_doc->project());
        const std::vector<Polygon> sw = suggestSwales(m_doc->project(), plan);
        if (sw.empty()) {
            showBanner(siteGround(plan, plan.empty() ? Vec2{} : centroid(plan.footprint))
                           ? tr("The ground falls away from the house on every side, so no swale is needed.")
                           : tr("Swales follow the ground: enter lot corner grades under Site and lot…, or import a survey, first."),
                       false, tr("Swales"));
            return;
        }
        siteEdit(tr("Add swales"), [sw](Project &p) {
            p.site.swales = sw;
            p.site.showDrainage = true;
        });
    })->setToolTip(tr("Swales about 10' out from the walls where the ground runs toward the house, carrying water around it"));
    menu->addAction(tr("Clear swales"), this, [siteEdit] { siteEdit(tr("Clear swales"), [](Project &p) { p.site.swales.clear(); }); });
    // Planting and exterior lighting on the site plan.
    QMenu *land = menu->addMenu(tr("Landscape"));
    for (int k = 0; k <= int(kLastLandscapeKind); ++k) {
        land->addAction(tr("Place %1").arg(landscapeKindName(LandscapeKind(k)).toLower()), this, [this, k] {
            setPlanMode(PlanMode::Site);
            m_view->startSiteTool(k + 1);
        });
        if (LandscapeKind(k) == LandscapeKind::Groundcover)
            land->addSeparator();
    }
    land->addSeparator();
    land->addAction(tr("Plant the front of the house"), this, [this, siteEdit] {
        int n = 0;
        siteEdit(tr("Plant the front"), [&n](Project &p) { n = autoPlanting(p); });
        statusBar()->showMessage(n ? tr("%n plant(s) placed along the front. Click one to change the plant; drag to move.", nullptr, n)
                                   : tr("Nothing placed: draw the house's outside walls first."),
                                 8000);
    })->setToolTip(tr("Foundation shrubs along the walls facing the street, ornamental trees off the front corners and a shade tree in the yard"));
    land->addAction(tr("Exterior lighting"), this, [this, siteEdit] {
        ExteriorLighting n;
        siteEdit(tr("Exterior lighting"), [&n](Project &p) { n = autoExteriorLighting(p); });
        statusBar()->showMessage(tr("%1 wall lights by the doors, %2 path lights, %3 post light(s), and uplights under the trees.")
                                     .arg(n.wallLights)
                                     .arg(n.pathLights)
                                     .arg(n.postLights),
                                 8000);
    })->setToolTip(tr("Wall lights by the outside doors and garage, path lights along walks, a post light at the street, uplights under trees"));
    land->addAction(tr("Clear landscaping"), this, [siteEdit] {
        siteEdit(tr("Clear landscaping"), [](Project &p) { p.site.landscape.clear(); });
    });
    menu->addAction(tr("Foundation…"), this, &MainWindow::editFoundation)
        ->setToolTip(tr("Slab or crawlspace, footing sizes and frost depth"));
    menu->addAction(tr("Show foundation plan"), this, [this] { setPlanMode(PlanMode::Foundation); });
    menu->addAction(tr("Electrical plan for this floor…"), this, &MainWindow::autoElectricalPlan)
        ->setToolTip(tr("Outlets spaced to code, counter and bath GFCIs, lights and fans by room, switches at the doors and smoke alarms"));
    // Posts, piers and girders under a framed floor.
    auto framedOnly = [this] {
        if (hasFramedFloor(m_doc->project().foundation.kind))
            return true;
        showBanner(tr("Posts and girders carry a framed floor: choose a crawlspace or basement under Foundation… first."), false,
                   tr("Posts and girders"));
        return false;
    };
    menu->addAction(tr("Add post or pier"), this, [this, framedOnly] {
        if (!framedOnly())
            return;
        setPlanMode(PlanMode::Foundation);
        m_view->startFoundationTool(1);
    })->setToolTip(tr("Click on the foundation plan to place a post or pier; near a girder it lands on its line"));
    menu->addAction(tr("Add girder"), this, [this, framedOnly] {
        if (!framedOnly())
            return;
        setPlanMode(PlanMode::Foundation);
        m_view->startFoundationTool(2);
    })->setToolTip(tr("Click where a girder starts and ends; ends on a foundation wall bear in a pocket"));
    QMenu *joists = menu->addMenu(tr("Floor joists run"));
    for (const auto &[run, name] : {std::pair{JoistRun::Auto, tr("The short way (automatic)")}, std::pair{JoistRun::NorthSouth, tr("Up and down the plan")},
                                    std::pair{JoistRun::EastWest, tr("Across the plan")}}) {
        QAction *a = joists->addAction(name, this, [this, run] {
            if (m_doc->project().foundation.joistRun == run)
                return;
            Project before = m_doc->project();
            m_doc->project().foundation.joistRun = run;
            m_doc->notifyChanged();
            m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Change joist direction"), std::move(before), m_doc->project()));
        });
        a->setCheckable(true);
        connect(joists, &QMenu::aboutToShow, a, [this, a, run] { a->setChecked(m_doc->project().foundation.joistRun == run); });
    }
    menu->addAction(tr("Posts and girders back to automatic"), this, [this] {
        if (!m_doc->project().foundation.customSupports)
            return;
        Project before = m_doc->project();
        resetSupports(m_doc->project());
        m_doc->notifyChanged();
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Automatic posts and girders"), std::move(before), m_doc->project()));
    })->setToolTip(tr("Forget the posts and girders placed by hand and work them out from the walls again"));
    menu->addSeparator();
    menu->addAction(tr("Rename this floor…"), this, [this] {
        const Level *l = m_doc->project().level(m_doc->project().activeLevel());
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Rename floor"), tr("Name"), QLineEdit::Normal, l->name, &ok);
        if (ok && !name.trimmed().isEmpty() && name != l->name)
            floorEdit(tr("Rename floor"), [&](Project &p) { p.renameLevel(p.activeLevel(), name); });
    });
    menu->addAction(tr("Delete this floor"), this, [this] {
        const Project &p = m_doc->project();
        if (p.levels().size() <= 1) {
            showBanner(tr("A house needs at least one floor."), false, tr("Delete floor"));
            return;
        }
        const QString name = p.level(p.activeLevel())->name;
        floorEdit(tr("Delete floor"), [](Project &q) { q.removeLevel(q.activeLevel()); });
        showBanner(tr("Deleted “%1” and everything on it.").arg(name), true);
    });
    createSketchMenu();
    createRemodelMenu();
}

// Commands that were only in the menu bar get toolbar buttons, each a drop-down
// of the same actions (so shortcuts, checks and enabled states stay in step).
void MainWindow::createToolbarMenus()
{
    auto plain = [](QString t) { return t.remove(QLatin1Char('&')).remove(QStringLiteral("…")).trimmed(); };
    std::function<QAction *(QMenu *, const QString &)> findIn = [&](QMenu *m, const QString &text) -> QAction * {
        for (QAction *a : m->actions()) {
            if (a->menu()) {
                if (plain(a->text()) == text)
                    return a;
                if (QAction *f = findIn(a->menu(), text))
                    return f;
            } else if (!a->isSeparator() && plain(a->text()) == text) {
                return a;
            }
        }
        return nullptr;
    };
    auto find = [&](const QString &text) -> QAction * {
        for (QAction *top : menuBar()->actions())
            if (top->menu())
                if (QAction *a = findIn(top->menu(), text))
                    return a;
        return nullptr;
    };
    auto findTool = [&](const QString &text) -> QAction * {
        for (QAction *a : m_toolsBar->actions())
            if (plain(a->text()) == text || plain(a->iconText()) == text)
                return a;
        return nullptr;
    };
    // A drop-down button: entries are action texts, "-" a separator.
    auto dropDown = [&](const QString &label, const char *icon, const QString &tip, const QStringList &entries) {
        auto *menu = new QMenu(this);
        for (const QString &e : entries) {
            if (e == QLatin1String("-")) {
                menu->addSeparator();
            } else if (QAction *a = find(e)) {
                if (a->menu())
                    menu->addMenu(a->menu());
                else
                    menu->addAction(a);
            }
        }
        auto *a = new QAction(toolIcon(QLatin1String(icon)), label, this);
        a->setToolTip(tip);
        a->setMenu(menu);
        return a;
    };
    auto insertAfter = [&](QAction *after, QAction *a, bool separatorBefore = false) {
        const QList<QAction *> all = m_toolsBar->actions();
        const int i = after ? int(all.indexOf(after)) : -1;
        QAction *before = i >= 0 && i + 1 < all.size() ? all[i + 1] : nullptr;
        if (separatorBefore)
            m_toolsBar->insertSeparator(before);
        m_toolsBar->insertAction(before, a);
        if (auto *button = qobject_cast<QToolButton *>(m_toolsBar->widgetForAction(a)))
            button->setPopupMode(QToolButton::InstantPopup);
    };

    QAction *modify = dropDown(tr("Modify"), "modify", tr("Align, space, offset, mirror, rotate and move point to point"),
                               {QStringLiteral("Align and space"), QStringLiteral("Offset wall"), QStringLiteral("Line up wall faces"), QStringLiteral("Center between walls"), QStringLiteral("Match properties"), QStringLiteral("-"),
                                QStringLiteral("Move point to point"), QStringLiteral("Copy point to point"), QStringLiteral("Duplicate"), QStringLiteral("-"),
                                QStringLiteral("Mirror left to right"), QStringLiteral("Mirror top to bottom"),
                                QStringLiteral("Rotate 90° clockwise"), QStringLiteral("Rotate 90° counterclockwise")});
    insertAfter(findTool(tr("Select")), modify);

    QAction *floors = dropDown(tr("Floors"), "floors", tr("Add, rename and delete floors, basements and a bonus room"),
                               {QStringLiteral("Add floor above, with the same exterior walls"), QStringLiteral("Add empty floor above"),
                                QStringLiteral("Add basement"), QStringLiteral("Add split level"), QStringLiteral("Bonus room in the trusses"), QStringLiteral("-"),
                                QStringLiteral("Rename this floor"), QStringLiteral("Delete this floor")});
    insertAfter(findTool(tr("Stairs")), floors);

    QAction *site = dropDown(tr("Terrain"), "terrain", tr("The lot, terrain and site plan: lot lines, setbacks, grades and the plot plan"),
                             {QStringLiteral("Site and lot"), QStringLiteral("Show site plan"), QStringLiteral("-"), QStringLiteral("Import survey points"),
                              QStringLiteral("Ground from USGS by address"), QStringLiteral("Grades and floor height"), QStringLiteral("Clear survey"),
                              QStringLiteral("-"), QStringLiteral("Export plot plan")});
    QAction *foundation = findTool(tr("Foundation"));
    insertAfter(foundation, site);
    if (foundation) {
        // Foundation: its settings and its plan, in one drop-down.
        auto *menu = new QMenu(this);
        if (QAction *f = find(QStringLiteral("Foundation")))
            menu->addAction(f);
        for (const char *name : {"Show foundation plan", "Add post or pier", "Add girder", "Floor joists run", "Posts and girders back to automatic"})
            if (QAction *f = find(QString::fromLatin1(name)))
                menu->addAction(f);
        foundation->setMenu(menu);
        if (auto *button = qobject_cast<QToolButton *>(m_toolsBar->widgetForAction(foundation)))
            button->setPopupMode(QToolButton::InstantPopup);  // like the other drop-downs; Foundation… is its first entry
    }

    QAction *drawings = dropDown(tr("Drawings"), "drawings", tr("Elevations, sections, construction details, schedules and the story pole"),
                                 {QStringLiteral("Elevations"), QStringLiteral("Sections"), QStringLiteral("Construction details"),
                                  QStringLiteral("Interior elevations"), QStringLiteral("Door and window schedules"),
                                  QStringLiteral("Story pole"), QStringLiteral("-"), QStringLiteral("Plan dimensions")});
    QAction *planSet = dropDown(tr("Plan Set"), "planset", tr("Put the drawings on sheets and export them: PDF, DXF for CAD, plot plan"),
                                {QStringLiteral("Plan set"), QStringLiteral("Send to plan set"), QStringLiteral("Plan set settings"), QStringLiteral("Project information"), QStringLiteral("Export plan as PDF"), QStringLiteral("Export for CAD (DXF)"),
                                 QStringLiteral("Export plot plan"), QStringLiteral("-"), QStringLiteral("Materials and costs")});
    QAction *show3d = findTool(tr("3D"));
    insertAfter(show3d, drawings);
    insertAfter(drawings, planSet);

    QAction *more = dropDown(tr("Remodel"), "sketch", tr("Trace a hand sketch or photo, and mark what is existing, removed or new"),
                             {QStringLiteral("Build plan from a picture"), QStringLiteral("Trace a sketch"), QStringLiteral("Set scale"), QStringLiteral("Move sketch"), QStringLiteral("Show sketch"),
                              QStringLiteral("Remove sketch"), QStringLiteral("-"), QStringLiteral("Mark whole floor as existing"),
                              QStringLiteral("Mark selection as existing"), QStringLiteral("Mark selection to be removed"),
                              QStringLiteral("Mark selection as new"), QStringLiteral("Remodel settings")});
    insertAfter(planSet, more);
}

void MainWindow::markSelection(Phase phase)
{
    const auto ids = m_scene->selectedIds();
    if (ids.empty()) {
        statusBar()->showMessage(tr("Select walls, doors, windows, fixtures or rooms first"), 4000);
        return;
    }
    const QString what = phase == Phase::New        ? tr("Mark as new")
                         : phase == Phase::Existing ? tr("Mark as existing")
                                                    : tr("Mark to be removed");
    m_view->applyEdit(what, [&ids, phase](Project &p) {
        for (Id id : ids) {
            if (const Wall *w = p.wall(id)) {
                Wall c = *w;
                c.phase = phase;
                p.replaceWall(c);
            } else if (const Opening *o = p.opening(id)) {
                Opening c = *o;
                c.phase = phase;
                p.replaceOpening(c);
            } else if (const Fixture *f = p.fixture(id)) {
                Fixture c = *f;
                c.phase = phase;
                p.replaceFixture(c);
            } else if (const Room *r = p.room(id)) {
                Room c = *r;
                c.phase = phase == Phase::Demolish ? Phase::Existing : phase;  // a room's floor stays or is redone
                p.replaceRoom(c);
            }
        }
    });
}

void MainWindow::createRemodelMenu()
{
    QMenu *menu = menuBar()->addMenu(tr("&Remodel"));
    menu->setToolTipsVisible(true);
    menu->addAction(tr("Mark whole floor as existing"), this, [this] {
        m_view->applyEdit(tr("Mark floor as existing"), [](Project &p) {
            const Id level = p.activeLevel();
            for (Wall w : p.walls())
                if (w.level == level && w.phase == Phase::New) {
                    w.phase = Phase::Existing;
                    p.replaceWall(w);
                }
            for (Opening o : p.openings())
                if (const Wall *w = p.wall(o.wallId); w && w->level == level && o.phase == Phase::New) {
                    o.phase = Phase::Existing;
                    p.replaceOpening(o);
                }
            for (Fixture f : p.fixtures())
                if (f.level == level && f.phase == Phase::New) {
                    f.phase = Phase::Existing;
                    p.replaceFixture(f);
                }
            for (Room r : p.rooms())
                if (r.level == level && r.phase == Phase::New) {
                    r.phase = Phase::Existing;
                    p.replaceRoom(r);
                }
        });
        statusBar()->showMessage(tr("Everything on this floor is now existing. Draw the new work, and mark what comes out."), 8000);
    })->setToolTip(tr("Start a remodel: draw or trace the house as it is, then mark it all existing"));
    menu->addSeparator();
    QAction *existing = menu->addAction(tr("Mark selection as existing"), this, [this] { markSelection(Phase::Existing); });
    existing->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_E));
    existing->setToolTip(tr("Already there and staying: drawn light grey and left off the materials list"));
    QAction *demo = menu->addAction(tr("Mark selection to be removed"), this, [this] { markSelection(Phase::Demolish); });
    demo->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_D));
    demo->setToolTip(tr("Comes out: drawn dashed, left out of 3D and elevations, and listed under Demolition"));
    QAction *fresh = menu->addAction(tr("Mark selection as new"), this, [this] { markSelection(Phase::New); });
    fresh->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_N));
    menu->addSeparator();
    menu->addAction(tr("Remodel settings…"), this, [this] {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Remodel settings"));
        auto *form = new QFormLayout(&dialog);
        form->addRow(new QLabel(tr("Once anything is marked existing, the materials list counts only the new work.\n"
                                   "Tick what stays as it is on the existing house:"), &dialog));
        const RemodelSettings now = m_doc->project().remodel;
        auto *foundation = new QCheckBox(tr("Keep the existing foundation"), &dialog);
        foundation->setChecked(now.keepFoundation);
        auto *roof = new QCheckBox(tr("Keep the existing roof"), &dialog);
        roof->setChecked(now.keepRoof);
        auto *siding = new QCheckBox(tr("Keep the existing siding (side only new exterior walls)"), &dialog);
        siding->setChecked(now.keepSiding);
        form->addRow(foundation);
        form->addRow(roof);
        form->addRow(siding);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        form->addRow(buttons);
        if (dialog.exec() != QDialog::Accepted)
            return;
        RemodelSettings next{foundation->isChecked(), roof->isChecked(), siding->isChecked()};
        m_view->applyEdit(tr("Change remodel settings"), [next](Project &p) { p.remodel = next; });
    })->setToolTip(tr("Whether the foundation, roof and siding are new or stay as they are"));
}

void MainWindow::createSketchMenu()
{
    QMenu *menu = menuBar()->addMenu(tr("S&ketch"));
    menu->setToolTipsVisible(true);
    menu->addAction(tr("Build plan from a picture…"), this, &MainWindow::importFloorPlanPicture)
        ->setToolTip(tr("Read the walls, doors and windows in a floor plan picture, scan or PDF and build them on this floor"));
    menu->addAction(tr("Trace a sketch…"), this, &MainWindow::importSketch)
        ->setToolTip(tr("Put a photo, scan or PDF of a drawing under this floor and draw walls over it"));
    menu->addSeparator();
    auto *scale = menu->addAction(tr("Set scale…"), this, [this] {
        setPlanMode(PlanMode::Floor);
        m_view->setTool(Tool::TraceScale);
    });
    scale->setToolTip(tr("Click both ends of a line you know the length of, then type it"));
    auto *move = menu->addAction(tr("Move sketch"), this, [this] {
        setPlanMode(PlanMode::Floor);
        m_view->setTool(Tool::TraceMove);
    });
    move->setToolTip(tr("Line a corner of the sketch up with a corner you've drawn"));
    auto *turn = menu->addAction(tr("Turn a quarter turn"), this, [this] {
        m_view->applyEdit(tr("Turn sketch"), [](Project &p) {
            TraceImage *t = traceFor(p, p.activeLevel());
            QImage image;
            if (!t || !image.loadFromData(t->image))
                return;
            // Turn about the middle, so the sketch stays where it is on screen.
            const Vec2 centre = tracePixelToModel(*t, {image.width() / 2.0, image.height() / 2.0});
            image = image.transformed(QTransform().rotate(90));
            t->image = encodeSketch(image);
            t->origin = centre + Vec2{-image.width() * t->mmPerPixel / 2, image.height() * t->mmPerPixel / 2};
        });
    });
    QMenu *strength = menu->addMenu(tr("Fade"));
    for (auto [label, opacity] : {std::pair{tr("Faint"), 0.25}, {tr("Medium"), 0.5}, {tr("Strong"), 0.8}}) {
        QAction *a = strength->addAction(label, this, [this, opacity] {
            m_view->applyEdit(tr("Fade sketch"), [opacity](Project &p) {
                if (TraceImage *t = traceFor(p, p.activeLevel()))
                    t->opacity = opacity;
            });
        });
        a->setData(opacity);
        a->setCheckable(true);
    }
    auto *show = menu->addAction(tr("Show sketch"), this, [this](bool on) {
        m_view->applyEdit(on ? tr("Show sketch") : tr("Hide sketch"), [on](Project &p) {
            if (TraceImage *t = traceFor(p, p.activeLevel()))
                t->visible = on;
        });
    });
    show->setCheckable(true);
    menu->addSeparator();
    auto *remove = menu->addAction(tr("Remove sketch"), this, [this] {
        m_view->applyEdit(tr("Remove sketch"), [](Project &p) { removeTrace(p, p.activeLevel()); });
    });
    connect(menu, &QMenu::aboutToShow, this, [=, this] {
        const TraceImage *t = traceFor(m_doc->project(), m_doc->project().activeLevel());
        for (QAction *a : {scale, move, turn, show, remove})
            a->setEnabled(t);
        strength->setEnabled(t);
        show->setChecked(t && t->visible);
        for (QAction *a : strength->actions())
            a->setChecked(t && std::abs(a->data().toDouble() - t->opacity) < 0.01);
    });
}

void MainWindow::importSketch()
{
    QSettings settings;
    const QString path = QFileDialog::getOpenFileName(this, tr("Trace a sketch"), settings.value("sketchDir").toString(),
                                                      sketchFileFilter());
    if (path.isEmpty())
        return;
    settings.setValue("sketchDir", QFileInfo(path).absolutePath());
    QString error;
    const LoadedSketch sketch = loadSketch(path, this, &error);
    if (sketch.image.isNull()) {
        if (!error.isEmpty())
            QMessageBox::warning(this, tr("Trace a sketch"), error);
        return;
    }
    TraceImage t;
    t.level = m_doc->project().activeLevel();
    t.image = encodeSketch(sketch.image);
    const QPointF c = m_view->mapToScene(m_view->viewport()->rect().center());
    const Vec2 centre{c.x(), -c.y()};
    // A first guess until the scale is set: a printed plan at 1/4" = 1', or a photo about 50' across.
    if (sketch.dotsPerInch > 0)
        fitTraceWidth(t, sketch.image.width(), centre, sketch.image.height(),
                      sketch.image.width() / sketch.dotsPerInch * units::inches(48));
    else
        fitTraceWidth(t, sketch.image.width(), centre, sketch.image.height(), units::feet(50));
    const bool replacing = traceFor(m_doc->project(), t.level);
    floorEdit(replacing ? tr("Replace sketch") : tr("Trace a sketch"), [&](Project &p) { setTrace(p, t); });
    setPlanMode(PlanMode::Floor);
    m_view->zoomToFit();
    m_view->setTool(Tool::TraceScale);
    statusBar()->showMessage(tr("Now set the sketch's scale: click both ends of a line you know the length of."), 15000);
}

void MainWindow::importFloorPlanPicture()
{
    const QString title = tr("Build plan from a picture");
    QSettings settings;
    const QString path = QFileDialog::getOpenFileName(this, title, settings.value("sketchDir").toString(), sketchFileFilter());
    if (path.isEmpty())
        return;
    settings.setValue("sketchDir", QFileInfo(path).absolutePath());
    QString error;
    const LoadedSketch sketch = loadSketch(path, this, &error);
    if (sketch.image.isNull()) {
        if (!error.isEmpty())
            QMessageBox::warning(this, title, error);
        return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QImage image = straightenPlanImage(sketch.image);
    const PlanReading reading = readFloorPlan(toGrayImage(image));
    QApplication::restoreOverrideCursor();
    if (reading.walls.size() < 3) {
        const auto answer = QMessageBox::question(
            this, title,
            tr("HewnHome couldn't find the walls in this picture. It reads plans whose walls are drawn thick "
               "(filled, grey or as two lines) and square to the page.\n\nPut it under the plan to trace by hand instead?"));
        if (answer == QMessageBox::Yes) {
            TraceImage t;
            t.level = m_doc->project().activeLevel();
            t.image = encodeSketch(image);
            fitTraceWidth(t, image.width(), {0, 0}, image.height(), units::feet(50));
            floorEdit(tr("Trace a sketch"), [&](Project &p) { setTrace(p, t); });
            setPlanMode(PlanMode::Floor);
            m_view->setTool(Tool::TraceScale);
            statusBar()->showMessage(tr("Now set the sketch's scale: click both ends of a line you know the length of."), 15000);
        }
        return;
    }
    const Project &current = m_doc->project();
    const Id level = current.activeLevel();
    const bool hasWalls = std::any_of(current.allWalls().begin(), current.allWalls().end(), [&](const Wall &w) { return w.level == level; });
    PlanImportDialog dialog(image, reading, current, hasWalls, this);
    if (dialog.exec() != QDialog::Accepted || dialog.mmPerPixel() <= 0)
        return;
    const double s = dialog.mmPerPixel();
    // The house's outside corner at the bottom left lands on the origin.
    const Vec2 origin{-reading.left * s, reading.bottom * s};
    PlanBuildResult built;
    floorEdit(title, [&](Project &p) {
        if (dialog.replaceFloor()) {
            std::vector<Id> walls, rooms;
            for (const Wall &w : p.allWalls())
                if (w.level == level)
                    walls.push_back(w.id);
            for (const Room &r : p.rooms())
                if (r.level == level)
                    rooms.push_back(r.id);
            for (Id id : walls)
                p.removeWall(id);
            for (Id id : rooms)
                p.removeRoom(id);
        }
        built = buildReadPlan(p, reading, s, origin, dialog.openings(), dialog.rooms());
        if (dialog.keepPicture()) {
            TraceImage t;
            t.level = level;
            t.image = encodeSketch(image);
            t.origin = origin;
            t.mmPerPixel = s;
            t.opacity = 0.35;
            setTrace(p, t);
        } else {
            removeTrace(p, level);
        }
    });
    setPlanMode(PlanMode::Floor);
    m_view->setTool(Tool::Select);
    m_view->zoomToFit();
    statusBar()->showMessage(tr("Built %1 walls, %2 doors, %3 windows and %4 rooms. Check them against the picture; "
                                "Sketch > Show sketch hides it.")
                                 .arg(built.walls).arg(built.doors).arg(built.windows).arg(built.rooms),
                             20000);
}

void MainWindow::refresh()
{
    const Project &p = m_doc->project();
    m_scene->rebuild(p);

    m_updatingLayers = true;
    m_layers->clear();
    for (const Layer &l : p.layers()) {
        auto *item = new QListWidgetItem(l.name, m_layers);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
        item->setCheckState(l.visible ? Qt::Checked : Qt::Unchecked);
        item->setData(Qt::UserRole, QVariant::fromValue<qulonglong>(l.id));
        if (l.locked) {
            item->setIcon(toolIcon(QStringLiteral("lock")));
            item->setToolTip(tr("Locked: it shows, but can't be picked or changed. Right-click to unlock."));
        } else {
            item->setToolTip(tr("Tick to show, untick to hide. Right-click to lock it."));
        }
    }
    m_updatingLayers = false;

    refreshLayerSetControls();

    if (p.levels().size() > 1)
        m_totals->setText(tr("This floor %1, whole house %2")
                              .arg(units::formatArea(p.roomAreaOnLevel(p.activeLevel()), p.unitSystem),
                                   units::formatArea(p.totalRoomArea(), p.unitSystem)));
    else
        m_totals->setText(tr("%n room(s), %1", nullptr, int(p.rooms().size()))
                              .arg(units::formatArea(p.totalRoomArea(), p.unitSystem)));

    // Floors list, top floor first like a building directory.
    const QSignalBlocker block(m_floors);
    m_floors->clear();
    for (auto it = p.levels().rbegin(); it != p.levels().rend(); ++it)
        m_floors->addItem(it->name, QVariant::fromValue<qulonglong>(it->id));
    m_floors->setCurrentIndex(m_floors->findData(QVariant::fromValue<qulonglong>(p.activeLevel())));
    if (m_steps)
        m_steps->refresh(p, m_planSetSaved);
    if (m_metric)
        m_metric->setChecked(p.unitSystem == units::System::Metric);
    refreshSendButton();
    updateTitle();
}

void MainWindow::createStepBar()
{
    addToolBarBreak();
    QToolBar *bar = addToolBar(tr("Steps"));
    bar->setMovable(false);
    m_steps = new StepBar(bar);
    bar->addWidget(m_steps);
    // The steps help new users; anyone can hide them, and the choice is remembered.
    QAction *show = bar->toggleViewAction();
    show->setText(tr("Show &Steps"));
    show->setToolTip(tr("The guided steps through a plan: rooms, doors and windows, floors, kitchen and bath, roof, plan set"));
    m_viewMenu->insertAction(m_viewMenu->actions().value(3), show);
    bar->setVisible(QSettings().value(QStringLiteral("showSteps"), true).toBool());
    connect(show, &QAction::triggered, this, [](bool on) { QSettings().setValue(QStringLiteral("showSteps"), on); });
    connect(m_steps, &StepBar::hideRequested, this, [bar] {
        bar->hide();
        QSettings().setValue(QStringLiteral("showSteps"), false);
    });
    auto choose = [this](StepBar::Step step) {
        switch (step) {
        case StepBar::Rooms: m_view->setTool(Tool::Room); break;
        case StepBar::Openings: m_view->setTool(Tool::Door); break;
        case StepBar::Floors:
            if (m_doc->project().levels().size() > 1)
                m_view->setTool(Tool::Stairs);
            break;
        case StepBar::Fixtures:
            m_fixtureDock->show();
            m_view->setFixtureKind(m_view->fixtureKind());
            break;
        case StepBar::Roof:
        case StepBar::PlanSet:
        case StepBar::StepCount: m_view->setTool(Tool::Select); break;
        }
    };
    connect(m_steps, &StepBar::stepChosen, this, choose);
    connect(m_steps, &StepBar::actionRequested, this, [this, choose](StepBar::Step step) {
        switch (step) {
        case StepBar::Floors: m_addFloorAbove->trigger(); break;
        case StepBar::Roof: editRoof(); break;
        case StepBar::PlanSet: exportPlanSet(); break;
        default: choose(step); break;
        }
    });
}

void MainWindow::exportPlanSet()
{
    // The plan set opens in its own tab, laid out from its settings the first
    // time; it is edited there and its PDF printed from what is shown.
    if (LayoutTab *tab = planSetTab())
        tab->showPlanSet();
}

bool MainWindow::viewOnScreen(LayoutView &v, QString &name) const
{
    const Project &p = m_doc->project();
    const QString tab = m_viewTabs ? m_viewTabs->tabData(m_viewTabs->currentIndex()).toString() : QString();
    v = LayoutView{};
    if (tab == QLatin1String("plan") || tab == QLatin1String("plan3d")) {
        switch (m_scene->mode()) {
        case PlanMode::Site: v.kind = LayoutViewKind::Site; break;
        case PlanMode::Foundation: v.kind = LayoutViewKind::Foundation; break;
        case PlanMode::Framing: v.kind = LayoutViewKind::Framing; break;
        case PlanMode::Plumbing: v.kind = LayoutViewKind::Plumbing; break;
        case PlanMode::Hvac: v.kind = LayoutViewKind::Hvac; break;
        default: v.kind = m_scene->showWiring() ? LayoutViewKind::Electrical : LayoutViewKind::Plan; break;
        }
        if (v.kind != LayoutViewKind::Site && v.kind != LayoutViewKind::Foundation)
            v.level = p.activeLevel();
    } else if (tab == QLatin1String("3d")) {
        v.kind = LayoutViewKind::Picture3D;
        v.showTitle = false;
    } else if (tab.startsWith(QLatin1String("elev:"))) {
        v.kind = LayoutViewKind::Elevation;
        v.arg = tab.mid(5);
    } else if (tab == QLatin1String("section")) {
        v.kind = LayoutViewKind::Section;
    } else {
        return false;
    }
    name = layoutViewTitle(p, v);
    if (name.isEmpty() || v.kind == LayoutViewKind::Picture3D)
        name = tr("3D view");
    name = name.left(1).toUpper() + name.mid(1);
    return true;
}

void MainWindow::showOnPlanSet(const LayoutView &v)
{
    const auto found = layoutFindDrawing(m_doc->project(), v);
    LayoutTab *t = planSetTab();
    if (!t || found.empty())
        return;
    t->setCurrentSheet(found.front().first);
    t->selectView(found.front().second);
    t->canvas()->setFocus();
}

void MainWindow::refreshSendButton()
{
    if (!m_sendButton)
        return;
    LayoutView v;
    QString name;
    const QString tab = m_viewTabs ? m_viewTabs->tabData(m_viewTabs->currentIndex()).toString() : QString();
    m_sendButton->setVisible(tab != QLatin1String("layout"));  // the plan set has its own Add
    const bool known = viewOnScreen(v, name);
    const QString where = known ? layoutDrawingSheets(m_doc->project(), v) : QString();
    QMenu *menu = m_sendButton->menu();
    menu->clear();
    if (!where.isEmpty()) {
        m_sendButton->setText(tr("✓ On plan set: %1").arg(where));
        m_sendButton->setToolTip(tr("%1 is on sheet %2 of the plan set. Click to go there; the arrow sends another copy or something else.")
                                     .arg(name, where));
        m_sendButton->setProperty("placed", true);
        menu->addAction(tr("Go to it on sheet %1").arg(where.section(QStringLiteral(", "), 0, 0)), this, [this, v] { showOnPlanSet(v); });
        menu->addAction(tr("Send another copy…"), this, &MainWindow::sendToPlanSet);
    } else {
        m_sendButton->setText(known ? tr("Send to plan set") : tr("Send to plan set…"));
        m_sendButton->setToolTip(known ? tr("%1 is not in the plan set yet. Click to put it on a sheet (Ctrl+Shift+L).").arg(name)
                                       : tr("Put a drawing on a sheet of the plan set (Ctrl+Shift+L)"));
        m_sendButton->setProperty("placed", false);
        menu->addAction(tr("Send this view…"), this, &MainWindow::sendToPlanSet);
    }
    menu->addAction(tr("Send something else…"), this, &MainWindow::sendToPlanSet);
    menu->addSeparator();
    menu->addAction(tr("Open the plan set"), this, [this] {
        if (LayoutTab *t = planSetTab())
            t->showPlanSet();
    });
    // The stylesheet picks the colours from the property.
    m_sendButton->style()->unpolish(m_sendButton);
    m_sendButton->style()->polish(m_sendButton);
}

void MainWindow::sendToPlanSet()
{
    const Project &p = m_doc->project();
    if (p.walls().empty()) {
        showBanner(tr("Draw some walls or rooms first."), false, tr("Send to plan set"));
        return;
    }
    struct Choice {
        QString name, group;
        LayoutView view;
    };
    std::vector<Choice> choices;
    QString group;
    auto choice = [&](const QString &name, LayoutViewKind kind, const QString &arg = {}, Id level = 0, bool title = true) {
        LayoutView v;
        v.kind = kind, v.arg = arg, v.level = level, v.showTitle = title;
        choices.push_back({name, group, v});
    };
    const bool many = p.levels().size() > 1;
    const std::vector<std::pair<LayoutViewKind, QString>> planKinds = {
        {LayoutViewKind::Plan, tr("floor plan")}, {LayoutViewKind::Framing, tr("framing plan")}, {LayoutViewKind::Plumbing, tr("plumbing plan")},
        {LayoutViewKind::Hvac, tr("heating and cooling plan")}, {LayoutViewKind::Electrical, tr("electrical plan")}};
    group = tr("Plans");
    for (const auto &[kind, what] : planKinds)
        for (const Level &l : p.levels())
            choice(many ? (l.name.endsWith(QLatin1String("floor"), Qt::CaseInsensitive) && what.startsWith(QLatin1String("floor "))
                               ? QStringLiteral("%1 %2").arg(l.name, what.mid(6))  // "First floor plan"
                               : QStringLiteral("%1 %2").arg(l.name, what))
                        : what.left(1).toUpper() + what.mid(1),
                   kind, {}, l.id);
    choice(tr("Site plan"), LayoutViewKind::Site);
    choice(tr("Foundation plan"), LayoutViewKind::Foundation);
    group = tr("Elevations and sections");
    for (const auto &[f, name] : {std::pair{"S", tr("Front elevation")}, std::pair{"E", tr("Right elevation")}, std::pair{"N", tr("Back elevation")},
                                  std::pair{"W", tr("Left elevation")}})
        choice(name, LayoutViewKind::Elevation, QString::fromLatin1(f));
    choice(tr("Building section"), LayoutViewKind::Section);
    choice(tr("Typical wall section"), LayoutViewKind::WallSection);
    choice(tr("3D view"), LayoutViewKind::Picture3D, {}, 0, false);
    group = tr("Kitchen and bath walls");
    const auto interiors = interiorElevations(p);
    for (size_t i = 0; i < interiors.size(); ++i)
        choice(interiors[i].title, LayoutViewKind::Interior, QString::number(i), 0, false);
    group = tr("Schedules, lists and notes");
    for (const auto &[key, name] : schedulePartNames())
        choice(name, LayoutViewKind::Schedules, key);
    choice(tr("All schedules"), LayoutViewKind::Schedules);
    choice(tr("Materials list"), LayoutViewKind::Materials, {}, 0, false);
    choice(tr("General notes"), LayoutViewKind::Notes, {}, 0, false);
    group = tr("Construction details");
    QStringList details = detailsOnSheets(p);
    for (const QString &id : suggestedDetails(p))
        if (!details.contains(id))
            details << id;
    for (const QString &id : details)
        if (const DetailInfo *d = detailInfo(id))
            choice(QStringLiteral("%1  %2").arg(d->id, d->title), LayoutViewKind::Detail, id);

    // What is on screen comes first, picked.
    LayoutView screenView;
    QString screenName;
    int current = -1;
    if (viewOnScreen(screenView, screenName))
        for (size_t i = 0; i < choices.size() && current < 0; ++i)
            if (layoutSameDrawing(p, choices[i].view, screenView))
                current = int(i);

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Send to plan set"));
    dialog.resize(620, 640);
    auto *col = new QVBoxLayout(&dialog);
    auto *intro = new QLabel(tr("Pick a drawing to put on a sheet. A <b>✓</b> means it is already in the plan set, on the sheet shown."), &dialog);
    intro->setWordWrap(true);
    col->addWidget(intro);
    auto *find = new QLineEdit(&dialog);
    find->setPlaceholderText(tr("Find a drawing…"));
    find->setClearButtonEnabled(true);
    col->addWidget(find);
    auto *list = new QTreeWidget(&dialog);
    list->setColumnCount(2);
    list->setHeaderLabels({tr("Drawing"), tr("In the plan set")});
    list->setRootIsDecorated(false);
    list->setUniformRowHeights(true);
    list->setAlternatingRowColors(false);
    list->header()->setStretchLastSection(false);
    list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    list->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    const QColor placedColor(0x9c, 0xc5, 0x9a), muted(0x8a, 0x84, 0x7c);
    std::map<QString, QTreeWidgetItem *> groups;
    QTreeWidgetItem *currentItem = nullptr;
    for (size_t i = 0; i < choices.size(); ++i) {
        const Choice &c = choices[i];
        QTreeWidgetItem *&g = groups[c.group];
        if (!g) {
            g = new QTreeWidgetItem(list, {c.group});
            g->setFlags(Qt::ItemIsEnabled);
            QFont f = g->font(0);
            f.setBold(true);
            g->setFont(0, f);
            g->setFirstColumnSpanned(true);
            g->setExpanded(true);
        }
        const QString where = layoutDrawingSheets(p, c.view);
        auto *item = new QTreeWidgetItem(g, {int(i) == current ? tr("%1   (on screen)").arg(c.name) : c.name,
                                             where.isEmpty() ? tr("Not yet") : tr("✓ %1").arg(where)});
        item->setData(0, Qt::UserRole, int(i));
        item->setForeground(1, where.isEmpty() ? muted : placedColor);
        if (int(i) == current) {
            QFont f = item->font(0);
            f.setBold(true);
            item->setFont(0, f);
            currentItem = item;
        }
    }
    col->addWidget(list, 1);
    auto *status = new QLabel(&dialog);
    status->setWordWrap(true);
    status->setTextFormat(Qt::RichText);
    auto *showIt = new QPushButton(tr("Go to it"), &dialog);
    auto *statusRow = new QHBoxLayout;
    statusRow->addWidget(status, 1);
    statusRow->addWidget(showIt);
    col->addLayout(statusRow);

    auto *form = new QFormLayout;
    auto *where = new QComboBox(&dialog);
    where->addItem(tr("A new sheet at the end"), -1);
    const LayoutSettings &layout = p.layout;
    for (size_t i = 0; i < layout.sheets.size(); ++i) {
        const int n = int(layout.sheets[i].views.size());
        where->addItem(n ? tr("%1   %2   (%n drawing(s))", nullptr, n).arg(layout.sheets[i].number, layout.sheets[i].title)
                         : tr("%1   %2   (empty)").arg(layout.sheets[i].number, layout.sheets[i].title),
                       int(i));
    }
    form->addRow(tr("Put it on"), where);
    auto *title = new QLineEdit(&dialog);
    form->addRow(tr("New sheet's title"), title);
    auto *scale = new QComboBox(&dialog);
    scale->addItem(tr("Largest that fits"), -1);
    const auto scales = layoutScales(p.unitSystem);
    for (size_t i = 0; i < scales.size(); ++i)
        scale->addItem(scales[i].label, int(i));
    form->addRow(tr("Scale"), scale);
    col->addLayout(form);
    if (layout.sheets.empty()) {
        auto *note = new QLabel(tr("The plan set has no sheets yet. It is laid out first, then this goes on a sheet of its own after the others."), &dialog);
        note->setWordWrap(true);
        col->addWidget(note);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    col->addWidget(buttons);

    auto picked = [list]() -> int {
        const QTreeWidgetItem *it = list->currentItem();
        return it && it->data(0, Qt::UserRole).isValid() ? it->data(0, Qt::UserRole).toInt() : -1;
    };
    constexpr int kShowIt = 2;
    auto sync = [&] {
        const int i = picked();
        ok->setEnabled(i >= 0);
        const int sheet = where->currentData().toInt();
        title->setEnabled(sheet < 0);
        ok->setText(sheet < 0 ? tr("Send to a new sheet") : tr("Send to %1").arg(layout.sheets[size_t(sheet)].number));
        if (i < 0) {
            status->setText(tr("Pick a drawing above."));
            showIt->hide();
            return;
        }
        const Choice &c = choices[size_t(i)];
        title->setPlaceholderText(c.name);
        const LayoutViewKind k = c.view.kind;
        scale->setEnabled(k != LayoutViewKind::Picture3D && k != LayoutViewKind::Schedules && k != LayoutViewKind::Materials &&
                          k != LayoutViewKind::Notes);
        const QString on = layoutDrawingSheets(p, c.view);
        if (on.isEmpty()) {
            status->setText(tr("<b>%1</b> is not in the plan set yet.").arg(c.name.toHtmlEscaped()));
            showIt->hide();
        } else {
            status->setText(tr("<span style='color:%1'>✓</span> <b>%2</b> is already on sheet %3. Sending it again adds a second copy.")
                                .arg(placedColor.name(), c.name.toHtmlEscaped(), on.toHtmlEscaped()));
            showIt->show();
        }
    };
    connect(list, &QTreeWidget::currentItemChanged, &dialog, sync);
    connect(list, &QTreeWidget::itemDoubleClicked, &dialog, [&](QTreeWidgetItem *it) {
        if (it && it->data(0, Qt::UserRole).isValid())
            dialog.accept();
    });
    connect(where, &QComboBox::currentIndexChanged, &dialog, sync);
    connect(showIt, &QPushButton::clicked, &dialog, [&] { dialog.done(kShowIt); });
    connect(find, &QLineEdit::textChanged, &dialog, [&](const QString &text) {
        const QString needle = text.trimmed();
        for (int g = 0; g < list->topLevelItemCount(); ++g) {
            QTreeWidgetItem *gi = list->topLevelItem(g);
            int shown = 0;
            for (int c = 0; c < gi->childCount(); ++c) {
                const bool match = needle.isEmpty() || gi->child(c)->text(0).contains(needle, Qt::CaseInsensitive);
                gi->child(c)->setHidden(!match);
                shown += match;
            }
            gi->setHidden(shown == 0);
        }
    });
    if (currentItem) {
        list->setCurrentItem(currentItem);
        list->scrollToItem(currentItem, QAbstractItemView::PositionAtCenter);
    } else if (list->topLevelItemCount() && list->topLevelItem(0)->childCount()) {
        list->setCurrentItem(list->topLevelItem(0)->child(0));
    }
    sync();
    list->setFocus();
    const int result = dialog.exec();
    const int i = picked();
    if (i < 0)
        return;
    if (result == kShowIt) {
        showOnPlanSet(choices[size_t(i)].view);
        return;
    }
    if (result != QDialog::Accepted)
        return;
    LayoutView v = choices[size_t(i)].view;
    if (scale->isEnabled())
        v.scale = scale->currentData().toInt();
    const int sheet = where->currentData().toInt();
    const QString newTitle = title->text().trimmed().isEmpty() ? choices[size_t(i)].name : title->text().trimmed();
    if (LayoutTab *t = planSetTab()) {
        t->showPlanSet();
        t->sendView(v, sheet, newTitle);
        const LayoutSettings &after = m_doc->project().layout;
        const int at = t->currentSheet();
        if (at >= 0 && at < int(after.sheets.size()))
            statusBar()->showMessage(tr("%1 is on sheet %2 %3 now, selected. Drag it to move it, or its corner to resize it.")
                                         .arg(choices[size_t(i)].name, after.sheets[size_t(at)].number, after.sheets[size_t(at)].title),
                                     12000);
    }
}

LayoutTab *MainWindow::planSetTab()
{
    openViewTab(QStringLiteral("layout"));
    auto it = m_drawingPages.find(QStringLiteral("layout"));
    return it != m_drawingPages.end() ? qobject_cast<LayoutTab *>(it->second) : nullptr;
}

std::vector<QImage> MainWindow::printPictures()
{
    // Pictures of the house for the cover and the 3D sheet; the 3D view must be on screen to draw them.
    const bool hidden = !m_view3dPane->isVisible();
    QWidget *current = m_viewStack->currentWidget();
    if (hidden) {
        m_viewStack->setCurrentWidget(m_split);
        m_view3dPane->show();
        QApplication::processEvents();
    }
    std::vector<QImage> pictures = m_view3d->isValid() ? m_view3d->presentationImages(QSize(1800, 1100)) : std::vector<QImage>{};
    if (hidden) {
        m_view3dPane->hide();
        m_viewStack->setCurrentWidget(current);
    }
    return pictures;
}

QString MainWindow::displayName() const
{
    return m_doc->filePath().isEmpty() ? tr("Untitled plan") : QFileInfo(m_doc->filePath()).completeBaseName();
}

void MainWindow::updateTitle()
{
    if (!m_doc->filePath().isEmpty() && !m_doc->isModified())
        recent::note(m_doc->filePath());  // saved or opened: to the top of File > Open recent
    setWindowTitle(QStringLiteral("%1[*] — HewnHome").arg(displayName()));
    setWindowModified(m_doc->isModified());
}

bool MainWindow::confirmDiscard()
{
    saveViewState();  // the plan may be closing: remember where you were in it
    if (!m_doc->isModified())
        return true;
    const auto answer = QMessageBox::question(this, tr("Save changes?"),
                                              tr("Do you want to save the changes to “%1”?").arg(displayName()),
                                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (answer == QMessageBox::Save)
        return save();
    return answer == QMessageBox::Discard;
}

void MainWindow::newPlan()
{
    if (!confirmDiscard())
        return;
    m_doc->newProject();
    setMetric(QSettings().value(QStringLiteral("metric"), false).toBool(), false);  // new plans use your last choice
}

void MainWindow::newFromBrief()
{
    const auto brief = askHouseBrief(this);
    if (!brief || !confirmDiscard())
        return;
    QStringList notes;
    m_doc->newProject(buildHouse(*brief, &notes));
    setMetric(QSettings().value(QStringLiteral("metric"), false).toBool(), false);
    m_view->zoomToFit();
    if (!notes.isEmpty())
        statusBar()->showMessage(notes.join(QLatin1Char(' ')), 15000);
}

void MainWindow::newFromTemplate()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("New from template"));
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(tr("Pick a starting plan. Everything in it can be changed."), &dialog));
    auto *list = new QListWidget(&dialog);
    for (const TemplateInfo &t : starterTemplates()) {
        auto *item = new QListWidgetItem(QStringLiteral("%1\n%2").arg(t.name, t.description), list);
        item->setData(Qt::UserRole, int(t.kind));
        item->setSizeHint(QSize(0, 64));
    }
    list->setWordWrap(true);
    list->setCurrentRow(0);
    list->setMinimumSize(520, 300);
    layout->addWidget(list);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Start plan"));
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(list, &QListWidget::itemDoubleClicked, &dialog, &QDialog::accept);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted || !list->currentItem())
        return;
    if (!confirmDiscard())
        return;
    m_doc->newProject(buildTemplate(StarterTemplate(list->currentItem()->data(Qt::UserRole).toInt())));
    setMetric(QSettings().value(QStringLiteral("metric"), false).toBool(), false);
    m_view->zoomToFit();
}

bool MainWindow::newProject(bool atStartup)
{
    NewProjectDialog dialog(this, atStartup);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    if (!dialog.openPath().isEmpty())
        return openRecent(dialog.openPath());  // a recent project, picked instead of a new one
    if (dialog.type() == ProjectType::PoleBarn)
        return startNewBarn(dialog.barnOptions());
    NewHouseOptions options = dialog.houseOptions();
    HouseBrief brief;
    if (options.start == HouseStart::Brief) {
        // The rooms come next, with the size and floors already filled in.
        brief.width = options.width / units::feet(1);
        brief.depth = options.depth / units::feet(1);
        brief.stories = std::clamp(options.stories, 1, 2);
        const auto asked = askHouseBrief(this, brief);
        if (!asked)
            return false;
        brief = *asked;
        options.width = units::feet(brief.width);
        options.depth = units::feet(brief.depth);
        options.stories = brief.stories;
    }
    return startNewHouse(options, brief);
}

bool MainWindow::startNewHouse(const NewHouseOptions &options, const HouseBrief &brief)
{
    if (m_barnMode ? !switchProjectType(false) : !confirmDiscard())
        return false;
    QStringList notes;
    m_doc->newProject(buildNewHouse(options, brief, &notes));
    setMetric(QSettings().value(QStringLiteral("metric"), false).toBool(), false);
    m_view->zoomToFit();
    if (!notes.isEmpty())
        statusBar()->showMessage(notes.join(QLatin1Char(' ')), 15000);
    else if (options.start == HouseStart::Blank && options.drawOutline)
        statusBar()->showMessage(tr("The outside walls are up. Draw rooms inside them with the Room tool (R)."), 10000);
    return true;
}

bool MainWindow::startNewBarn(const barn::NewBarnOptions &options)
{
    if (m_barnMode ? !m_barn->maybeSave() : !switchProjectType(true))
        return false;
    m_barn->clearToNew(barn::buildNewBarn(options));
    return true;
}

void MainWindow::setMetric(bool on, bool undoable)
{
    const auto system = on ? units::System::Metric : units::System::Imperial;
    QSettings().setValue(QStringLiteral("metric"), on);
    if (m_doc->project().unitSystem == system)
        return;
    Project before = m_doc->project();
    Project &p = m_doc->project();
    p.unitSystem = system;
    // A round grid in the new units: 100 mm or 6".
    p.defaults.gridSpacing = on ? 100.0 : units::inches(6);
    m_doc->notifyChanged();
    if (undoable)
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, on ? tr("Switch to metric") : tr("Switch to feet and inches"),
                                                     std::move(before), m_doc->project()));
}

void MainWindow::open()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open plan"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
        tr("HewnHome plans and pole barns (*.hewn *.hewnbarn);;HewnHome plans (*.hewn)"));
    if (path.isEmpty())
        return;
    // A pole barn asks about this plan's changes as it switches over.
    if (!path.endsWith(QLatin1String(".hewnbarn"), Qt::CaseInsensitive) && !confirmDiscard())
        return;
    openFile(path);
}

bool MainWindow::openFile(const QString &path)
{
    // A pole barn file makes this a pole barn window, and a plan a house window.
    const bool barnFile = path.endsWith(QLatin1String(".hewnbarn"), Qt::CaseInsensitive);
    if (barnFile != m_barnMode && !switchProjectType(barnFile))
        return false;
    if (barnFile)
        return m_barn->openFile(path);
    QString error;
    if (!m_doc->load(path, &error)) {
        QMessageBox::warning(this, tr("Could not open plan"), error);
        return false;
    }
    m_view->zoomToFit();
    recent::note(path);
    restoreViewState();  // back to the floor, view and zoom it was left at
    return true;
}

bool MainWindow::save()
{
    if (m_doc->filePath().isEmpty())
        return saveAs();
    QString error;
    if (!m_doc->save(m_doc->filePath(), &error)) {
        QMessageBox::warning(this, tr("Could not save plan"), error);
        return false;
    }
    updateTitle();
    return true;
}

bool MainWindow::saveAs()
{
    QString path = QFileDialog::getSaveFileName(
        this, tr("Save plan"),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') + displayName() +
            QStringLiteral(".hewn"),
        tr("HewnHome plans (*.hewn)"));
    if (path.isEmpty())
        return false;
    if (!path.endsWith(QLatin1String(".hewn")))
        path += QStringLiteral(".hewn");
    m_doc->setFilePath(path);
    return save();
}

void MainWindow::exportPdf()
{
    if (!checkBeforePrint())
        return;
    QString path = QFileDialog::getSaveFileName(
        this, tr("Export plan as PDF"),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') + displayName() +
            QStringLiteral(".pdf"),
        tr("PDF (*.pdf)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
        path += QStringLiteral(".pdf");
    QString error;
    if (!exportPlanPdf(m_scene, m_doc->project(), displayName(), path, &error))
        QMessageBox::warning(this, tr("Could not export PDF"), error);
    else
        statusBar()->showMessage(tr("Saved %1").arg(QFileInfo(path).fileName()), 4000);
}

bool MainWindow::offerRecovery()
{
    for (const RecoverableAutosave &entry : Autosave::findRecoverable()) {
        const QString name = entry.originalPath.isEmpty() ? tr("your new plan")
                                                          : QStringLiteral("“%1”").arg(QFileInfo(entry.originalPath).completeBaseName());
        QMessageBox box(QMessageBox::Question, tr("Recover your work?"),
                        tr("HewnHome closed before you saved %1. A copy from %2 was kept.")
                            .arg(name, QLocale().toString(entry.savedAt, QLocale::ShortFormat)),
                        QMessageBox::NoButton, this);
        QPushButton *recover = box.addButton(tr("Recover"), QMessageBox::AcceptRole);
        QPushButton *discard = box.addButton(tr("Discard"), QMessageBox::DestructiveRole);
        box.addButton(tr("Not now"), QMessageBox::RejectRole);
        box.setDefaultButton(recover);
        box.exec();
        if (box.clickedButton() == recover) {
            QString error;
            if (!m_doc->recover(entry.autosavePath, entry.originalPath, &error)) {
                QMessageBox::warning(this, tr("Could not recover plan"), error);
                return false;
            }
            m_autosave->writeNow();  // keep a copy under this session before removing the old one
            Autosave::discard(entry);
            m_view->zoomToFit();
            statusBar()->showMessage(tr("Recovered. Save the plan to keep it."), 8000);
            return true;  // one plan per window; any others are offered next time
        }
        if (box.clickedButton() == discard) {
            Autosave::discard(entry);
            continue;
        }
        return false;  // Not now: keep them all for next time
    }
    return false;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_barn && !m_barn->maybeSave()) {
        event->ignore();
        return;
    }
    if (confirmDiscard())
        event->accept();
    else
        event->ignore();
}

void MainWindow::editStoryPole()
{
    const StoryPoleSettings now = m_doc->project().storyPole;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Story pole"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *intro = new QLabel(tr("The story pole stacks every height that matters beside the elevations and sections, "
                                "with the distance between each one, measured from the first floor. Pick what it shows."),
                             &dialog);
    intro->setWordWrap(true);
    layout->addWidget(intro);
    auto *show = new QCheckBox(tr("Show the story pole"), &dialog);
    show->setChecked(now.show);
    layout->addWidget(show);
    auto *group = new QWidget(&dialog);
    auto *grid = new QGridLayout(group);
    grid->setContentsMargins(20, 0, 0, 0);
    struct Item {
        QString text;
        bool StoryPoleSettings::*field;
    };
    const std::vector<Item> items = {
        {tr("Top of footing"), &StoryPoleSettings::footing},     {tr("Grade"), &StoryPoleSettings::grade},
        {tr("Top of foundation or slab"), &StoryPoleSettings::foundation}, {tr("Top of sill (framed floors)"), &StoryPoleSettings::subfloor},
        {tr("Finished floors"), &StoryPoleSettings::floors},      {tr("Window and door heads"), &StoryPoleSettings::heads},
        {tr("Top plates"), &StoryPoleSettings::plates},           {tr("Ceilings, vaults and trays"), &StoryPoleSettings::ceilings},
        {tr("Ridge"), &StoryPoleSettings::ridge},             {tr("Reference points with a height"), &StoryPoleSettings::points},
    };
    std::vector<QCheckBox *> boxes;
    for (size_t i = 0; i < items.size(); ++i) {
        auto *b = new QCheckBox(items[i].text, group);
        b->setChecked(now.*(items[i].field));
        grid->addWidget(b, int(i / 2), int(i % 2));
        boxes.push_back(b);
    }
    layout->addWidget(group);
    group->setEnabled(now.show);
    connect(show, &QCheckBox::toggled, group, &QWidget::setEnabled);
    auto *preview = new QLabel(&dialog);
    preview->setWordWrap(true);
    preview->setStyleSheet(QStringLiteral("color: %1;").arg(theme().mutedText.name()));
    auto update = [&] {
        StoryPoleSettings s;
        s.show = show->isChecked();
        for (size_t i = 0; i < items.size(); ++i)
            s.*(items[i].field) = boxes[i]->isChecked();
        QStringList lines;
        const auto marks = storyPole(m_doc->project(), s);
        for (auto it = marks.rbegin(); it != marks.rend(); ++it)
            lines << QStringLiteral("%1  %2").arg(units::formatLength(it->z, m_doc->project().unitSystem), it->label);
        preview->setText(lines.isEmpty() ? tr("Nothing to show yet.") : lines.join(QLatin1Char('\n')));
        return s;
    };
    update();
    connect(show, &QCheckBox::toggled, &dialog, [&] { update(); });
    for (QCheckBox *b : boxes)
        connect(b, &QCheckBox::toggled, &dialog, [&] { update(); });
    layout->addWidget(preview);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const StoryPoleSettings next = update();
    if (next == now)
        return;
    Project before = m_doc->project();
    m_doc->project().storyPole = next;
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Change story pole"), std::move(before), m_doc->project()));
}

// ---- Pole Barn mode: the same window shows the Pole Barn workspace instead of
// the house. The house's central widget, toolbars, docks and menus are put
// away (its shortcuts too, so Cmd+S saves the barn) and come back unchanged.
namespace {
bool insideOf(QObject *o, QObject *ancestor)
{
    for (; o; o = o->parent())
        if (o == ancestor)
            return true;
    return false;
}
} // namespace

bool MainWindow::switchProjectType(bool poleBarn)
{
    if (poleBarn == m_barnMode)
        return true;
    if (poleBarn) {
        if (m_doc->isModified()) {
            const auto answer = QMessageBox::question(
                this, tr("Start a pole barn?"),
                tr("A window holds one project at a time, so starting a pole barn closes the house plan “%1”. Save your changes to it first?")
                    .arg(displayName()),
                QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
            if (answer == QMessageBox::Cancel || (answer == QMessageBox::Save && !save()))
                return false;
        }
        m_doc->newProject();  // the house plan is closed, not kept behind the barn
        setMetric(QSettings().value(QStringLiteral("metric"), false).toBool(), false);
        setPoleBarnMode(true);
        m_barn->clearToNew();
    } else {
        if (m_barn->isModified()) {
            const auto answer = QMessageBox::question(
                this, tr("Start a house plan?"),
                tr("A window holds one project at a time, so starting a house plan closes the pole barn “%1”. Save your changes to it first?")
                    .arg(m_barn->displayName()),
                QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
            if (answer == QMessageBox::Cancel)
                return false;
            if (answer == QMessageBox::Save && !m_barn->save())
                return false;
        }
        m_barn->clearToNew();
        setPoleBarnMode(false);
    }
    return true;
}

void MainWindow::setPoleBarnMode(bool on)
{
    if (on == m_barnMode)
        return;
    if (!m_barn) {
        m_barn = new PoleBarnWorkspace(this);
        m_barn->hide();
        connect(m_barn, &PoleBarnWorkspace::houseRequested, this, [this] { switchProjectType(false); });
        connect(m_barn, &PoleBarnWorkspace::newProjectRequested, this, [this] { newProject(); });
        connect(m_barn, &PoleBarnWorkspace::houseFileRequested, this, [this](const QString &path) { openFile(path); });
        connect(m_barn, &PoleBarnWorkspace::titleChanged, this, [this] {
            if (m_barnMode) {
                setWindowTitle(tr("%1[*] — Pole Barn — HewnHome").arg(m_barn->displayName()));
                setWindowModified(m_barn->isModified());
            }
        });
        for (QMenu *menu : m_barn->menus()) {
            menuBar()->addMenu(menu);
            menu->menuAction()->setVisible(false);
        }
        m_barn->setShortcutsActive(false);
    }
    m_barnMode = on;
    if (on) {
        m_houseHidden.clear();
        m_houseShortcuts.clear();
        for (QAction *a : findChildren<QAction *>())
            if (!insideOf(a, m_barn) && !a->shortcuts().isEmpty()) {
                m_houseShortcuts.push_back({a, a->shortcuts()});
                a->setShortcuts({});
            }
        for (QAction *a : menuBar()->actions())
            if (!m_barn->menus().contains(a->menu()) && a->isVisible()) {
                a->setVisible(false);
                m_houseHidden.push_back(a);
            }
        for (QWidget *w : findChildren<QToolBar *>(QString(), Qt::FindDirectChildrenOnly))
            if (w->isVisible()) {
                m_houseWidgets.push_back(w);
                w->hide();
            }
        for (QWidget *w : findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly))
            if (w->isVisible()) {
                m_houseWidgets.push_back(w);
                w->hide();
            }
        if (statusBar()->isVisible()) {
            m_houseWidgets.push_back(statusBar());
            statusBar()->hide();
        }
        for (QMenu *menu : m_barn->menus())
            menu->menuAction()->setVisible(true);
        m_barn->setShortcutsActive(true);
        m_houseCentral = takeCentralWidget();
        if (m_houseCentral) {
            m_houseCentral->hide();
            m_houseCentral->setParent(this);
        }
        setCentralWidget(m_barn);
        m_barn->show();
        m_barn->setFocus();
        emit m_barn->titleChanged();
    } else {
        m_barn->setShortcutsActive(false);
        for (QMenu *menu : m_barn->menus())
            menu->menuAction()->setVisible(false);
        QWidget *barn = takeCentralWidget();
        if (barn) {
            barn->hide();
            barn->setParent(this);
        }
        if (m_houseCentral) {
            setCentralWidget(m_houseCentral);
            m_houseCentral->show();
            m_houseCentral = nullptr;
        }
        for (QAction *a : m_houseHidden)
            a->setVisible(true);
        m_houseHidden.clear();
        for (auto &[a, keys] : m_houseShortcuts)
            if (a)
                a->setShortcuts(keys);
        m_houseShortcuts.clear();
        for (QWidget *w : m_houseWidgets)
            if (w)
                w->show();
        m_houseWidgets.clear();
        refresh();
    }
}

// ---- View tabs
QString MainWindow::viewTabTitle(const QString &kind) const
{
    if (kind == QLatin1String("plan3d"))
        return tr("Plan + 3D");
    if (kind == QLatin1String("plan"))
        return tr("Plan");
    if (kind == QLatin1String("3d"))
        return tr("3D");
    if (kind == QLatin1String("section"))
        return tr("Section A");
    if (kind == QLatin1String("layout"))
        return tr("Plan set");
    if (kind.startsWith(QLatin1String("elev:"))) {
        static const std::map<QString, QString> names = {{QStringLiteral("S"), tr("Front elevation")}, {QStringLiteral("N"), tr("Back elevation")},
                                                         {QStringLiteral("E"), tr("Right elevation")}, {QStringLiteral("W"), tr("Left elevation")}};
        const auto it = names.find(kind.mid(5));
        return it != names.end() ? it->second : kind;
    }
    return kind;
}

void MainWindow::createViewTabs()
{
    auto *central = new QWidget(this);
    auto *column = new QVBoxLayout(central);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    auto *tabRow = new QHBoxLayout;
    tabRow->setContentsMargins(4, 2, 4, 0);
    m_viewTabs = new QTabBar(central);
    m_viewTabs->setDocumentMode(true);
    m_viewTabs->setMovable(true);
    m_viewTabs->setTabsClosable(true);
    m_viewTabs->setExpanding(false);
    m_viewTabs->setElideMode(Qt::ElideNone);
    tabRow->addWidget(m_viewTabs);
    // "+" opens any view as a tab (again).
    auto *add = new QToolButton(central);
    add->setText(QStringLiteral("+"));
    add->setToolTip(tr("Open a view in a new tab: plan, 3D, an elevation or the section"));
    add->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(add);
    for (const char *k : {"plan3d", "plan", "3d", "elev:S", "elev:N", "elev:W", "elev:E", "section", "layout"}) {
        const QString kind = QString::fromLatin1(k);
        menu->addAction(viewTabTitle(kind), this, [this, kind] { openViewTab(kind); });
    }
    add->setMenu(menu);
    tabRow->addWidget(add);
    // Whatever is on screen, onto a sheet. It says when the view is in the plan set already
    // (and which sheet), and then goes there instead.
    m_sendButton = new QToolButton(central);
    m_sendButton->setObjectName(QStringLiteral("sendToPlanSet"));
    m_sendButton->setPopupMode(QToolButton::MenuButtonPopup);
    m_sendButton->setMenu(new QMenu(m_sendButton));
    m_sendButton->setStyleSheet(QStringLiteral(
        "QToolButton#sendToPlanSet { padding: 3px 10px; border-radius: 5px; border: 1px solid %1; background: %2; color: %3; font-weight: 600; }"
        "QToolButton#sendToPlanSet:hover { background: %4; }"
        "QToolButton#sendToPlanSet[placed=\"true\"] { background: transparent; color: #9cc59a; border-color: #4f6b4e; font-weight: normal; }"
        "QToolButton#sendToPlanSet[placed=\"true\"]:hover { background: #24301f; }"
        "QToolButton#sendToPlanSet::menu-button { border-left: 1px solid rgba(0,0,0,0.25); width: 16px; }")
                                    .arg(theme().accent.name(), theme().accent.name(), theme().accentText.name(), theme().accentHover.name()));
    connect(m_sendButton, &QToolButton::clicked, this, [this] {
        LayoutView v;
        QString name;
        if (viewOnScreen(v, name) && !layoutFindDrawing(m_doc->project(), v).empty())
            showOnPlanSet(v);
        else
            sendToPlanSet();
    });
    tabRow->addWidget(m_sendButton);
    tabRow->addStretch(1);
    column->addLayout(tabRow);
    m_viewStack = new QStackedWidget(central);
    m_viewStack->addWidget(m_split);
    column->addWidget(m_viewStack, 1);
    setCentralWidget(central);

    connect(m_viewTabs, &QTabBar::currentChanged, this, &MainWindow::showViewTab);
    connect(m_viewTabs, &QTabBar::currentChanged, this, &MainWindow::refreshSendButton);
    connect(m_viewTabs, &QTabBar::tabCloseRequested, this, [this](int index) {
        if (m_viewTabs->count() <= 1)
            return;  // keep one view open
        const QString kind = m_viewTabs->tabData(index).toString();
        m_viewTabs->removeTab(index);
        if (auto it = m_drawingPages.find(kind); it != m_drawingPages.end()) {
            m_viewStack->removeWidget(it->second);
            it->second->deleteLater();
            m_drawingPages.erase(it);
        }
    });
    // Plan + 3D side by side to start; the others a click away. Elevations open only when asked
    // for (the + menu or View > Elevations), so nothing is drawn that nobody looked at.
    for (const char *k : {"plan3d", "plan", "3d", "section", "layout"}) {
        const QString kind = QString::fromLatin1(k);
        const int i = m_viewTabs->addTab(viewTabTitle(kind));
        m_viewTabs->setTabData(i, kind);
    }
    m_viewTabs->setCurrentIndex(0);
    showViewTab(0);
}

void MainWindow::openViewTab(const QString &kind)
{
    for (int i = 0; i < m_viewTabs->count(); ++i)
        if (m_viewTabs->tabData(i).toString() == kind) {
            m_viewTabs->setCurrentIndex(i);
            return;
        }
    const int i = m_viewTabs->addTab(viewTabTitle(kind));
    m_viewTabs->setTabData(i, kind);
    m_viewTabs->setCurrentIndex(i);
}

void MainWindow::showViewTab(int index)
{
    if (index < 0)
        return;
    const QString kind = m_viewTabs->tabData(index).toString();
    const bool split = kind == QLatin1String("plan3d") || kind == QLatin1String("plan") || kind == QLatin1String("3d");
    if (split) {
        const bool plan = kind != QLatin1String("3d"), three = kind != QLatin1String("plan");
        const bool was3d = m_view3dPane->isVisible();
        m_view->setVisible(plan);
        m_view3dPane->setVisible(three);
        if (plan && three)
            QTimer::singleShot(0, this, [this] {
                m_split->setSizes({1000, 1000});  // half and half, once laid out
                QTimer::singleShot(0, m_view, &PlanView::zoomToFit);
            });
        m_viewStack->setCurrentWidget(m_split);
        if (three && !was3d)
            m_view3d->resetCamera();
        if (plan)
            QTimer::singleShot(0, m_view, &PlanView::zoomToFit);  // the plan just changed width
        if (m_show3d) {
            m_switchingTabs = true;
            m_show3d->setChecked(three);
            m_switchingTabs = false;
        }
        return;
    }
    QWidget *page = nullptr;
    if (auto it = m_drawingPages.find(kind); it != m_drawingPages.end()) {
        page = it->second;
    } else {
        DrawingTab::Renderer render;
        if (kind == QLatin1String("layout")) {
            // 3D pictures for 3D frames, once the 3D view has been drawn.
            auto *tab = new LayoutTab(m_doc, [this] {
                return m_view3d->isValid() ? m_view3d->presentationImages(QSize(1800, 1100)) : std::vector<QImage>{};
            }, m_viewStack);
            tab->setPrintPictures([this] { return printPictures(); });
            tab->setExportHooks([this] { return checkBeforePrint(); },  // mainwindow_planassist.cpp
                                [this](const QString &path) {
                                    m_planSetSaved = true;
                                    refresh();
                                    statusBar()->showMessage(tr("Saved %1 (%n sheet(s))", nullptr, int(m_doc->project().layout.sheets.size()))
                                                                 .arg(QFileInfo(path).fileName()), 6000);
                                });
            page = tab;
            m_viewStack->addWidget(page);
            m_drawingPages[kind] = page;
            m_viewStack->setCurrentWidget(page);
            return;
        }
        if (kind == QLatin1String("section")) {
            render = [this](QSize size, qreal dpr) {
                const Project &p = m_doc->project();
                const SectionCut cut = defaultSectionCut(p);
                if (!cut.valid()) {
                    QPixmap pm(size * dpr);
                    pm.setDevicePixelRatio(dpr);
                    pm.fill(Qt::white);
                    QPainter painter(&pm);
                    painter.drawText(QRect(QPoint(), size), Qt::AlignCenter, tr("Draw the outside walls first, and the section appears here."));
                    return pm;
                }
                return sectionPreview(buildingSection(p, cut), size, dpr);
            };
        } else {
            const QString f = kind.mid(5);
            const Facing facing = f == QLatin1String("N") ? Facing::North : f == QLatin1String("E") ? Facing::East
                                  : f == QLatin1String("W") ? Facing::West : Facing::South;
            // The last elevation drawn and where, so a click can find the part under it.
            struct Drawn {
                Elevation e;
                QRectF target;
            };
            auto drawn = std::make_shared<Drawn>();
            render = [this, facing, drawn](QSize size, qreal dpr) {
                const Project &p = m_doc->project();
                drawn->e = Elevation{};
                QPixmap pm(size * dpr);
                pm.setDevicePixelRatio(dpr);
                pm.fill(Qt::white);
                QPainter painter(&pm);
                painter.setRenderHint(QPainter::Antialiasing);
                const Elevation probe = renderElevation(p, facing, 0.002);
                if (probe.width() <= 0) {
                    painter.drawText(QRect(QPoint(), size), Qt::AlignCenter, tr("Draw some walls first, and the elevation appears here."));
                    return pm;
                }
                const double ground = units::feet(3);
                const double k = std::min((size.width() - 200) / (probe.width() + 2 * ground), (size.height() - 60) / probe.height());
                if (k <= 0)
                    return pm;
                const Elevation e = renderElevation(p, facing, k * dpr);
                const double drawW = (e.width() + 2 * ground) * k + 170;
                const QPointF origin((size.width() - drawW) / 2 + ground * k, size.height() - 40 - e.height() * k);
                paintElevation(painter, origin, k, e, p, 9);
                drawn->e = e;
                drawn->target = QRectF(origin, QSizeF(e.width() * k, e.height() * k));
                return pm;
            };
            // The paint tool, eyedropper and right-click colour menu work on the drawing too.
            auto pickAt = [this, drawn](QPointF pos) {
                View3D::Pick pick;
                const Elevation &e = drawn->e;
                if (e.empty() || drawn->target.isEmpty() || !drawn->target.contains(pos))
                    return pick;
                const int x = int((pos.x() - drawn->target.left()) / drawn->target.width() * e.image.width());
                const int y = int((pos.y() - drawn->target.top()) / drawn->target.height() * e.image.height());
                const int s = e.surfaceAt(x, y);
                if (s < 0)
                    return pick;
                pick.hit = true;
                pick.surface = Surface(s);
                // Seen from outside: well away from any room, so it paints the outside.
                pick.point = pick.cameraSide = {0, 0, -1e9};
                pick.color = surfaceColor(pick.surface, m_doc->project().exterior);
                return pick;
            };
            auto *tab = new DrawingTab(m_doc, render, m_viewStack);
            tab->setMouseHandlers(
                [this, pickAt](QPointF pos, QPoint global, Qt::MouseButton button) {
                    const bool menu = button == Qt::RightButton;
                    if (!menu && (button != Qt::LeftButton || m_view3d->colorTool() == View3D::ColorTool::Off))
                        return;
                    const View3D::Pick pick = pickAt(pos);
                    if (pick.hit)
                        surfaceClicked(pick, global, menu);
                },
                [this, pickAt](QPointF pos) {
                    if (m_view3d->colorTool() == View3D::ColorTool::Off)
                        return QString();
                    const View3D::Pick pick = pickAt(pos);
                    return pick.hit ? paintHoverText(pick) : QString();
                });
            // Esc puts the paint tool or eyedropper down here too.
            auto *esc = new QShortcut(QKeySequence(Qt::Key_Escape), tab, nullptr, nullptr, Qt::WidgetShortcut);
            connect(esc, &QShortcut::activated, this, [this] { m_view3d->setColorTool(View3D::ColorTool::Off); });
            page = tab;
        }
        if (!page)
            page = new DrawingTab(m_doc, render, m_viewStack);
        m_viewStack->addWidget(page);
        m_drawingPages[kind] = page;
    }
    m_viewStack->setCurrentWidget(page);
}

void MainWindow::autoElectricalPlan()
{
    if (runElectricalDialog(m_doc, this)) {
        setPlanMode(PlanMode::Floor);
        if (m_wiringAction)
            m_wiringAction->setChecked(true);
    }
}

void MainWindow::newRevision()
{
    Project before = m_doc->project();
    const QString last = currentRevision(before);
    // The next number or letter after the last one.
    QString next = QStringLiteral("1");
    if (!before.info.revisions.empty()) {
        bool numeric = false;
        const int n = last.toInt(&numeric);
        if (numeric)
            next = QString::number(n + 1);
        else if (last.size() == 1 && last[0].isLetter())
            next = QString(QChar(last[0].unicode() + 1));
        else
            next = last + QStringLiteral("+");
    }
    bool ok = false;
    const QString what = QInputDialog::getText(this, tr("New revision"), tr("Revision %1, %2. What changed?").arg(next, QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"))),
                                               QLineEdit::Normal, QString(), &ok)
                             .trimmed();
    if (!ok)
        return;
    Project &p = m_doc->project();
    p.info.revisions.push_back({next, QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd")), what.isEmpty() ? tr("Revised") : what});
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("New revision"), std::move(before), p));
    statusBar()->showMessage(tr("Revision %1 added. Right-click a change on the plan to cloud it.").arg(next), 8000);
}

void MainWindow::addRevisionCloud(std::optional<Vec2> at)
{
    QRectF box;
    for (QGraphicsItem *item : m_scene->selectedItems())
        box |= item->sceneBoundingRect();
    Vec2 lo, hi;
    const double pad = units::feet(1);
    if (!box.isEmpty()) {
        lo = {box.left() - pad, -box.bottom() - pad};
        hi = {box.right() + pad, -box.top() + pad};
    } else if (at) {
        lo = *at - Vec2{units::feet(4), units::feet(3)};
        hi = *at + Vec2{units::feet(4), units::feet(3)};
    } else {
        statusBar()->showMessage(tr("Select what changed first, or right-click where the cloud goes."), 6000);
        return;
    }
    Project before = m_doc->project();
    Project &p = m_doc->project();
    Annotation a = makeRevisionCloud(p, lo, hi);
    p.addAnnotation(a);
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Revision cloud"), std::move(before), p));
}
