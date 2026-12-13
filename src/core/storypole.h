#pragma once
// The story pole: every height that matters on the job, stacked from the top
// of the footing to the ridge (grade, foundation, floors, window and door
// heads, plates, ceilings), drawn beside elevations and sections with the
// distance between each pair, like a carpenter's story pole.
#include "model.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace hewn {

enum class StoryMarkKind { Footing, Grade, Foundation, Subfloor, Floor, Head, Plate, Ceiling, Ridge, Point };

struct StoryMark {
    double z = 0;      // above the first floor's finished floor, mm
    QString label;     // "TOP PLATE", "WINDOW HEAD"
    StoryMarkKind kind = StoryMarkKind::Floor;
};

// The marks the settings turn on, bottom to top. Marks at the same height
// (within 1/4") are merged into one with both labels.
std::vector<StoryMark> storyPole(const Project &project, const StoryPoleSettings &settings);
inline std::vector<StoryMark> storyPole(const Project &project) { return storyPole(project, project.storyPole); }

// "STORY POLE: 9 marks, grade to ridge 24' 3\""
QString storyPoleSummary(const Project &project, const std::vector<StoryMark> &marks);

} // namespace hewn
