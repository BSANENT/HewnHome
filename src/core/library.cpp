#include "library.h"

#include "cabinets.h"
#include "drafting.h"
#include "finishes.h"
#include "layout.h"
#include "planset.h"
#include "roof.h"
#include "selection.h"
#include "serialization.h"
#include "units.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>
#include <map>

namespace hewn {

// ------------------------------------------------------------ mirror

void mirrorWholePlan(Project &project, bool leftRight)
{
    if (project.walls().empty() && project.rooms().empty())
        return;
    double lo = 1e300, hi = -1e300;
    auto take = [&](Vec2 v) {
        const double c = leftRight ? v.x : v.y;
        lo = std::min(lo, c), hi = std::max(hi, c);
    };
    for (const Wall &w : project.walls())
        take(w.start), take(w.end);
    if (project.walls().empty())
        for (const Room &r : project.rooms())
            for (Vec2 v : r.boundary)
                take(v);
    const double c = (lo + hi) / 2;
    const PointMap map = leftRight ? mirrorLeftRight(c) : mirrorTopBottom(c);

    Selection all;
    all.walls = project.allWalls();
    all.openings = project.openings();
    all.rooms = project.rooms();
    all.fixtures = project.fixtures();
    all.annotations = project.annotations();
    all.decks = project.decks();
    transformInPlace(project, all, map, true);
    // A reflection reverses outlines; keep them turning the same way.
    for (Room r : std::vector<Room>(project.rooms())) {
        std::reverse(r.boundary.begin(), r.boundary.end());
        project.replaceRoom(r);
    }
    std::vector<Deck> decks = project.decks();
    for (Deck &d : decks)
        std::reverse(d.boundary.begin(), d.boundary.end());
    project.setDecks(decks);
    for (Fixture f : std::vector<Fixture>(project.fixtures()))
        if (isCornerCabinet(f.kind)) {
            f.mirrored = !f.mirrored;
            project.replaceFixture(f);
        }
    for (Stair s : std::vector<Stair>(project.stairs())) {
        const Vec2 up = map(s.start + s.direction);
        s.start = map(s.start);
        s.direction = (up - s.start).normalized();
        project.replaceStair(s);
    }
    for (CustomRoofPlane &r : project.roofPlanes) {
        const size_t n = r.outline.size();
        for (Vec2 &v : r.outline)
            v = map(v);
        std::reverse(r.outline.begin(), r.outline.end());
        if (n >= 3)
            r.baseEdge = int((2 * n - 2 - size_t(r.baseEdge)) % n);  // the same edge, counted the other way round
    }
    for (Dormer &d : project.dormers)
        d.at = map(d.at);
    for (Chimney &ch : project.chimneys)
        ch.at = map(ch.at);
    for (FoundationPost &fp : project.foundation.posts)
        fp.at = map(fp.at);
    for (FloorBeam &b : project.floorBeams) {
        b.a = map(b.a), b.b = map(b.b);
    }
    for (FoundationBeam &b : project.foundation.beams)
        b.a = map(b.a), b.b = map(b.b);
}

// ------------------------------------------------------------ plan library

QString LibraryPlan::summary() const
{
    QStringList parts;
    if (bedrooms)
        parts << QObject::tr("%n bed", nullptr, bedrooms);
    if (baths > 0)
        parts << QObject::tr("%1 bath").arg(QLocale().toString(baths, 'g', 3));
    if (area > 0)
        parts << units::formatArea(area);
    if (floors > 1)
        parts << QObject::tr("%n floors", nullptr, floors);
    if (width > 0 && depth > 0)
        parts << QStringLiteral("%1 x %2").arg(units::formatLength(width), units::formatLength(depth));
    return parts.join(QStringLiteral(" · "));
}

LibraryPlan describePlan(const Project &p)
{
    LibraryPlan out;
    out.name = p.info.projectName.isEmpty() ? p.planSet.projectName : p.info.projectName;
    out.area = planTotals(p).houseArea;
    for (const Level &l : p.levels())
        if (std::any_of(p.walls().begin(), p.walls().end(), [&](const Wall &w) { return w.level == l.id; }))
            ++out.floors;
    for (const Room &r : p.rooms()) {
        const RoomType t = roomTypeOf(r);
        if (t == RoomType::Bedroom)
            ++out.bedrooms;
        if (t == RoomType::Bathroom) {
            bool wet = false;
            for (const Fixture &f : p.fixtures()) {
                const FixtureKind k = plumbingRole(f.kind);
                if (f.level == r.level && (k == FixtureKind::Bathtub || k == FixtureKind::Shower) && containsPoint(r.boundary, f.position))
                    wet = true;
            }
            const bool anyFixture = std::any_of(p.fixtures().begin(), p.fixtures().end(), [&](const Fixture &f) {
                return f.level == r.level && containsPoint(r.boundary, f.position);
            });
            out.baths += wet || !anyFixture ? 1.0 : 0.5;  // a bath with no fixtures yet counts as full
        }
    }
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const Wall &w : p.walls())
        for (Vec2 v : w.outline())
            x0 = std::min(x0, v.x), y0 = std::min(y0, v.y), x1 = std::max(x1, v.x), y1 = std::max(y1, v.y);
    if (x1 > x0)
        out.width = x1 - x0, out.depth = y1 - y0;
    return out;
}

QString defaultLibraryDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/Plan library");
}

namespace {
QString cardPath(const QString &plan) { return plan.left(plan.size() - 5) + QStringLiteral(".json"); }
QString fileStem(const QString &name)
{
    QString s = name.trimmed();
    s.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9 _.()-]")), QStringLiteral("-"));
    return s.isEmpty() ? QStringLiteral("Plan") : s.left(80);
}
} // namespace

std::vector<LibraryPlan> listLibrary(const QString &dir)
{
    std::vector<LibraryPlan> out;
    const QFileInfoList files = QDir(dir).entryInfoList({QStringLiteral("*.hewn")}, QDir::Files, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &fi : files) {
        LibraryPlan plan;
        plan.path = fi.absoluteFilePath();
        plan.name = fi.completeBaseName();
        QFile card(cardPath(plan.path));
        if (card.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(card.readAll()).object();
            plan.name = o.value(QStringLiteral("name")).toString(plan.name);
            plan.description = o.value(QStringLiteral("description")).toString();
            plan.area = o.value(QStringLiteral("area")).toDouble();
            plan.floors = o.value(QStringLiteral("floors")).toInt();
            plan.bedrooms = o.value(QStringLiteral("bedrooms")).toInt();
            plan.baths = o.value(QStringLiteral("baths")).toDouble();
            plan.width = o.value(QStringLiteral("width")).toDouble();
            plan.depth = o.value(QStringLiteral("depth")).toDouble();
        }
        out.push_back(plan);
    }
    return out;
}

QString saveToLibrary(const Project &project, const QString &dir, const QString &name, const QString &description, QString *error)
{
    if (!QDir().mkpath(dir)) {
        if (error)
            *error = QObject::tr("Couldn't make the library folder %1").arg(dir);
        return {};
    }
    const QString path = QDir(dir).filePath(fileStem(name) + QStringLiteral(".hewn"));
    if (!saveProject(project, path, error))
        return {};
    LibraryPlan d = describePlan(project);
    QJsonObject o{{QStringLiteral("name"), name.trimmed()},
                  {QStringLiteral("description"), description},
                  {QStringLiteral("area"), d.area},
                  {QStringLiteral("floors"), d.floors},
                  {QStringLiteral("bedrooms"), d.bedrooms},
                  {QStringLiteral("baths"), d.baths},
                  {QStringLiteral("width"), d.width},
                  {QStringLiteral("depth"), d.depth}};
    QFile card(cardPath(path));
    if (card.open(QIODevice::WriteOnly | QIODevice::Truncate))
        card.write(QJsonDocument(o).toJson());
    return path;
}

bool removeFromLibrary(const LibraryPlan &plan)
{
    QFile::remove(cardPath(plan.path));
    QFile::remove(plan.path.left(plan.path.size() - 5) + QStringLiteral(".png"));
    return QFile::remove(plan.path);
}

bool startFromLibrary(const LibraryPlan &plan, Project &project, QString *error)
{
    Project p;
    if (!loadProject(plan.path, p, error))
        return false;
    // The house stays; the job's own details go.
    const ProjectInfo blank;
    p.info.owner.clear();
    p.info.projectName.clear();
    p.info.address.clear();
    p.info.cityStateZip.clear();
    p.info.parcel.clear();
    p.info.legalDescription.clear();
    p.info.buildingPermit = blank.buildingPermit;
    p.info.stormWaterPermit = blank.stormWaterPermit;
    p.info.siteDisturbance = blank.siteDisturbance;
    p.info.revisions.clear();
    p.planSet.projectName.clear();
    p.planSet.client.clear();
    p.planSet.address.clear();
    p.planSet.revision.clear();
    p.planSet.date.clear();
    project = std::move(p);
    return true;
}

// ------------------------------------------------------------ print presets

QString printPresetName(PrintPreset p)
{
    switch (p) {
    case PrintPreset::Permit: return QObject::tr("Permit set");
    case PrintPreset::Framing: return QObject::tr("Framing set");
    case PrintPreset::Client: return QObject::tr("Client set");
    case PrintPreset::Everything: return QObject::tr("Everything");
    }
    return {};
}

QString printPresetDescription(PrintPreset p)
{
    switch (p) {
    case PrintPreset::Permit:
        return QObject::tr("For the building department: cover, site plan, floor plans, foundation, framing, elevations, "
                           "sections, schedules and details. Floor plans print without furniture");
    case PrintPreset::Framing:
        return QObject::tr("For the crew: floor plans, foundation, framing, sections, details, elevations and the materials list. Floor plans show walls, openings, stairs and dimensions");
    case PrintPreset::Client:
        return QObject::tr("For the owner: cover, floor plans, elevations, kitchen and bath elevations, a 3D picture and the site plan. Floor plans show furniture, without wiring or notes");
    case PrintPreset::Everything:
        return QObject::tr("Every sheet with something on it");
    }
    return {};
}

QString printPresetLayerSet(PrintPreset p)
{
    switch (p) {
    case PrintPreset::Permit: return QStringLiteral("*permit");
    case PrintPreset::Framing: return QStringLiteral("*trade:framing");
    case PrintPreset::Client: return QStringLiteral("*client");
    case PrintPreset::Everything: return QStringLiteral("*all");
    }
    return {};
}

std::vector<PlanSheet> presetSheets(const Project &project, PrintPreset preset)
{
    std::vector<PlanSheet> sheets = defaultPlanSheets(project);
    auto wanted = [preset](SheetKind k) {
        using S = SheetKind;
        switch (preset) {
        case PrintPreset::Permit:
            return k == S::Cover || k == S::Site || k == S::Floor || k == S::Foundation || k == S::Framing || k == S::Elevations ||
                   k == S::Sections || k == S::Schedules || k == S::Details;
        case PrintPreset::Framing:
            return k == S::Floor || k == S::Foundation || k == S::Framing || k == S::Sections || k == S::Details || k == S::Elevations ||
                   k == S::Materials;
        case PrintPreset::Client:
            return k == S::Cover || k == S::Floor || k == S::Elevations || k == S::Interiors || k == S::Picture3D || k == S::Site;
        case PrintPreset::Everything:
            return true;
        }
        return true;
    };
    for (PlanSheet &s : sheets) {
        s.include = wanted(s.kind);
        if (s.kind == SheetKind::Floor)
            s.layerSet = printPresetLayerSet(preset);
    }
    // The ones in the set first, in the usual order; the rest after, unticked.
    std::stable_partition(sheets.begin(), sheets.end(), [](const PlanSheet &s) { return s.include; });
    return sheets;
}

std::vector<LayoutSheet> presetLayoutSheets(const Project &project, const LayoutSettings &settings, PrintPreset preset)
{
    using K = LayoutViewKind;
    auto wanted = [preset](K k) {
        switch (preset) {
        case PrintPreset::Permit:
            return k != K::Picture3D && k != K::Plumbing && k != K::Hvac && k != K::Image;
        case PrintPreset::Framing:
            return k == K::Plan || k == K::Foundation || k == K::Framing || k == K::Section || k == K::WallSection || k == K::Detail ||
                   k == K::Elevation;
        case PrintPreset::Client:
            return k == K::Plan || k == K::Elevation || k == K::Picture3D || k == K::Site;
        case PrintPreset::Everything:
            return true;
        }
        return true;
    };
    std::vector<LayoutSheet> out;
    for (LayoutSheet sh : defaultLayoutSheets(project, settings)) {
        if (std::none_of(sh.views.begin(), sh.views.end(), [&](const LayoutView &v) { return wanted(v.kind); }))
            continue;
        // Floor plans show what the purpose needs (no furniture for the permit, no wiring for the owner).
        for (LayoutView &v : sh.views)
            if (v.kind == K::Plan)
                v.layerSet = printPresetLayerSet(preset);
        out.push_back(std::move(sh));
    }
    // Renumber within each discipline letter: A1, A2... with the template's digits.
    std::map<QString, int> next;
    for (LayoutSheet &sh : out) {
        int letters = 0;
        while (letters < sh.number.size() && sh.number.at(letters).isLetter())
            ++letters;
        const QString prefix = sh.number.left(letters);
        sh.number = QStringLiteral("%1%2").arg(prefix).arg(++next[prefix], settings.tmpl.numberDigits, 10, QLatin1Char('0'));
    }
    return out;
}

// ------------------------------------------------------------ kitchen finishes

namespace {
std::vector<const Fixture *> cabinetsIn(const Project &p, Id roomId)
{
    std::vector<const Fixture *> out;
    const Room *room = p.room(roomId);
    if (!room)
        return out;
    for (const Fixture &f : p.fixtures())
        if (f.level == room->level && (isCabinet(f.kind) || f.kind == FixtureKind::Island) && containsPoint(room->boundary, f.position))
            out.push_back(&f);
    return out;
}

template <typename T>
T mostCommon(const std::vector<T> &values, T fallback)
{
    std::map<int, int> counts;
    for (T v : values)
        ++counts[int(v)];
    int best = -1, bestCount = 0;
    for (auto [v, c] : counts)
        if (c > bestCount)
            best = v, bestCount = c;
    return best < 0 ? fallback : T(best);
}
} // namespace

KitchenFinish kitchenFinishOf(const Project &project, Id roomId)
{
    KitchenFinish k;
    std::vector<CabinetStyle> styles;
    std::vector<CounterKind> counters;
    std::vector<CounterEdge> edges;
    std::vector<Backsplash> splashes;
    int crowns = 0, crownable = 0, rails = 0, wall = 0;
    for (const Fixture *f : cabinetsIn(project, roomId)) {
        styles.push_back(f->cabinetStyle);
        if (hasCountertop(f->kind)) {
            counters.push_back(f->counter);
            edges.push_back(f->counterEdge);
            splashes.push_back(f->backsplash);
        }
        if (takesCrown(f->kind))
            ++crownable, crowns += f->crown;
        if (isWallHung(f->kind))
            ++wall, rails += f->lightRail;
    }
    k.style = mostCommon(styles, k.style);
    k.counter = mostCommon(counters, k.counter);
    k.edge = mostCommon(edges, k.edge);
    k.backsplash = mostCommon(splashes, k.backsplash);
    k.crown = crownable ? crowns * 2 >= crownable : k.crown;
    k.lightRail = wall ? rails * 2 > wall : k.lightRail;
    return k;
}

int applyKitchenFinish(Project &project, Id roomId, const KitchenFinish &k)
{
    int n = 0;
    std::vector<Fixture> changed;
    for (const Fixture *f0 : cabinetsIn(project, roomId)) {
        Fixture f = *f0;
        f.cabinetStyle = k.style;
        if (hasCountertop(f.kind)) {
            f.counter = k.counter;
            f.counterEdge = k.edge;
            f.backsplash = f.kind == FixtureKind::Island ? Backsplash::None : k.backsplash;
        }
        if (takesCrown(f.kind))
            f.crown = k.crown;
        if (isWallHung(f.kind))
            f.lightRail = k.lightRail;
        if (f.cabinetStyle != f0->cabinetStyle || f.counter != f0->counter || f.counterEdge != f0->counterEdge ||
            f.backsplash != f0->backsplash || f.crown != f0->crown || f.lightRail != f0->lightRail)
            changed.push_back(f);
    }
    for (const Fixture &f : changed) {
        project.replaceFixture(f);
        ++n;
    }
    return n;
}

} // namespace hewn
