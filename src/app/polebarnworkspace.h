#pragma once
// The Pole Barn section of HewnHome: a workspace the main window switches to
// (Pole Barn mode). The barn's settings are on the left, its drawings in the
// middle and a live 3D view on the right. Doors and windows are placed,
// dragged and resized right on the plan and elevations. Saves .hewnbarn files.
#include "polebarn.h"
#include "polebarndraw.h"
#include "mesh.h"

#include <QLineEdit>
#include <QPointF>
#include <QUndoStack>
#include <QWidget>
#include <functional>
#include <optional>
#include <vector>

class Document;
class QAction;
class QActionGroup;
class QGroupBox;
class QLabel;
class QScrollArea;
class QMenu;
class QStackedWidget;
class QTabBar;
class QTableWidget;
class QToolBar;
class QVBoxLayout;
class View3D;
class PoleBarnWorkspace;

// A length box: type 12', 12' 6", 150" or 3.5m; shows feet and inches.
class LengthEdit : public QLineEdit {
    Q_OBJECT
public:
    explicit LengthEdit(QWidget *parent = nullptr);
    void setValue(double mm);
    double value() const { return m_value; }
signals:
    void committed(double mm);

private:
    double m_value = 0;
};

// What a click on the drawing does.
enum class BarnTool { Select, Overhead, Sliding, WalkDoor, Window, Partition, LeanTo, Porch };

// One thing that can be done to what is selected: a button, or a list to pick
// from (sizes, spacings, colours) that may also take typed text. The quick
// tools beside the selection and the 3D right-click menu are both built from these.
struct BarnAction {
    QString text, tip, name;
    std::function<void()> run;                   // a button
    QStringList choices;                         // a list
    int current = -1;                            // the choice that matches now, or -1
    QString shown;                               // what the list shows when nothing matches
    std::function<void(int)> choose;
    std::function<void(const QString &)> typed;  // the list also takes typed text
    std::vector<unsigned> swatches;              // colour lists: a swatch per choice (0: none)
};

// A temporary dimension on the drawing for what is selected; click its number to type a new one.
struct TempDim {
    QPointF a, b;    // model millimetres in the drawing
    double off = 0;  // the line's offset to the left of a->b, model millimetres
    QString what;    // undo text
    std::function<void(double)> set;  // empty: read only
    double value = 0;
};

// One drawing on screen, fitted to the widget; wheel zooms, middle- or
// Space-drag pans. Everything on the plan, elevations and framing drawings
// can be picked, dragged and resized; a quick-tools bar pops up beside what
// is selected, with temporary dimensions to type into.
class BarnCanvas : public QWidget {
    Q_OBJECT
public:
    explicit BarnCanvas(PoleBarnWorkspace *ws, QWidget *parent = nullptr);
    void setDrawing(barnview::Drawing d);
    barnview::Drawing drawing() const { return m_drawing; }
    void resetView();
    // The selection or the barn changed: rebuild the quick tools.
    void selectionChanged();
    // Starts typing into temporary dimension `i` (tests use it).
    void editDimension(int i);
    const std::vector<TempDim> &tempDims() const { return m_dims; }
    // Model millimetres in the drawing <-> widget pixels.
    QPointF toWidget(QPointF model) const;
    QPointF toModel(QPointF widgetPos) const;
    QWidget *quickTools() const { return m_quick; }

protected:
    void paintEvent(QPaintEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void leaveEvent(QEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    double tolerance() const;
    std::optional<hewn::barn::Opening> placing(QPointF widgetPos) const;
    void drag(QPointF widgetPos, Qt::KeyboardModifiers mods);
    void buildTempDims();
    void placeQuickTools();
    QRectF selectionBox() const;  // widget pixels
    hewn::Vec2 snapPartitionPoint(hewn::Vec2 p, const hewn::Vec2 *from, int skip) const;
    void finishPartition(hewn::Vec2 end);

    PoleBarnWorkspace *m_ws;
    barnview::Drawing m_drawing = barnview::Drawing::Plan;
    double m_zoom = 1;
    QPointF m_pan, m_last;
    bool m_panning = false;
    barnview::Mapping m_map;
    // Dragging
    barnview::PartHit m_hit;
    bool m_dragging = false;
    QPointF m_press;
    hewn::Vec2 m_pressModel;
    double m_grabOffset = 0;  // along the wall, from the opening's left edge to the mouse
    double m_grabHeight = 0;  // elevations: from the window sill to the mouse
    hewn::barn::PoleBarn m_before;
    QString m_dragInfo;       // what the drag is doing, shown at the bottom
    std::optional<hewn::barn::Opening> m_preview;
    // Drawing an inside wall
    std::optional<hewn::Vec2> m_partStart;
    hewn::Vec2 m_cursor;
    QString m_typed;
    // Temporary dimensions and the quick tools
    std::vector<TempDim> m_dims;
    std::vector<QRectF> m_dimLabels;  // widget pixels, matching m_dims
    QLineEdit *m_dimEdit = nullptr;
    QWidget *m_quick = nullptr;
};

class PoleBarnWorkspace : public QWidget {
    Q_OBJECT
public:
    explicit PoleBarnWorkspace(QWidget *parent = nullptr);

    const hewn::barn::PoleBarn &barn() const { return m_barn; }
    void setBarn(const hewn::barn::PoleBarn &barn);  // no undo; commands use it
    // Changes the barn through the undo stack.
    void change(const QString &what, const std::function<void(hewn::barn::PoleBarn &)> &edit);
    // While dragging: show `barn` without an undo step; commit() adds the step.
    void preview(const hewn::barn::PoleBarn &barn);
    void commit(const hewn::barn::PoleBarn &before, const QString &what);

    // The selected door or window, or -1.
    int selected() const { return m_sel.part == barnview::Part::Opening ? m_sel.index : -1; }
    void select(int opening);
    barnview::Selection selection() const { return m_sel; }
    void setSelection(barnview::Selection sel);
    // What can be done to a selection: the quick tools and the 3D menu.
    std::vector<BarnAction> actionsFor(barnview::Selection sel);
    // What a point picked in 3D is part of; `along` and `height` say where on a wall.
    barnview::Selection pick3d(const hewn::Vec3 &point, bool roofSurface, hewn::barn::Wall *wall = nullptr, double *along = nullptr) const;
    BarnCanvas *canvas() const { return m_canvas; }
    View3D *view3d() const { return m_view3d; }
    void removeSelection();
    BarnTool tool() const { return m_tool; }
    void setTool(BarnTool t);

    // The File, Edit and View menus for the main window's menu bar.
    QList<QMenu *> menus() const { return m_menus; }
    // Turns the menu shortcuts on or off (off while the house is showing).
    void setShortcutsActive(bool on);

    bool isModified() const { return !m_undo.isClean(); }
    QString filePath() const { return m_path; }
    QString displayName() const;
    bool maybeSave();
    bool save();  // Save as when it has no file yet; false if cancelled
    void newBarn();
    // A fresh barn with no file and nothing to undo, without asking (the window
    // has already asked about unsaved changes).
    void clearToNew(const hewn::barn::PoleBarn &barn = hewn::barn::defaultBarn());
    void openDialog();
    bool openFile(const QString &path);

    // Writes the plan set: plan, elevations, wall and roof framing, section and materials.
    static bool exportPdf(const hewn::barn::PoleBarn &barn, const QString &path, QString *error);

signals:
    void newProjectRequested();  // File > New project…: the guided start
    void houseRequested();     // close the barn and start a house plan
    void houseFileRequested(const QString &path);  // a .hewn picked in Open: open it as a house plan
    void titleChanged();       // name or modified state changed

protected:
    void keyPressEvent(QKeyEvent *) override;

private:
    void show3dMenu(const hewn::Vec3 &point, bool roof, QPoint globalPos);
    void showSelectedSettings();
    void buildActions();
    QWidget *buildSettings();
    void refresh();
    void refreshOpenings();
    void refreshAddOns();
    void refreshDetails();
    void refreshMaterials();
    bool saveAs();
    void exportPdfDialog();
    void exportCsv();

    hewn::barn::PoleBarn m_barn;
    QString m_path;
    QUndoStack m_undo;
    bool m_refreshing = false;
    barnview::Selection m_sel;
    BarnTool m_tool = BarnTool::Select;
    std::vector<std::function<void()>> m_refreshers;
    std::vector<std::function<void()>> m_detailRefreshers;
    QList<QMenu *> m_menus;
    QList<QAction *> m_shortcutActions;
    std::vector<QList<QKeySequence>> m_savedShortcuts;
    QActionGroup *m_toolGroup = nullptr;
    QToolBar *m_bar = nullptr;
    BarnCanvas *m_canvas = nullptr;
    QTabBar *m_tabs = nullptr;
    QStackedWidget *m_stack = nullptr;
    QTableWidget *m_materials = nullptr;
    QTableWidget *m_openings = nullptr;
    QVBoxLayout *m_addOnsLayout = nullptr;
    QWidget *m_addOnsList = nullptr;
    QString m_addOnsShape;  // kinds of the add-ons the list was built for
    std::vector<std::function<void()>> m_addOnRefreshers;
    QGroupBox *m_details = nullptr;
    QGroupBox *m_partDetails = nullptr;
    std::vector<std::function<void()>> m_partRefreshers;
    QScrollArea *m_scroll = nullptr;
    QGroupBox *m_buildingGroup = nullptr, *m_postsGroup = nullptr, *m_wallsGroup = nullptr, *m_roofGroup = nullptr,
              *m_addOnsGroup = nullptr, *m_colorsGroup = nullptr;
    std::vector<QGroupBox *> m_addOnBoxes;
    QLabel *m_warnings = nullptr;
    QLabel *m_summary = nullptr;
    Document *m_doc3d = nullptr;  // unused house document the 3D view needs
    View3D *m_view3d = nullptr;
};
