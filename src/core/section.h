#pragma once
// Cut drawings: a building section through the whole house, and a typical
// wall section from footing to roof. Both are flat drawings in their own
// coordinates: x across the drawing, y up, in model millimetres, with y = 0
// at the first floor.
#include "model.h"

#include <QString>
#include <vector>

namespace hewn {

// LumberEnd: a board cut across its length (an X through it). Rigid: foam board.
// Steel: bolts, straps, connectors and rebar, filled dark. Membrane: flashing, tape, gaskets.
enum class SectionPart { Earth, Gravel, Concrete, Framing, Lumber, Insulation, Board, Siding, Roofing, Glass,
                         LumberEnd, Rigid, Steel, Membrane };

struct SectionShape {
    SectionPart part = SectionPart::Framing;
    Polygon shape;
};

struct SectionLabel {
    Vec2 at;  // middle of the text
    QString text;
    double room = 0;  // width available for it, model mm
};

// A note with a leader to the thing it names, set in a column to one side.
struct SectionCallout {
    Vec2 target;
    QString text;
    bool left = false;  // the column on the outside of the wall
    QString detail;     // a library detail that shows this part ("FD-10"), for a "see" reference
};

// A dimension in the drawing: a to b, with the line `offset` to the left of a->b.
// Empty text shows the length.
struct SectionDim {
    Vec2 a, b;
    double offset = 0;
    QString text;
};

struct SectionDrawing {
    std::vector<SectionShape> shapes;
    std::vector<std::pair<Vec2, Vec2>> lines;   // grade, vapour barriers, break lines
    std::vector<SectionLabel> labels;           // room names
    std::vector<SectionCallout> callouts;
    std::vector<SectionDim> dims;
    std::vector<std::pair<Vec2, Vec2>> dashed;  // hidden or beyond: vents, bolts in concrete, outlines
    std::vector<std::pair<double, QString>> marks;  // heights to mark at the side ("First floor"), bottom to top
    bool storyPole = false;
    units::System unitSystem = units::System::Imperial;  // draw the marks as a story pole, with the distances between them
    double xMin = 0, xMax = 0, yMin = 0, yMax = 0;
    bool empty() const { return shapes.empty(); }
    void fit();  // sets the bounds from the shapes and lines
};

// A cut line in plan: a to b. The drawing's x runs from a towards b.
struct SectionCut {
    Vec2 a, b;
    bool valid() const { return distance(a, b) > 1.0; }
};

// Across the house's short side through its middle, clear of walls that run
// along the cut. Invalid when the first floor's exterior walls don't close.
SectionCut defaultSectionCut(const Project &p);

SectionDrawing buildingSection(const Project &p, const SectionCut &cut);

// A typical exterior wall from footing to roof, from the project's wall,
// foundation, roof and finish settings. The wall's outside face is at x = 0
// with the outside to the left. A tall wall is drawn with a break.
SectionDrawing wallSectionDetail(const Project &p);

// The pieces of a segment a + dir * t, 0 <= t <= length, that lie inside a
// polygon, as (t0, t1) pairs.
std::vector<std::pair<double, double>> cutIntervals(const Polygon &poly, Vec2 a, Vec2 dir, double length);

} // namespace hewn
