// Turning the plan into sheets: PDF names, sheet ranges, favourite sheets,
// laying out again while keeping changes, clickable PDFs and the client set.
#include "layout.h"
#include "layoutmerge.h"
#include "model.h"
#include "pdfnav.h"
#include "sheettools.h"

#include <QFile>
#include <QGuiApplication>
#include <QPainter>
#include <QPdfWriter>
#include <QTemporaryDir>
#include <QTest>

using namespace hewn;

namespace {

LayoutView view(LayoutViewKind kind, double x, double y, double w, double h, const QString &arg = {}, Id level = 0)
{
    LayoutView v;
    v.kind = kind, v.arg = arg, v.level = level;
    v.x = x, v.y = y, v.w = w, v.h = h;
    return v;
}

// A small plan set as the plan set lays it out: cover, two floors, elevations, two details sheets.
LayoutSettings planSet(int detailSheets = 2, bool secondFloor = true)
{
    LayoutSettings s;
    s.paper = QStringLiteral("ansiB");
    s.tmpl.style = TitleBlockStyle::PlanSet;
    s.tmpl.border = BorderStyle::None;
    s.tmpl.titleBlockSize = 1.0;
    int n = 0;
    auto add = [&](const QString &title, std::vector<LayoutView> views) {
        s.sheets.push_back({QStringLiteral("A-%1").arg(n++), title, std::move(views), {}});
    };
    add(QStringLiteral("Cover sheet"), {view(LayoutViewKind::JobTitle, 0.5, 0.5, 16, 1), view(LayoutViewKind::SheetList, 0.5, 2, 5, 5)});
    add(QStringLiteral("First floor plan"), {view(LayoutViewKind::Plan, 0.5, 0.5, 16, 8, {}, 1)});
    if (secondFloor)
        add(QStringLiteral("Second floor plan"), {view(LayoutViewKind::Plan, 0.5, 0.5, 16, 8, {}, 2)});
    add(QStringLiteral("Elevations"), {view(LayoutViewKind::Elevation, 0.5, 0.5, 8, 4, QStringLiteral("S")),
                                       view(LayoutViewKind::Elevation, 8.5, 0.5, 8, 4, QStringLiteral("N"))});
    for (int d = 0; d < detailSheets; ++d)
        add(QStringLiteral("Details"), {view(LayoutViewKind::Detail, 0.5, 0.5, 8, 4, QStringLiteral("FD-%1").arg(d * 2 + 1)),
                                        view(LayoutViewKind::Detail, 8.5, 0.5, 8, 4, QStringLiteral("FD-%1").arg(d * 2 + 2))});
    return s;
}

int sheetNumbered(const LayoutSettings &s, const QString &number)
{
    for (int i = 0; i < int(s.sheets.size()); ++i)
        if (s.sheets[size_t(i)].number == number)
            return i;
    return -1;
}

} // namespace

class TestSheets : public QObject {
    Q_OBJECT
private slots:
    // "Smith Residence - Permit set - Rev 2.pdf", from the project name, else the owner's surname.
    void pdfNames()
    {
        Project p;
        QCOMPARE(planSetPdfName(p, QStringLiteral("house"), QString()), QStringLiteral("house - Plan set.pdf"));
        p.info.owner = QStringLiteral("John and Mary Smith");
        p.planSet.revision = QStringLiteral("2");
        QCOMPARE(planSetPdfName(p, QStringLiteral("house"), QStringLiteral("Permit set")), QStringLiteral("Smith Residence - Permit set - Rev 2.pdf"));
        p.planSet.projectName = QStringLiteral("Lake: Cabin / Phase 1");
        p.planSet.revision.clear();
        p.info.revisions.push_back({QStringLiteral("Rev B"), {}, {}});
        QCOMPARE(planSetPdfName(p, {}, QStringLiteral("Client presentation"), QStringLiteral("A-3")),
                 QStringLiteral("Lake Cabin Phase 1 - Client presentation - Rev B - A-3.pdf"));
    }

    // Typed sheet lists: numbers, places and runs.
    void sheetRanges()
    {
        const LayoutSettings s = planSet();  // A-0 .. A-5
        std::vector<int> picked;
        QString error;
        QVERIFY(parseSheetRange(s, QStringLiteral("A-1"), &picked, &error));
        QCOMPARE(picked, std::vector<int>({1}));
        QVERIFY(parseSheetRange(s, QStringLiteral("a-1 to A-3, A-0"), &picked, &error));
        QCOMPARE(picked, std::vector<int>({1, 2, 3, 0}));
        QVERIFY(parseSheetRange(s, QStringLiteral("2-4"), &picked, &error));
        QCOMPARE(picked, std::vector<int>({1, 2, 3}));
        QVERIFY(parseSheetRange(s, QStringLiteral("A-4 - A-2"), &picked, &error));
        QCOMPARE(picked, std::vector<int>({2, 3, 4}));
        QVERIFY(!parseSheetRange(s, QStringLiteral("S-1"), &picked, &error));
        QVERIFY(error.contains(QStringLiteral("S-1")));
        QVERIFY(!parseSheetRange(s, QString(), &picked, &error));
        QCOMPARE(sheetRangeLabel(s, {2}), QStringLiteral("A-2"));
        QCOMPARE(sheetRangeLabel(s, {1, 2, 3}), QStringLiteral("A-1 to A-3"));
        QCOMPARE(sheetRangeLabel(s, {0, 3}), QStringLiteral("2 sheets"));
    }

    // A favourite sheet keeps its views, fitted to other paper and to the floors this house has.
    void favouriteSheets()
    {
        LayoutSettings s = planSet();
        s.sheets[0].views.push_back(view(LayoutViewKind::Text, 10, 5, 4, 2, QStringLiteral("Our standard notes")));
        const FavouriteSheet f = favouriteSheetFromJson(favouriteSheetToJson(makeFavouriteSheet(s, 0, QStringLiteral("My cover"))));
        QCOMPARE(f.name, QStringLiteral("My cover"));
        QCOMPARE(int(f.sheet.views.size()), 3);
        LayoutSettings big = s;
        big.paper = QStringLiteral("archD");
        Project p;
        const LayoutSheet placed = placeFavouriteSheet(f, big, p);
        const LayoutRect a = layoutDrawingArea(s), b = layoutDrawingArea(big);
        QVERIFY(std::abs((placed.views[2].x - b.x) / b.w - (10 - a.x) / a.w) < 1e-9);
        QVERIFY(placed.views[2].w > 4);
        QCOMPARE(placed.views[2].arg, QStringLiteral("Our standard notes"));
        // A plan on a floor this house doesn't have goes to the first floor.
        const FavouriteSheet planFav = makeFavouriteSheet(s, 2, QStringLiteral("Upstairs"));
        QCOMPARE(placeFavouriteSheet(planFav, s, p).views[0].level, Id(0));
    }

    // Laying out again keeps what you changed and follows the plan elsewhere.
    void layOutAgainKeepsChanges()
    {
        LayoutSettings laid = planSet();
        stampLayoutBase(laid);
        QCOMPARE(int(laid.autoBase.sheets.size()), int(laid.sheets.size()));
        QVERIFY(laid.sheets[4].autoKey != laid.sheets[5].autoKey);  // two details sheets

        // You: move the first floor plan and rescale it, rename the elevations sheet,
        // delete the second details sheet, take the back elevation off, add a sheet of your own.
        LayoutSettings mine = laid;
        mine.sheets[1].views[0].x += 2;
        mine.sheets[1].views[0].scale = 3;
        mine.sheets[3].title = QStringLiteral("Outside");
        mine.sheets[3].views.pop_back();
        mine.sheets.erase(mine.sheets.begin() + 5);
        mine.sheets.push_back({QStringLiteral("X-1"), QStringLiteral("My notes"), {view(LayoutViewKind::Text, 1, 1, 4, 2, QStringLiteral("Hi"))}, {}});

        // The plan changes: the elevations move down, the floor plans' frames grow,
        // and there is a third details sheet.
        LayoutSettings fresh = planSet(3);
        fresh.sheets[1].views[0].h = 9;
        fresh.sheets[2].views[0].h = 9;
        fresh.sheets[3].views[0].y = 1;

        LayoutMergeReport r;
        const LayoutSettings out = mergeLayout(mine, fresh, &r);
        // Your move and your scale stay (a frame's place and size go together, so its new height doesn't apply).
        const int first = sheetNumbered(out, QStringLiteral("A-1"));
        QVERIFY(first >= 0);
        QCOMPARE(out.sheets[size_t(first)].views[0].x, laid.sheets[1].views[0].x + 2);
        QCOMPARE(out.sheets[size_t(first)].views[0].scale, 3);
        // The second floor, untouched, follows the plan.
        QCOMPARE(out.sheets[size_t(sheetNumbered(out, QStringLiteral("A-2")))].views[0].h, 9.0);
        // The renamed sheet keeps its name; its front elevation follows the plan; the back stays off.
        const LayoutSheet &elev = out.sheets[size_t(sheetNumbered(out, QStringLiteral("A-3")))];
        QCOMPARE(elev.title, QStringLiteral("Outside"));
        QCOMPARE(int(elev.views.size()), 1);
        QCOMPARE(elev.views[0].y, 1.0);
        // The deleted details sheet stays deleted; the new third one comes in after the first.
        QCOMPARE(r.stayDeleted.size(), 1);
        QCOMPARE(r.added.size(), 1);
        const int d1 = sheetNumbered(out, QStringLiteral("A-4")), d3 = sheetNumbered(out, QStringLiteral("A-6"));
        QVERIFY(d1 >= 0 && d3 == d1 + 1);
        QCOMPARE(sheetNumbered(out, QStringLiteral("A-5")), -1);
        // Your own sheet is still at the end.
        QCOMPARE(out.sheets.back().title, QStringLiteral("My notes"));
        QVERIFY(out.sheets.back().autoKey.isEmpty());
        QCOMPARE(r.ownSheets.size(), 1);
        QVERIFY(r.kept.size() >= 2);
        QVERIFY(r.hasUserChanges());
        // The result is the new base: laying out again straight away changes nothing.
        LayoutMergeReport again;
        QCOMPARE(mergeLayout(out, fresh, &again).sheets, out.sheets);

        // A floor taken out of the plan takes its sheet with it.
        LayoutMergeReport gone;
        const LayoutSettings oneFloor = mergeLayout(laid, planSet(2, false), &gone);
        QCOMPARE(gone.removed.size(), 1);
        QCOMPARE(int(oneFloor.sheets.size()), int(laid.sheets.size()) - 1);
        QVERIFY(!gone.hasUserChanges());

        // Sheets laid out before the base was kept are matched by number.
        LayoutSettings old = planSet();
        old.sheets[1].views[0].scale = 5;
        LayoutMergeReport legacy;
        const LayoutSettings fromOld = mergeLayout(old, planSet(), &legacy);
        QCOMPARE(int(fromOld.sheets.size()), int(old.sheets.size()));
        QCOMPARE(fromOld.sheets[1].views[0].scale, 5);
        QVERIFY(legacy.ownSheets.isEmpty());

        // Saved with the plan.
        const LayoutSettings back = layoutFromJson(layoutToJson(out));
        QCOMPARE(back.autoBase, out.autoBase);
        QCOMPARE(back.sheets, out.sheets);
    }

    // Bookmarks for every sheet, and sheet links that jump to their page.
    void clickablePdf()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("set.pdf"));
        {
            QPdfWriter pdf(path);
            pdf.setResolution(72);
            QPainter painter(&pdf);
            for (int i = 0; i < 3; ++i) {
                if (i > 0)
                    pdf.newPage();
                painter.drawRect(10, 10, 100, 100);
            }
        }
        std::vector<PdfBookmark> marks{{QStringLiteral("A-0  Cover"), 0}, {QStringLiteral("A-1  Floor plan ½"), 1}, {QStringLiteral("S-1  Framing"), 2}};
        std::vector<PdfLink> links{{0, QRectF(20, 20, 40, 12), 2}, {2, QRectF(20, 20, 40, 12), 1}};
        QString error;
        QVERIFY2(addPdfNavigation(path, marks, links, {}, &error), qPrintable(error));
        PdfNavigation nav;
        QVERIFY(readPdfNavigation(path, &nav));
        QCOMPARE(nav.pages, 3);
        QCOMPARE(nav.bookmarks, std::vector<QString>({QStringLiteral("A-0  Cover"), QStringLiteral("A-1  Floor plan ½"), QStringLiteral("S-1  Framing")}));
        QCOMPARE(nav.bookmarkPages, std::vector<int>({0, 1, 2}));
        QCOMPARE(nav.jumps[0], std::vector<int>({2}));
        QCOMPARE(nav.jumps[1], std::vector<int>());
        QCOMPARE(nav.jumps[2], std::vector<int>({1}));
        // Written as an update: the file still starts as it did and ends with a new trailer.
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        QVERIFY(bytes.startsWith("%PDF"));
        QCOMPARE(bytes.count("%%EOF"), 2);
        QVERIFY(bytes.contains("/PageMode /UseOutlines"));
        // A second pass (another update on top) still reads.
        QVERIFY(addPdfNavigation(path, {{QStringLiteral("Only"), 1}}, {}, {}, &error));
        QVERIFY(readPdfNavigation(path, &nav));
        QCOMPARE(nav.bookmarks, std::vector<QString>({QStringLiteral("Only")}));
        QCOMPARE(nav.jumps[0], std::vector<int>({2}));
        QCOMPARE(sheetFromPdfUri(pdfSheetUri(QStringLiteral("A-3 (1 of 2)"))), QStringLiteral("A-3 (1 of 2)"));
    }

    // The client presentation: a welcome sheet, each floor in colour with its room sizes, 3D and the front and back.
    void clientPresentation()
    {
        Project p;
        Room r = p.makeRoom({{0, 0}, {units::feet(12), 0}, {units::feet(12), units::feet(14)}, {0, units::feet(14)}});
        r.name = QStringLiteral("Kitchen");
        p.addRoom(r);
        const LayoutSettings s = clientPresentationLayout(p, planSet());
        QCOMPARE(s.name, clientPresentationName());
        QCOMPARE(int(s.sheets.size()), 3 + int(p.levels().size()));
        QCOMPARE(s.sheets[1].views[0].kind, LayoutViewKind::Plan);
        QCOMPARE(s.sheets[1].views[0].layerSet, QStringLiteral("*client"));
        QCOMPARE(s.sheets[1].views[1].kind, LayoutViewKind::RoomSizes);
        const QString html = roomSizesHtml(p, 0);
        QVERIFY(html.contains(QStringLiteral("Kitchen")));
        QVERIFY(html.contains(QStringLiteral("14' 0\" x 12' 0\"")) || html.contains(QStringLiteral("14'")));
        QVERIFY(html.contains(QStringLiteral("168 sq ft")));
        // Saved beside the plan set.
        p.layout = planSet();
        p.otherLayouts.push_back(s);
        const LayoutSettings back = layoutFromJson(layoutToJson(s));
        QCOMPARE(back.name, s.name);
        QCOMPARE(back.sheets[1].views[1].kind, LayoutViewKind::RoomSizes);
    }

    // The built-in templates differ, and carry the firm's details over.
    void templateGallery()
    {
        const auto all = builtInTemplates();
        QVERIFY(all.size() >= 6);
        LayoutTemplate mine;
        mine.firmName = QStringLiteral("Hewn Builders");
        mine.logo = QByteArray("png");
        for (size_t i = 0; i < all.size(); ++i) {
            const LayoutTemplate t = withFirmDetails(all[i].tmpl, mine);
            QCOMPARE(t.firmName, QStringLiteral("Hewn Builders"));
            QCOMPARE(t.logo, QByteArray("png"));
            for (size_t j = 0; j < i; ++j)
                QVERIFY(!(all[i].tmpl == all[j].tmpl));
        }
    }
};

QTEST_MAIN(TestSheets)
#include "test_sheets.moc"
