// Plan views and layer sets: each view on the "Show" list (floor, electrical,
// client, site, foundation, framing, plumbing, heating) switches to its own
// layer set, so the electrical plan shows the wiring and not the furniture,
// the framing plan what the crew needs, and the client plan the furniture
// without the wiring. "This view" on the Layers panel picks a view's set:
// a built-in one, one of your own, or your own layers as you leave them.
#include "mainwindow.h"

#include "commands.h"
#include "document.h"
#include "layersets.h"
#include "layersetui.h"
#include "planscene.h"

#include <QAction>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QVBoxLayout>

using namespace hewn;

namespace {
PlanMode modeOfView(const QString &view)
{
    if (view == QLatin1String("site"))
        return PlanMode::Site;
    if (view == QLatin1String("foundation"))
        return PlanMode::Foundation;
    if (view == QLatin1String("framing"))
        return PlanMode::Framing;
    if (view == QLatin1String("plumbing"))
        return PlanMode::Plumbing;
    if (view == QLatin1String("hvac"))
        return PlanMode::Hvac;
    if (view == QLatin1String("ceiling"))
        return PlanMode::Ceiling;
    return PlanMode::Floor;  // floor, electrical and client are all the floor plan
}

QString viewOfMode(PlanMode mode)
{
    switch (mode) {
    case PlanMode::Site: return QStringLiteral("site");
    case PlanMode::Foundation: return QStringLiteral("foundation");
    case PlanMode::Framing: return QStringLiteral("framing");
    case PlanMode::Plumbing: return QStringLiteral("plumbing");
    case PlanMode::Hvac: return QStringLiteral("hvac");
    case PlanMode::Ceiling: return QStringLiteral("ceiling");
    case PlanMode::Floor: break;
    }
    return QStringLiteral("floor");
}

QString viewName(const QString &view)
{
    for (const PlanViewInfo &v : planViews())
        if (v.key == view)
            return v.name;
    return view;
}
} // namespace

void MainWindow::setPlanMode(PlanMode mode)
{
    // The electrical and client views are the floor plan too: stay on them.
    if (modeOfView(m_viewKey) == mode && m_scene->mode() == mode)
        return applyPlanMode(mode);
    showView(viewOfMode(mode));
}

void MainWindow::showView(const QString &view)
{
    Project &p = m_doc->project();
    const QString was = m_viewKey;
    if (view != was)
        m_viewHidden[was] = hiddenLayers(p);
    m_viewKey = view;
    if (m_wiringAction) {
        if (view == QLatin1String("electrical"))
            m_wiringAction->setChecked(true);
        else if (was == QLatin1String("electrical"))
            m_wiringAction->setChecked(false);
    }
    applyPlanMode(modeOfView(view));
    const QString set = viewLayerSet(p, view);
    if (!set.isEmpty())
        applyLayerSet(p, set);
    else if (const auto it = m_viewHidden.find(view); view != was && it != m_viewHidden.end())
        restoreHiddenLayers(p, it->second);  // your own layers, as you left them
    if (m_planMode) {
        const QSignalBlocker block(m_planMode);
        m_planMode->setCurrentIndex(std::max(0, m_planMode->findData(view)));
    }
    refresh();
}

void MainWindow::useLayerSet(const QString &key)
{
    Project &p = m_doc->project();
    // A trade's set belongs on that trade's drawing: go there, then show the set.
    if (key.startsWith(QLatin1String("*trade:")))
        for (const LayerSetInfo &s : builtInLayerSets())
            if (s.key == key && s.view != m_viewKey)
                showView(s.view);
    applyLayerSet(p, key);
    if (m_wiringAction)
        m_wiringAction->setChecked(key == QLatin1String("*electrical") || key == QLatin1String("*trade:electrical"));
    refresh();
}

void MainWindow::createViewLayerRow(QWidget *box, QVBoxLayout *column)
{
    auto *row = new QHBoxLayout;
    m_viewSetLabel = new QLabel(box);
    row->addWidget(m_viewSetLabel);
    m_viewSet = new QComboBox(box);
    m_viewSet->setToolTip(tr("The layer set this view switches to each time you show it. "
                             "\"Your own layers\" keeps the layers you turn on and off here."));
    row->addWidget(m_viewSet, 1);
    column->addLayout(row);
    connect(m_viewSet, &QComboBox::activated, this, [this](int index) {
        const QString key = m_viewSet->itemData(index).toString();
        const QString view = m_viewKey;
        Project before = m_doc->project();
        m_doc->project().viewLayerSets[view] = key;
        if (!key.isEmpty())
            applyLayerSet(m_doc->project(), key);
        m_doc->notifyChanged();
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Layers for the %1").arg(viewName(view).toLower()), std::move(before),
                                                     m_doc->project()));
        statusBar()->showMessage(key.isEmpty() ? tr("The %1 keeps the layers you leave on.").arg(viewName(view).toLower())
                                               : tr("The %1 now shows %2.").arg(viewName(view).toLower(), layerSetName(m_doc->project(), key)),
                                 6000);
    });
}

void MainWindow::refreshLayerSetControls()
{
    const Project &p = m_doc->project();
    // The quick-pick list names the set that matches what is showing now.
    fillLayerSetCombo(m_layerSets, p, tr("Layer set…"), matchingLayerSet(p));
    if (m_viewSet) {
        m_viewSetLabel->setText(tr("%1:").arg(viewName(m_viewKey)));
        const QString usual = defaultViewLayerSet(m_viewKey);
        fillLayerSetCombo(m_viewSet, p, tr("Your own layers"), viewLayerSet(p, m_viewKey));
        if (!usual.isEmpty())
            m_viewSet->setItemText(m_viewSet->findData(usual), tr("%1 (usual)").arg(layerSetName(p, usual)));
    }
}
