#include "checkerpanel.h"

#include <QElapsedTimer>
#include <algorithm>

#include "commands.h"
#include "document.h"
#include "theme.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <map>

using namespace hewn;

CheckerPanel::CheckerPanel(Document *doc, Checker check, Fixer fix, QWidget *parent)
    : QDockWidget(tr("Plan checker"), parent), m_doc(doc), m_check(std::move(check)), m_fix(std::move(fix))
{
    setObjectName(QStringLiteral("planChecker"));
    auto *body = new QWidget(this);
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(6, 6, 6, 6);
    m_summary = new QLabel(body);
    m_summary->setWordWrap(true);
    layout->addWidget(m_summary);
    m_tree = new QTreeWidget(body);
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(true);
    m_tree->setWordWrap(true);
    m_tree->setUniformRowHeights(false);
    m_tree->header()->setStretchLastSection(true);
    layout->addWidget(m_tree, 1);
    m_showWarnings = new QCheckBox(tr("Show suggestions too"), body);
    m_showWarnings->setChecked(true);
    layout->addWidget(m_showWarnings);
    auto *buttons = new QHBoxLayout;
    m_fixButton = new QPushButton(tr("Fix"), body);
    m_fixButton->setToolTip(tr("Fix the selected problem in one step you can undo"));
    m_fixAll = new QPushButton(tr("Fix all"), body);
    m_fixAll->setToolTip(tr("Fix every problem that has a fix (not the suggestions), in one step you can undo"));
    buttons->addWidget(m_fixButton, 1);
    buttons->addWidget(m_fixAll, 1);
    layout->addLayout(buttons);
    setWidget(body);

    m_timer.setSingleShot(true);
    m_timer.setInterval(400);
    connect(&m_timer, &QTimer::timeout, this, &CheckerPanel::refreshNow);
    connect(doc, &Document::changed, this, [this] { m_timer.start(); });
    connect(m_showWarnings, &QCheckBox::toggled, this, &CheckerPanel::rebuildList);
    connect(this, &QDockWidget::visibilityChanged, this, [this](bool on) {
        if (on)
            rebuildList();
    });
    connect(m_fixButton, &QPushButton::clicked, this, &CheckerPanel::fixSelected);
    connect(m_fixAll, &QPushButton::clicked, this, &CheckerPanel::fixAll);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
        const PlanIssue *i = issueFor(item);
        m_fixButton->setEnabled(i && i->fix != IssueFix::None);
        m_fixButton->setText(i && !i->fixLabel.isEmpty() ? i->fixLabel : tr("Fix"));
        if (i)
            emit showRequested(i->level, i->at, i->ids);
    });
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item) {
        if (const PlanIssue *i = issueFor(item); i && i->fix != IssueFix::None)
            fixSelected();
    });
    refreshNow();
}

int CheckerPanel::errorCount() const
{
    return int(std::count_if(m_issues.begin(), m_issues.end(), [](const PlanIssue &i) { return !i.warning; }));
}

void CheckerPanel::refreshNow()
{
    QElapsedTimer took;
    took.start();
    m_issues = m_check(m_doc->project());
    // On a big plan the check takes a while: wait longer after each change so drawing stays quick.
    m_timer.setInterval(int(std::clamp<qint64>(400 + took.elapsed() * 8, 400, 5000)));
    const int errors = errorCount();
    emit countChanged(errors, int(m_issues.size()) - errors);
    if (isVisible())
        rebuildList();
}

const PlanIssue *CheckerPanel::issueFor(QTreeWidgetItem *item) const
{
    if (!item || !item->data(0, Qt::UserRole).isValid())
        return nullptr;
    const int k = item->data(0, Qt::UserRole).toInt();
    return k >= 0 && k < int(m_issues.size()) ? &m_issues[size_t(k)] : nullptr;
}

void CheckerPanel::rebuildList()
{
    const QString was = m_tree->currentItem() ? m_tree->currentItem()->text(0) : QString();
    m_tree->clear();
    std::map<QString, QTreeWidgetItem *> groups;
    const bool warnings = m_showWarnings->isChecked();
    int shown = 0;
    const Project &p = m_doc->project();
    for (size_t k = 0; k < m_issues.size(); ++k) {
        const PlanIssue &i = m_issues[k];
        if (i.warning && !warnings)
            continue;
        QTreeWidgetItem *&group = groups[i.category];
        if (!group) {
            group = new QTreeWidgetItem(m_tree, {i.category});
            QFont f = group->font(0);
            f.setBold(true);
            group->setFont(0, f);
            group->setExpanded(true);
        }
        QString text = i.text;
        if (p.levels().size() > 1)
            if (const Level *l = p.level(i.level))
                text += QStringLiteral(" (%1)").arg(l->name);
        auto *item = new QTreeWidgetItem(group, {(i.warning ? QStringLiteral("○ ") : QStringLiteral("● ")) + text});
        item->setData(0, Qt::UserRole, int(k));
        item->setToolTip(0, i.fix != IssueFix::None ? tr("%1\nDouble-click to %2").arg(text, i.fixLabel.toLower()) : text);
        item->setForeground(0, i.warning ? theme().mutedText : QColor(0xd9, 0x5d, 0x39));
        if (item->text(0) == was)
            m_tree->setCurrentItem(item);
        ++shown;
    }
    for (auto &[name, group] : groups)
        group->setText(0, QStringLiteral("%1 (%2)").arg(name).arg(group->childCount()));
    const int errors = errorCount(), sugg = int(m_issues.size()) - errors;
    if (m_issues.empty())
        m_summary->setText(tr("No problems found. The checker looks for gaps between walls, rooms that aren't closed in, "
                              "headers that won't fit, things overlapping and more, as you draw."));
    else
        m_summary->setText(tr("%n problem(s)", nullptr, errors) + (sugg ? tr(" and %n suggestion(s)", nullptr, sugg) : QString()) +
                           tr(". Click one to go to it."));
    m_fixAll->setEnabled(std::any_of(m_issues.begin(), m_issues.end(), [](const PlanIssue &i) { return !i.warning && i.fix != IssueFix::None; }));
    if (!m_tree->currentItem())
        m_fixButton->setEnabled(false);
    Q_UNUSED(shown);
}

void CheckerPanel::fixSelected()
{
    const PlanIssue *i = issueFor(m_tree->currentItem());
    if (!i || i->fix == IssueFix::None)
        return;
    const PlanIssue issue = *i;
    Project before = m_doc->project();
    if (!m_fix(m_doc->project(), issue)) {
        m_doc->project() = before;
        return;
    }
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, issue.fixLabel.isEmpty() ? tr("Fix plan problem") : issue.fixLabel,
                                                 std::move(before), m_doc->project()));
    refreshNow();
}

void CheckerPanel::fixAll()
{
    Project before = m_doc->project();
    int fixed = 0;
    // Fixes change the plan, so check again after each and fix the next one found.
    for (int round = 0; round < 200; ++round) {
        bool any = false;
        for (const PlanIssue &i : m_check(m_doc->project())) {
            if (i.warning || i.fix == IssueFix::None)
                continue;
            Project trial = m_doc->project();
            if (m_fix(trial, i)) {
                m_doc->project() = trial;
                ++fixed;
                any = true;
                break;
            }
        }
        if (!any)
            break;
    }
    if (!fixed)
        return;
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Fix %n plan problem(s)", nullptr, fixed), std::move(before), m_doc->project()));
    refreshNow();
}
