#include "mainwindow.h"

#include "autosave.h"
#include "document.h"
#include "pdfexport.h"
#include "planscene.h"
#include "planview.h"
#include "propertiespanel.h"
#include "view3d.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeySequence>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QSplitter>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QUndoStack>

using namespace hewn;

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    m_doc = new Document(this);
    m_autosave = new Autosave(m_doc, this);
    m_scene = new PlanScene(this);
    m_view = new PlanView(m_doc, m_scene, this);
    m_view3d = new View3D(m_doc, this);
    // Plan and 3D side by side; the 3D side starts hidden.
    m_split = new QSplitter(Qt::Horizontal, this);
    m_split->addWidget(m_view);
    m_split->addWidget(m_view3d);
    m_split->setStretchFactor(0, 1);
    m_split->setStretchFactor(1, 1);
    m_view3d->hide();
    setCentralWidget(m_split);

    m_hint = new QLabel(this);
    m_cursorInfo = new QLabel(this);
    m_totals = new QLabel(this);
    statusBar()->addWidget(m_hint, 1);
    statusBar()->addPermanentWidget(m_cursorInfo);
    statusBar()->addPermanentWidget(m_totals);

    connect(m_view, &PlanView::hintChanged, m_hint, &QLabel::setText);
    connect(m_view, &PlanView::cursorInfo, m_cursorInfo, &QLabel::setText);
    connect(m_doc, &Document::changed, this, &MainWindow::refresh);
    connect(m_doc->undoStack(), &QUndoStack::cleanChanged, this, &MainWindow::updateTitle);

    createActions();
    createLayersPanel();
    refresh();
    m_view->setTool(Tool::Wall);
    resize(1280, 820);
}

void MainWindow::createActions()
{
    // ---- File
    QMenu *file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&New plan"), QKeySequence::New, this, &MainWindow::newPlan);
    file->addAction(tr("&Open…"), QKeySequence::Open, this, &MainWindow::open);
    file->addAction(tr("&Save"), QKeySequence::Save, this, &MainWindow::save);
    file->addAction(tr("Save &as…"), QKeySequence::SaveAs, this, &MainWindow::saveAs);
    file->addSeparator();
    QAction *pdf = file->addAction(tr("&Export plan as PDF…"), this, &MainWindow::exportPdf);
    pdf->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_P));
    file->addSeparator();
    file->addAction(tr("&Quit"), QKeySequence::Quit, qApp, &QApplication::closeAllWindows);

    // ---- Edit
    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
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
    edit->addSeparator();
    edit->addAction(tr("&Copy"), QKeySequence::Copy, m_view, &PlanView::copySelection);
    edit->addAction(tr("&Paste"), QKeySequence::Paste, m_view, &PlanView::paste);
    edit->addAction(tr("D&uplicate"), QKeySequence(Qt::CTRL | Qt::Key_D), m_view, &PlanView::duplicateSelection);
    edit->addSeparator();
    edit->addAction(tr("Mirror left to right"), this, [this] { m_view->mirrorSelection(true); });
    edit->addAction(tr("Mirror top to bottom"), this, [this] { m_view->mirrorSelection(false); });
    edit->addAction(tr("Rotate 90° clockwise"), QKeySequence(Qt::CTRL | Qt::Key_R), this, [this] { m_view->rotateSelection(true); });
    edit->addAction(tr("Rotate 90° counterclockwise"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R), this, [this] { m_view->rotateSelection(false); });

    // ---- Tools (one active at a time)
    auto *tools = new QActionGroup(this);
    QToolBar *bar = addToolBar(tr("Tools"));
    bar->setMovable(false);
    bar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    QMenu *toolMenu = menuBar()->addMenu(tr("&Draw"));

    struct ToolDef {
        Tool tool;
        QString label;
        QString tip;
        Qt::Key key;
    };
    const ToolDef defs[] = {
        {Tool::Select, tr("Select"), tr("Pick and delete things (V)"), Qt::Key_V},
        {Tool::Room, tr("Room"), tr("Draw a rectangular room by two corners; walls are built for you (R)"), Qt::Key_R},
        {Tool::CustomRoom, tr("Custom room"), tr("Draw a room of any shape, corner by corner (P)"), Qt::Key_P},
        {Tool::Wall, tr("Outside wall"), tr("Draw outside walls one click at a time (W)"), Qt::Key_W},
        {Tool::InsideWall, tr("Inside wall"), tr("Draw thinner 2x4 inside walls between rooms (I)"), Qt::Key_I},
        {Tool::Door, tr("Door"), tr("Click a wall to add a door (D)"), Qt::Key_D},
        {Tool::Window, tr("Window"), tr("Click a wall to add a window (N)"), Qt::Key_N},
    };
    for (const ToolDef &d : defs) {
        QAction *a = tools->addAction(d.label);
        a->setCheckable(true);
        a->setToolTip(d.tip);
        a->setShortcut(QKeySequence(d.key));
        a->setChecked(d.tool == Tool::Wall);
        const Tool t = d.tool;
        connect(a, &QAction::triggered, this, [this, t] { m_view->setTool(t); });
        bar->addAction(a);
        toolMenu->addAction(a);
    }

    bar->addSeparator();
    QAction *buildWalls = bar->addAction(tr("Build walls around rooms"));
    buildWalls->setCheckable(true);
    buildWalls->setChecked(m_view->buildWallsForRooms());
    buildWalls->setToolTip(tr("When on, drawing a room also draws its outside walls"));
    connect(buildWalls, &QAction::toggled, m_view, &PlanView::setBuildWallsForRooms);

    QAction *show3d = bar->addAction(tr("3D view"));
    show3d->setCheckable(true);
    show3d->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_3));
    show3d->setToolTip(tr("Show the house in 3D beside the plan (Cmd+3)"));
    connect(show3d, &QAction::toggled, this, [this](bool on) {
        m_view3d->setVisible(on);
        if (on) {
            m_split->setSizes({m_split->width() / 2, m_split->width() / 2});
            m_view3d->resetCamera();
        }
        QTimer::singleShot(0, m_view, &PlanView::zoomToFit);  // the plan just changed width
    });

    QAction *snapAction = bar->addAction(tr("Snap"));
    snapAction->setCheckable(true);
    snapAction->setChecked(true);
    snapAction->setToolTip(tr("Snap to the 6\" grid, wall ends and 15° angles"));
    connect(snapAction, &QAction::toggled, m_view, &PlanView::setSnappingEnabled);

    // ---- View
    QMenu *view = menuBar()->addMenu(tr("&View"));
    view->addAction(tr("Zoom &in"), QKeySequence::ZoomIn, this, [this] { m_view->zoomBy(1.25); });
    view->addAction(tr("Zoom &out"), QKeySequence::ZoomOut, this, [this] { m_view->zoomBy(0.8); });
    QAction *fit = view->addAction(tr("&Fit plan to window"), this, [this] { m_view->zoomToFit(); });
    fit->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_0));
}

void MainWindow::createLayersPanel()
{
    auto *dock = new QDockWidget(tr("Layers"), this);
    dock->setFeatures(QDockWidget::DockWidgetMovable);
    m_layers = new QListWidget(dock);
    m_layers->setMaximumHeight(110);  // four layers; leave the rest of the column for Details
    dock->setWidget(m_layers);
    addDockWidget(Qt::RightDockWidgetArea, dock);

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

void MainWindow::refresh()
{
    const Project &p = m_doc->project();
    m_scene->rebuild(p);

    m_updatingLayers = true;
    m_layers->clear();
    for (const Layer &l : p.layers()) {
        auto *item = new QListWidgetItem(l.name, m_layers);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        item->setCheckState(l.visible ? Qt::Checked : Qt::Unchecked);
        item->setData(Qt::UserRole, QVariant::fromValue<qulonglong>(l.id));
    }
    m_updatingLayers = false;

    m_totals->setText(tr("%n room(s), %1", nullptr, int(p.rooms().size()))
                          .arg(units::formatArea(p.totalRoomArea(), p.unitSystem)));
    updateTitle();
}

QString MainWindow::displayName() const
{
    return m_doc->filePath().isEmpty() ? tr("Untitled plan") : QFileInfo(m_doc->filePath()).completeBaseName();
}

void MainWindow::updateTitle()
{
    setWindowTitle(QStringLiteral("%1[*] — HewnHome").arg(displayName()));
    setWindowModified(m_doc->isModified());
}

bool MainWindow::confirmDiscard()
{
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
    if (confirmDiscard())
        m_doc->newProject();
}

void MainWindow::open()
{
    if (!confirmDiscard())
        return;
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open plan"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
        tr("HewnHome plans (*.hewn)"));
    if (!path.isEmpty())
        openFile(path);
}

bool MainWindow::openFile(const QString &path)
{
    QString error;
    if (!m_doc->load(path, &error)) {
        QMessageBox::warning(this, tr("Could not open plan"), error);
        return false;
    }
    m_view->zoomToFit();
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

void MainWindow::offerRecovery()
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
                return;
            }
            m_autosave->writeNow();  // keep a copy under this session before removing the old one
            Autosave::discard(entry);
            m_view->zoomToFit();
            statusBar()->showMessage(tr("Recovered. Save the plan to keep it."), 8000);
            return;  // one plan per window; any others are offered next time
        }
        if (box.clickedButton() == discard) {
            Autosave::discard(entry);
            continue;
        }
        return;  // Not now: keep them all for next time
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (confirmDiscard())
        event->accept();
    else
        event->ignore();
}
