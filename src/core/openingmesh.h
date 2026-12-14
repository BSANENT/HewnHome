#pragma once

#include "mesh.h"
#include "model.h"

namespace hewn {

// What fills a door or window opening, shut: jambs, the door slabs or sashes in
// the opening's style and design, glass, grilles and knobs. An arch-top or round
// window also fills the corners of its rectangular hole in the wall with wall.
// `open`: doors stand open (walking through the house): hinged leaves swung back
// square to the wall, pocket and garage doors out of the way.
void addOpeningUnit(Mesh &mesh, const Wall &w, const Opening &o, bool open = false);

// The outside trim of a door or window on an exterior wall, standing proud of
// the siding on the side `out`: casings in the opening's casing style, a sill
// under windows, and shutters.
void addOpeningOutsideTrim(Mesh &mesh, const Wall &w, const Opening &o, Vec2 out);

} // namespace hewn
