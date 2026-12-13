#pragma once
// The Pole Barn section of HewnHome: a workspace the main window switches to
// (Pole Barn mode). The barn's settings are on the left, its drawings in the
// middle and a live 3D view on the right. Doors and windows are placed,
// dragged and resized right on the plan and elevations. Saves .hewnbarn files.
#include "polebarn.h"
#include "polebarndraw.h"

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
enum class BarnTool { Select, Overhead, Sliding, WalkDoor, Window };

// One drawing on screen, fitted to the widget; wheel zooms, middle- or
// Space-drag pans. On the plan and elevations, doors and windows can be
// placed, selected, dragged along their wall (or to another) and resized.
class BarnCanvas : public QWidget {
    Q_OBJECT
public:
    explicit BarnCanvas(PoleBarnWorkspace *ws, QWidget *parent = nullptr);
    void setDrawing(barnview::Drawing d);
    barnview::Drawing drawing() const { return m_drawing; }
    void resetView();

protected:
    void paintEvent(QPaintEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;

private:
    QPointF toModel(QPointF widgetPos) const;
    std::optional<hewn::barn::Opening> placing(QPointF widgetPos) const;

    PoleBarnWorkspace *m_ws;
    barnview::Drawing m_drawing = barnview::Drawing::Plan;
    double m_zoom = 1;
    QPointF m_pan, m_last;
    bool m_panning = false;
    barnview::Mapping m_map;
    // Dragging a door or window
    int m_drag = -1;
    barnview::Grip m_grip = barnview::Grip::None;
    double m_grabOffset = 0;  // along the wall, from the opening's left edge to the mouse
    double m_grabHeight = 0;  // elevations: from the window sill to the mouse
    hewn::barn::PoleBarn m_before;
    std::optional<hewn::barn::Opening> m_preview;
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

    int selected() const { return m_selected; }
    void select(int opening);
    BarnTool tool() const { return m_tool; }
    void setTool(BarnTool t);

    // The File, Edit and View menus for the main window's menu bar.
    QList<QMenu *> menus() const { return m_menus; }
    // Turns the menu shortcuts on or off (off while the house is showing).
    void setShortcutsActive(bool on);

    bool isModified() const { return !m_undo.isClean(); }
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
    int m_selected = -1;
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
    QLabel *m_warnings = nullptr;
    QLabel *m_summary = nullptr;
    Document *m_doc3d = nullptr;  // unused house document the 3D view needs
    View3D *m_view3d = nullptr;
};
