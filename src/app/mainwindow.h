#pragma once
#include <QMainWindow>

class Autosave;
class Document;
class PlanScene;
class PlanView;
class View3D;
class QSplitter;
class QLabel;
class QListWidget;
class QActionGroup;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    bool openFile(const QString &path);
    // Offers to recover plans left unsaved by a crash. Call once the window is showing.
    void offerRecovery();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void createActions();
    void createLayersPanel();
    void refresh();
    void updateTitle();
    bool confirmDiscard();
    bool save();
    bool saveAs();
    void open();
    void newPlan();
    void exportPdf();
    QString displayName() const;

    Document *m_doc;
    Autosave *m_autosave;
    PlanScene *m_scene;
    PlanView *m_view;
    View3D *m_view3d;
    QSplitter *m_split;
    QListWidget *m_layers = nullptr;
    QLabel *m_hint = nullptr;
    QLabel *m_cursorInfo = nullptr;
    QLabel *m_totals = nullptr;
    bool m_updatingLayers = false;
};
