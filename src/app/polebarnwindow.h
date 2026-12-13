#pragma once
// The Pole Barn section of HewnHome: its own window for post-frame buildings,
// with the barn's settings on the left and its drawings and materials list on
// the right. Saves .hewnbarn files.
#include "polebarn.h"
#include "polebarndraw.h"

#include <QLineEdit>
#include <QMainWindow>
#include <QPointF>
#include <QUndoStack>
#include <QWidget>
#include <functional>
#include <vector>

class QLabel;
class QStackedWidget;
class QTabBar;
class QTableWidget;
class QFormLayout;
class QVBoxLayout;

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

// One drawing on screen, fitted to the widget; wheel zooms, drag pans.
class BarnCanvas : public QWidget {
    Q_OBJECT
public:
    explicit BarnCanvas(QWidget *parent = nullptr);
    void setBarn(const hewn::barn::PoleBarn &barn);
    void setDrawing(barnview::Drawing d);
    void resetView();

protected:
    void paintEvent(QPaintEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;

private:
    hewn::barn::PoleBarn m_barn;
    barnview::Drawing m_drawing = barnview::Drawing::Plan;
    double m_zoom = 1;
    QPointF m_pan, m_last;
};

class PoleBarnWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit PoleBarnWindow(QWidget *parent = nullptr);
    bool openFile(const QString &path);

    const hewn::barn::PoleBarn &barn() const { return m_barn; }
    void setBarn(const hewn::barn::PoleBarn &barn);  // no undo; commands use it
    // Changes the barn through the undo stack.
    void change(const QString &what, const std::function<void(hewn::barn::PoleBarn &)> &edit);

    // Writes the plan set: plan, elevations, wall and roof framing, section and materials.
    static bool exportPdf(const hewn::barn::PoleBarn &barn, const QString &path, QString *error);

protected:
    void closeEvent(QCloseEvent *) override;

private:
    void buildMenus();
    QWidget *buildSettings();
    void refresh();
    void refreshOpenings();
    void refreshMaterials();
    bool save();
    bool saveAs();
    bool maybeSave();
    void exportPdfDialog();
    void exportCsv();
    void addOpening(hewn::barn::OpeningKind kind);
    QString displayName() const;

    hewn::barn::PoleBarn m_barn;
    QString m_path;
    QUndoStack m_undo;
    bool m_refreshing = false;
    std::vector<std::function<void()>> m_refreshers;
    BarnCanvas *m_canvas = nullptr;
    QTabBar *m_tabs = nullptr;
    QStackedWidget *m_stack = nullptr;
    QTableWidget *m_materials = nullptr;
    QTableWidget *m_openings = nullptr;
    QLabel *m_warnings = nullptr;
    QLabel *m_summary = nullptr;
};
