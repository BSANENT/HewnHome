// Ordering and pricing: stud packs and cut lists, the takeoff by build phase
// and supplier price sheets, on the starter templates.
#include "phases.h"
#include "pricesheet.h"
#include "serialization.h"
#include "studpacks.h"
#include "templates.h"

#include <QtTest>

#include <cmath>

using namespace hewn;

namespace {

const MaterialLine *findItem(const std::vector<MaterialLine> &lines, const QString &startsWith)
{
    for (const MaterialLine &l : lines)
        if (l.item.startsWith(startsWith))
            return &l;
    return nullptr;
}

// A zip archive of stored (uncompressed) files: enough of an .xlsx for the reader.
QByteArray storedZip(const std::vector<std::pair<QString, QByteArray>> &files)
{
    QByteArray out, central;
    auto u16 = [](QByteArray &b, int v) { b.append(char(v & 0xff)).append(char((v >> 8) & 0xff)); };
    auto u32 = [](QByteArray &b, quint32 v) {
        for (int k = 0; k < 4; ++k)
            b.append(char((v >> (8 * k)) & 0xff));
    };
    for (const auto &[name, data] : files) {
        const quint32 offset = quint32(out.size());
        const QByteArray n = name.toUtf8();
        u32(out, 0x04034b50);
        u16(out, 20); u16(out, 0); u16(out, 0); u16(out, 0); u16(out, 0);
        u32(out, 0); u32(out, quint32(data.size())); u32(out, quint32(data.size()));
        u16(out, int(n.size())); u16(out, 0);
        out += n;
        out += data;
        u32(central, 0x02014b50);
        u16(central, 20); u16(central, 20); u16(central, 0); u16(central, 0); u16(central, 0); u16(central, 0);
        u32(central, 0); u32(central, quint32(data.size())); u32(central, quint32(data.size()));
        u16(central, int(n.size())); u16(central, 0); u16(central, 0); u16(central, 0); u16(central, 0);
        u32(central, 0); u32(central, offset);
        central += n;
    }
    const quint32 start = quint32(out.size());
    out += central;
    u32(out, 0x06054b50);
    u16(out, 0); u16(out, 0); u16(out, int(files.size())); u16(out, int(files.size()));
    u32(out, quint32(central.size())); u32(out, start); u16(out, 0);
    return out;
}

} // namespace

class TestTakeoff : public QObject {
    Q_OBJECT
private slots:
    void templates_data()
    {
        QTest::addColumn<int>("kind");
        for (const TemplateInfo &t : starterTemplates())
            QTest::newRow(qPrintable(t.name)) << int(t.kind);
    }

    // ------------------------------------------------------------ stud packs

    void studPacksCoverEveryWall_data() { templates_data(); }
    void studPacksCoverEveryWall()
    {
        QFETCH(int, kind);
        const Project p = buildTemplate(StarterTemplate(kind));
        const auto walls = wallFramingElevations(p);
        const StudPackReport r = studPacks(p);
        QCOMPARE(r.packs.size(), walls.size());
        QVERIFY(!r.packs.empty());
        for (size_t i = 0; i < r.packs.size(); ++i) {
            const StudPack &pack = r.packs[i];
            const WallFramingElevation &e = walls[i];
            QCOMPARE(pack.mark, e.mark);
            // Panels run end to end, none longer than the limit, and never through a rough opening.
            QVERIFY(!pack.panels.empty());
            QCOMPARE(pack.panels.front().x0, 0.0);
            QVERIFY(std::abs(pack.panels.back().x1 - e.length) < 0.01);
            for (size_t k = 0; k < pack.panels.size(); ++k) {
                QVERIFY2(pack.panels[k].x1 - pack.panels[k].x0 <= r.maxPanelLength + 1.0, qPrintable(pack.panels[k].mark));
                if (k > 0) {
                    QCOMPARE(pack.panels[k].x0, pack.panels[k - 1].x1);
                    for (const auto &o : pack.openings)
                        if (o.x1 - o.x0 < r.maxPanelLength - units::feet(4))  // a 16' garage door's header spans panels
                            QVERIFY2(!(pack.panels[k].x0 > o.x0 && pack.panels[k].x0 < o.x1), qPrintable(pack.mark));
                }
            }
            // Every stud, header, sill, cripple, backer and block of the elevation is in the pack,
            // plus an end stud per extra panel; plates are split, never lost.
            int uprights = 0, packUprights = 0, ends = 0;
            double plates = 0, packPlates = 0;
            for (const FramePiece &pc : e.pieces) {
                if (pc.kind == FramePiece::Kind::BottomPlate || pc.kind == FramePiece::Kind::TopPlate)
                    plates += pc.to - pc.from;
                else if (pc.kind != FramePiece::Kind::Header)
                    ++uprights;
            }
            for (const PackPiece &pc : pack.pieces) {
                QVERIFY(pc.length > 0);
                if (pc.kind == FramePiece::Kind::BottomPlate || pc.kind == FramePiece::Kind::TopPlate) {
                    packPlates += pc.length;
                    QVERIFY2(pc.length <= r.maxPanelLength + 1.0, qPrintable(pack.mark + QStringLiteral(" ") + pc.part));
                    QCOMPARE(pc.panel < 0, pc.part == QLatin1String("Top plate (cap)"));
                } else if (pc.part == QLatin1String("Panel end stud")) {
                    ++ends;
                } else if (pc.kind != FramePiece::Kind::Header) {
                    ++packUprights;
                }
            }
            QCOMPARE(packUprights, uprights);
            QCOMPARE(ends, int(pack.panels.size()) - 1);
            QVERIFY(std::abs(packPlates - plates) < 1.0);
            // The cut list counts every piece once.
            int listed = 0;
            for (const PackLine &l : pack.lines)
                listed += l.count;
            QCOMPARE(listed, pack.pieceCount());
            // Each board holds its cuts.
            for (const PackBoard &b : pack.boards) {
                double used = 0;
                for (double c : b.cuts)
                    used += c;
                QVERIFY(used <= b.length + 0.01);
                QVERIFY(std::find(standardLumberLengths().begin(), standardLumberLengths().end(), b.length) != standardLumberLengths().end());
            }
        }
        // The order is the packs added up.
        double boards = 0, ordered = 0;
        for (const StudPack &pack : r.packs)
            boards += double(pack.boards.size());
        for (const StockOrderLine &l : r.order)
            if (l.unit == QLatin1String("pcs") && !l.what.contains(QLatin1String("precut")))
                ordered += l.quantity;
        QCOMPARE(ordered, boards);
    }

    void ranchStudsArePrecut()
    {
        const Project p = buildTemplate(StarterTemplate::Ranch);
        const StudPackReport r = studPacks(p);
        // 9' walls: studs 103 1/2" cut from 104 5/8" precuts.
        const auto it = std::find_if(r.order.begin(), r.order.end(), [](const StockOrderLine &l) {
            return l.stock == QLatin1String("2x6") && l.what.startsWith(QLatin1String("104 5/8\" precut"));
        });
        QVERIFY(it != r.order.end());
        QVERIFY(it->quantity > 50);
        QVERIFY(it->floors.join(QString()).contains(QLatin1String("First floor")));
    }

    void longerPanelsMeanFewerBreaks()
    {
        const Project p = buildTemplate(StarterTemplate::Ranch);
        auto panels = [&](double feet) {
            int n = 0;
            for (const StudPack &pack : studPacks(p, units::feet(feet)).packs)
                n += int(pack.panels.size());
            return n;
        };
        QVERIFY(panels(24) < panels(16));
        QVERIFY(panels(16) < panels(8));
        // Out-of-range limits are held to 8' to 24'.
        QCOMPARE(studPacks(p, units::feet(100)).maxPanelLength, kMaxPanel);
        QCOMPARE(studPacks(p, 0).maxPanelLength, kMinPanel);
    }

    void studPackExports()
    {
        const Project p = buildTemplate(StarterTemplate::TwoStory);
        const StudPackReport r = studPacks(p);
        const QString csv = studPacksCsv(r, units::System::Imperial);
        QVERIFY(csv.startsWith(QLatin1String("Pack,Floor,Wall,Part,Stock,Cut length")));
        QVERIFY(csv.contains(QLatin1String("Order,Stock,Length,Quantity")));
        QVERIFY(csv.contains(QLatin1String("W1,")));
        const QString panels = panelScheduleCsv(r, units::System::Imperial);
        QVERIFY(panels.startsWith(QLatin1String("Panel,Wall,Floor")));
        QVERIFY(panels.contains(QLatin1String("Rough opening, window")));
        QVERIFY(panels.contains(QLatin1String("Top plate (cap)")));
        // One line per piece plus the rough openings and the header.
        int openings = 0;
        for (const StudPack &pack : r.packs)
            openings += int(pack.openings.size());
        QCOMPARE(int(panels.count(QLatin1Char('\n'))), 1 + r.pieces() + openings);
        const QString metric = panelScheduleCsv(r, units::System::Metric);
        QVERIFY(metric.contains(QLatin1String("Length (mm)")));
        const QString html = studPacksHtml(r, QStringLiteral("Two-story"), units::System::Imperial);
        QVERIFY(html.contains(QLatin1String("Cutting plan")));
        QVERIFY(html.contains(QLatin1String("Second floor")) || html.contains(QLatin1String("Upper")));
        QVERIFY(studPacksHtml(studPacks(Project{}), QStringLiteral("Empty"), units::System::Imperial).contains(QLatin1String("Draw some walls")));
    }

    // ------------------------------------------------------------ phases

    void phasesAddUpToTheEstimate_data() { templates_data(); }
    void phasesAddUpToTheEstimate()
    {
        QFETCH(int, kind);
        Project p = buildTemplate(StarterTemplate(kind));
        p.costs.salesTax = 7.25;
        const CostEstimate e = estimateCost(p);
        const PhasedTakeoff t = phasedTakeoff(e, p.costs);
        QCOMPARE(int(t.phases.size()), kBuildPhaseCount);
        size_t lines = 0;
        double share = 0;
        for (const PhaseGroup &g : t.phases) {
            lines += g.lines.size();
            share += g.share;
        }
        QCOMPARE(lines, e.lines.size());
        QVERIFY(std::abs(t.total - e.total) < 0.01);
        QVERIFY(std::abs(share - 1.0) < 1e-9);
        QVERIFY(t.phases[size_t(BuildPhase::Framing)].total > 0);
        QVERIFY(t.phases[size_t(BuildPhase::Finish)].total > 0);
        const QString csv = phasedTakeoffCsv(t);
        QVERIFY(csv.contains(QLatin1String("Draw schedule")));
        QVERIFY(!phasedTakeoffCsv(t, false).contains(QLatin1String("Unit price")));
        QVERIFY(phasedTakeoffHtml(t, QStringLiteral("x")).contains(QLatin1String("Dry-in")));
    }

    void itemsGoInTheirPhase()
    {
        auto phase = [](const char *cat, const char *item) { return defaultBuildPhase({QString::fromUtf8(cat), QString::fromUtf8(item), 1, {}, {}}); };
        QCOMPARE(phase("Foundation", "Ready-mix concrete, 3000 psi"), BuildPhase::Foundation);
        QCOMPARE(phase("Foundation", "3/4\" T&G subfloor, 4x8"), BuildPhase::Framing);
        QCOMPARE(phase("Allowances (installed)", "Permits and plan review"), BuildPhase::Foundation);
        QCOMPARE(phase("Allowances (installed)", "Electrical wiring and panel"), BuildPhase::DryIn);
        QCOMPARE(phase("Framing", "2x6 studs, 92 5/8\" precut (8' walls)"), BuildPhase::Framing);
        QCOMPARE(phase("Roof framing", "Truss T1: common, 24' span, 6 in 12"), BuildPhase::Framing);
        QCOMPARE(phase("Sheathing and insulation", "7/16\" OSB wall sheathing, 4x8"), BuildPhase::Framing);
        QCOMPARE(phase("Sheathing and insulation", "House wrap, 9' x 100' roll"), BuildPhase::DryIn);
        QCOMPARE(phase("Sheathing and insulation", "R-21 wall insulation batts"), BuildPhase::Finish);
        QCOMPARE(phase("Roofing", "Architectural shingles, bundles"), BuildPhase::DryIn);
        QCOMPARE(phase("Roofing", "7/16\" OSB roof sheathing, 4x8"), BuildPhase::Framing);
        QCOMPARE(phase("Doors and windows", "Double hung window, 36\" x 48\""), BuildPhase::DryIn);
        QCOMPARE(phase("Doors and windows", "Hinged door, 36\" x 80\""), BuildPhase::DryIn);
        QCOMPARE(phase("Doors and windows", "Hinged door, 30\" x 80\""), BuildPhase::Finish);
        QCOMPARE(phase("Doors and windows", "Overhead garage door, 192\" x 84\""), BuildPhase::DryIn);
        QCOMPARE(phase("Plumbing", "PEX pipe, red (hot), 1/2\""), BuildPhase::DryIn);
        QCOMPARE(phase("Electrical", "Single-gang wall box"), BuildPhase::DryIn);
        QCOMPARE(phase("Electrical", "Outlet"), BuildPhase::Finish);
        QCOMPARE(phase("Heating and cooling", "Trunk duct, 8x16 sheet metal"), BuildPhase::DryIn);
        QCOMPARE(phase("Heating and cooling", "Programmable thermostat"), BuildPhase::Finish);
        QCOMPARE(phase("Stairs", "2x12 x 18' stringers (First floor)"), BuildPhase::Framing);
        QCOMPARE(phase("Stairs", "Treads, 3' 6\" wide (First floor)"), BuildPhase::Finish);
        QCOMPARE(phase("Drywall and paint", "1/2\" drywall, 4x8"), BuildPhase::Finish);
    }

    void phaseMovesAreKept()
    {
        Project p = buildTemplate(StarterTemplate::Ranch);
        const CostEstimate e = estimateCost(p);
        const std::vector<MaterialLine> items = materialsList(p);
        const MaterialLine *wrap = findItem(items, QStringLiteral("House wrap"));
        QVERIFY(wrap);
        const double dryIn = phasedTakeoff(e, p.costs).phases[size_t(BuildPhase::DryIn)].total;
        p.costs.phases[wrap->item] = int(BuildPhase::Framing);
        QCOMPARE(buildPhase(*wrap, p.costs), BuildPhase::Framing);
        const PhasedTakeoff moved = phasedTakeoff(e, p.costs);
        QVERIFY(moved.phases[size_t(BuildPhase::DryIn)].total < dryIn);
        QVERIFY(std::abs(moved.total - e.total) < 0.01);
        // Saved with the plan, with the price sheet's name.
        p.costs.priceSource = QStringLiteral("Yard.xlsx, Dec 13, 2026");
        Project q;
        QVERIFY(fromJson(toJson(p), q));
        QCOMPARE(q.costs.phases, p.costs.phases);
        QCOMPARE(q.costs.priceSource, p.costs.priceSource);
        QVERIFY(q.costs == p.costs);
    }

    // ------------------------------------------------------------ price sheets

    void readsDelimitedText()
    {
        const PriceSheet a = parseDelimited(QStringLiteral("\xFEFF" "Item #,Description,Price,UOM\r\n"
                                                           "1001,\"2X4 92-5/8\"\" STUD, SPF\",$3.98,EA\r\n"
                                                           "\r\n"
                                                           "1002,2X6-16 #2 SPF,\"1,234.50\",EA\r\n"));
        QVERIFY(a.error.isEmpty());
        QCOMPARE(int(a.rows.size()), 3);
        QCOMPARE(a.rows[1][1], QStringLiteral("2X4 92-5/8\" STUD, SPF"));
        QCOMPARE(parsePrice(a.rows[2][2]), 1234.5);
        PriceSheet b = parseDelimited(QStringLiteral("Artikel;Description;Unit price\nx;OSB 7/16 4X8;12,5\n"));
        QCOMPARE(b.rows[1].size(), 3);
        const PriceColumns c = guessPriceColumns(b);
        QCOMPARE(c.description, 1);
        QCOMPARE(c.price, 2);
        QCOMPARE(parsePrice(QStringLiteral("$4.98/EA")), 4.98);
        QCOMPARE(parsePrice(QStringLiteral("call")), 0.0);
    }

    void guessesColumns()
    {
        PriceSheet s = parseDelimited(QStringLiteral("Smith Lumber price list\nDecember\nSKU,Product Description,U/M,Net Price\n"
                                                     "A1,2X4 STUD,EA,3.50\n"));
        const PriceColumns c = guessPriceColumns(s);
        QCOMPARE(s.headerRow, 2);
        QCOMPARE(c.sku, 0);
        QCOMPARE(c.description, 1);
        QCOMPARE(c.unit, 2);
        QCOMPARE(c.price, 3);
        QCOMPARE(s.headers().at(1), QStringLiteral("Product Description"));
        // No header row: the longest text column and the money column.
        PriceSheet n = parseDelimited(QStringLiteral("A1,2X4 STUD 92-5/8,3.50\nA2,2X6 X 16 SPF,9.75\n"));
        const PriceColumns d = guessPriceColumns(n);
        QCOMPARE(n.headerRow, -1);
        QCOMPARE(d.description, 1);
        QCOMPARE(d.price, 2);
        QCOMPARE(n.headers().at(0), QStringLiteral("Column A"));
    }

    void readsExcel()
    {
        const QByteArray workbook = "<workbook xmlns:r=\"urn:r\"><sheets><sheet name=\"Prices\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>";
        const QByteArray rels = "<Relationships><Relationship Id=\"rId1\" Target=\"worksheets/prices.xml\"/></Relationships>";
        const QByteArray strings = "<sst><si><t>Description</t></si><si><t>Price</t></si><si><r><t>2X6 </t></r><r><t>16' SPF</t></r></si></sst>";
        const QByteArray sheet = "<worksheet><sheetData>"
                                 "<row r=\"1\"><c r=\"A1\" t=\"s\"><v>0</v></c><c r=\"C1\" t=\"s\"><v>1</v></c></row>"
                                 "<row r=\"2\"><c r=\"A2\" t=\"s\"><v>2</v></c><c r=\"C2\"><v>9.75</v></c></row>"
                                 "<row r=\"3\"><c r=\"A3\" t=\"inlineStr\"><is><t>OSB 7/16 4X8</t></is></c><c r=\"C3\"><v>14.2</v></c></row>"
                                 "</sheetData></worksheet>";
        const PriceSheet s = parseXlsx(storedZip({{QStringLiteral("xl/workbook.xml"), workbook},
                                                  {QStringLiteral("xl/_rels/workbook.xml.rels"), rels},
                                                  {QStringLiteral("xl/sharedStrings.xml"), strings},
                                                  {QStringLiteral("xl/worksheets/prices.xml"), sheet}}));
        QVERIFY2(s.error.isEmpty(), qPrintable(s.error));
        QCOMPARE(int(s.rows.size()), 3);
        QCOMPARE(s.rows[1][0], QStringLiteral("2X6 16' SPF"));
        QCOMPARE(s.rows[1][1], QString());
        QCOMPARE(s.rows[1][2], QStringLiteral("9.75"));
        QCOMPARE(s.rows[2][0], QStringLiteral("OSB 7/16 4X8"));
        QVERIFY(!parseXlsx(QByteArray("not a zip")).error.isEmpty());
    }

    void matchesSupplierWording()
    {
        const QString stud8 = QStringLiteral("2x4 studs, 92 5/8\" precut (8' walls)");
        const QString stud8x6 = QStringLiteral("2x6 studs, 92 5/8\" precut (8' walls)");
        const QString plates = QStringLiteral("2x6 x 16' plates, exterior walls");
        QVERIFY(priceMatchScore(QStringLiteral("2X4-92 5/8 STUD SPF"), stud8) >= kPriceMatchThreshold);
        QCOMPARE(priceMatchScore(QStringLiteral("2X4-92 5/8 STUD SPF"), stud8x6), 0.0);
        QVERIFY(priceMatchScore(QStringLiteral("2X6X16 #2&BTR SPF"), plates) >= kPriceMatchThreshold);
        QCOMPARE(priceMatchScore(QStringLiteral("2X6X12 #2&BTR SPF"), plates), 0.0);
        QVERIFY(priceMatchScore(QStringLiteral("7/16 OSB 4X8 SHEATHING"), QStringLiteral("7/16\" OSB wall sheathing, 4x8")) >= kPriceMatchThreshold);
        QVERIFY(priceMatchScore(QStringLiteral("1/2 X 4 X 8 DRYWALL REG"), QStringLiteral("1/2\" drywall, 4x8")) >= kPriceMatchThreshold);
        QVERIFY(priceMatchScore(QStringLiteral("Hammer, framing 22oz"), QStringLiteral("1/2\" drywall, 4x8")) < kPriceMatchThreshold);
    }

    void convertsLumberPrices()
    {
        const MaterialLine plate{QStringLiteral("Framing"), QStringLiteral("2x6 x 16' plates, exterior walls"), 20, QStringLiteral("pcs"), {}};
        const MaterialLine stud{QStringLiteral("Framing"), QStringLiteral("2x4 studs, 92 5/8\" precut (8' walls)"), 100, QStringLiteral("pcs"), {}};
        const MaterialLine lvl{QStringLiteral("Framing"), QStringLiteral("LVL, 1 3/4\" x 11 7/8\""), 30, QStringLiteral("lin ft"), {}};
        const MaterialLine sheet{QStringLiteral("Drywall and paint"), QStringLiteral("1/2\" drywall, 4x8"), 80, QStringLiteral("sheets"), {}};
        QString how;
        QCOMPARE(convertPrice(0.80, PriceBasis::PerFoot, plate, &how), 12.80);
        QVERIFY(how.contains(QLatin1String("lin ft")));
        // 2x6 x 16' is 16 board feet: $650/MBF is $10.40 a board.
        QVERIFY(std::abs(convertPrice(650, PriceBasis::PerThousandBoardFeet, plate) - 10.40) < 1e-9);
        QVERIFY(std::abs(convertPrice(650, PriceBasis::PerThousandBoardFeet, stud) - 650 * (2 * 4 / 12.0) * (92.625 / 12) / 1000) < 1e-9);
        QCOMPARE(convertPrice(9.5, PriceBasis::PerFoot, lvl), 9.5);
        QCOMPARE(convertPrice(650, PriceBasis::PerThousandBoardFeet, sheet), 0.0);
        QCOMPARE(convertPrice(15, PriceBasis::Each, sheet), 15.0);
        QCOMPARE(convertPrice(250, PriceBasis::PerHundred, sheet), 2.5);
        QCOMPARE(priceBasis(QStringLiteral("MBF"), {}), PriceBasis::PerThousandBoardFeet);
        QCOMPARE(priceBasis(QStringLiteral("lf"), {}), PriceBasis::PerFoot);
        QCOMPARE(priceBasis(QStringLiteral("EA"), {}), PriceBasis::Each);
        QCOMPARE(priceBasis({}, QStringLiteral("2X6 SPF $/MBF")), PriceBasis::PerThousandBoardFeet);
    }

    void importUpdatesTheEstimate()
    {
        Project p = buildTemplate(StarterTemplate::Ranch);
        const std::vector<MaterialLine> items = materialsList(p);
        const MaterialLine *plates = findItem(items, QStringLiteral("2x6 x 16' plates"));
        const MaterialLine *osb = findItem(items, QStringLiteral("7/16\" OSB wall sheathing"));
        QVERIFY(plates && osb);
        PriceSheet sheet = parseDelimited(QStringLiteral("SKU,Description,Price,UOM\n"
                                                         "100,2X6X16 #2 SPF,0.78,LF\n"
                                                         "101,2X6X16 #2 SPF KD,0.99,LF\n"
                                                         "200,OSB 7/16 4X8 SHEATHING,14.25,EA\n"
                                                         "300,Contractor bags 42 gal,29.00,BX\n"
                                                         "400,No price,,EA\n"));
        const PriceColumns c = guessPriceColumns(sheet);
        QVERIFY(c.valid());
        std::vector<PriceMatch> m = matchPriceSheet(sheet, c, items);
        QCOMPARE(int(m.size()), 4);  // the row without a price is left out
        QCOMPARE(m[0].item, plates->item);
        QVERIFY(std::abs(m[0].unitPrice - 0.78 * 16) < 1e-9);
        QVERIFY(m[0].use);
        QVERIFY(!m[1].use);  // the same item: only the closest row prices it
        QCOMPARE(m[2].item, osb->item);
        QVERIFY(m[3].item.isEmpty());
        std::map<QString, double> prices = matchedPrices(m);
        QCOMPARE(int(prices.size()), 2);
        QCOMPARE(prices[plates->item], 12.48);
        // A remembered match wins over the closest one.
        const std::map<QString, QString> remembered{{QStringLiteral("sku:101"), plates->item}, {QStringLiteral("sku:300"), QStringLiteral("Not in this plan")}};
        m = matchPriceSheet(sheet, c, items, remembered);
        QVERIFY(m[1].remembered && m[1].use);
        QVERIFY(!m[0].use);
        QVERIFY(m[3].item.isEmpty());
        QCOMPARE(priceSheetKey(m[1]), QStringLiteral("sku:101"));
        // Changing a match re-prices it.
        setMatchItem(m[2], osb->item, items);
        QCOMPARE(m[2].unitPrice, 14.25);
        // The estimate uses them.
        const double before = estimateCost(p).total;
        for (const auto &[item, price] : matchedPrices(m))
            p.costs.prices[item] = price;
        const CostEstimate after = estimateCost(p);
        QVERIFY(after.total != before);
        const auto line = std::find_if(after.lines.begin(), after.lines.end(), [&](const CostLine &l) { return l.line.item == osb->item; });
        QVERIFY(line != after.lines.end() && line->custom);
        QCOMPARE(line->unitPrice, 14.25);
    }
};

QTEST_GUILESS_MAIN(TestTakeoff)
#include "test_takeoff.moc"
