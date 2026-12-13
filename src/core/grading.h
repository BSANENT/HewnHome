#pragma once
// Grading and drainage on the site plan: the ground at any point (from the
// survey or the lot corner grades), finished grade falling away from the
// house, the driveway's slope, and swales that carry water around the house.
#include "model.h"
#include "site.h"

#include <QStringList>
#include <optional>
#include <vector>

namespace hewn {

// The ground at a point: the survey's surface, or the lot corner grades on a fan
// of triangles; outside them, a plane fitted to the points. Nothing without grades.
std::optional<double> siteGround(const SitePlan &plan, Vec2 at);

struct DrainageArrow {
    Vec2 from, to;          // away from the house
    QString side;           // "front", "rear", "left", "right"
    double existingFall = 0;  // ground fall over the first 10' (mm); negative runs toward the house
    bool known = false;     // grades were given
    bool ok = true;         // the existing ground already falls 6" in 10'
};

struct DrivewaySlope {
    Vec2 top, bottom;       // garage end, street end
    double length = 0;
    double topZ = 0, bottomZ = 0;
    double percent = 0;     // positive falls toward the street
    bool known = false;
    QString problem;        // empty when it's fine
};

// Where a downspout lets its water out (with gutters on, see roof.h), and
// whether the ground carries it away.
struct DownspoutFlow {
    Vec2 at, out;
    QString side;
    bool known = false;
    bool ok = true;  // the ground falls along `out` for the next 5'
};

// Finished grade at a corner of the house where the ground isn't level (a walkout
// or split level, see terrain.h): its height from the first floor, and its elevation
// when the finished floor elevation is known.
struct GradeSpot {
    Vec2 at;
    double z = 0;
    double elevation = 0;
    bool hasElevation = false;
};

struct GradingPlan {
    std::vector<DrainageArrow> arrows;
    std::vector<GradeSpot> spots;
    std::vector<DownspoutFlow> downspouts;
    std::vector<DrivewaySlope> driveways;
    QStringList notes, problems;
    bool hasGround = false;
};

GradingPlan gradingPlan(const Project &p, const SitePlan &plan);

// Swales on the uphill sides of the house: a path about 10' out from the walls
// where the ground runs toward them, highest end first, with a tail carrying
// the water downhill past the house. Empty when no side needs one or there are no grades.
std::vector<Polygon> suggestSwales(const Project &p, const SitePlan &plan);

} // namespace hewn
