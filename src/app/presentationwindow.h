#pragma once
// Present to client: the house full screen in 3D with nothing to edit, a set
// of outside looks to switch between, colour swatches, camera views and a
// slow turntable tour.
#include <QWidget>

#include "model.h"

class Document;
class View3D;
class QTimer;
class QVBoxLayout;
class QLabel;

class PresentationWindow : public QWidget {
    Q_OBJECT
public:
    explicit PresentationWindow(Document *doc, QWidget *parent = nullptr);

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    void rebuildLooks();
    void tryLook(const hewn::FinishOption &look, const QString &undoText);
    void setPart(int part, unsigned rgb);  // 0 siding, 1 roof, 2 trim
    void view(float yaw, float pitch, float zoom);
    void setTour(bool on);

    Document *m_doc;
    View3D *m_view;
    QTimer *m_tour;
    QVBoxLayout *m_looks;
    QLabel *m_current;
    hewn::ExteriorFinish m_started;  // the finish when the window opened
};
