#include "tutorial.h"

#include "document.h"
#include "drafting.h"
#include "theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

using namespace hewn;

namespace {
int countIf(const Project &p, const std::function<bool(const Opening &, const Wall &)> &test)
{
    int n = 0;
    for (const Opening &o : p.openings())
        if (const Wall *w = p.wall(o.wallId); w && test(o, *w))
            ++n;
    return n;
}
} // namespace

std::vector<TutorialPanel::Step> TutorialPanel::steps()
{
    return {
        {tr("Draw the outside"),
         tr("Press <b>R</b> for the Room tool. Click once for a corner, then type <b>36 x 28</b> and press <b>Return</b>. "
            "The size you type is the outside of the walls, the way it reads on a plan."),
         [](const Project &p) {
             int ext = 0;
             for (const Wall &w : p.walls())
                 ext += w.kind == WallKind::Exterior;
             return !p.rooms().empty() && ext >= 4;
         }},
        {tr("Split off the bedrooms"),
         tr("Pick <b>Draw &gt; Split room</b> (<b>Shift+S</b>). Point inside the house near its left side, type <b>14</b> and press "
            "<b>Return</b>. A wall goes in 14' from that side and the room becomes two."),
         [](const Project &p) { return p.rooms().size() >= 2; }},
        {tr("Split again for a bath"),
         tr("Still in Split room, point inside the smaller room near its top side, type <b>9</b> and press <b>Return</b>."),
         [](const Project &p) { return p.rooms().size() >= 3; }},
        {tr("Name the rooms"),
         tr("Press <b>Space</b> for Select, then double-click each room to give it a name and type: a Bedroom, a Bath and "
            "Living. The type sets the floor and the checks that follow."),
         [](const Project &p) {
             int named = 0;
             for (const Room &r : p.rooms())
                 named += r.type != RoomType::Unset || !r.name.startsWith(QLatin1String("Room"));
             return named >= 3;
         }},
        {tr("Connect the rooms"),
         tr("Pick <b>Draw &gt; Connect rooms</b> (<b>Shift+D</b>), then click a room and the room next door. A door goes in the "
            "wall they share, sized for the rooms (30\" into a bath). Connect each room to Living."),
         [](const Project &p) {
             return countIf(p, [](const Opening &o, const Wall &w) { return o.kind == OpeningKind::Door && w.kind == WallKind::Interior; }) >= 2;
         }},
        {tr("Add a front door"),
         tr("Press <b>D</b> for the Door tool and click an outside wall of Living. Watch the distances to the wall ends as you move."),
         [](const Project &p) {
             return countIf(p, [](const Opening &o, const Wall &w) { return o.kind == OpeningKind::Door && w.kind == WallKind::Exterior; }) >= 1;
         }},
        {tr("Space windows evenly"),
         tr("Press <b>Space</b> for Select, click the long front wall, then pick <b>Edit &gt; Space evenly on wall…</b> and ask for "
            "3 windows. Then press <b>N</b> and add one more on another wall: the dashed guide lines it up with the others."),
         [](const Project &p) {
             return countIf(p, [](const Opening &o, const Wall &) { return o.kind == OpeningKind::Window; }) >= 4;
         }},
        {tr("Resize a room by its side"),
         tr("With Select, drag a wall between two rooms. Both rooms change size together, and the live readouts show the "
            "distance to the next walls. Undo (Cmd+Z) if you don't like it."),
         [](const Project &p) {
             // Any interior wall moved off where Split room put it counts; so does any edit after the windows.
             Q_UNUSED(p);
             return true;
         }},
        {tr("Put a roof on"),
         tr("Click <b>Roof…</b> on the top bar, pick Gable and a 6 in 12 slope. The roof follows the walls as you change them."),
         [](const Project &p) { return p.roof.enabled; }},
        {tr("Check the plan"),
         tr("Open <b>View &gt; Plan checker</b>. It lists gaps between walls, rooms that aren't closed in, headers that won't fit and "
            "more. Click one to go to it, and <b>Fix</b> to repair it."),
         [](const Project &p) {
             const auto issues = checkDrafting(p);
             return std::none_of(issues.begin(), issues.end(), [](const PlanIssue &i) { return !i.warning; });
         }},
    };
}

TutorialPanel::TutorialPanel(Document *doc, QWidget *parent) : QDockWidget(tr("Tutorial: draw a small house"), parent), m_doc(doc)
{
    setObjectName(QStringLiteral("tutorial"));
    m_steps = steps();
    auto *body = new QWidget(this);
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(10, 8, 10, 10);
    m_progress = new QProgressBar(body);
    m_progress->setRange(0, int(m_steps.size()));
    m_progress->setTextVisible(false);
    m_progress->setFixedHeight(6);
    layout->addWidget(m_progress);
    m_title = new QLabel(body);
    QFont f = m_title->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * 1.15);
    m_title->setFont(f);
    m_title->setWordWrap(true);
    layout->addWidget(m_title);
    m_body = new QLabel(body);
    m_body->setWordWrap(true);
    m_body->setTextFormat(Qt::RichText);
    layout->addWidget(m_body);
    auto *buttons = new QHBoxLayout;
    m_skip = new QPushButton(tr("Skip this step"), body);
    auto *blank = new QPushButton(tr("Start with a blank plan"), body);
    buttons->addWidget(m_skip);
    buttons->addWidget(blank);
    layout->addLayout(buttons);
    m_list = new QLabel(body);
    m_list->setWordWrap(true);
    m_list->setTextFormat(Qt::RichText);
    layout->addWidget(m_list);
    layout->addStretch(1);
    setWidget(body);
    connect(m_skip, &QPushButton::clicked, this, [this] {
        if (m_current < int(m_steps.size())) {
            ++m_current;
            showStep();
            check();
        }
    });
    connect(blank, &QPushButton::clicked, this, [this] {
        emit blankPlanRequested();
        restart();
    });
    // Some steps run the plan checker, which takes a while on a big plan: only
    // while the tutorial is open, and once per burst of edits.
    connect(doc, &Document::changed, this, [this] {
        if (!isVisible() || m_checkQueued)
            return;
        m_checkQueued = true;
        QTimer::singleShot(0, this, [this] {
            m_checkQueued = false;
            check();
        });
    });
    connect(this, &QDockWidget::visibilityChanged, this, [this](bool on) {
        // Catch up on what was drawn while it was closed (the resize step waits for a real change).
        if (on && m_current < int(m_steps.size()) && m_steps[size_t(m_current)].title != tr("Resize a room by its side"))
            check();
    });
    showStep();
}

void TutorialPanel::restart()
{
    m_current = 0;
    showStep();
}

void TutorialPanel::check()
{
    // Only while it's open: the checks walk the whole plan on every change.
    if (!isVisible() || m_current >= int(m_steps.size()))
        return;
    // Advance past every step that is done now (a step done ahead of time counts).
    bool moved = false;
    while (m_current < int(m_steps.size()) && m_steps[size_t(m_current)].done(m_doc->project()) &&
           m_steps[size_t(m_current)].title != tr("Resize a room by its side")) {
        ++m_current;
        moved = true;
    }
    // The resize step ticks off on the next change after it shows.
    if (!moved && m_current < int(m_steps.size()) && m_steps[size_t(m_current)].title == tr("Resize a room by its side")) {
        ++m_current;
        moved = true;
    }
    if (moved)
        showStep();
}

void TutorialPanel::showStep()
{
    m_progress->setValue(m_current);
    if (m_current >= int(m_steps.size())) {
        m_title->setText(tr("You drew a house"));
        m_body->setText(tr("That's the core of HewnHome. Next try <b>File &gt; Plan set…</b> to print it, the Plan + 3D tab to "
                           "walk around it, or <b>Space</b> and <b>Return</b> in Select to repeat the last tool."));
        m_skip->setEnabled(false);
    } else {
        const Step &s = m_steps[size_t(m_current)];
        m_title->setText(tr("Step %1 of %2: %3").arg(m_current + 1).arg(m_steps.size()).arg(s.title));
        m_body->setText(s.body);
        m_skip->setEnabled(true);
    }
    QString list;
    for (int k = 0; k < int(m_steps.size()); ++k) {
        const QString mark = k < m_current ? QStringLiteral("✓") : k == m_current ? QStringLiteral("▸") : QStringLiteral("○");
        const QString color = k == m_current ? theme().text.name() : theme().mutedText.name();
        list += QStringLiteral("<div style='color:%1'>%2 %3</div>").arg(color, mark, m_steps[size_t(k)].title.toHtmlEscaped());
    }
    m_list->setText(list);
}
