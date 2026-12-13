#pragma once
// The plan checker: a side panel listing problems on the plan (gaps between
// walls, rooms not closed in, headers that won't fit, things overlapping,
// doors swinging into each other, missing egress and more), grouped by kind.
// Click one to go to it; Fix repairs it in one undoable step.
#include "drafting.h"

#include <QDockWidget>
#include <QTimer>
#include <functional>

class Document;
class QTreeWidget;
class QTreeWidgetItem;
class QPushButton;
class QLabel;
class QCheckBox;

class CheckerPanel : public QDockWidget {
    Q_OBJECT
public:
    using Checker = std::function<std::vector<hewn::PlanIssue>(const hewn::Project &)>;
    using Fixer = std::function<bool(hewn::Project &, const hewn::PlanIssue &)>;
    CheckerPanel(Document *doc, Checker check, Fixer fix, QWidget *parent = nullptr);

    const std::vector<hewn::PlanIssue> &issues() const { return m_issues; }
    int errorCount() const;
    void refreshNow();

signals:
    // Go to an issue: its floor, where it is, and what it is about.
    void showRequested(hewn::Id level, hewn::Vec2 at, const std::vector<hewn::Id> &ids);
    void countChanged(int errors, int warnings);

private:
    void rebuildList();
    void fixSelected();
    void fixAll();
    const hewn::PlanIssue *issueFor(QTreeWidgetItem *item) const;

    Document *m_doc;
    Checker m_check;
    Fixer m_fix;
    std::vector<hewn::PlanIssue> m_issues;
    QTreeWidget *m_tree = nullptr;
    QPushButton *m_fixButton = nullptr;
    QPushButton *m_fixAll = nullptr;
    QCheckBox *m_showWarnings = nullptr;
    QLabel *m_summary = nullptr;
    QTimer m_timer;
};
