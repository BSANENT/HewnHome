#pragma once
// Exterior elevations (front, back and sides) drawn from the 3D model.
// Each view is rendered with hidden surfaces removed and outlined where
// one surface meets another, like a hand-drafted elevation.
#include "model.h"
#include "mesh.h"

#include <QImage>
#include <functional>
#include <optional>
#include <utility>
#include <vector>
#include <QString>

class QPainter;
class QRectF;

enum class Facing { South, North, East, West };

QString facingName(Facing f);  // "Front (south)", "Back (north)", ...

struct Elevation {
    Facing facing = Facing::South;
    QImage image;            // transparent where there is no building
    double hMin = 0, hMax = 0;  // across the view, model mm, left to right
    double zMin = 0, zMax = 0;  // height, model mm
    // On a slope (walkout or split level): the finished grade at the house's face, as
    // (across, height) points left to right. Empty on level ground.
    std::vector<std::pair<double, double>> grade;
    // What each pixel of `image` shows: a hewn::Surface as an int, or -1 for nothing
    // (sky, or a wall cut through). Lets a click on the drawing find the part.
    std::vector<signed char> surfaces;
    int surfaceAt(int x, int y) const
    {
        if (x < 0 || y < 0 || x >= image.width() || y >= image.height() || surfaces.size() != size_t(image.width()) * image.height())
            return -1;
        return surfaces[size_t(y) * image.width() + x];
    }
    // A point well inside each kind of surface seen (roofing, siding, trim, glass...), as
    // (surface, across, height): where a material callout's arrow points.
    struct Spot {
        hewn::Surface surface;
        double h, z;
    };
    std::vector<Spot> spots;
    bool empty() const { return image.isNull(); }
    double width() const { return hMax - hMin; }
    double height() const { return zMax - zMin; }
};

// `pxPerMm` sets the image resolution.
Elevation renderElevation(const hewn::Project &project, Facing facing, double pxPerMm);

// An elevation looking any way across the plan. Standing at `at`, everything
// behind the viewer is cut away and cut walls and floors are filled in; with no
// `at`, the whole house is seen from outside.
struct ElevationCamera {
    hewn::Vec2 look{0, 1};             // the way the viewer looks, on the plan
    std::optional<hewn::Vec2> at;      // where the viewer stands
};
Elevation renderElevation(const hewn::Project &project, const ElevationCamera &camera, double pxPerMm);

// Draws the elevation with its top-left at `origin`, `unitsPerMm` drawing
// units per model millimetre, plus a ground line and floor-height markers
// to the right. Returns the width used, including the markers.
double paintElevation(QPainter &painter, QPointF origin, double unitsPerMm, const Elevation &e,
                      const hewn::Project &project, double fontPoints);
// Material callouts to the left of an elevation drawn at `origin`: the roofing, siding,
// trim, windows and foundation named in a column, each with a leader and arrow to it.
// `width` is the column's width.
void paintElevationCallouts(QPainter &painter, QPointF origin, double unitsPerMm, const Elevation &e, const hewn::Project &project,
                            double fontPoints, double width);

// A story pole: a vertical dimension line at `x` with a tick at each mark, the
// distance between marks written along it, and each mark's label to the right
// (kept apart, with leaders when moved). `yAt` maps a height to the page.
// Marks must be sorted bottom to top. Returns the width used.
double paintStoryPole(QPainter &painter, double x, const std::function<double(double)> &yAt,
                      const std::vector<std::pair<double, QString>> &marks, double fontPoints, hewn::units::System system);
double storyPoleWidth(const std::vector<std::pair<double, QString>> &marks, double fontPoints);

// All four elevations on one 11x17 sheet at a standard scale, with a title block.
bool paintElevationsSheet(QPainter &painter, const QRectF &printable, const hewn::Project &project, const QString &title,
                          const QString &sheet);

bool exportElevationsPdf(const hewn::Project &project, const QString &title, const QString &path, QString *error);
