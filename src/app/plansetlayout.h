#pragma once
// The plan set as Layout sheets (LayoutSettings in model.h): every sheet the
// plan set has, from its settings (paper, which sheets, their order, titles
// and scales), with the drawings placed as the plan set places them and its
// title block. The Plan set tab shows these sheets at paper size, they are
// edited there like any layout, and the PDF is printed from them, so what is
// on screen is what prints.
#include "model.h"

#include <QString>

// `jobTitle` names the job where the plan set has no project name;
// `withPicture` keeps the 3D views sheet (it needs the 3D view drawn).
hewn::LayoutSettings planSetLayout(const hewn::Project &project, const QString &jobTitle, bool withPicture = true);

// The layout paper for a plan set paper size ("archD" for 24 x 36).
QString layoutPaperKey(hewn::PaperSize paper);
