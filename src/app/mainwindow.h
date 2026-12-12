#pragma once
#include <QMainWindow>

class Document;
class PlanScene;
class PlanView;
class QLabel;
class QListWidget;
class QActionGroup;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    bool openFile(const QString &path);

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
    PlanScene *m_scene;
    PlanView *m_view;
    QListWidget *m_layers = nullptr;
    QLabel *m_hint = nullptr;
    QLabel *m_cursorInfo = nullptr;
    QLabel *m_totals = nullptr;
    bool m_updatingLayers = false;
};
