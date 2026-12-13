#pragma once
// Reusing plans: mirroring a whole house, your own plan library (houses saved
// as templates to start new jobs from), print presets for the plan set, and
// kitchen finishes applied to a whole kitchen at once.
#include "model.h"

#include <QString>
#include <vector>

namespace hewn {

// ------------------------------------------------------------ mirror

// Flips the whole house, every floor: walls, doors and windows (they keep
// swinging into the same rooms), rooms, cabinets (corner cabinets turn the
// other way), stairs, notes and dimensions, decks, roof planes, dormers,
// chimneys and foundation posts and beams. About the middle of the walls.
void mirrorWholePlan(Project &project, bool leftRight);

// ------------------------------------------------------------ plan library

struct LibraryPlan {
    QString path;         // the .hewn file
    QString name;
    QString description;
    double area = 0;      // finished floor area, mm²
    int floors = 0, bedrooms = 0;
    double baths = 0;  // a half bath counts 1/2
    double width = 0, depth = 0;  // outside of the walls, mm
    QString summary() const;      // "3 bed · 2 bath · 1,640 sq ft · 2 floors · 52' x 34'"
};

// Facts about a plan for the library card.
LibraryPlan describePlan(const Project &project);

// Where the library lives: a folder of .hewn plans, each with a .json card and a .png picture beside it.
QString defaultLibraryDir();
std::vector<LibraryPlan> listLibrary(const QString &dir);
// Saves the plan into the library as `name` (a file name is made from it; an
// existing plan of that name is replaced). Returns the saved path, or empty.
QString saveToLibrary(const Project &project, const QString &dir, const QString &name, const QString &description,
                      QString *error = nullptr);
bool removeFromLibrary(const LibraryPlan &plan);
// The plan as a fresh job: the same house, with the job's own details
// (client, address, permit numbers, revisions, title block job lines) cleared.
bool startFromLibrary(const LibraryPlan &plan, Project &project, QString *error = nullptr);

// ------------------------------------------------------------ print presets

enum class PrintPreset { Permit, Framing, Client, Everything };
QString printPresetName(PrintPreset p);
QString printPresetDescription(PrintPreset p);
// The layer set the preset's floor plans print with ("*permit", "*trade:framing", "*client", "*all").
QString printPresetLayerSet(PrintPreset p);
// The usual sheets for this house, ticked for the purpose; floor plans carry the preset's layer set.
std::vector<PlanSheet> presetSheets(const Project &project, PrintPreset preset);

// The usual Layout sheets for the purpose: sheets that show nothing it needs
// are left out and the rest renumbered (A1, A2, S1...).
std::vector<LayoutSheet> presetLayoutSheets(const Project &project, const LayoutSettings &settings, PrintPreset preset);

// ------------------------------------------------------------ kitchen finishes

struct KitchenFinish {
    CabinetStyle style = CabinetStyle::Shaker;
    CounterKind counter = CounterKind::Quartz;
    CounterEdge edge = CounterEdge::Eased;
    Backsplash backsplash = Backsplash::FullHeight;
    bool crown = true;
    bool lightRail = false;
};
// What the room's cabinets are now (the most common choice of each).
KitchenFinish kitchenFinishOf(const Project &project, Id roomId);
// Applies to every cabinet in the room (and an island or peninsula in it).
// Returns how many cabinets changed.
int applyKitchenFinish(Project &project, Id roomId, const KitchenFinish &finish);

} // namespace hewn
