#include "layersets.h"

#include <QCoreApplication>
#include <algorithm>

namespace hewn {

namespace {
QString tr(const char *s) { return QCoreApplication::translate("LayerSets", s); }
} // namespace

const std::vector<LayerSetInfo> &builtInLayerSets()
{
    static const std::vector<LayerSetInfo> sets = {
        {QStringLiteral("*all"), tr("Everything"), tr("Every layer"), QStringLiteral("floor")},
        {QStringLiteral("*permit"), tr("Permit plan (no furniture)"), tr("Everything the building department wants: no furniture or room dividers"),
         QStringLiteral("floor")},
        {QStringLiteral("*client"), tr("Client copy"),
         tr("Rooms, furniture, doors, windows, cabinets and fixtures with the main dimensions; no wiring, notes, roof notes or section marks"),
         QStringLiteral("client")},
        {QStringLiteral("*electrical"), tr("Electrical"), tr("The floor plan with outlets, switches and lights; no furniture or decks"),
         QStringLiteral("electrical")},
        {QStringLiteral("*furniture"), tr("Furniture layout"), tr("Rooms and furniture without dimensions, wiring or notes"),
         QStringLiteral("floor")},
        {QStringLiteral("*walls"), tr("Walls and openings"), tr("Walls, doors and windows and their dimensions only"), QStringLiteral("floor")},
        {QStringLiteral("*trade:framing"), tr("Trade: Framing"), tr("Walls, openings, stairs, roof and dimensions for the framing crew"),
         QStringLiteral("framing")},
        {QStringLiteral("*trade:foundation"), tr("Trade: Foundation"), tr("What the foundation crew needs"), QStringLiteral("foundation")},
        {QStringLiteral("*trade:plumbing"), tr("Trade: Plumbing"), tr("Walls, rooms and plumbing fixtures"), QStringLiteral("plumbing")},
        {QStringLiteral("*trade:hvac"), tr("Trade: HVAC"), tr("Walls, rooms and cabinets for the heating and cooling layout"),
         QStringLiteral("hvac")},
        {QStringLiteral("*trade:electrical"), tr("Trade: Electrical"), tr("The electrical plan for the electrician: no furniture, plumbing, decks or roof"),
         QStringLiteral("electrical")},
        {QStringLiteral("*trade:site"), tr("Trade: Site"), tr("The house outline, decks and the lot"), QStringLiteral("site")},
    };
    return sets;
}

bool isBuiltInLayerSet(const QString &key)
{
    const auto &sets = builtInLayerSets();
    return std::any_of(sets.begin(), sets.end(), [&](const LayerSetInfo &s) { return s.key == key; });
}

QString layerSetName(const Project &project, const QString &key)
{
    for (const LayerSetInfo &s : builtInLayerSets())
        if (s.key == key)
            return s.name;
    return project.layerSets.count(key) ? key : QString();
}

bool layerSetExists(const Project &project, const QString &key)
{
    return !key.isEmpty() && (isBuiltInLayerSet(key) || project.layerSets.count(key));
}

std::optional<std::vector<Id>> layerSetHidden(const Project &p, const QString &key)
{
    if (key.isEmpty())
        return std::nullopt;
    if (!key.startsWith(QLatin1Char('*'))) {
        const auto it = p.layerSets.find(key);
        if (it == p.layerSets.end())
            return std::nullopt;
        return it->second;
    }
    if (!isBuiltInLayerSet(key) || p.layers().size() < 15)
        return std::nullopt;
    const QString which = key.mid(1);
    std::vector<Id> hidden;
    if (which == QLatin1String("all"))
        ;
    else if (which == QLatin1String("permit"))
        hidden = {p.furnitureLayer(), p.dividerLayer()};
    else if (which == QLatin1String("client"))
        hidden = {p.electricalLayer(), p.noteLayer(), p.roofNoteLayer(), p.sectionMarkLayer()};
    else if (which == QLatin1String("electrical"))
        hidden = {p.furnitureLayer(), p.deckLayer()};
    else if (which == QLatin1String("furniture"))
        hidden = {p.dimensionLayer(), p.electricalLayer(), p.noteLayer()};
    else if (which == QLatin1String("walls")) {
        for (const Layer &l : p.layers())
            if (l.id != p.wallLayer() && l.id != p.openingLayer() && l.id != p.dimensionLayer())
                hidden.push_back(l.id);
    } else if (which == QLatin1String("trade:framing"))
        hidden = {p.furnitureLayer(), p.electricalLayer(), p.plumbingLayer(), p.fixtureLayer(), p.roomLayer(), p.dividerLayer()};
    else if (which == QLatin1String("trade:foundation"))
        hidden = {p.furnitureLayer(), p.electricalLayer(), p.fixtureLayer(), p.roomLayer(), p.dividerLayer()};
    else if (which == QLatin1String("trade:plumbing"))
        hidden = {p.furnitureLayer(), p.electricalLayer(), p.deckLayer()};
    else if (which == QLatin1String("trade:hvac"))
        hidden = {p.furnitureLayer(), p.electricalLayer(), p.plumbingLayer(), p.deckLayer()};
    else if (which == QLatin1String("trade:electrical"))
        hidden = {p.furnitureLayer(), p.plumbingLayer(), p.deckLayer(), p.roofLayer(), p.roofNoteLayer()};
    else if (which == QLatin1String("trade:site"))
        hidden = {p.furnitureLayer(), p.electricalLayer(), p.plumbingLayer(), p.fixtureLayer(), p.dividerLayer()};
    return hidden;
}

bool applyLayerSet(Project &project, const QString &key)
{
    const auto hidden = layerSetHidden(project, key);
    if (!hidden)
        return false;
    restoreHiddenLayers(project, *hidden);
    return true;
}

std::vector<Id> hiddenLayers(const Project &project)
{
    std::vector<Id> out;
    for (const Layer &l : project.layers())
        if (!l.visible)
            out.push_back(l.id);
    return out;
}

void restoreHiddenLayers(Project &project, const std::vector<Id> &hidden)
{
    for (const Layer &l : std::vector<Layer>(project.layers()))
        project.setLayerVisible(l.id, std::find(hidden.begin(), hidden.end(), l.id) == hidden.end());
}

QString matchingLayerSet(const Project &project)
{
    std::vector<Id> now = hiddenLayers(project);
    std::sort(now.begin(), now.end());
    auto same = [&](std::vector<Id> h) {
        // Ids of layers the project no longer has don't count.
        h.erase(std::remove_if(h.begin(), h.end(), [&](Id id) { return !project.layer(id); }), h.end());
        std::sort(h.begin(), h.end());
        h.erase(std::unique(h.begin(), h.end()), h.end());
        return h == now;
    };
    for (const auto &[name, hidden] : project.layerSets)
        if (same(hidden))
            return name;
    for (const LayerSetInfo &s : builtInLayerSets())
        if (const auto h = layerSetHidden(project, s.key); h && same(*h))
            return s.key;
    return {};
}

const std::vector<PlanViewInfo> &planViews()
{
    static const std::vector<PlanViewInfo> views = {
        {QStringLiteral("floor"), tr("Floor plan")},
        {QStringLiteral("electrical"), tr("Electrical plan")},
        {QStringLiteral("client"), tr("Client plan")},
        {QStringLiteral("site"), tr("Site plan")},
        {QStringLiteral("foundation"), tr("Foundation plan")},
        {QStringLiteral("framing"), tr("Framing plan")},
        {QStringLiteral("plumbing"), tr("Plumbing plan")},
        {QStringLiteral("hvac"), tr("Heating and cooling plan")},
        {QStringLiteral("ceiling"), tr("Ceiling plan")},
    };
    return views;
}

QString defaultViewLayerSet(const QString &view)
{
    if (view == QLatin1String("electrical"))
        return QStringLiteral("*trade:electrical");
    if (view == QLatin1String("client"))
        return QStringLiteral("*client");
    if (view == QLatin1String("site") || view == QLatin1String("foundation") || view == QLatin1String("framing") ||
        view == QLatin1String("plumbing") || view == QLatin1String("hvac"))
        return QStringLiteral("*trade:") + view;
    return {};
}

QString viewLayerSet(const Project &project, const QString &view)
{
    if (const auto it = project.viewLayerSets.find(view); it != project.viewLayerSets.end())
        return layerSetExists(project, it->second) ? it->second : QString();
    return defaultViewLayerSet(view);
}

QString defaultSheetLayerSet(LayoutViewKind kind)
{
    return kind == LayoutViewKind::Electrical ? QStringLiteral("*trade:electrical") : QString();
}

} // namespace hewn
