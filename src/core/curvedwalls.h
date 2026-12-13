#pragma once
// Curved walls and curved (bow) bays.
//
// A curved wall is built of short straight walls, "facets", whose ends lie on
// one arc (the wall's centre line). Every facet carries the curve's id, centre
// and radius (see Wall::curve), so the roof, framing, 3D, sections and the
// materials list see ordinary straight walls, while the plan draws and
// dimensions the curve as one wall and edits rebuild all of its facets at once.
//
// Facets are as short as it takes to keep the flat sections within 1/2" of the
// true curve, except under a door or window: that gets one flat section just
// wider than the unit, the way a curved wall is framed for a flat window. A bay
// (Wall::curveSegments > 0) is cut into that many equal flat sections instead.
#include "model.h"

#include <optional>
#include <vector>

namespace hewn {

struct Arc {
    Vec2 centre;
    double radius = 0;
    double startAngle = 0;  // radians
    double sweep = 0;       // radians, positive counter-clockwise; never 0 for a real arc

    Vec2 at(double t) const;  // t from 0 (start) to 1 (end)
    Vec2 start() const { return at(0); }
    Vec2 end() const { return at(1); }
    Vec2 mid() const { return at(0.5); }
    double length() const { return radius * std::abs(sweep); }
    // How far along the arc (0..length) the point nearest `p` is.
    double along(Vec2 p) const;
    // The arc's bulge: how far its middle stands off the chord, positive to the
    // left of start->end.
    double bulge() const;
};

// The arc from a to b through `through`. Nothing if the three are in a line.
std::optional<Arc> arcThrough(Vec2 a, Vec2 through, Vec2 b);
// The arc from a to b that stands `bulge` off the chord at its middle (positive:
// to the left of a->b). Nothing for a zero bulge.
std::optional<Arc> arcWithBulge(Vec2 a, Vec2 b, double bulge);
// The arc around `centre` from `start`, turning `sweepDegrees` (positive:
// counter-clockwise).
std::optional<Arc> arcAround(Vec2 centre, Vec2 start, double sweepDegrees);
// The arc from a to b with the given turn (the same shape, a new size).
std::optional<Arc> arcWithSweep(Vec2 a, Vec2 b, double sweep);

// The points of the facets along an arc, start to end. `segments` > 0 cuts it
// into that many equal parts; otherwise the parts are short enough to stay
// within `tolerance` of the curve, and each of `flats` (stretches given as
// along-the-arc from and to) is kept as one straight part.
std::vector<Vec2> facetPoints(const Arc &arc, int segments, const std::vector<std::pair<double, double>> &flats = {},
                              double tolerance = 12.7);

// The facets of a curve, in order from its start to its end.
std::vector<const Wall *> curveFacets(const Project &project, Id curve);
// The curve's arc, from its facets.
std::optional<Arc> curveArc(const Project &project, Id curve);
// The ids of every curve on a storey.
std::vector<Id> curvesOn(const Project &project, Id level);
// A point where two facets of the same curve meet (not one of its ends).
bool isCurveJoint(const Project &project, Id level, Vec2 p, double tolerance = 1.0);

// Adds a curved wall along `arc`, like `like` (kind, thickness, height, level,
// layer and finishes). Returns its facets' ids, start to end, and sets `curve`
// to the new curve's id when given.
std::vector<Id> addCurvedWall(Project &project, const Arc &arc, const Wall &like, int segments = 0, Id *curve = nullptr);

// Rebuilds a curve along a new arc (or the same one, after its doors and windows
// changed). Doors and windows keep their place along the curve (as a share of
// its length), each on a flat section of its own; rooms whose outline follows
// the curve follow it, and walls joined to its ends move with them.
// `segments` < 0 keeps the curve's own. False if there is no such curve.
bool rebuildCurve(Project &project, Id curve, const Arc &arc, int segments = -1);

// Puts a door or window on a curve with its centre `along` the arc from the
// curve's start, giving it a flat section. False if the opening is not on a
// curve or will not fit.
bool placeOnCurve(Project &project, Id opening, double along);
// The same for a new opening, not yet added: adds it to the curve that hosts
// `facet`, centred at the point on the curve nearest `p`.
bool addOpeningOnCurve(Project &project, Opening opening, Vec2 p);

// Turns a curve back into one straight wall from its start to its end. Doors
// and windows go along with it. Returns the wall's id, or 0.
Id straightenCurve(Project &project, Id curve);

// Moving a point of a curve, as dragging a corner does: an end of the curve
// keeps the curve's turn, a point part way along bends the curve through it.
// Returns false when `from` is not on a curve on the active storey.
bool moveCurvePoint(Project &project, Vec2 from, Vec2 to);
// Pushing a curve out (positive, to the left of its facets) or in by a facet:
// the curve's ends stay put and its middle moves.
bool pushCurve(Project &project, Id facet, double distance);

// A curved bay (a bow): replaces the stretch of `wallId` `width` wide centred
// `centre` along it with an arc standing `depth` out from the wall (negative:
// in), in `segments` flat sections (0: a smooth curve). Rooms along the wall
// take the curve into their outline; doors and windows on the stretch go onto
// the curve. Returns the curve's id.
std::optional<Id> curvedBay(Project &project, Id wallId, double centre, double width, double depth, int segments = 0);

// The wall and, for a curve, every other flat section of it: what a change to
// a curved wall's type, thickness, height or finishes applies to.
std::vector<Id> wallAndCurve(const Project &project, Id wallId);

// Angled walls: a wall's direction in degrees, counter-clockwise from the
// right (east), 0 to 360.
double wallAngle(const Wall &wall);
// Turns a straight wall about its start to `degrees`, keeping its length.
// Walls joined at its end stretch to follow, as when its corner is dragged.
void setWallAngle(Project &project, Id wallId, double degrees);

// After a selection is moved, mirrored or copied: each facet's arc centre and
// radius are worked out again from where its curve's facets are now.
void refitCurve(Project &project, Id curve);

} // namespace hewn
