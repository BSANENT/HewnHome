#include "planset.h"
#include "plumbingdiagram.h"
#include "deckplan.h"
#include "details.h"

#include "foundation.h"
#include "framing.h"
#include "interior.h"
#include "mep.h"
#include "schedule.h"
#include "section.h"
#include "site.h"
#include "wallsections.h"

#include <algorithm>
#include <map>

namespace hewn {

namespace {
const std::map<PaperSize, std::pair<const char *, const char *>> kPapers = {
    {PaperSize::Tabloid, {"tabloid", "11 x 17 (Tabloid)"}}, {PaperSize::ArchC, {"arch-c", "18 x 24 (Arch C)"}},
    {PaperSize::ArchD, {"arch-d", "24 x 36 (Arch D)"}},     {PaperSize::Letter, {"letter", "8 1/2 x 11 (Letter)"}},
    {PaperSize::A3, {"a3", "A3"}},                          {PaperSize::A1, {"a1", "A1"}},
};
const std::map<SheetKind, const char *> kKinds = {
    {SheetKind::Cover, "cover"},           {SheetKind::Site, "site"},           {SheetKind::Floor, "floor"},
    {SheetKind::Elevations, "elevations"}, {SheetKind::Sections, "sections"},   {SheetKind::Interiors, "interiors"},
    {SheetKind::Schedules, "schedules"},   {SheetKind::Foundation, "foundation"}, {SheetKind::Framing, "framing"},
    {SheetKind::Plumbing, "plumbing"},     {SheetKind::Hvac, "hvac"},           {SheetKind::Picture3D, "3d"},
    {SheetKind::Materials, "materials"},   {SheetKind::Details, "details"},     {SheetKind::WallFraming, "wall-framing"},
    {SheetKind::PlumbingRiser, "plumbing-risers"},
    {SheetKind::DeckFraming, "deck-framing"},
    {SheetKind::Ceiling, "ceiling"},
};
constexpr int kInteriorsPerSheet = 6;
constexpr int kWallFramingSheet = 6;

bool levelHasWalls(const Project &p, Id level)
{
    for (const Wall &w : p.walls())
        if (w.level == level)
            return true;
    return false;
}
} // namespace

QString paperName(PaperSize paper) { return QString::fromLatin1(kPapers.at(paper).second); }
QString paperKey(PaperSize paper) { return QString::fromLatin1(kPapers.at(paper).first); }
PaperSize paperFromKey(const QString &key)
{
    for (const auto &[p, names] : kPapers)
        if (key == QLatin1String(names.first))
            return p;
    return PaperSize::Tabloid;
}
QString sheetKindKey(SheetKind kind) { return QString::fromLatin1(kKinds.at(kind)); }
SheetKind sheetKindFromKey(const QString &key)
{
    for (const auto &[k, name] : kKinds)
        if (key == QLatin1String(name))
            return k;
    return SheetKind::Floor;
}

std::vector<PlanSheet> defaultPlanSheets(const Project &p)
{
    std::vector<PlanSheet> out;
    auto add = [&](SheetKind kind, Id level = 0) {
        PlanSheet s;
        s.kind = kind;
        s.level = level;
        out.push_back(s);
    };
    add(SheetKind::Cover);
    add(SheetKind::Site);
    for (const Level &l : p.levels())
        add(SheetKind::Floor, l.id);
    for (const Level &l : p.levels())
        add(SheetKind::Ceiling, l.id);  // only floors with a ceiling worth drawing, see sheetHasContent
    add(SheetKind::Elevations);
    add(SheetKind::Sections);
    add(SheetKind::Interiors);
    add(SheetKind::Schedules);
    add(SheetKind::Foundation);
    for (const Level &l : p.levels())
        add(SheetKind::Framing, l.id);
    add(SheetKind::WallFraming);
    add(SheetKind::DeckFraming);
    for (const Level &l : p.levels())
        add(SheetKind::Plumbing, l.id);
    add(SheetKind::PlumbingRiser);
    for (const Level &l : p.levels())
        add(SheetKind::Hvac, l.id);
    add(SheetKind::Details);
    add(SheetKind::Picture3D);
    add(SheetKind::Materials);
    // Only what has something on it; the 3D sheet is offered but left out until asked for.
    std::vector<PlanSheet> kept;
    for (PlanSheet &s : out) {
        if (s.kind == SheetKind::Picture3D || s.kind == SheetKind::WallFraming)
            s.include = false;  // offered, left out until asked for
        if (s.kind == SheetKind::Picture3D || sheetHasContent(p, s))
            kept.push_back(s);
    }
    return kept;
}

std::vector<PlanSheet> planSheets(const Project &p)
{
    if (p.planSet.sheets.empty())
        return defaultPlanSheets(p);
    std::vector<PlanSheet> out;
    for (const PlanSheet &s : p.planSet.sheets) {
        const bool needsLevel = s.kind == SheetKind::Floor || s.kind == SheetKind::Framing || s.kind == SheetKind::Plumbing ||
                                s.kind == SheetKind::Hvac || s.kind == SheetKind::Ceiling;
        if (needsLevel && !p.level(s.level))
            continue;
        out.push_back(s);
    }
    // Floors added since the list was saved get their plan after the last floor plan.
    for (const Level &l : p.levels()) {
        const bool listed = std::any_of(out.begin(), out.end(), [&](const PlanSheet &s) {
            return s.kind == SheetKind::Floor && s.level == l.id;
        });
        if (listed || !levelHasWalls(p, l.id))
            continue;
        auto at = out.end();
        for (auto it = out.begin(); it != out.end(); ++it)
            if (it->kind == SheetKind::Floor)
                at = it + 1;
        PlanSheet s;
        s.kind = SheetKind::Floor;
        s.level = l.id;
        out.insert(at, s);
    }
    // Decks drawn since the list was saved get their framing sheet after the other framing.
    if (sheetHasContent(p, PlanSheet{SheetKind::DeckFraming, 0, true, -1, QString()}) &&
        std::none_of(out.begin(), out.end(), [](const PlanSheet &s) { return s.kind == SheetKind::DeckFraming; })) {
        auto at = out.end();
        for (auto it = out.begin(); it != out.end(); ++it)
            if (it->kind == SheetKind::Foundation || it->kind == SheetKind::Framing || it->kind == SheetKind::WallFraming)
                at = it + 1;
        PlanSheet s;
        s.kind = SheetKind::DeckFraming;
        out.insert(at, s);
    }
    // Details picked since the list was saved get their sheet before the 3D picture and materials.
    if (!detailsOnSheets(p).isEmpty() &&
        std::none_of(out.begin(), out.end(), [](const PlanSheet &s) { return s.kind == SheetKind::Details; })) {
        auto at = std::find_if(out.begin(), out.end(), [](const PlanSheet &s) {
            return s.kind == SheetKind::Picture3D || s.kind == SheetKind::Materials;
        });
        PlanSheet s;
        s.kind = SheetKind::Details;
        out.insert(at, s);
    }
    // Lists saved before the riser diagrams existed get them after the last plumbing plan.
    if (std::none_of(out.begin(), out.end(), [](const PlanSheet &s) { return s.kind == SheetKind::PlumbingRiser; })) {
        auto at = out.end();
        for (auto it = out.begin(); it != out.end(); ++it)
            if (it->kind == SheetKind::Plumbing)
                at = it + 1;
        if (at != out.end() || (!out.empty() && out.back().kind == SheetKind::Plumbing)) {
            PlanSheet s;
            s.kind = SheetKind::PlumbingRiser;
            out.insert(at, s);
        }
    }
    return out;
}

QString sheetName(const Project &p, const PlanSheet &s)
{
    if (!s.title.trimmed().isEmpty())
        return s.title.trimmed();
    const Level *l = p.level(s.level);
    const QString floor = l ? l->name : QString();
    switch (s.kind) {
    case SheetKind::Cover: return QStringLiteral("Cover sheet");
    case SheetKind::Site: return QStringLiteral("Plot plan");
    case SheetKind::Floor: return p.levels().size() > 1 ? floor + QStringLiteral(" plan") : QStringLiteral("Floor plan");
    case SheetKind::Elevations: return QStringLiteral("Exterior elevations");
    case SheetKind::Sections: return QStringLiteral("Building section and wall sections");
    case SheetKind::Interiors: return QStringLiteral("Interior elevations");
    case SheetKind::Schedules: return QStringLiteral("Door and window schedules");
    case SheetKind::Foundation: return QStringLiteral("Foundation plan");
    case SheetKind::Framing: return floor + QStringLiteral(" framing");
    case SheetKind::Plumbing: return floor + QStringLiteral(" plumbing");
    case SheetKind::Hvac: return floor + QStringLiteral(" heating and cooling");
    case SheetKind::Picture3D: return QStringLiteral("3D views");
    case SheetKind::Materials: return QStringLiteral("Materials list");
    case SheetKind::Details: return QStringLiteral("Construction details");
    case SheetKind::WallFraming: return QStringLiteral("Wall framing elevations");
    case SheetKind::PlumbingRiser: return QStringLiteral("Plumbing riser diagrams");
    case SheetKind::DeckFraming: return QStringLiteral("Deck framing plan");
    case SheetKind::Ceiling: return floor + QStringLiteral(" reflected ceiling plan");
    }
    return {};
}

bool sheetHasContent(const Project &p, const PlanSheet &s)
{
    switch (s.kind) {
    case SheetKind::Cover:
    case SheetKind::Picture3D: return !p.walls().empty();
    case SheetKind::Site: return p.site.placed && !sitePlan(p).empty();
    case SheetKind::Floor:
    case SheetKind::Framing: return levelHasWalls(p, s.level);
    case SheetKind::Elevations:
    case SheetKind::Materials: return !p.walls().empty();
    case SheetKind::Sections: return !buildingSection(p, defaultSectionCut(p)).empty();
    case SheetKind::Interiors: return !interiorElevations(p).empty();
    case SheetKind::Schedules: return !p.openings().empty();
    case SheetKind::Details: return !detailsOnSheets(p).isEmpty();
    case SheetKind::Foundation: return !foundationPlan(p).empty();
    case SheetKind::WallFraming: return !p.walls().empty();
    case SheetKind::DeckFraming: return !framedDecks(p).empty();
    case SheetKind::Ceiling:
        // Worth a sheet once a room on the floor has more than a plain flat ceiling.
        return levelHasWalls(p, s.level) && std::any_of(p.rooms().begin(), p.rooms().end(), [&](const Room &r) {
                   return r.level == s.level && (r.ceiling != CeilingKind::Flat || r.beams != CeilingBeams::None || r.ceilingHeight > 0);
               });
    case SheetKind::Plumbing: return p.level(s.level) && !plumbingPlan(p, s.level).empty();
    case SheetKind::PlumbingRiser: return !dwvDiagram(p).empty() || !waterDiagram(p).empty();
    case SheetKind::Hvac: return p.level(s.level) && !hvacPlan(p, s.level).empty();
    }
    return false;
}

std::vector<NumberedSheet> numberedSheets(const Project &p)
{
    std::vector<NumberedSheet> out;
    std::map<QChar, int> next;
    for (const PlanSheet &s : planSheets(p)) {
        if (!s.include || !sheetHasContent(p, s))
            continue;
        QChar prefix = QLatin1Char('A');
        switch (s.kind) {
        case SheetKind::Cover: prefix = QLatin1Char('G'); break;
        case SheetKind::Foundation:
        case SheetKind::Framing:
        case SheetKind::WallFraming:
        case SheetKind::DeckFraming: prefix = QLatin1Char('S'); break;
        case SheetKind::Plumbing:
        case SheetKind::PlumbingRiser: prefix = QLatin1Char('P'); break;
        case SheetKind::Hvac: prefix = QLatin1Char('M'); break;
        default: break;
        }
        NumberedSheet n;
        n.sheet = s;
        n.name = sheetName(p, s);
        if (s.kind == SheetKind::Sections)
            n.pages = sectionsPages(p);
        if (s.kind == SheetKind::Interiors)
            n.pages = std::max(1, int((interiorElevations(p).size() + kInteriorsPerSheet - 1) / kInteriorsPerSheet));
        if (s.kind == SheetKind::WallFraming)
            n.pages = std::max(1, int((wallFramingElevations(p).size() + kWallFramingSheet - 1) / kWallFramingSheet));
        if (s.kind == SheetKind::Details)
            n.pages = std::max(1, int((detailsOnSheets(p).size() + kDetailsPerSheet - 1) / kDetailsPerSheet));
        if (s.kind == SheetKind::DeckFraming)
            n.pages = std::max(1, int(framedDecks(p).size()));  // one deck a sheet
        const int first = prefix == QLatin1Char('G') ? next[prefix] : next[prefix] + 1;
        next[prefix] = first + n.pages - 1 + (prefix == QLatin1Char('G') ? 1 : 0);
        n.number = QStringLiteral("%1-%2").arg(prefix).arg(first);
        if (n.pages > 1)
            n.number += QStringLiteral(" to %1-%2").arg(prefix).arg(first + n.pages - 1);
        out.push_back(n);
    }
    return out;
}

QStringList standardGeneralNotes()
{
    return {
        QStringLiteral("All work to follow the International Residential Code as adopted and amended by the local building department."),
        QStringLiteral("The contractor checks every dimension and condition on site before starting and reports any differences."),
        QStringLiteral("Do not scale the drawings. Written dimensions govern."),
        QStringLiteral("Dimensions are to the face of framing unless noted."),
        QStringLiteral("Smoke and carbon monoxide alarms as required by code, hard-wired and interconnected with battery backup."),
        QStringLiteral("Glazing in hazardous locations (doors, tubs and showers, low windows) to be tempered."),
        QStringLiteral("Bedroom windows to meet emergency escape and rescue opening requirements."),
        QStringLiteral("Engineered lumber, trusses and beams to be sized by the supplier or an engineer where noted."),
        QStringLiteral("Insulation and air sealing to meet the energy code for this climate zone."),
    };
}

QStringList generalNotes(const Project &p)
{
    QStringList out;
    for (const QString &line : p.planSet.generalNotes.split(QLatin1Char('\n')))
        if (!line.trimmed().isEmpty())
            out << line.trimmed();
    return out.isEmpty() ? standardGeneralNotes() : out;
}

} // namespace hewn
