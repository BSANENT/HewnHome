// The builder's tools: energy code check, bid package, change orders and the
// job folder, on the starter templates.
#include "bid.h"
#include "changeorder.h"
#include "energy.h"
#include "jobfolder.h"
#include "serialization.h"
#include "templates.h"
#include "validate.h"

#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>

using namespace hewn;

namespace {

const EnergyAssembly *assembly(const EnergyReport &r, const QString &startsWith)
{
    for (const EnergyAssembly &a : r.assemblies)
        if (a.name.startsWith(startsWith))
            return &a;
    return nullptr;
}

Id firstExteriorWall(const Project &p)
{
    for (const Wall &w : p.walls())
        if (w.kind == WallKind::Exterior && w.length() > units::feet(10))
            return w.id;
    return 0;
}

} // namespace

class TestContractor : public QObject {
    Q_OBJECT
private slots:
    void climateZones()
    {
        Project p;
        QCOMPARE(energyClimateZone(p), 5);
        bool marine = true;
        p.info.climateZone = QStringLiteral("5A");
        QCOMPARE(energyClimateZone(p, &marine), 5);
        QVERIFY(!marine);
        p.info.climateZone = QStringLiteral("Zone 4C (marine)");
        QCOMPARE(energyClimateZone(p, &marine), 4);
        QVERIFY(marine);
        p.contract.energy.climateZone = 2;
        QCOMPARE(energyClimateZone(p, &marine), 2);
        QVERIFY(!marine);
        // 2021 IECC Table R402.1.2.
        QCOMPARE(codeUFactors(5).frameWall, 0.045);
        QCOMPARE(codeUFactors(3).frameWall, 0.060);
        QCOMPARE(codeUFactors(4, true).floor, codeUFactors(5).floor);
        QCOMPARE(codeUFactors(2).fenestration, 0.40);
        QCOMPARE(codeRValues(5).ceiling, QStringLiteral("R-60"));
    }

    void assemblyUFactors()
    {
        // ASHRAE puts a 2x6 R-21 wall near U-0.057 and a 2x4 R-13 near U-0.082.
        QVERIFY(std::abs(frameWallU(21, 0, 5.5) - 0.057) < 0.005);
        QVERIFY(std::abs(frameWallU(13, 0, 3.5) - 0.082) < 0.008);
        // Continuous insulation is what gets a 2x6 wall to zone 5.
        QVERIFY(frameWallU(21, 0, 5.5) > codeUFactors(5).frameWall);
        QVERIFY(frameWallU(20, 5, 5.5) <= codeUFactors(5).frameWall + 0.002);
        QVERIFY(ceilingU(49) < codeUFactors(5).ceiling);
        QVERIFY(ceilingU(60) < ceilingU(49));
        QVERIFY(framedFloorU(30) <= codeUFactors(5).floor + 0.001);
        QVERIFY(belowGradeWallU(15) <= codeUFactors(5).basementWall + 0.001);
    }

    void energyOnTemplates_data()
    {
        QTest::addColumn<int>("kind");
        for (const TemplateInfo &t : starterTemplates())
            QTest::newRow(qPrintable(t.name)) << int(t.kind);
    }
    void energyOnTemplates()
    {
        QFETCH(int, kind);
        Project p = buildTemplate(StarterTemplate(kind));
        const EnergyReport r = energyReport(p);
        if (StarterTemplate(kind) == StarterTemplate::Garage) {
            QVERIFY2(!assembly(r, QStringLiteral("Walls")), "a detached garage has no heated walls");
            return;
        }
        QVERIFY(r.conditionedArea > 300);
        const EnergyAssembly *walls = assembly(r, QStringLiteral("Walls"));
        const EnergyAssembly *ceiling = assembly(r, QStringLiteral("Ceiling"));
        const EnergyAssembly *windows = assembly(r, QStringLiteral("Windows"));
        QVERIFY(walls && ceiling && windows);
        QVERIFY(walls->area > 200);
        QVERIFY(windows->area > 10);
        QVERIFY(r.windowToWall() > 0.03 && r.windowToWall() < 0.4);
        // The ceiling is the top of the heated rooms: about the footprint, never more than all of it.
        QVERIFY(ceiling->area <= r.conditionedArea + 1);
        if (StarterTemplate(kind) == StarterTemplate::TwoStory)
            QVERIFY2(ceiling->area < r.conditionedArea * 0.8, "a two-storey house counted its first floor ceiling as attic");
        QVERIFY(std::isfinite(r.ua) && r.ua > 0 && r.codeUA > 0);

        // Better insulation always lowers the UA, and enough of it passes.
        Project better = p;
        better.contract.energy.wallContinuousR = 10;
        better.contract.energy.ceilingR = 60;
        better.contract.energy.windowU = 0.25;
        const EnergyReport rb = energyReport(better);
        QVERIFY(rb.ua < r.ua);
        QVERIFY2(rb.passesUA(), qPrintable(QStringLiteral("UA %1 vs code %2").arg(rb.ua).arg(rb.codeUA)));
        // A failing house gets suggestions, and each one passes.
        if (!r.passesUA()) {
            const QStringList fixes = energySuggestions(p);
            QVERIFY(!fixes.isEmpty());
            QVERIFY(energyReportHtml(p, r).contains(fixes.front().toHtmlEscaped()));
        }
        QVERIFY(energySuggestions(better).isEmpty());
        // Poor windows fail.
        Project worse = p;
        worse.contract.energy.windowU = 0.9;
        QVERIFY(!energyReport(worse).passes());

        QVERIFY(energyReportHtml(p, r).contains(QStringLiteral("Total")));
        QVERIFY(energyReportCsv(r).count(QLatin1Char('\n')) >= int(r.assemblies.size()) + 2);
    }

    void energyMandatoryItems()
    {
        Project p = buildTemplate(StarterTemplate::Ranch);
        p.foundation.kind = FoundationKind::Slab;
        p.contract.energy.climateZone = 6;
        p.contract.energy.slabEdgeR = 5;
        EnergyReport r = energyReport(p);
        QVERIFY(!r.passes());
        QVERIFY(r.requirements.filter(QStringLiteral("Fails: Slab")).size() == 1);
        p.contract.energy.slabEdgeR = 10;
        p.contract.energy.slabEdgeDepth = units::feet(4);
        r = energyReport(p);
        QVERIFY(r.requirements.filter(QStringLiteral("Fails: Slab")).isEmpty());
        p.contract.energy.ach50 = 4;
        QVERIFY(!energyReport(p).requirements.filter(QStringLiteral("Fails: Blower")).isEmpty());
        // Crawlspace: the floor is part of the envelope.
        p.foundation.kind = FoundationKind::Crawlspace;
        QVERIFY(assembly(energyReport(p), QStringLiteral("Floor over crawlspace")));
        p.contract.energy.crawlWallR = 15;
        r = energyReport(p);
        QVERIFY(!assembly(r, QStringLiteral("Floor over crawlspace")));
        QVERIFY(assembly(r, QStringLiteral("Crawlspace walls")));
        // Basement walls.
        p.foundation.kind = FoundationKind::Basement;
        QVERIFY(assembly(energyReport(p), QStringLiteral("Basement walls")));
        // A window's own U-factor counts.
        Project q = buildTemplate(StarterTemplate::Ranch);
        const double before = energyReport(q).ua;
        for (const Opening &o : q.openings())
            if (o.kind == OpeningKind::Window)
                q.contract.energy.openingU[o.id] = 0.6;
        QVERIFY(energyReport(q).ua > before);
    }

    void contractDataRoundTrip()
    {
        Project p = buildTemplate(StarterTemplate::Ranch);
        EnergySettings &e = p.contract.energy;
        e.climateZone = 4;
        e.marine = true;
        e.wallContinuousR = 7.5;
        e.openingU[p.openings().front().id] = 0.27;
        e.ach50 = 2.5;
        p.contract.bid.laborRate = 72;
        p.contract.bid.scope = QStringLiteral("Build it, \"carefully\"");
        p.contract.bid.draws = {{QStringLiteral("Start"), 30}, {QStringLiteral("End"), 70}};
        setContractBaseline(p, QStringLiteral("Contract plan"), QDate(2026, 12, 1), 412000);
        p.contract.baseline.changeOrders.push_back({1, QStringLiteral("2026-12-05"), QStringLiteral("Bigger window"), 840});
        JobEntry permit = makeJobEntry(JobEntryKind::Permit, QStringLiteral("Building permit"), QDate(2026, 11, 20));
        permit.number = QStringLiteral("BP-2026-0042");
        permit.expires = QStringLiteral("2027-05-20");
        p.contract.job.push_back(permit);
        p.contract.job.push_back(makeJobEntry(JobEntryKind::Note, QStringLiteral("Owner wants a wider hall")));

        Project loaded;
        QVERIFY(fromJson(toJson(p), loaded));
        QVERIFY(loaded.contract == p.contract);
        QCOMPARE(QJsonDocument(toJson(loaded)).toJson(), QJsonDocument(toJson(p)).toJson());
        // The baseline does not hold a baseline of its own.
        Project base;
        QVERIFY(contractBaseline(loaded, base));
        QVERIFY(base.contract.baseline.empty());
        QCOMPARE(base.walls().size(), p.walls().size());
        QVERIFY(validateProject(base).isEmpty());
    }

    void bidPackageAddsUp_data() { energyOnTemplates_data(); }
    void bidPackageAddsUp()
    {
        QFETCH(int, kind);
        Project p = buildTemplate(StarterTemplate(kind));
        p.info.owner = QStringLiteral("Pat & Sam Rivera");
        const BidPackage b = bidPackage(p, QDate(2026, 12, 13));
        QVERIFY(b.price > 10000);
        QCOMPARE(b.price, b.estimate.total);
        double trades = 0, payments = 0, percent = 0;
        for (const BidTrade &t : b.trades)
            trades += t.price;
        for (const BidPayment &pay : b.payments) {
            payments += pay.amount;
            percent += pay.percent;
        }
        QVERIFY(std::abs(trades - b.price) < 1);
        QVERIFY(std::abs(payments - b.price) < 1);
        QVERIFY(std::abs(percent - 100) < 1e-6);
        QVERIFY(b.laborHours > 10);
        QCOMPARE(b.validUntil, QDate(2027, 1, 12));
        QVERIFY(!b.scope.isEmpty());
        const QString html = proposalHtml(p, b);
        QVERIFY(html.contains(QStringLiteral("Pat &amp; Sam Rivera")));
        QVERIFY(html.contains(formatMoney(b.price)));
        QVERIFY(bidCsv(b).count(QLatin1Char('\n')) > int(b.estimate.lines.size()));
    }

    void scopeDescribesTheHouse()
    {
        const QString s = describeScope(buildTemplate(StarterTemplate::Ranch));
        QVERIFY2(s.contains(QStringLiteral("3 bedrooms")), qPrintable(s));
        QVERIFY2(s.contains(QStringLiteral("2 baths")), qPrintable(s));
        const QString two = describeScope(buildTemplate(StarterTemplate::TwoStory));
        QVERIFY2(two.contains(QStringLiteral("two-story")), qPrintable(two));
        QVERIFY2(two.contains(QStringLiteral("2.5 baths")), qPrintable(two));
    }

    void changeOrders()
    {
        const Project before = buildTemplate(StarterTemplate::Ranch);
        QVERIFY(compareProjects(before, before).empty());
        QCOMPARE(compareProjects(before, before).total, 0.0);

        // Add a window: it shows up in words and costs money.
        Project after = before;
        Opening o = after.makeOpening(firstExteriorWall(after), OpeningKind::Window, units::feet(5));
        o.width = units::inches(36);
        o.height = units::inches(48);
        o.sill = units::inches(36);
        after.addOpening(o);
        QVERIFY(validateProject(after).isEmpty());
        ChangeOrder co = compareProjects(before, after);
        QVERIFY2(co.changes.filter(QStringLiteral("Added a")).size() == 1, qPrintable(co.changes.join(QStringLiteral("; "))));
        QVERIFY(co.total > 0);
        QVERIFY(!co.lines.empty());
        QVERIFY(std::abs(co.total - (co.material + co.labor + co.allowances + co.tax + co.overheadProfit)) < 0.01);
        // The other way is a credit of the same size.
        const ChangeOrder back = compareProjects(after, before);
        QVERIFY(back.total < 0);
        QVERIFY(std::abs(back.total + co.total) < 0.5);
        QVERIFY(back.changes.filter(QStringLiteral("Removed")).size() == 1);

        // A bigger room: the change is described and priced.
        Project bigger = before;
        Room r = bigger.rooms().front();
        for (Vec2 &v : r.boundary)
            v = v * 1.1;
        bigger.replaceRoom(r);
        QVERIFY(compareProjects(before, bigger).changes.filter(QStringLiteral("Changed the")).size() == 1);

        // Against the contract plan.
        Project job = before;
        setContractBaseline(job, QStringLiteral("Contract"), QDate(2026, 12, 1), 400000);
        job.addOpening(o);
        Project base;
        QVERIFY(contractBaseline(job, base));
        const ChangeOrder c2 = compareProjects(base, job);
        QVERIFY(std::abs(c2.total - co.total) < 0.5);
        const QString html = changeOrderHtml(job, c2, 1, QStringLiteral("Owner asked for a window"), QDate(2026, 12, 13));
        QVERIFY(html.contains(QStringLiteral("Change order 1")));
        QVERIFY(html.contains(formatMoney(400000 + c2.total)));
        QVERIFY(changeOrderCsv(c2).contains(QStringLiteral("Total")));
    }

    void jobFolder()
    {
        QTemporaryDir dir;
        const QString plan = dir.filePath(QStringLiteral("Rivera house.hewn"));
        QCOMPARE(jobFilesDir(plan), dir.filePath(QStringLiteral("Rivera house job files")));
        QString error;
        QVERIFY(addJobFile(QString(), plan, &error).isEmpty());
        QVERIFY(!error.isEmpty());

        const QString photo = dir.filePath(QStringLiteral("footing.png"));
        QImage img(40, 30, QImage::Format_RGB32);
        img.fill(Qt::darkGreen);
        QVERIFY(img.save(photo));
        const QString first = addJobFile(plan, photo, &error);
        QCOMPARE(first, QStringLiteral("footing.png"));
        const QString second = addJobFile(plan, photo, &error);
        QCOMPARE(second, QStringLiteral("footing (2).png"));
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("Rivera house job files/footing (2).png"))));

        Project p = buildTemplate(StarterTemplate::Ranch);
        JobEntry e = makeJobEntry(JobEntryKind::Photo, QStringLiteral("Footing forms"), QDate(2026, 12, 2));
        e.file = first;
        p.contract.job.push_back(e);
        JobEntry permit = makeJobEntry(JobEntryKind::Permit, QStringLiteral("Building permit"), QDate(2026, 6, 1));
        permit.number = QStringLiteral("BP-1");
        permit.expires = QStringLiteral("2026-12-20");
        p.contract.job.push_back(permit);
        JobEntry insp = makeJobEntry(JobEntryKind::Inspection, QStringLiteral("Footing"), QDate(2026, 12, 3));
        insp.result = QStringLiteral("Failed");
        p.contract.job.push_back(insp);
        QCOMPARE(jobEntriesByDate(p).front().title, QStringLiteral("Footing"));
        const QStringList todo = jobAttention(p, QDate(2026, 12, 13));
        QCOMPARE(todo.size(), 2);
        QVERIFY(todo.filter(QStringLiteral("BP-1")).size() == 1);
        QVERIFY(todo.filter(QStringLiteral("re-inspect")).size() == 1);
        QCOMPARE(jobFilePath(plan, e), dir.filePath(QStringLiteral("Rivera house job files/footing.png")));
        const QString html = jobLogHtml(p, plan);
        QVERIFY(html.contains(QStringLiteral("<img")));
        QVERIFY(html.contains(QStringLiteral("Footing forms")));
    }
};

QTEST_MAIN(TestContractor)
#include "test_contractor.moc"
