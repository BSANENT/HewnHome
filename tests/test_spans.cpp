// Span checks: the span engine against published IRC table values, the sizes
// picked from it, and the checks on whole plans.
#include "foundation.h"
#include "beams.h"
#include "framing.h"
#include "model.h"
#include "planassist.h"
#include "sitehazards.h"
#include "spans.h"
#include "templates.h"
#include "units.h"

#include <QTest>

using namespace hewn;

namespace {
double ft(double f) { return units::feet(f); }
double in(double i) { return units::inches(i); }
// A span in feet and inches, as the tables give it, in inches.
double fi(int f, int i) { return f * 12 + i; }
} // namespace

class TestSpans : public QObject {
    Q_OBJECT
private slots:
    // Published 2021 IRC values, #2 grade: the engine matches them to the inch.
    void floorJoistsMatchTheIrcTable()
    {
        const MemberLoad floor{40, 10, 1.0, 360};  // Table R502.3.1(2)
        struct Row {
            LumberSpecies sp;
            int size;
            double spacing, span;
        };
        const Row rows[] = {
            {LumberSpecies::DouglasFirLarch, 6, 16, fi(9, 9)},   {LumberSpecies::DouglasFirLarch, 8, 16, fi(12, 9)},
            {LumberSpecies::DouglasFirLarch, 10, 16, fi(15, 7)}, {LumberSpecies::DouglasFirLarch, 12, 16, fi(18, 1)},
            {LumberSpecies::DouglasFirLarch, 10, 12, fi(18, 0)}, {LumberSpecies::DouglasFirLarch, 10, 24, fi(12, 9)},
            {LumberSpecies::HemFir, 10, 16, fi(15, 2)},          {LumberSpecies::HemFir, 12, 24, fi(14, 4)},
            {LumberSpecies::SprucePineFir, 10, 16, fi(15, 5)},   {LumberSpecies::SprucePineFir, 8, 12, fi(13, 6)},
            {LumberSpecies::SouthernPine, 10, 19.2, fi(12, 10)}, {LumberSpecies::SouthernPine, 12, 24, fi(13, 6)},
        };
        for (const Row &r : rows) {
            const double got = sawnSpanIn(r.sp, r.size, r.spacing, floor);
            QVERIFY2(std::abs(got - r.span) <= 1.0, qPrintable(QStringLiteral("%1 2x%2 @ %3: %4 vs %5")
                                                                 .arg(lumberSpeciesName(r.sp)).arg(r.size).arg(r.spacing).arg(got).arg(r.span)));
        }
    }
    void raftersAndCeilingJoistsMatchTheIrcTables()
    {
        const LumberSpecies df = LumberSpecies::DouglasFirLarch;
        // R802.4.1(1): 20 psf roof live load, ceiling not attached.
        const MemberLoad live{20, 10, 1.25, 180};
        QVERIFY(std::abs(sawnSpanIn(df, 6, 16, live) - fi(14, 7)) <= 1);
        QVERIFY(std::abs(sawnSpanIn(df, 8, 16, live) - fi(18, 5)) <= 1);
        QVERIFY(std::abs(sawnSpanIn(df, 10, 24, live) - fi(18, 5)) <= 1);
        // R802.4.1(3) and (5): 30 and 50 psf ground snow.
        const MemberLoad snow30{30, 10, 1.15, 180}, snow50{50, 10, 1.15, 180};
        QVERIFY(std::abs(sawnSpanIn(df, 8, 16, snow30) - fi(15, 4)) <= 1);
        QVERIFY(std::abs(sawnSpanIn(df, 12, 24, snow30) - fi(17, 9)) <= 1);
        QVERIFY(std::abs(sawnSpanIn(df, 10, 16, snow50) - fi(15, 3)) <= 1);
        QVERIFY(std::abs(sawnSpanIn(df, 6, 24, snow50) - fi(8, 1)) <= 1);
        // R802.5.1(1): ceiling joists, attic without storage.
        const MemberLoad attic{10, 5, 1.0, 240};
        QVERIFY(std::abs(sawnSpanIn(df, 6, 16, attic) - fi(17, 8)) <= 1);
        QVERIFY(std::abs(sawnSpanIn(df, 8, 24, attic) - fi(19, 1)) <= 1);
    }
    void loadsAndSpeciesFromProjectInfo()
    {
        QCOMPARE(parsePsf(QStringLiteral("30 psf")), 30.0);
        QCOMPARE(parsePsf(QStringLiteral("Pg = 25")), 25.0);
        QVERIFY(std::abs(parsePsf(QStringLiteral("2.4 kPa")) - 50.1) < 0.2);
        QCOMPARE(parseLumberSpecies(QStringLiteral("SPF #2")), LumberSpecies::SprucePineFir);
        QCOMPARE(parseLumberSpecies(QStringLiteral("hem-fir")), LumberSpecies::HemFir);
        QCOMPARE(parseLumberSpecies(QStringLiteral("SYP")), LumberSpecies::SouthernPine);
        QCOMPARE(parseLumberSpecies(QString()), LumberSpecies::DouglasFirLarch);
        Project p;
        p.info.snowLoad = QStringLiteral("50 psf");
        // A 15' rafter needs a 2x10 at 50 psf snow, a 2x8 with only the 20 psf roof live load.
        QCOMPARE(rafterSizeFor(p, ft(15)), QStringLiteral("2x10"));
        p.info.snowLoad.clear();
        QCOMPARE(rafterSizeFor(p, ft(15)), QStringLiteral("2x8"));
        QVERIFY(rafterSizeFor(p, ft(30)).isEmpty());  // nothing sawn reaches
        QCOMPARE(floorJoistSizeFor(p, ft(14)), QStringLiteral("2x10"));
        QCOMPARE(floorJoistSizeFor(p, ft(17)), QStringLiteral("2x12"));
    }
    void headersFollowWhatTheyCarry()
    {
        Project p = buildTemplate(StarterTemplate::TwoStory);
        // Every worked-out header passes its own check.
        for (const SpanCheck &c : spanChecks(p))
            if (c.kind == SpanKind::Header)
                QVERIFY2(c.ok(), qPrintable(c.summary(units::System::Imperial)));
        // A first-floor exterior opening carries more than one on the floor above.
        const Id first = p.levels().front().id, second = p.levels().back().id;
        double lower = 0, upper = 0;
        for (const Opening &o : p.openings()) {
            const Wall *w = p.wall(o.wallId);
            if (!w || w->kind != WallKind::Exterior)
                continue;
            const HeaderLoad h = headerLoad(p, o);
            (w->level == first ? lower : upper) = std::max(w->level == first ? lower : upper, h.total);
            QVERIFY(w->level != second || h.bearing || !h.carries.contains(QStringLiteral("floor")));
        }
        QVERIFY(lower > upper && upper > 0);
        // Pick a header too small for a wide opening: the check flags it and the fix sizes it.
        Opening wide;
        for (const Opening &o : p.openings())
            if (const Wall *w = p.wall(o.wallId); w && w->level == first && headerLoad(p, o).bearing && o.width >= in(48)) {
                wide = o;
                break;
            }
        QVERIFY(wide.id != 0);
        wide.header = QStringLiteral("(2) 2x6");
        p.replaceOpening(wide);
        std::vector<PlanIssue> issues = spanIssues(p);
        QCOMPARE(int(issues.size()), 1);
        QCOMPARE(issues.front().ids.front(), wide.id);
        QVERIFY(issues.front().text.contains(QStringLiteral("(2) 2x6")));
        bool fixed = false;
        for (const PlanIssue &i : checkPlan(p))
            if (i.category == QStringLiteral("Structure") && !i.ids.empty() && i.ids.front() == wide.id && i.fix == IssueFix::Custom)
                fixed = fixPlanIssue(p, i);
        QVERIFY(fixed);
        QVERIFY(spanIssues(p).empty());
        QVERIFY(p.opening(wide.id)->header != QStringLiteral("(2) 2x6"));
    }
    void heavySnowMakesHeadersBigger()
    {
        Project p = buildTemplate(StarterTemplate::Garage);
        const Opening *door = nullptr;
        for (const Opening &o : p.openings())
            if (!door || o.width > door->width)
                door = &o;
        const QString light = autoHeaderFor(p, *door);
        p.info.snowLoad = QStringLiteral("70 psf");
        const QString heavy = autoHeaderFor(p, *door);
        QVERIFY2(light != heavy, qPrintable(light + QStringLiteral(" / ") + heavy));
        QVERIFY(headerLoad(p, *door).total > 70 * 10);
    }
    void floorJoistsOverACrawlspace()
    {
        Project p = buildTemplate(StarterTemplate::Ranch);
        p.foundation.kind = FoundationKind::Crawlspace;
        p.foundation.joist = FloorJoist::TwoBy10;
        auto joists = [&] {
            for (const SpanCheck &c : spanChecks(p))
                if (c.kind == SpanKind::FloorJoists && c.note.contains(QStringLiteral("crawlspace")))
                    return c;
            return SpanCheck{};
        };
        QVERIFY(joists().span > 0);
        QVERIFY(joists().ok());  // the girders are placed for the joists
        // 2x8 at 24" won't reach between the same girders.
        p.foundation.joist = FloorJoist::TwoBy8;
        p.foundation.joistSpacing = in(24);
        p.foundation.customSupports = true;  // keep the girders where they were
        p.foundation.beams = foundationPlan(p).beams;
        QVERIFY(!joists().ok());
        bool flagged = false;
        for (const PlanIssue &i : spanIssues(p))
            flagged = flagged || i.text.contains(QStringLiteral("2x8"));
        QVERIFY(flagged);
    }
    void floorBeamsInTheSpanList()
    {
        Project p = buildTemplate(StarterTemplate::TwoStory);
        QVERIFY(!p.floorBeams.empty());
        int beams = 0;
        for (const SpanCheck &c : spanChecks(p))
            if (c.kind == SpanKind::Girder && c.id == p.floorBeams.front().id) {
                ++beams;
                QVERIFY(c.checked && c.allowed > 0 && c.span > 0);
                QVERIFY2(c.ok(), qPrintable(c.summary(units::System::Imperial)));
            }
        QCOMPARE(beams, 1);
        // The floor joists now span to the beam, and pass for the framing lumber.
        for (const SpanCheck &c : spanChecks(p, p.levels().front().id))
            if (c.kind == SpanKind::FloorJoists)
                QVERIFY2(c.ok(), qPrintable(c.summary(units::System::Imperial)));
    }
    void raftersSizedForTheSnow()
    {
        Project p = buildTemplate(StarterTemplate::Adu);
        p.roof.framing = RoofFraming::Rafters;
        const QString before = overheadFraming(p, p.levels().back().id).text;
        p.info.snowLoad = QStringLiteral("70 psf");
        const QString after = overheadFraming(p, p.levels().back().id).text;
        QVERIFY2(before != after, qPrintable(before));
        for (const SpanCheck &c : spanChecks(p))
            if (c.kind == SpanKind::Rafters || c.kind == SpanKind::CeilingJoists)
                QVERIFY2(c.ok(), qPrintable(c.summary(units::System::Imperial)));
    }
    // ---- Design loads by address.
    void geocodeAndSeismicReplies()
    {
        const QByteArray census = R"({"result":{"input":{},"addressMatches":[{"matchedAddress":"1437 BANNOCK ST, DENVER, CO, 80202",
            "coordinates":{"x":-104.99,"y":39.74},"addressComponents":{"state":"CO","city":"DENVER","zip":"80202"}}]}})";
        const GeoMatch g = parseCensusGeocode(census);
        QVERIFY(g.ok);
        QCOMPARE(g.state, QStringLiteral("CO"));
        QVERIFY(std::abs(g.lat - 39.74) < 1e-9 && std::abs(g.lon + 104.99) < 1e-9);
        QVERIFY(!parseCensusGeocode(R"({"result":{"addressMatches":[]}})").ok);
        const QByteArray usgs = R"({"request":{"date":"x"},"response":{"data":{"pgam":0.2,"ss":0.212,"s1":0.06,"sms":0.339,"sm1":0.144,
            "sds":0.226,"sd1":0.096,"sdc":"B"}}})";
        const SeismicResult r = parseUsgsSeismic(usgs);
        QVERIFY(r.ok);
        QCOMPARE(r.sds, 0.226);
        QCOMPARE(ircSeismicCategory(r.sds), QStringLiteral("B"));
        QCOMPARE(ircSeismicCategory(0.6), QStringLiteral("D0"));
        QCOMPARE(ircSeismicCategory(1.4), QStringLiteral("E"));
        QVERIFY(usgsSeismicUrl(39.74, -104.99).toString().contains(QStringLiteral("siteClass=D")));
    }
    void suggestionsFillProjectInfo()
    {
        GeoMatch g;
        g.ok = true, g.state = QStringLiteral("CO");
        SeismicResult r;
        r.ok = true, r.sds = 0.226;
        const auto s = suggestDesignLoads(g, r);
        QCOMPARE(int(s.size()), 4);
        Project p;
        applyLoadSuggestions(p, s);
        QCOMPARE(p.info.seismicCategory, QStringLiteral("B"));
        QCOMPARE(p.info.snowLoad, QStringLiteral("30 psf"));
        QCOMPARE(p.info.windSpeed, QStringLiteral("110 mph"));
        QCOMPARE(p.info.climateZone, QStringLiteral("5B"));
        QCOMPARE(designLoads(p).groundSnow, 30.0);  // and the span checks read it
        // Every state and DC is there.
        for (const char *a : {"AL", "AK", "AZ", "CA", "DC", "FL", "ME", "TX", "WY"})
            QVERIFY(stateDesignValues(QString::fromLatin1(a)));
        QVERIFY(!stateDesignValues(QStringLiteral("ZZ")));
        p.info.address = QStringLiteral("12 Elm St");
        p.info.cityStateZip = QStringLiteral("Golden, CO 80401");
        QCOMPARE(siteAddressLine(p), QStringLiteral("12 Elm St, Golden, CO 80401"));
    }
};

QTEST_MAIN(TestSpans)
#include "test_spans.moc"
