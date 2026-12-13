#pragma once
// Geometry for notes and user-drawn dimensions, shared by the plan, hit
// testing and printing. Note text is sized in model units (like a printed
// drawing), so it scales with the plan.
#include "model.h"

namespace hewn {

// Height of one line of note text: 9 inches on the plan, which prints at
// about 3/32" on a 1/4" = 1' sheet.
constexpr double kNoteTextHeight = 228.6;

// The rectangle a note's text covers, centred on its anchor: min and max corners.
std::pair<Vec2, Vec2> noteBox(const Annotation &note);
// Radius of a detail bubble (a note with Annotation::detail set).
constexpr double kDetailBubbleRadius = kNoteTextHeight * 1.5;

// A note's leader: from the side of its text nearest the tip, to the tip.
std::pair<Vec2, Vec2> leaderLine(const Annotation &note);

// A dimension's line, moved off the measured points by its offset.
std::pair<Vec2, Vec2> dimensionLine(const Annotation &dim);

// What a dimension's label says: its own text, or the measured length.
QString dimensionText(const Annotation &dim, units::System system);

// Revision clouds: the scallops' centres around the rectangle (each scallop a
// half circle of radius `r` bulging out), and the delta's centre at the top
// right corner.
std::vector<Vec2> revisionScallops(const Annotation &cloud, double *r);
Vec2 revisionDelta(const Annotation &cloud);
constexpr double kRevisionDelta = kNoteTextHeight * 1.6;  // the triangle's side
// The newest revision's number from Project information, or "1".
QString currentRevision(const Project &p);
// A cloud on the active floor around lo..hi, tagged with the current revision.
Annotation makeRevisionCloud(Project &p, Vec2 lo, Vec2 hi);

// Whether p is on the note's text or the dimension's line.
bool annotationHit(const Annotation &a, Vec2 p, double tolerance);

} // namespace hewn
