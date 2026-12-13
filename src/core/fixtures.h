#pragma once
// The catalog of cabinets, appliances and plumbing fixtures, with standard
// US sizes, and the rule that pushes a new item back against the nearest wall.
#include "model.h"

#include <QString>
#include <vector>

namespace hewn {

struct FixtureSpec {
    FixtureKind kind;
    QString name;
    QString group;  // "Kitchen", "Bath", "Laundry and utility", "Electrical"
    double width, depth, height, elevation;
    std::vector<double> widths;  // standard widths to choose from (empty: any)
    bool againstWall = true;     // islands stand free
    std::vector<double> heights = {};  // standard heights to choose from (empty: any)
};

const std::vector<FixtureSpec> &fixtureCatalog();
const FixtureSpec &fixtureSpec(FixtureKind kind);

// Moves `f` so its back sits on the face of the nearest wall within `reach`
// of `cursor`, facing into the room, and returns true. Otherwise centres it
// on the cursor, keeps its facing and returns false.
bool placeAgainstWall(const Project &project, Fixture &f, Vec2 cursor, double reach);

} // namespace hewn
