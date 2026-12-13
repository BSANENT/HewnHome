#pragma once
// The electrical plan worked out from the rooms: receptacles spaced the way
// the NEC asks (210.52: no point along a wall more than 6' from one, 2' along
// a kitchen counter), GFCI where water is, lights and fans by room type,
// switches at the doors (3-way where a room has two), smoke alarms (IRC R314),
// and the switch legs drawn from each switch to what it turns on.
#include "model.h"

#include <QStringList>
#include <vector>

namespace hewn {

bool isLightFixture(FixtureKind k);   // ceiling, recessed and wall lights, fans
bool isSwitchFixture(FixtureKind k);  // switches and 3-way switches
bool isOutletFixture(FixtureKind k);

struct ElectricalOptions {
    bool outlets = true;    // wall receptacles in living spaces, garage and laundry
    bool counters = true;   // GFCI along counters, at the island and by bath sinks
    bool lights = true;     // lights and fans in rooms that have none
    bool switches = true;   // switches at the doors, wired to the lights
    bool smoke = true;      // smoke alarms in bedrooms, outside them and on each floor
    bool replace = false;   // take out this floor's outlets, switches, lights and alarms first
};

struct ElectricalLayout {
    std::vector<Fixture> add;
    std::vector<Id> remove;
    QStringList notes;
};
ElectricalLayout autoElectrical(const Project &p, Id level, const ElectricalOptions &options = {});
// Applies a layout: removes, then adds (ids are already assigned).
void applyElectrical(Project &p, const ElectricalLayout &layout);
// Smoke alarms only, on every floor (for starter plans: the rest is left to the electrical plan).
void addSmokeAlarms(Project &p);

// What a switch turns on, for the dashed switch legs on the plan.
struct SwitchLeg {
    Id from = 0, to = 0;  // switch, light (or the partner 3-way)
    Vec2 a, b;
    bool traveller = false;  // between two 3-way switches
};
std::vector<SwitchLeg> switchLegs(const Project &p, Id level);
// The switch a light is on: its own pick, or the nearest in its room.
Id switchFor(const Project &p, const Fixture &light);

// The room a point is in, or nullptr.
const Room *roomAt(const Project &p, Id level, Vec2 at);

// Notes for the electrical sheet.
QStringList electricalNotes(const Project &p);

} // namespace hewn
