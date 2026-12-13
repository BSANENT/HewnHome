#pragma once
// A pole barn as triangles for the 3D view: steel walls and roof in their
// colours with doors and windows, or its framing (posts, girts, carriers,
// trusses and purlins).
#include "mesh.h"
#include "polebarn.h"

namespace hewn::barn {

// options.framing shows the frame; options.roof off leaves the roof off.
Mesh barnMesh(const PoleBarn &barn, const MeshOptions &options = {});

} // namespace hewn::barn
