#include "catalog.h"

#include "finishes.h"
#include "units.h"

#include <QJsonObject>

#include <algorithm>

namespace hewn {

namespace {

// Screen colours are close matches for planning; real chips vary by light and batch.
std::vector<CatalogColor> hardieColorPlus()
{
    return {{"Arctic White", 0xf1f0ea},  {"Light Mist", 0xdcdcd2},   {"Pearl Gray", 0xb9bab4},
            {"Gray Slate", 0x7d8283},    {"Iron Gray", 0x55595a},    {"Night Gray", 0x4a4d4f},
            {"Aged Pewter", 0x6f7069},   {"Cobble Stone", 0x9a8f7b}, {"Monterey Taupe", 0x8e8270},
            {"Navajo Beige", 0xc9b99a},  {"Khaki Brown", 0x8b7a61},  {"Timber Bark", 0x6a5a48},
            {"Rich Espresso", 0x4b3a2f}, {"Mountain Sage", 0x8b9479}, {"Boothbay Blue", 0x7f97a3},
            {"Evening Blue", 0x3f4b5a},  {"Deep Ocean", 0x34505f},   {"Countrylane Red", 0x7a3530},
            {"Midnight Black", 0x2a2a2b}};
}

std::vector<CatalogColor> lpExpertFinish()
{
    return {{"Snowscape White", 0xeeede6}, {"Sand Dunes", 0xcfc2a3},     {"Desert Stone", 0xb3a48a},
            {"Quarry Gray", 0x8d8d86},     {"Prairie Clay", 0xa58a6c},   {"Terra Brown", 0x6e5442},
            {"Harvest Honey", 0xb88a4e},   {"Timberland Suede", 0x8c7a62}, {"Garden Sage", 0x8a9476},
            {"Redwood Red", 0x7b3b2e},     {"Tundra Gray", 0x9b9d98},    {"Summit Blue", 0x6f8596},
            {"Rapids Blue", 0x4c6478},     {"Cavern Steel", 0x5b5f61},   {"Midnight Shadow", 0x3a3d40},
            {"Abyss Black", 0x262728}};
}

std::vector<CatalogColor> diamondKote()
{
    return {{"White", 0xf0efe9},       {"Light Gray", 0xc4c5c1}, {"Glacier Fog", 0xb5bcbd}, {"French Gray", 0x9a9c97},
            {"Oyster Shell", 0xd6cfc0}, {"Sand", 0xcdbb98},       {"Clay", 0xb39d7f},        {"Canyon", 0x9c7c5e},
            {"Bedrock", 0x7d7368},      {"Seal", 0x5a5047},       {"Bordeaux", 0x6b2f2f},    {"Midnight", 0x2f3540},
            {"Pelican (DuoBlend)", 0xa59c8d}, {"Smoky Ash (DuoBlend)", 0x8c8a84}, {"Graphite (DuoBlend)", 0x55575a},
            {"Onyx (DuoBlend)", 0x2e2f31},    {"Grizzly (DuoBlend)", 0x6b5847},   {"Elkhorn (DuoBlend)", 0x9a8466},
            {"Chestnut (DuoBlend)", 0x6e4a35}, {"Mahogany (DuoBlend)", 0x5d3428}, {"Coffee (DuoBlend)", 0x5a4535},
            {"Umber (DuoBlend)", 0x4f3d30},   {"Terra Bronze (DuoBlend)", 0x7a5a3e}, {"Emerald (DuoBlend)", 0x3f5848},
            {"Olive (DuoBlend)", 0x6b6c4e},   {"Mountain Lake (DuoBlend)", 0x4d6472}, {"Cascade (DuoBlend)", 0x6f8a95}};
}

std::vector<CatalogColor> timberline()
{
    return {{"Charcoal", 0x3d3d3e},   {"Pewter Gray", 0x6b6c6c}, {"Weathered Wood", 0x6e675d}, {"Barkwood", 0x5a4a3d},
            {"Hickory", 0x6b523c},    {"Slate", 0x4f5659},       {"Shakewood", 0x7d6851},      {"Hunter Green", 0x3f4a3c},
            {"Mission Brown", 0x4f3d33}, {"Oyster Gray", 0x8a877f}};
}

std::vector<CatalogColor> duration()
{
    return {{"Onyx Black", 0x2c2c2d}, {"Estate Gray", 0x5d5f60}, {"Driftwood", 0x766b5e}, {"Teak", 0x5e4e40},
            {"Brownwood", 0x4f4036},  {"Quarry Gray", 0x6c6d6b}, {"Sand Dune", 0x8d806c},  {"Desert Tan", 0x9a8b74}};
}

double in(double v) { return units::inches(v); }

std::vector<CatalogProduct> builtIn()
{
    std::vector<CatalogProduct> v;
    auto siding = [&](QString id, QString brand, QString line, QString name, SidingKind kind, double exposureIn,
                      double boardsIn, QString unit, double coverage, QString note, std::vector<CatalogColor> colors, double price) {
        CatalogProduct p;
        p.id = id; p.brand = brand; p.line = line; p.name = name;
        p.part = ProductPart::Siding; p.siding = kind;
        p.exposure = in(exposureIn); p.boardSpacing = in(boardsIn);
        p.unit = unit; p.coverage = coverage; p.note = note; p.colors = std::move(colors); p.price = price;
        v.push_back(std::move(p));
    };
    auto roofing = [&](QString id, QString brand, QString line, QString name, double coverage, QString note,
                       std::vector<CatalogColor> colors, double price) {
        CatalogProduct p;
        p.id = id; p.brand = brand; p.line = line; p.name = name;
        p.part = ProductPart::Roofing; p.roofing = RoofingKind::AsphaltShingle;
        p.exposure = in(5.625); p.boardSpacing = in(13.25);
        p.unit = QStringLiteral("bundles"); p.coverage = coverage; p.note = note; p.colors = std::move(colors);
        p.price = price;
        v.push_back(std::move(p));
    };
    // James Hardie: fiber cement, ColorPlus prefinished.
    siding("hardie-plank-select-cedarmill-8", "James Hardie", "HardiePlank lap siding", "Select Cedarmill, 8 1/4\" x 12'",
           SidingKind::FiberCementLap, 7, 0, "pcs", 7.0, "7\" exposure, 7 sq ft a plank", hardieColorPlus(), 22);
    siding("hardie-plank-smooth-8", "James Hardie", "HardiePlank lap siding", "Smooth, 8 1/4\" x 12'",
           SidingKind::FiberCementLap, 7, 0, "pcs", 7.0, "7\" exposure, 7 sq ft a plank", hardieColorPlus(), 22);
    siding("hardie-plank-select-cedarmill-6", "James Hardie", "HardiePlank lap siding", "Select Cedarmill, 6 1/4\" x 12'",
           SidingKind::FiberCementLap, 5, 0, "pcs", 5.0, "5\" exposure, 5 sq ft a plank", hardieColorPlus(), 16);
    siding("hardie-panel-sierra-8", "James Hardie", "HardiePanel vertical siding", "Sierra 8, 4' x 8'",
           SidingKind::BoardAndBatten, 0, 8, "panels", 32.0, "Grooves 8\" on centre, 32 sq ft a panel", hardieColorPlus(), 78);
    siding("hardie-panel-bb", "James Hardie", "HardiePanel and HardieTrim battens", "Smooth panel, 4' x 8', battens 16\" o.c.",
           SidingKind::BoardAndBatten, 0, 16, "panels", 32.0, "32 sq ft a panel; add battens below", hardieColorPlus(), 74);
    siding("hardie-shingle-straight", "James Hardie", "HardieShingle siding", "Straight edge panel, 48\" wide",
           SidingKind::CedarShingle, 7, 6, "pcs", 2.33, "7\" exposure, about 2.3 sq ft a panel", hardieColorPlus(), 26);
    // LP SmartSide: treated engineered wood, ExpertFinish prefinished.
    siding("lp-smartside-38-lap-8", "LP", "SmartSide 38 Series lap siding", "Cedar texture, 8\" x 16'",
           SidingKind::FiberCementLap, 6.875, 0, "pcs", 9.17, "6 7/8\" exposure, about 9.2 sq ft a piece", lpExpertFinish(), 28);
    siding("lp-smartside-38-lap-6", "LP", "SmartSide 38 Series lap siding", "Cedar texture, 6\" x 16'",
           SidingKind::FiberCementLap, 4.875, 0, "pcs", 6.5, "4 7/8\" exposure, 6.5 sq ft a piece", lpExpertFinish(), 22);
    siding("lp-smartside-38-panel", "LP", "SmartSide 38 Series panel siding", "Cedar texture, 4' x 8', 8\" o.c. grooves",
           SidingKind::BoardAndBatten, 0, 8, "panels", 32.0, "32 sq ft a panel", lpExpertFinish(), 72);
    siding("lp-smartside-shakes", "LP", "SmartSide cedar shakes", "Shake panel, 12\" x 48\"",
           SidingKind::CedarShingle, 7, 6, "pcs", 2.33, "7\" exposure, about 2.3 sq ft a panel", lpExpertFinish(), 21);
    // Diamond Kote: prefinished engineered wood, RigidStack lap and shakes.
    siding("diamondkote-lap-8", "Diamond Kote", "RigidStack lap siding", "8\" x 16'",
           SidingKind::FiberCementLap, 7, 0, "pcs", 9.33, "About 7\" exposure; check the install guide", diamondKote(), 38);
    siding("diamondkote-lap-6", "Diamond Kote", "RigidStack lap siding", "6\" x 16'",
           SidingKind::FiberCementLap, 5, 0, "pcs", 6.67, "About 5\" exposure; check the install guide", diamondKote(), 30);
    siding("diamondkote-lap-12", "Diamond Kote", "RigidStack lap siding", "12\" x 16'",
           SidingKind::FiberCementLap, 11, 0, "pcs", 14.67, "About 11\" exposure; check the install guide", diamondKote(), 56);
    siding("diamondkote-panel-bb", "Diamond Kote", "Board and batten panel siding", "4' x 8' with battens",
           SidingKind::BoardAndBatten, 0, 12, "panels", 32.0, "32 sq ft a panel", diamondKote(), 96);
    siding("diamondkote-shake-staggered", "Diamond Kote", "RigidStack shake siding", "Staggered edge",
           SidingKind::CedarShingle, 7, 6, "pcs", 2.33, "About 7\" exposure; check the install guide", diamondKote(), 29);
    // Roofing.
    roofing("gaf-timberline-hdz", "GAF", "Timberline HDZ", "Architectural shingles", 32.8,
            "3 bundles a square", timberline(), 44);
    roofing("oc-duration", "Owens Corning", "TruDefinition Duration", "Architectural shingles", 32.8,
            "3 bundles a square", duration(), 42);
    return v;
}

std::vector<CatalogProduct> &store()
{
    static std::vector<CatalogProduct> products = builtIn();
    return products;
}

} // namespace

const std::vector<CatalogProduct> &catalogProducts() { return store(); }

const CatalogProduct *catalogProduct(const QString &id)
{
    if (id.isEmpty())
        return nullptr;
    for (const CatalogProduct &p : store())
        if (p.id == id)
            return &p;
    return nullptr;
}

const CatalogProduct *catalogProductNamed(const QString &item)
{
    for (const CatalogProduct &p : store())
        if (p.displayName() == item)
            return &p;
    return nullptr;
}

std::vector<const CatalogProduct *> catalogProducts(ProductPart part)
{
    std::vector<const CatalogProduct *> out;
    for (const CatalogProduct &p : store())
        if (p.part == part)
            out.push_back(&p);
    return out;
}

int addCatalogProducts(const QJsonArray &products, QString *error)
{
    int added = 0;
    for (const QJsonValue &value : products) {
        const QJsonObject o = value.toObject();
        CatalogProduct p;
        p.id = o.value("id").toString();
        if (p.id.isEmpty()) {
            if (error)
                *error = QStringLiteral("A product has no id");
            continue;
        }
        p.brand = o.value("brand").toString();
        p.line = o.value("line").toString();
        p.name = o.value("name").toString();
        p.part = o.value("part").toString() == QLatin1String("roofing") ? ProductPart::Roofing : ProductPart::Siding;
        const QString kind = o.value("kind").toString();
        if (p.part == ProductPart::Siding)
            p.siding = sidingFromKey(kind);
        else
            p.roofing = roofingFromKey(kind);
        p.exposure = units::inches(o.value("exposureIn").toDouble());
        p.boardSpacing = units::inches(o.value("boardSpacingIn").toDouble());
        p.unit = o.value("unit").toString(QStringLiteral("pcs"));
        p.coverage = o.value("coverageSqFt").toDouble();
        p.note = o.value("note").toString();
        p.price = o.value("price").toDouble();
        for (const QJsonValue &c : o.value("colors").toArray()) {
            const QJsonObject co = c.toObject();
            bool ok = false;
            const unsigned rgb = co.value("hex").toString().remove(QLatin1Char('#')).toUInt(&ok, 16);
            if (ok && rgb <= 0xffffff)
                p.colors.push_back({co.value("name").toString(), rgb});
        }
        std::vector<CatalogProduct> &all = store();
        auto it = std::find_if(all.begin(), all.end(), [&](const CatalogProduct &e) { return e.id == p.id; });
        if (it != all.end())
            *it = std::move(p);
        else
            all.push_back(std::move(p));
        ++added;
    }
    return added;
}

const CatalogProduct *sidingProduct(const ExteriorFinish &f)
{
    const CatalogProduct *p = catalogProduct(f.sidingProduct);
    return p && p->part == ProductPart::Siding && p->siding == f.siding ? p : nullptr;
}

const CatalogProduct *roofProduct(const ExteriorFinish &f)
{
    const CatalogProduct *p = catalogProduct(f.roofProduct);
    return p && p->part == ProductPart::Roofing && p->roofing == f.roofing ? p : nullptr;
}

QString sidingDisplayName(const ExteriorFinish &f)
{
    const CatalogProduct *p = sidingProduct(f);
    return p ? p->displayName() : sidingName(f.siding);
}

QString roofingDisplayName(const ExteriorFinish &f)
{
    const CatalogProduct *p = roofProduct(f);
    return p ? p->displayName() : roofingName(f.roofing);
}

QString productColorName(const CatalogProduct *product, unsigned rgb)
{
    if (product)
        for (const CatalogColor &c : product->colors)
            if (c.rgb == rgb)
                return c.name;
    return {};
}

FinishPattern sidingPattern(const ExteriorFinish &f)
{
    FinishPattern pattern = sidingPattern(f.siding);
    if (const CatalogProduct *p = sidingProduct(f)) {
        if (p->exposure > 0 && pattern.courses > 0)
            pattern.courses = p->exposure;
        if (p->boardSpacing > 0 && pattern.boards > 0)
            pattern.boards = p->boardSpacing;
    }
    return pattern;
}

FinishPattern roofingPattern(const ExteriorFinish &f)
{
    FinishPattern pattern = roofingPattern(f.roofing);
    if (const CatalogProduct *p = roofProduct(f)) {
        if (p->exposure > 0 && pattern.courses > 0)
            pattern.courses = p->exposure;
        if (p->boardSpacing > 0 && pattern.boards > 0)
            pattern.boards = p->boardSpacing;
    }
    return pattern;
}

} // namespace hewn
