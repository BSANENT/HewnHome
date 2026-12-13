#pragma once
#include <QWidget>

#include <vector>

class QLabel;
class QPushButton;
class QToolButton;
namespace hewn { class Project; }

// The guided path through a house plan: rooms, then doors and windows,
// floors and stairs, kitchen and bath, roof, and the plan set. Each step
// shows a tick once the plan has what it needs; clicking a step picks the
// right tool and says what to do in plain words.
class StepBar : public QWidget {
    Q_OBJECT
public:
    enum Step { Rooms, Openings, Floors, Fixtures, Roof, PlanSet, StepCount };

    explicit StepBar(QWidget *parent = nullptr);

    // Re-checks which steps are done.
    void refresh(const hewn::Project &project, bool planSetSaved);
    Step current() const { return m_current; }
    void setCurrent(Step step);

signals:
    // The user picked a step, or pressed its action button.
    void stepChosen(StepBar::Step step);
    void actionRequested(StepBar::Step step);
    void hideRequested();

private:
    void update();

    std::vector<QToolButton *> m_buttons;
    std::vector<bool> m_done = std::vector<bool>(StepCount, false);
    QLabel *m_hint;
    QPushButton *m_action;
    QPushButton *m_next;
    Step m_current = Rooms;
};
