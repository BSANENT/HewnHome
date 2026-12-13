#pragma once
// The site plan: the lot, setbacks, the house's footprint on it, the
// driveway, and how far the house sits from each lot line.
#include "model.h"

#include <QStringList>
#include <optional>
#include <vector>

namespace hewn {

struct SitePlan {
    SiteSettings site;            // with the lot placed (see effectiveSite)
    Polygon lot;                  // counter-clockwise from the front-left corner
    Polygon buildable;            // inside the setbacks
    Polygon footprint;            // outside face of the lowest floor's walls
    std::vector<Polygon> upper;   // upper floors that reach past the footprint
    Polygon eaves;                // roof edge, if there is a roof
    std::vector<Polygon> decks;
    struct Flat { Polygon outline; QString name; bool pavers = false; };
    std::vector<Flat> flatwork;  // patios, walks and drawn driveways
    Polygon driveway;             // empty if none
    double lotArea = 0, houseArea = 0, coveredArea = 0;  // covered: house, decks and driveway
    double front = 0, rear = 0, left = 0, right = 0;     // house to each lot line
    QStringList problems;         // setbacks the house breaks

    // Each lot line, in the order entered (front first), with its setback and the house's distance to it.
    struct Edge {
        Vec2 a, b;
        enum Role { Front, Side, Rear } role = Side;
        double setback = 0;
        double distance = 0;        // nearest house wall to this line
        Vec2 housePoint, linePoint; // the dimension between them
        double bearing = 0;         // azimuth, degrees
        double length = 0;
    };
    std::vector<Edge> edges;
    double closureError = 0;      // surveyed lots: how far the last line ends from the start
    struct Strip { Polygon outline; QString label; };
    std::vector<Strip> easements;
    struct Contour { std::vector<std::pair<Vec2, Vec2>> segments; double elevation = 0; bool major = false; };
    std::vector<Contour> contours;
    struct Service { QString name; Vec2 from, to; };
    std::vector<Service> services;  // water, sewer, gas, electric from the street to the house
    std::vector<Polygon> outbuildings;
    bool empty() const { return footprint.size() < 3; }
};

// Survey bearings: "N 45°30'15\" E", "N45-30-15E", "S 12.5 W" or a plain azimuth like "123.5".
// Returns the azimuth in degrees clockwise from north.
std::optional<double> parseBearing(const QString &text);
QString formatBearing(double azimuth);  // "N 45°30'15\" E"
// The lot outline the settings describe, starting at the point of beginning (lotCorner).
Polygon lotOutline(const SiteSettings &site, double *closureError = nullptr);

// The lot as saved, or, until it is placed, centred on the house with room
// for the setbacks.
SiteSettings effectiveSite(const Project &p);

// Empty when the lowest floor's exterior walls don't close.
SitePlan sitePlan(const Project &p);

QStringList siteNotes(const Project &p, const SitePlan &plan);

// How far the house sits from the lot's left and front lines, and the
// lot corner that puts it there.
Vec2 houseOffset(const Project &p, const SiteSettings &site);
Vec2 lotCornerFor(const Project &p, Vec2 houseOffset);

// Adds the "Site work" section of the materials list: the driveway slab.
struct MaterialLine;
void addSiteMaterials(const Project &p, std::vector<MaterialLine> &lines);

} // namespace hewn
