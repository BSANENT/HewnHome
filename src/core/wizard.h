#pragma once
// The house wizard: a whole first draft from a short brief (size, floors,
// bedrooms, baths, garage and extras). Bedrooms and baths go in a wing off a
// hall; kitchen, dining and living share an open end; the garage sits on one
// side. Everything it draws is ordinary walls, rooms, doors and fixtures.
#include "model.h"

#include <QStringList>

namespace hewn {

struct HouseBrief {
    double width = 56, depth = 30;  // the house's footprint in feet, not counting the garage
    int stories = 1;                // 1 or 2 (bedrooms upstairs)
    int bedrooms = 3;
    int fullBaths = 2;
    int halfBaths = 0;
    bool primarySuite = true;  // the primary bedroom has its own bath and walk-in closet
    bool office = false;
    bool laundry = true;
    bool mudroom = false;
    bool pantry = false;
    bool island = true;
    int garageCars = 2;        // 0 to 3
    bool garageLeft = false;   // the garage on the left as you face the front
    RoofStyle roof = RoofStyle::Gable;
    double pitch = 6;
};

// The plan, and notes on anything that didn't fit as asked.
Project buildHouse(const HouseBrief &brief, QStringList *notes = nullptr);

} // namespace hewn
