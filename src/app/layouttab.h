#pragma once
// The Plan set tab (once called Layout): the plan set as sheets of paper. Sheets are listed on the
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
class QLabel;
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
    // Lays the sheets out as the plan set has them (planset settings: paper,
    // sheets, order, scales), asking first if there are some.
    void startPlanSet(bool ask = true);
    // Shows the plan set, laying it out first if there are no sheets yet.
    void showPlanSet();
    // The plan set's paper, title block, notes and sheet list in a dialog;
    // lays the sheets out again when the list or paper changes.
    void editPlanSetSettings();
    // The title block's words (drawn by, project, client, address, revision, date).
    void editTitleBlock();
    void editGeneralNotes();
    // Puts a view on sheet `sheet`, or on a new sheet titled `newTitle` after the
    // last when `sheet` is -1, and shows it there selected.
    void sendView(hewn::LayoutView v, int sheet, const QString &newTitle);
    // Before a PDF: a check that can stop it; after: told the file was written.
    void setExportHooks(std::function<bool()> before, std::function<void(const QString &)> after);
    // 3D pictures drawn larger for a PDF (may show the 3D view to draw them).
    void setPrintPictures(std::function<std::vector<QImage>()> fn) { m_printPicturesFn = std::move(fn); }
    // The scale menu's entries for a view, and choosing one (-3: type a scale in).
    void fillScaleCombo(QComboBox *combo, const hewn::LayoutView &v) const;
    void chooseScale(int sheet, int view, int choice);
    // The view the sheet bar's scale box works on: the selected one, else the sheet's first drawing at a scale.
    int scaleTarget() const;
    // Gives every view of the same kind (all the floor plans, say) this view's scale.
    void useScaleForKind(int sheet, int view);
    // One standard scale larger (+1) or smaller (-1) for the selected view, or the sheet's drawing.
    void stepScale(int step);
    void showViewMenu(int view, QPoint globalPos);
    // The job's name used on the sheets.
    QString jobTitle() const;
    // A drop-down for the permit, framing and client sets (layouttab_presets.cpp).
    QWidget *presetSetButton(QWidget *parent);
    void startPresetSet(int preset);
    // Writes the sheets (all, or those listed by index) to a clickable PDF.
    bool exportPdf(const QString &path, QString *error, const std::vector<int> &sheets = {});
    // Asks which sheets (all, this one, a range), the file's name and folder, then writes it (layouttab_sheets.cpp).
    void exportPdfInteractive();
    // The usual file name: "Smith Residence - Permit set - Rev 2.pdf", with the part printed.
    QString pdfFileName(const std::vector<int> &sheets = {}) const;
    // Lays the plan set out again keeping your changes, after showing what would change (layouttab_sheets.cpp).
    void layOutAgain();
    // Favourite sheets kept for the next job (layouttab_sheets.cpp).
    void saveFavouriteSheet(const QString &name);
    void addFavouriteSheet(const QString &name);
    static QStringList favouriteSheetNames();
    static bool removeFavouriteSheet(const QString &name);
    // The sheet templates, with pictures: built in, saved to the gallery, and from a file.
    void showTemplateGallery();
    void applyTemplate(const hewn::LayoutTemplate &t, const QString &paper = {}, bool landscape = true);
    static QString templateGalleryDir();
    // The sets of sheets: the plan set and any kept beside it (a client presentation).
    QStringList setNames() const;
    void switchToSet(int index);   // 0 is the set shown now
    void startClientPresentation();
    void editTemplate();
    void addView(hewn::LayoutView v);

    // One edit to the layout as an undo step.
    void edit(const QString &text, const std::function<void(hewn::LayoutSettings &)> &change);
    // One edit to the project (title block words, notes, plan set settings) as an undo step.
    void editProject(const QString &text, const std::function<void(hewn::Project &)> &change);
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
    void refreshPager();
    QMenu *buildAddMenu(QWidget *parent);

    Document *m_doc;
    std::function<std::vector<QImage>()> m_picturesFn;
    std::function<std::vector<QImage>()> m_printPicturesFn;
    std::function<bool()> m_beforeExport;
    std::function<void(const QString &)> m_afterExport;
    std::vector<QImage> m_pictures;
    std::unique_ptr<PlanScene> m_scene;
    int m_sheet = 0;
    int m_view = -1;
    bool m_updating = false;

    QWidget *buildSheetsExtras(QWidget *parent);  // favourites and the set picker (layouttab_sheets.cpp)
    void refreshSets();

    QComboBox *m_set = nullptr;     // which set of sheets is shown
    QComboBox *m_paper = nullptr;
    QCheckBox *m_landscape = nullptr;
    QListWidget *m_sheets = nullptr;
    QLabel *m_onSheetLabel = nullptr;
    QListWidget *m_onSheet = nullptr;  // the drawings on the sheet shown, by name
    QLineEdit *m_number = nullptr;
    QLineEdit *m_title = nullptr;
    QWidget *m_viewBox = nullptr;
    QLineEdit *m_viewTitle = nullptr;
    QCheckBox *m_showTitle = nullptr;
    QComboBox *m_scale = nullptr;
    QComboBox *m_level = nullptr;
    QComboBox *m_layerSet = nullptr;  // plans: which layers the view shows
    QCheckBox *m_clientColour = nullptr;  // plans: drawn in colour for the owner
    LayoutCanvas *m_canvas = nullptr;
    QLabel *m_pageLabel = nullptr;
    QLabel *m_zoomLabel = nullptr;
    QComboBox *m_barScale = nullptr;
    std::vector<QString> m_drawnScales;  // each view's scale on the sheet as last drawn
    int m_drawnSheet = -1;
    QToolButton *m_prev = nullptr, *m_next = nullptr;
    friend class LayoutCanvas;
};

// The sheet on screen: draws it, and moves, resizes and crops its views.
class LayoutCanvas : public QWidget {
    Q_OBJECT
public:
    explicit LayoutCanvas(LayoutTab *tab);
    void zoomToFit();
    // The sheet at its real size on this screen (an inch of paper an inch on the glass).
    void zoomActualSize();
    void setZoom(double pixelsPerInch);
    void markDirty();
    void refit() { m_fitted ? zoomToFit() : markDirty(); }  // after an edit; the paper may have changed
    double zoom() const { return m_zoom; }        // pixels per inch
    QPointF sheetOrigin() const { return m_offset; }
    QRectF viewRect(int index) const;            // on screen
    QRectF titleBlockRect() const;               // on screen
signals:
    void zoomChanged(double pixelsPerInch);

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
    void contextMenuEvent(QContextMenuEvent *) override;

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
    QPushButton *m_start = nullptr;  // "Lay out the plan set", when there are no sheets
};
