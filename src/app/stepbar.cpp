#include "stepbar.h"

#include "model.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

using namespace hewn;

namespace {
struct StepText {
    const char *title;
    const char *hint;
    const char *action;
};
const StepText kSteps[] = {
    {QT_TRANSLATE_NOOP("StepBar", "Rooms"),
     QT_TRANSLATE_NOOP("StepBar", "Draw each room by clicking two corners, or type a size like 12 x 14. Walls go up around them."),
     QT_TRANSLATE_NOOP("StepBar", "Draw rooms")},
    {QT_TRANSLATE_NOOP("StepBar", "Doors and windows"),
     QT_TRANSLATE_NOOP("StepBar", "Click on a wall to add a door, then switch to Window (N) and click walls for windows. Change styles in Details."),
     QT_TRANSLATE_NOOP("StepBar", "Add doors")},
    {QT_TRANSLATE_NOOP("StepBar", "Floors and stairs"),
     QT_TRANSLATE_NOOP("StepBar", "One storey? Skip this. Otherwise add a floor above or a basement, then place stairs where they go up."),
     QT_TRANSLATE_NOOP("StepBar", "Add a floor above")},
    {QT_TRANSLATE_NOOP("StepBar", "Kitchen and bath"),
     QT_TRANSLATE_NOOP("StepBar", "Pick cabinets, appliances and fixtures from the list and click near a wall. They back up against it."),
     QT_TRANSLATE_NOOP("StepBar", "Show cabinets and fixtures")},
    {QT_TRANSLATE_NOOP("StepBar", "Roof"),
     QT_TRANSLATE_NOOP("StepBar", "Choose hip or gable and the slope. The roof follows your exterior walls."),
     QT_TRANSLATE_NOOP("StepBar", "Put on a roof")},
    {QT_TRANSLATE_NOOP("StepBar", "Plan set"),
     QT_TRANSLATE_NOOP("StepBar", "The Plan set tab lays out every sheet. To add the view you are looking at, press Send to plan set by the view tabs; it shows a ✓ and the sheet once it is there. Then save the PDF."),
     QT_TRANSLATE_NOOP("StepBar", "Save plan set")},
};
} // namespace

StepBar::StepBar(QWidget *parent) : QWidget(parent)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(6, 4, 6, 4);
    outer->setSpacing(2);
    auto *row = new QHBoxLayout;
    row->setSpacing(2);
    for (int i = 0; i < StepCount; ++i) {
        auto *b = new QToolButton(this);
        b->setCheckable(true);
        b->setAutoRaise(true);
        b->setToolButtonStyle(Qt::ToolButtonTextOnly);
        connect(b, &QToolButton::clicked, this, [this, i] {
            setCurrent(Step(i));
            emit stepChosen(Step(i));
        });
        m_buttons.push_back(b);
        row->addWidget(b);
        if (i + 1 < StepCount) {
            auto *arrow = new QLabel(QStringLiteral("›"), this);
            arrow->setStyleSheet(QStringLiteral("color: palette(mid);"));
            row->addWidget(arrow);
        }
    }
    row->addStretch(1);
    auto *hide = new QToolButton(this);
    hide->setText(QStringLiteral("\u00d7"));
    hide->setAutoRaise(true);
    hide->setToolTip(tr("Hide the steps. Bring them back from View > Show Steps."));
    connect(hide, &QToolButton::clicked, this, &StepBar::hideRequested);
    row->addWidget(hide);
    outer->addLayout(row);

    auto *line = new QHBoxLayout;
    m_hint = new QLabel(this);
    m_hint->setWordWrap(true);
    line->addWidget(m_hint, 1);
    m_action = new QPushButton(this);
    connect(m_action, &QPushButton::clicked, this, [this] { emit actionRequested(m_current); });
    line->addWidget(m_action);
    m_next = new QPushButton(tr("Next step"), this);
    connect(m_next, &QPushButton::clicked, this, [this] {
        if (m_current + 1 < StepCount) {
            setCurrent(Step(m_current + 1));
            emit stepChosen(m_current);
        }
    });
    line->addWidget(m_next);
    outer->addLayout(line);
    update();
}

void StepBar::setCurrent(Step step)
{
    m_current = step;
    update();
}

void StepBar::refresh(const Project &p, bool planSetSaved)
{
    bool door = false, window = false;
    for (const Opening &o : p.openings())
        (o.kind == OpeningKind::Door ? door : window) = true;
    m_done[Rooms] = !p.rooms().empty();
    m_done[Openings] = door && window;
    m_done[Floors] = p.levels().size() > 1 && !p.stairs().empty();
    m_done[Fixtures] = !p.fixtures().empty();
    m_done[Roof] = p.roof.enabled || !p.roofPlanes.empty();
    m_done[PlanSet] = planSetSaved;
    update();
}

void StepBar::update()
{
    for (int i = 0; i < StepCount; ++i) {
        QToolButton *b = m_buttons[size_t(i)];
        const QString title = tr(kSteps[i].title);
        b->setText(m_done[size_t(i)] ? QStringLiteral("✓ %1").arg(title) : QStringLiteral("%1  %2").arg(i + 1).arg(title));
        b->setChecked(i == m_current);
        QFont f = b->font();
        f.setBold(i == m_current);
        b->setFont(f);
    }
    m_hint->setText(tr(kSteps[m_current].hint));
    m_action->setText(tr(kSteps[m_current].action));
    m_next->setVisible(m_current + 1 < StepCount);
}
