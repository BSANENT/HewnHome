#pragma once
// Manufacturer products for siding and roofing: brand, product line, size,
// coverage and the colours they come in. A built-in starter set ships with
// HewnHome; more can be added from JSON files (see docs/catalog.md), so a
// supplier's full catalog can be loaded without changing the app.
#include "model.h"

#include <QJsonArray>
#include <QString>
#include <vector>

namespace hewn {

struct CatalogColor {
    QString name;
    unsigned rgb = 0;  // what the screen shows; colours are approximate, check a sample
};

enum class ProductPart { Siding, Roofing };

struct CatalogProduct {
    QString id;      // "hardie-plank-select-cedarmill-8"
    QString brand;   // "James Hardie"
    QString line;    // "HardiePlank lap siding"
    QString name;    // "Select Cedarmill, 8 1/4\" x 12'"
    ProductPart part = ProductPart::Siding;
    SidingKind siding = SidingKind::FiberCementLap;   // how it is drawn and what goes with it
    RoofingKind roofing = RoofingKind::AsphaltShingle;
    double exposure = 0;     // mm between courses (lap, shakes, shingles), 0 for the kind's own
    double boardSpacing = 0; // mm between vertical lines (panels and battens), 0 for the kind's own
    QString unit;            // "pcs", "panels", "bundles"
    double coverage = 0;     // sq ft one unit covers once installed
    QString note;            // shown on the materials list
    double price = 0;        // a typical price a unit, for the cost estimate (edit it in Costs)
    std::vector<CatalogColor> colors;

    QString displayName() const { return brand + QLatin1Char(' ') + line + QStringLiteral(", ") + name; }
};

// Every product: the built-in set, then any added.
const std::vector<CatalogProduct> &catalogProducts();
const CatalogProduct *catalogProduct(const QString &id);
std::vector<const CatalogProduct *> catalogProducts(ProductPart part);

// Adds (or replaces, by id) products read from JSON; returns how many were read.
// Each entry: {"id", "brand", "line", "name", "part": "siding"|"roofing",
// "kind": a siding or roofing key, "exposureIn", "boardSpacingIn", "unit",
// "coverageSqFt", "price", "note", "colors": [{"name", "hex": "#rrggbb"}]}.
int addCatalogProducts(const QJsonArray &products, QString *error = nullptr);

// The siding and roofing products a finish uses, or null for generic.
const CatalogProduct *sidingProduct(const ExteriorFinish &finish);
const CatalogProduct *roofProduct(const ExteriorFinish &finish);
// The product whose displayName() is `item`, for pricing.
const CatalogProduct *catalogProductNamed(const QString &item);
// "James Hardie HardiePlank lap siding, Select Cedarmill" or the generic name.
QString sidingDisplayName(const ExteriorFinish &finish);
QString roofingDisplayName(const ExteriorFinish &finish);
// The name of a colour in the chosen product's range, or empty.
QString productColorName(const CatalogProduct *product, unsigned rgb);
// The drawing pattern for the finish, using the product's exposure when one is chosen.
struct FinishPattern;
FinishPattern sidingPattern(const ExteriorFinish &finish);
FinishPattern roofingPattern(const ExteriorFinish &finish);

} // namespace hewn
