#pragma once
// Local pricing from a supplier's price sheet: read a CSV or Excel (.xlsx)
// file, work out which columns hold the description, price, unit and SKU,
// match each row to an item in the plan's materials list, and convert the
// price to the item's unit (a lumber yard's price per lin ft or per thousand
// board feet becomes a price per board). The matches go into the plan's
// prices (CostSettings::prices), which the cost estimate uses before its
// typical prices.
#include "materials.h"

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <map>
#include <vector>

namespace hewn {

struct PriceSheet {
    QString name;                 // the file name
    std::vector<QStringList> rows;  // every row, header included, as read
    int headerRow = 0;            // the row with the column names (-1: none)
    QString error;                // why it could not be read
    QStringList headers() const;  // the header row's cells, or "Column A", "Column B", ...
    int columnCount() const;
};

// A delimited text file: commas, semicolons or tabs, quoted fields as Excel writes them.
PriceSheet parseDelimited(const QString &text);
// The first worksheet of an Excel workbook (.xlsx).
PriceSheet parseXlsx(const QByteArray &data);
// By extension: .xlsx, else delimited text.
PriceSheet readPriceSheet(const QString &path);

struct PriceColumns {
    int description = -1, price = -1, unit = -1, sku = -1;
    bool valid() const { return description >= 0 && price >= 0; }
};
// Picks the header row and the columns from the header names (and failing that, the cells).
PriceColumns guessPriceColumns(PriceSheet &sheet);

// "$4.98", "4.98 USD", "1,234.50" -> 4.98; 0 when there is no number.
double parsePrice(const QString &text);

// What a supplier's price is for.
enum class PriceBasis { Each, PerFoot, PerThousandBoardFeet, PerHundred };
PriceBasis priceBasis(const QString &unit, const QString &description);

// The supplier's price turned into a price for one of the item's units, or
// 0 when it cannot be (an MBF price for an item that is not lumber).
double convertPrice(double price, PriceBasis basis, const MaterialLine &item, QString *how = nullptr);

// How alike a supplier's description and a materials list item are, 0..1.
// Sizes must agree: a 2x4 row never prices a 2x6 item, a 12' board never a 16' one.
double priceMatchScore(const QString &supplier, const QString &item);
constexpr double kPriceMatchThreshold = 0.5;

struct PriceMatch {
    int row = 0;          // in the sheet
    QString description, sku, unit;
    double sheetPrice = 0;
    QString item;         // the materials list item it prices, or empty
    double score = 0;     // 1 for a remembered match
    double unitPrice = 0; // converted to the item's unit
    QString conversion;   // "$0.82/lin ft x 16'", empty when as listed
    bool remembered = false;
    bool use = false;     // apply it: matched, priced, and the best row for its item
};

// One match per priced row. `remembered` maps a supplier key (priceSheetKey) to an item chosen before.
std::vector<PriceMatch> matchPriceSheet(const PriceSheet &sheet, const PriceColumns &columns, const std::vector<MaterialLine> &items,
                                        const std::map<QString, QString> &remembered = {});
// Re-prices a match for a newly chosen item.
void setMatchItem(PriceMatch &match, const QString &item, const std::vector<MaterialLine> &items);
// The key a row is remembered by: its SKU, or its description.
QString priceSheetKey(const PriceMatch &match);

// The prices to keep: item -> unit price, from the matches marked `use`.
std::map<QString, double> matchedPrices(const std::vector<PriceMatch> &matches);

} // namespace hewn
