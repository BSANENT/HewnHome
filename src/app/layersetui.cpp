#include "layersetui.h"
#include "layersets.h"

#include <QComboBox>
#include <QSignalBlocker>

using namespace hewn;

void fillLayerSetCombo(QComboBox *combo, const Project &project, const QString &usualLabel, const QString &current)
{
    const QSignalBlocker block(combo);
    combo->clear();
    combo->addItem(usualLabel, QString());
    combo->insertSeparator(combo->count());
    for (const LayerSetInfo &s : builtInLayerSets()) {
        combo->addItem(s.name, s.key);
        combo->setItemData(combo->count() - 1, s.description, Qt::ToolTipRole);
    }
    if (!project.layerSets.empty())
        combo->insertSeparator(combo->count());
    for (const auto &[name, hidden] : project.layerSets)
        combo->addItem(name, name);
    const int at = combo->findData(current);
    combo->setCurrentIndex(at >= 0 ? at : 0);
}
