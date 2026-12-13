#pragma once
// A weighted straight skeleton: the roof a builder would frame over any
// footprint when every wall's roof plane rises from it at its own pitch.
//
// Each edge of the outline moves inward as the roof rises: `speed` is how far
// in (plan millimetres) per millimetre of rise, so 12 / pitch for a sloped
// roof plane and 0 for a wall that stands up vertically (a gable end, the high
// side of a shed). An edge can change speed at `breakZ` (a mansard's or
// gambrel's break, or a Dutch hip's gable). Where moving edges meet they leave
// hips, valleys and ridges behind; the area each edge sweeps is its roof face.
#include "geometry.h"
#include "mesh.h"

#include <limits>
#include <vector>

namespace hewn {

struct SkeletonEdge {
    double speed = 1;  // plan distance in per unit of rise; 0: vertical
    double breakZ = std::numeric_limits<double>::infinity();
    double speed2 = 0;  // from breakZ up
};

struct SkeletonFace {
    int edge = 0;
    std::vector<Vec3> loop;  // counter-clockwise seen from inside the polygon (for sloped faces: from above)
};

struct SkeletonArc {
    Vec3 a, b;
    int left = -1, right = -1;  // the edges whose faces it divides
};

struct Skeleton {
    bool ok = false;
    double topZ = 0;  // where the last part of the wavefront closed
    std::vector<SkeletonFace> faces;  // one per edge that swept any area (vertical faces included)
    std::vector<SkeletonArc> arcs;    // ridges, hips and valleys (and the edges of vertical faces)
};

// `outline`: counter-clockwise, at height z0. edges[i] runs outline[i] -> outline[i + 1].
Skeleton straightSkeleton(const Polygon &outline, const std::vector<SkeletonEdge> &edges, double z0);

} // namespace hewn
