#pragma once
// Picks the outside finishes: siding, roofing and trim, with their colours.
#include "model.h"

#include "finishes.h"

class QComboBox;
class QWidget;

// A colour list with swatches and "Custom colour…" at the end. The chosen
// colour is the current item's data (0xRRGGBB as an unsigned int).
QComboBox *colourChooser(QWidget *parent, const std::vector<hewn::ColorChoice> &choices, unsigned current,
                         unsigned matchColour = 0);

// Shows the dialog starting from `finish`. Returns true and updates it if
// the user pressed OK.
bool editExteriorFinish(QWidget *parent, hewn::ExteriorFinish &finish);
