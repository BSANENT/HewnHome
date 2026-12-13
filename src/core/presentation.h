#pragma once
// Showing a house to a client: ready-made outside looks to try, the house's
// own saved looks, and switching between them.
#include "model.h"

#include <vector>

namespace hewn {

// Ready-made looks: siding, roofing and trim that go together.
const std::vector<FinishOption> &presetLooks();
// The look the house has now, under a name.
FinishOption currentLook(const ExteriorFinish &finish, const QString &name);
// Puts a look on the house. Products are kept only while they still match the
// siding and roofing kinds.
void applyLook(ExteriorFinish &finish, const FinishOption &look);
bool sameLook(const ExteriorFinish &finish, const FinishOption &look);


} // namespace hewn
