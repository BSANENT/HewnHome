#pragma once
// The Layout tab: the plan set as sheets of paper. Sheets are listed on the
// left; views of the drawings (plans, elevations, sections, details, the 3D
// picture, schedules, notes, text, pictures) are placed on a sheet, moved,
// resized, cropped and scaled; the border and title block come from a
// template that can be saved and reused. Exports a PDF at the paper size.
#include <QImage>
#include <QPixmap>
#include <QWidget>
#include <functional>
#include <memory>
#include <vector>

#include "model.h"

class Document;
class PlanScene;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QMenu;
class QListWidget;
class QPushButton;
class QTimer;
class QToolButton;
class LayoutCanvas;
struct LayoutPaintContext;

class LayoutTab : public QWidget {
    Q_OBJECT
public:
    // `pictures` gives the 3D views for 3D frames (empty if none can be drawn).
    LayoutTab(Document *doc, std::function<std::vector<QImage>()> pictures, QWidget *parent = nullptr);
    ~LayoutTab() override;

    int currentSheet() const { return m_sheet; }
    void setCurrentSheet(int index);
    int selectedView() const { return m_view; }
    void selectView(int index);

    // Fills the layout with the usual set of sheets (asks first if there are some).
    void startUsualSet(bool ask = true);
    // A drop-down for the permit, framing and client sets (layouttab_presets.cpp).
    QWidget *presetSetButton(QWidget *parent);
    void startPresetSet(int preset);
    bool exportPdf(const QString &path, QString *error);
    void exportPdfInteractive();
    void editTemplate();
    void addView(hewn::LayoutView v);

    // One edit to the layout as an undo step.
    void edit(const QString &text, const std::function<void(hewn::LayoutSettings &)> &change);
    LayoutPaintContext paintContext();
    LayoutCanvas *canvas() const { return m_canvas; }

    // The template a new layout starts from (saved in the settings).
    static hewn::LayoutTemplate defaultTemplate(QString *paper = nullptr, bool *landscape = nullptr);
    static void saveDefaultTemplate(const hewn::LayoutTemplate &t, const QString &paper, bool landscape);

protected:
    void showEvent(QShowEvent *) override;

private:
    void refresh();
    void refreshViewControls();
    QMenu *buildAddMenu(QWidget *parent);

    Document *m_doc;
    std::function<std::vector<QImage>()> m_picturesFn;
    std::vector<QImage> m_pictures;
    std::unique_ptr<PlanScene> m_scene;
    int m_sheet = 0;
    int m_view = -1;
    bool m_updating = false;

    QComboBox *m_paper = nullptr;
    QCheckBox *m_landscape = nullptr;
    QListWidget *m_sheets = nullptr;
    QLineEdit *m_number = nullptr;
    QLineEdit *m_title = nullptr;
    QWidget *m_viewBox = nullptr;
    QLineEdit *m_viewTitle = nullptr;
    QCheckBox *m_showTitle = nullptr;
    QComboBox *m_scale = nullptr;
    QComboBox *m_level = nullptr;
    QComboBox *m_layerSet = nullptr;  // plans: which layers the view shows
    LayoutCanvas *m_canvas = nullptr;
    friend class LayoutCanvas;
};

// The sheet on screen: draws it, and moves, resizes and crops its views.
class LayoutCanvas : public QWidget {
    Q_OBJECT
public:
    explicit LayoutCanvas(LayoutTab *tab);
    void zoomToFit();
    void markDirty();
    void refit() { m_fitted ? zoomToFit() : markDirty(); }  // after an edit; the paper may have changed
    double zoom() const { return m_zoom; }        // pixels per inch
    QPointF sheetOrigin() const { return m_offset; }
    QRectF viewRect(int index) const;            // on screen

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void showEvent(QShowEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void keyPressEvent(QKeyEvent *) override;

private:
    enum class Drag { None, Move, Resize, Crop, PanSheet };
    void render();
    int hit(QPointF pos) const;
    QRectF handleRect(int index) const;

    LayoutTab *m_tab;
    double m_zoom = 20;
    QPointF m_offset;
    bool m_fitted = true;  // keeps fitting the sheet until zoomed or panned
    QPixmap m_cache;
    double m_cacheZoom = 0;
    QPointF m_cacheOffset;
    bool m_dirty = true;
    QTimer *m_timer = nullptr;
    Drag m_drag = Drag::None;
    QPointF m_pressPos;
    hewn::Project m_before;
    hewn::LayoutView m_startView;
    QPointF m_startOffset;
    bool m_moved = false;
};
