#pragma once
// Layer sets: which layers a view or a sheet shows. Built-in sets are keyed
// "*permit", "*trade:framing" and so on; your own sets (Project::layerSets)
// by their name. Each plan view (floor, electrical, framing, client...) can
// switch to its own set, and each plan on a sheet can print with its own.
#include "model.h"

#include <QString>
#include <optional>
#include <vector>

namespace hewn {

struct LayerSetInfo {
    QString key;          // "*permit"
    QString name;         // "Permit plan (no furniture)"
    QString description;  // what it shows, for a tooltip
    QString view;         // the plan view it belongs on ("floor", "framing"...)
};

// The built-in sets, in menu order.
const std::vector<LayerSetInfo> &builtInLayerSets();
bool isBuiltInLayerSet(const QString &key);
// "Permit plan (no furniture)", or the user set's own name; empty for an unknown key.
QString layerSetName(const Project &project, const QString &key);
bool layerSetExists(const Project &project, const QString &key);
// The layers the set hides; nullopt for an empty or unknown key.
std::optional<std::vector<Id>> layerSetHidden(const Project &project, const QString &key);
// Shows exactly the set's layers. False (and nothing changes) for an unknown key.
bool applyLayerSet(Project &project, const QString &key);
// The layers hidden now, to put back later with restoreHiddenLayers.
std::vector<Id> hiddenLayers(const Project &project);
void restoreHiddenLayers(Project &project, const std::vector<Id> &hidden);
// The set whose layers match what is showing now ("*all" when everything shows);
// empty when none matches.
QString matchingLayerSet(const Project &project);

// ------------------------------------------------------------ per view
// The plan views: floor, electrical, client, site, foundation, framing, plumbing, hvac, ceiling.
struct PlanViewInfo {
    QString key, name;
};
const std::vector<PlanViewInfo> &planViews();
// The set a view uses unless you pick another: framing -> "*trade:framing";
// the floor plan keeps your own layers ("").
QString defaultViewLayerSet(const QString &view);
// The set the view uses in this project ("" keeps your own layers).
QString viewLayerSet(const Project &project, const QString &view);

// ------------------------------------------------------------ per sheet
// The set a plan drawing of this kind prints with by default: "" (the
// layers showing on screen), or "*trade:electrical" for an electrical plan.
QString defaultSheetLayerSet(LayoutViewKind kind);

} // namespace hewn
