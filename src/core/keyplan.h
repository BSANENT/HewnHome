#pragma once
// The key plan in a sheet's title block: a small outline of the house with the
// part the sheet covers filled in (a floor, a room), and heavy marks for the
// side an elevation looks at or where a section cuts.
#include "model.h"

#include <utility>
#include <vector>

namespace hewn {

struct KeyPlan {
    std::vector<Polygon> outline;  // every room of the house, on every floor (model mm)
    std::vector<Polygon> covered;  // the rooms the sheet shows
    std::vector<std::pair<Vec2, Vec2>> marks;  // an elevation's side, a section's cut
    bool whole = false;            // the sheet covers the whole house (site, foundation, cover)
    bool empty() const { return outline.empty(); }
    bool showsSomething() const { return whole || !covered.empty() || !marks.empty(); }
};

KeyPlan keyPlanFor(const Project &project, const LayoutSheet &sheet);

} // namespace hewn
