#pragma once
// The guided start: what a new project is built from. A window holds a house
// plan or a pole barn; a house starts blank (optionally with its outside walls
// already drawn), from a short brief, or from a starter template, and a pole
// barn from an empty shell or a ready-made shop or equipment shed. The size,
// floors and foundation picked up front are applied to whichever it is.
#include "model.h"
#include "polebarn.h"
#include "templates.h"
#include "wizard.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace hewn {

enum class ProjectType { House, PoleBarn };
enum class HouseStart { Blank, Brief, Template };

struct NewHouseOptions {
    QString name;                 // the project's name (title block); empty: none
    HouseStart start = HouseStart::Blank;
    StarterTemplate starter = StarterTemplate::Ranch;
    // Blank and brief: the footprint, outside faces, and the number of floors.
    double width = units::feet(40), depth = units::feet(28);
    int stories = 1;                    // 1 to 3 for a blank plan; 1 or 2 from a brief
    bool drawOutline = true;            // blank: draw the outside walls of the footprint on every floor
    double wallHeight = units::feet(9); // blank: floor to top plate
    FoundationSettings foundation = guidedFoundation(FoundationKind::Crawlspace);

    // The foundation defaults the guided start offers: a 48" foundation wall
    // with 6" showing above grade on a 24" x 8" footing.
    static FoundationSettings guidedFoundation(FoundationKind kind);
};

// The house the guided start makes. `brief` is used for HouseStart::Brief (its
// width, depth and stories are taken from `options`); notes say what changed
// to make it fit.
Project buildNewHouse(const NewHouseOptions &options, const HouseBrief &brief = {}, QStringList *notes = nullptr);

// What a template's plan comes to: its footprint (the box round its outside
// walls) and floors, so the guided start can show them.
struct TemplateSize {
    double width = 0, depth = 0;
    int stories = 0;
};
TemplateSize templateSize(StarterTemplate kind);

namespace barn {

enum class BarnStart { EmptyShell, Shop, EquipmentShed };
constexpr BarnStart kLastBarnStart = BarnStart::EquipmentShed;
QString barnStartName(BarnStart s);
QString barnStartDescription(BarnStart s);

struct NewBarnOptions {
    QString name;  // empty: "Pole barn"
    BarnStart start = BarnStart::Shop;
    double width = units::feet(30), length = units::feet(40);
    double eaveHeight = units::feet(12);
    double pitch = 4;
    bool slab = true;
};

// A barn of that size with the start's doors, windows and lean-to placed to
// suit it (an overhead door sized to the endwall, the walk door near a corner).
PoleBarn buildNewBarn(const NewBarnOptions &options);

} // namespace barn

} // namespace hewn
