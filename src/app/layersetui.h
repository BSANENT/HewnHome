#pragma once
// A drop-down of layer sets: an "usual" entry (empty key), the built-in sets
// and the project's own sets, each item's data the set's key (layersets.h).
#include "model.h"

class QComboBox;

void fillLayerSetCombo(QComboBox *combo, const hewn::Project &project, const QString &usualLabel, const QString &current);
