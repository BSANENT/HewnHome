#pragma once
// Picks the outside finishes: siding, roofing and trim, with their colours.
#include "model.h"

class QWidget;

// Shows the dialog starting from `finish`. Returns true and updates it if
// the user pressed OK.
bool editExteriorFinish(QWidget *parent, hewn::ExteriorFinish &finish);
