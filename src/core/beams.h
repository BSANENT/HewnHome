#pragma once
// Beams in the floors (and ceilings) over a storey, and the posts that hold
// them up. A beam stands on walls or posts on its storey; each post's load is
// followed down through the floors below to a footing. Beams are sized the
// way the span checks size girders: allowable bending, shear and deflection
// for the floor (40 psf live, 10 dead, L/360) or attic (20 live, 10 dead,
// L/240) they carry, with #2 Douglas fir-larch for built-up lumber and typical
// published values for LVL, glulam and steel. For layout and permits; the
// lumber yard or an engineer confirms the final size.
#include "drafting.h"  // PlanIssue
#include "model.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace hewn {

FloorBeam *floorBeam(Project &project, Id id);
const FloorBeam *floorBeam(const Project &project, Id id);
// "B1", "B2", in the order they were added.
QString beamMark(const Project &project, Id id);
// A beam over `level` from a to b: it gets a post at each end that lands on no wall.
// Returns its id.
Id addFloorBeam(Project &project, Id level, Vec2 a, Vec2 b, bool flush = false);
bool removeFloorBeam(Project &project, Id id);
// A post on the beam at `along` (from end a). False when one is already within 6".
bool addBeamPost(Project &project, Id beam, double along);
bool removeBeamPost(Project &project, Id beam, int index);
// Posts so no span is longer than the beam's size can carry (or `maxSpan`, when given).
int addPostsToSpan(Project &project, Id beam, double maxSpan = 0);
// Runs both ends out along its line to the nearest wall face (or the outside wall).
void extendFloorBeamToWalls(Project &project, Id beam);
QString beamPostKindName(BeamPostKind kind);  // "6x6 post"

// The way the joists run over a storey: the short way across the house.
Vec2 joistDirection(const Project &project, Id level);

// One support under a beam, and what carries it on down.
struct BeamSupport {
    double along = 0;      // from end a
    Vec2 at;
    bool wall = false;     // on a wall (else a post)
    Id wallId = 0;
    bool end = false;      // at one of the beam's ends
    double reaction = 0;   // lb
    int studs = 0;         // studs it needs under it in the wall (or a built-up post)
    QString text;          // "Wall: (3) studs under it" or "6x6 post"
    QString below;         // what carries it below: "2' x 2' x 12\" footing", "the wall below"
    bool belowOk = true;
    double pad = 0;        // side of the footing pad, mm (0: none, on a wall or foundation wall)
    double padDepth = 0;
    bool onFoundation = false;  // the pad is a footing in the foundation
    double postHeight = 0; // post: floor to the beam's underside, mm
};

struct BeamDesign {
    bool valid = false;
    QString mark;              // "B1"
    double length = 0;
    Vec2 direction;            // a to b
    bool carriesFloor = true;  // a floor (false: a ceiling and attic under the roof)
    bool squareToJoists = true;
    double tributary = 0;      // width of floor it carries, mm
    double totalPlf = 0, livePlf = 0;
    double deflection = 360;   // L/x on the live load
    QString basis;             // "carries 13' 0\" of floor: 650 plf (40 live, 10 dead), L/360"
    std::vector<BeamSupport> supports;  // in order from end a
    double longestSpan = 0;    // between supports, mm
    QString sizeKey;           // the size used: its own, or the smallest that works
    bool autoSized = false;
    QString sizeName;          // "3-ply 1 3/4\" x 11 7/8\" LVL"
    double width = 0, depth = 0;  // mm
    double allowed = 0;        // what that size can span, mm
    bool ok() const { return longestSpan <= allowed + 1.0; }
    QString needs;             // when too small: the smallest that works, or posts
    QStringList problems;      // in words, for Details and the plan check
    QString undersized, unsupportedEnd;  // two of the problems, when they are
    QString joists;            // "2x10 floor joists"
    double joistDepth = 0;
    double top = 0, bottom = 0;  // elevations, mm above the first floor's finished floor
    double floorZ = 0;           // its storey's finished floor
    double ceiling = 0;          // its storey's ceiling, where a dropped beam comes through it
};
BeamDesign designBeam(const Project &project, const FloorBeam &beam);
// The size a beam gets when it is sized from its load.
QString autoBeamSize(const Project &project, const FloorBeam &beam);

// The longest clear span of the floor joists (or ceiling joists) over a storey,
// with beams and interior walls square to them as bearings.
struct JoistSpan {
    double span = 0;
    Vec2 a, b;           // where, along the joists
    Vec2 direction{0, 1};
    bool valid = false;
};
JoistSpan longestJoistSpan(const Project &project, Id level);
// Floor joists over a storey that is not the top: the smallest of 2x10, 2x12
// and I-joists that spans `clear`, as {name, depth mm, allowed span mm}.
struct JoistChoice {
    QString name;  // "2x10", "2x12", "11 7/8\" I-joist"
    double depth = 0, allowed = 0;
    bool fits = true;  // false: nothing spans it, a beam is needed
};
JoistChoice floorJoistsFor(double clear);

// Floor spans too long for the joists (fix: add beams), beams too small (fix:
// size from the load), and posts with nothing under them.
std::vector<PlanIssue> beamIssues(const Project &project);
// The fixes those issues offer.
enum BeamFix { FixAddBeams = 100, FixSizeBeam, FixBeamPosts };
bool fixBeamIssue(Project &project, const PlanIssue &issue);
// Puts beams under the floor over `level` wherever the joists would span
// further than 2x12s reach: on the line of an interior wall where there is
// one, from wall to wall. Returns how many were added.
int addBeamsForLongSpans(Project &project, Id level);

// The beams, posts, hangers, bearing studs and post footings, under "Framing".
struct MaterialLine;
void addBeamMaterials(const Project &project, std::vector<MaterialLine> &lines);

// Notes for the framing plan of `level`, one per beam.
QStringList beamNotes(const Project &project, Id level);

} // namespace hewn
