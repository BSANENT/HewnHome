#pragma once
// Site survey data: reading surveyors' point files (CSV in PNEZD and similar
// orders, and DXF points and contour lines), placing the points on the lot,
// a triangulated ground surface, contours from it, and grades around the
// house for the finished floor.
#include "model.h"

#include <QByteArray>
#include <QString>
#include <array>
#include <optional>
#include <vector>

namespace hewn {

// A shot as the surveyor gave it: northing and easting (mm), elevation (mm).
struct RawSurveyPoint {
    double northing = 0, easting = 0, z = 0;
    QString code;
};

// A point file: comma, tab or space separated; PNEZD (the usual), PENZD,
// NEZ and NEZD orders; a header row naming the columns is followed. Lengths
// are in `unitMm` per unit (304.8 for feet). `order` says which was read.
std::vector<RawSurveyPoint> parseSurveyCsv(const QString &text, double unitMm, QString *order = nullptr, QString *error = nullptr);
// DXF: POINT entities, block inserts with elevations, 3D polylines, and
// contour polylines at their elevation. Units from $INSUNITS (feet if not given).
std::vector<RawSurveyPoint> parseSurveyDxf(const QByteArray &dxf, QString *error = nullptr);

// Puts the shots on the plan: north turned by the site's north angle, and the
// middle of the shots on the middle of the lot (or `anchor` mapped onto `to`).
std::vector<SurveyPoint> placeSurveyPoints(const std::vector<RawSurveyPoint> &raw, const SiteSettings &site, Vec2 lotCentre,
                                           const RawSurveyPoint *anchor = nullptr, Vec2 to = {});

// Delaunay triangles over the points (indices).
std::vector<std::array<int, 3>> delaunay(const std::vector<Vec2> &points);

// The ground at a point from the survey (inside the triangles), or nothing.
std::optional<double> groundElevation(const SiteSettings &site, Vec2 at);

// Contour segments at every `interval` across the survey's triangles.
struct ContourLine {
    double elevation = 0;
    bool major = false;  // every fifth
    std::vector<std::pair<Vec2, Vec2>> segments;
};
std::vector<ContourLine> surveyContours(const SiteSettings &site, double interval);

// Grades at the house: the ground at each outside corner, the highest, and a
// finished floor that clears it (6" of fall away from the walls plus the
// foundation's height above grade).
struct HouseGrades {
    std::vector<std::pair<Vec2, double>> corners;
    double highest = 0, lowest = 0;
    double suggestedFloor = 0;   // finished floor elevation
    double suggestedGarage = 0;  // garage slab, a step below
    bool valid = false;
};
HouseGrades houseGrades(const Project &p);

} // namespace hewn
