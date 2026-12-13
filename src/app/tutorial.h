#pragma once
// The interactive tutorial: a side panel that walks a new user through drawing
// a small house, one step at a time. Each step watches the plan and ticks
// itself off when it's done, so the user learns by doing rather than reading.
#include "model.h"

#include <QDockWidget>
#include <functional>
#include <vector>

class Document;
class QLabel;
class QPushButton;
class QProgressBar;

class TutorialPanel : public QDockWidget {
    Q_OBJECT
public:
    struct Step {
        QString title;
        QString body;  // what to do, with the keys to press
        std::function<bool(const hewn::Project &)> done;
    };
    TutorialPanel(Document *doc, QWidget *parent = nullptr);
    static std::vector<Step> steps();
    void restart();
    int current() const { return m_current; }

signals:
    // "Start with a blank plan" was clicked.
    void blankPlanRequested();

private:
    void check();
    bool m_checkQueued = false;
    void showStep();
    Document *m_doc;
    std::vector<Step> m_steps;
    int m_current = 0;
    QLabel *m_list = nullptr;
    QLabel *m_title = nullptr;
    QLabel *m_body = nullptr;
    QProgressBar *m_progress = nullptr;
    QPushButton *m_skip = nullptr;
};
