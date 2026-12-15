#pragma once
#include <QPointer>
#include <QKeySequence>
#include "view3d.h"
#include <optional>
#include <map>
#include "planview.h"
#include "model.h"
#include "newproject.h"

#include <QMainWindow>
#include <functional>

class Autosave;
class Document;
#include "planscene.h"
class PlanView;
class View3D;
class QSplitter;
class QLabel;
class QListWidget;
class QDockWidget;
class QActionGroup;
class QComboBox;
class QToolBar;
class QWidgetAction;
class QToolButton;
class QVBoxLayout;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    bool openFile(const QString &path);
    // Offers to recover plans left unsaved by a crash. Call once the window is showing.
    // Offers to recover unsaved work after a crash; true if a plan was recovered.
    bool offerRecovery();
    // The guided start (File > New project…): house or pole barn, how it starts, size,
    // floors and foundation. False if cancelled. `atStartup` words it for the first window.
    bool newProject(bool atStartup = false);
    // What the guided start does once it has the answers (also for tests): closes
    // the project showing, asking to save it first, and opens the new one.
    bool startNewHouse(const hewn::NewHouseOptions &options, const hewn::HouseBrief &brief = {});
    bool startNewBarn(const hewn::barn::NewBarnOptions &options);
    // What HewnHome does when it starts with nothing to open (Settings): recover a
    // crash, reopen the last project where you left off, or the New project window.
    bool startup();
    // Opens a project from the recent list, asking to save this one first.
    bool openRecent(const QString &path);
    // Where you left off in this plan (floor, Show, tab, zoom), kept per file.
    void saveViewState();
    bool restoreViewState();
    void showSettings();
    void showShortcuts();
    // Hide this / show only this in the 3D right-click menu (mainwindow_ease.cpp).
    void add3dVisibility(QMenu &menu, const View3D::Pick &pick);
    // Lock layers: a locked layer shows but its things can't be picked or changed.
    void setLayerLocked(hewn::Id layer, bool locked);
    // A banner over the plan instead of a message box; with Undo after a change.
    void showBanner(const QString &text, bool offerUndo, const QString &title = {});
    QString bannerText() const;  // showing now, or empty (for tests)
    // Page Up / Page Down: the floor above (+1) or below (-1).
    void stepFloor(int step);

    // Getting around (mainwindow_navigate.cpp).
    // What a click in 3D lands on, as plan items: a door or window, wall, cabinet, stair, deck or room.
    struct PlanTarget {
        std::vector<hewn::Id> ids;
        hewn::Id level = 0;
        hewn::Vec2 at;              // where it is on the plan
        bool outside = false;       // seen best from outside the house
        hewn::Vec2 outward;         // and from which way
        hewn::Surface surface = hewn::Surface::Wall;
    };
    PlanTarget planTargetAt(const View3D::Pick &pick) const;
    // A left click in 3D: selects what was clicked on the plan (going to its floor) and shows Details.
    bool selectFromPick(const View3D::Pick &pick);
    // Turns the 3D view to face what is selected on the plan.
    void showSelectionIn3d();
    // Fills the plan with the selection (and turns the 3D to it when it shows).
    void zoomToSelection();
    void goToRoom(hewn::Id room);
    // Saved spots: the plan's floor, Show and zoom, and the 3D camera, by name.
    void saveSpot(const QString &name);
    void goToSpot(int index);
    // The panel sidebar: one panel at a time in the right column ("" closes the column).
    void showPanel(const QString &key);
    QString panelShowing() const;

protected:
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

public:
    // A window holds one project at a time, a house plan or a pole barn.
    // switchProjectType closes the one showing (asking to save unsaved changes;
    // false if cancelled) and starts a fresh one of the other kind.
    bool switchProjectType(bool poleBarn);
    // Pole Barn mode: the window shows the Pole Barn workspace instead of the house
    // (the low-level switch; switchProjectType is the one that closes the other).
    void setPoleBarnMode(bool on);
    bool isPoleBarnMode() const { return m_barnMode; }

protected:

private:
    void createActions();
    // Drafting helpers (mainwindow_drafting.cpp): plan checker, tutorial, hover tips,
    // live cost, the 3D preview in the plan's corner and repeat-last-command.
    void createDraftingTools();
    void repeatLastCommand();
    // Plan helpers (mainwindow_planassist.cpp).
    void createPlanAssistTools();
    void createSplitJoinTools();  // mainwindow_splitjoin.cpp
    void addSplitJoinMenuItems(QMenu &menu, hewn::Vec2 at);
    void applyPlanOverlays();
    void kitchenLayout();
    void bathLayout();
    void windowsOnASide();
    bool checkBeforePrint(bool printing = true);  // false: stop and look
    const hewn::Room *roomForLayout(hewn::RoomType want) const;
    // Plan reuse (mainwindow_library.cpp).
    void createLibraryTools();
    // Easier to get around (mainwindow_ease.cpp): Open Recent, Settings, shortcuts.
    void createEaseTools();
    void createNavigationTools();  // mainwindow_navigate.cpp
    bool eventFilter(QObject *watched, QEvent *event) override;
    QRectF selectionSceneRect() const;
    void frame3dOn(QRectF sceneRect, bool outside, hewn::Vec2 outward);
    void fillGoToRoomMenu();
    void fillSpotsMenu();
    void manageSpots();
    QMenu *m_roomMenu = nullptr, *m_spotsMenu = nullptr;
    QAction *m_spotsEnd = nullptr, *m_manageSpots = nullptr;
    QList<QAction *> m_spotActions;
    void createSidebar();
    QDockWidget *panelDock(const QString &key) const;
    void panelChanged(const QString &key);
    QString panelForView(const QString &view) const;
    std::map<QString, QDockWidget *> m_panels;
    QToolBar *m_sidebar = nullptr;
    QActionGroup *m_panelGroup = nullptr;
    bool m_sidebarBusy = false, m_restoringPanel = false;
    // The drawing windows (elevations, sections, framing...) open as view tabs.
    QWidget *makeWindowTab(const QString &kind);
    QString windowTabTitle(const QString &kind) const;
    class QDialog *makeSchedulesWindow(QWidget *parent);
    void showWallFraming(hewn::Id wall);
    hewn::Id m_framingWall = 0;
    void tidyViewMenu();
    void fillRecentMenu();
    QMenu *m_recentMenu = nullptr;
    class QFrame *m_banner = nullptr;
    QLabel *m_bannerText = nullptr;
    class QPushButton *m_bannerUndo = nullptr;
    class QTimer *m_bannerTimer = nullptr;
    int m_bannerUndoIndex = -1;
    void saveToPlanLibrary();
    void newFromLibrary();
    void kitchenFinishes();
    QAction *m_bearingAction = nullptr, *m_headersAction = nullptr, *m_clearanceAction = nullptr, *m_spansAction = nullptr;
    void placeGhost3d();
    class CheckerPanel *m_checker = nullptr;
    class TutorialPanel *m_tutorial = nullptr;
    View3D *m_ghost3d = nullptr;
    QAction *m_ghostAction = nullptr;
    QLabel *m_costLabel = nullptr;
    class QToolButton *m_issueButton = nullptr;
    class QTimer *m_costTimer = nullptr;
    QPointer<QAction> m_lastCommand;
    qint64 m_lastCommandAt = 0, m_lastToolAt = 0;
    void createLayersPanel();
    void createFixturePanel();
    void createStepBar();
    void exportPlanSet();     // opens the Plan set tab
    void sendToPlanSet();     // a view onto a sheet
    // The drawing in the view on screen, as a plan set view, with its name; false when the
    // view on screen is not one that goes on a sheet (the plan set itself, say).
    bool viewOnScreen(hewn::LayoutView &v, QString &name) const;
    // Opens the plan set at the first sheet the drawing is on, with it selected.
    void showOnPlanSet(const hewn::LayoutView &v);
    // The button by the view tabs says whether the view on screen is in the plan set yet.
    void refreshSendButton();
    class LayoutTab *planSetTab();  // the Plan set tab, opened
    std::vector<QImage> printPictures();
    void createFloorControls();
    void createToolbarMenus();  // buttons that bring the menu-only commands onto the toolbar
    void addDormer(hewn::Vec2 at, hewn::DormerKind kind, const QString &name);
    void addChimney(hewn::Vec2 at);
    void editRoof();
    void editBonusRoom();
    void placeExteriorDims(bool place);
    void showPlanMenu(QPoint globalPos, hewn::Vec2 at, bool selection);
    void editFinishes();
    void editFoundation();
    void editSite();
    void createSketchMenu();
    void createRemodelMenu();
    void updateOptionsBar(Tool tool);
    // In a narrow window the tool bars drop their labels (icons only, names on the hover cards) rather than run off the edge.
    void fitToolbars();
    int m_toolsFullWidth = 0;
    void setDarkPlanColours(bool dark);
    void markSelection(hewn::Phase phase);
    void importSketch();
    void setPlanMode(PlanMode mode);  // goes to that mode's view, unless the current view already shows it
    void applyPlanMode(PlanMode mode);
    // Snap panel and ortho lock (mainwindow_snap.cpp).
    void createSnapControls();
    void setSnapOptions(const hewn::SnapSettings &options);
    void setOrthoStep(double degrees);
    // Plan views and their layer sets (mainwindow_layersets.cpp): floor,
    // electrical, client, site, foundation, framing, plumbing, hvac.
    void showView(const QString &view);
    void useLayerSet(const QString &key);
    void createViewLayerRow(QWidget *box, QVBoxLayout *column);
    void refreshLayerSetControls();
    QString m_viewKey = QStringLiteral("floor");
    std::map<QString, std::vector<hewn::Id>> m_viewHidden;  // the layers each view last had, this session
    QComboBox *m_viewSet = nullptr;
    QLabel *m_viewSetLabel = nullptr;
    QAction *m_orthoAction = nullptr;
    class QWidgetAction *m_snapControls = nullptr;  // the Snap and Ortho buttons, on the tool options bar
    QToolButton *m_snapButton = nullptr, *m_orthoButton = nullptr;
    class SnapPanel *m_snapPanel = nullptr;
    QList<QAction *> m_orthoSteps;
    void floorEdit(const QString &undoText, const std::function<void(hewn::Project &)> &change);
    void refresh();
    void updateTitle();
    bool confirmDiscard();
    bool save();
    bool saveAs();
    void open();
    void newPlan();
    void newFromTemplate();
    void exportPdf();
    QString displayName() const;

    Document *m_doc;
    Autosave *m_autosave;
    PlanScene *m_scene;
    QAction *m_wiringAction = nullptr;
    void autoElectricalPlan();
    void newFromBrief();
    void newRevision();
    void addRevisionCloud(std::optional<hewn::Vec2> at);
    PlanView *m_view;
    View3D *m_view3d;
    QSplitter *m_split;
    // View tabs: Plan + 3D, Plan, 3D, each elevation, the section. The first
    // three share the plan/3D split; the drawings have pages of their own.
    class QTabBar *m_viewTabs = nullptr;
    QToolButton *m_sendButton = nullptr;
    class QStackedWidget *m_viewStack = nullptr;
    std::map<QString, QWidget *> m_drawingPages;
    QAction *m_show3d = nullptr;
    bool m_switchingTabs = false;
    void createViewTabs();
    void openViewTab(const QString &kind);
    void showViewTab(int index);
    QString viewTabTitle(const QString &kind) const;
    QWidget *m_view3dPane = nullptr;
    QToolBar *m_view3dBar = nullptr;
    QAction *m_darkAction = nullptr;
    QAction *m_eyedropper = nullptr, *m_paint = nullptr;
    std::optional<unsigned> m_pickedColour;
    QListWidget *m_layers = nullptr;
    QComboBox *m_layerSets = nullptr;
    QDockWidget *m_undoHistory = nullptr;
    QDockWidget *m_fixtureDock = nullptr;
    QToolBar *m_toolsBar = nullptr;
    QToolBar *m_optionsBar = nullptr;
    QAction *m_snapAction = nullptr;
    std::map<Tool, QList<QAction *>> m_options;  // each tool's versions, for the options bar
    QDockWidget *m_presetDock = nullptr;
    QListWidget *m_presetList = nullptr;
    QAction *m_metric = nullptr;
    void setMetric(bool on, bool undoable);
    void addShortcutToTip(QAction *a);
    void surfaceClicked(const View3D::Pick &pick, QPoint globalPos, bool menu);
    // nullopt: back to the default. Walls: just the side clicked, or every wall of the room.
    void setSurfaceColour(const View3D::Pick &pick, std::optional<unsigned> rgb, bool wholeRoom = false);
    // The wall face a 3D pick landed on, and which side (0 left, 1 right); id 0 if none.
    std::pair<hewn::Id, int> wallSideAt(const View3D::Pick &pick) const;
    void editStoryPole();
    QString surfaceTargetName(const View3D::Pick &pick) const;
    const hewn::Room *roomAt(const View3D::Pick &pick) const;
    void setPickedColour(unsigned rgb);
    // The Colours panel (paintpanel.h): the paint tool's colour picker.
    class PaintPanel *m_paintPanel = nullptr;
    QDockWidget *m_paintDock = nullptr;
    void createPaintPanel();
    // Turns the paint tool on or off; on brings up the Colours panel and somewhere to paint.
    void setPainting(bool on);
    // What a click with the colour tool would do to the part picked ("Paint siding Navy").
    QString paintHoverText(const View3D::Pick &pick) const;
    bool elevationTabShowing() const;
    class StepBar *m_steps = nullptr;
    QMenu *m_viewMenu = nullptr;
    QAction *m_addFloorAbove = nullptr;
    bool m_planSetSaved = false;
    QListWidget *m_fixtureList = nullptr;
    QLabel *m_hint = nullptr;
    QLabel *m_cursorInfo = nullptr;
    QLabel *m_totals = nullptr;
    QComboBox *m_floors = nullptr;
    QComboBox *m_planMode = nullptr;
    QWidgetAction *m_viewControls = nullptr;  // Floor and Show, at the right of the options bar
    bool m_updatingLayers = false;
    // Pole Barn mode
    class PoleBarnWorkspace *m_barn = nullptr;
    bool m_barnMode = false;
    QWidget *m_houseCentral = nullptr;
    QList<QAction *> m_houseHidden;
    std::vector<std::pair<QPointer<QAction>, QList<QKeySequence>>> m_houseShortcuts;
    QList<QPointer<QWidget>> m_houseWidgets;
};
