#pragma once
// The site plan: the lot, setbacks, the house's footprint on it, the
// driveway, and how far the house sits from each lot line.
#include "model.h"

#include <QStringList>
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
    bool empty() const { return footprint.size() < 3; }
};

// The lot as saved, or, until it is placed, centred on the house with room
// for the setbacks.
SiteSettings effectiveSite(const Project &p);

// Empty when the lowest floor's outside walls don't close.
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
