// The deck builder: structure sized from the IRC deck tables, stairs, guards,
// the materials list, saving, the 3D model and its framing plan sheet.
#include "costs.h"
#include "deckplan.h"
#include "decks.h"
#include "materials.h"
#include "mesh.h"
#include "model.h"
#include "planset.h"
#include "serialization.h"
#include "terrain.h"
#include "units.h"

#include <QtTest>

using namespace hewn;

namespace {

double ft(double f) { return units::feet(f); }

void addBox(Project &p, Id level, double x0, double y0, double x1, double y1)
{
    const Polygon outline{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    for (size_t i = 0; i < outline.size(); ++i) {
        Wall w = p.makeWall(outline[i], outline[(i + 1) % outline.size()]);
        w.level = level;
        p.addWall(w);
    }
    Room r = p.makeRoom(outline, QStringLiteral("Living"));
    r.level = level;
    p.addRoom(r);
}

// A 40' x 28' house on a crawlspace with a 20' x 12' deck off the back.
Project deckHouse(double depth = 12)
{
    Project p;
    addBox(p, p.levels().front().id, 0, 0, ft(40), ft(28));
    p.foundation.kind = FoundationKind::Crawlspace;
    Deck d = p.makeDeck({{ft(8), ft(28)}, {ft(28), ft(28)}, {ft(28), ft(28 + depth)}, {ft(8), ft(28 + depth)}});
    p.addDeck(d);
    return p;
}

// The same house with a walkout to the back, so the deck stands high.
Project highDeck()
{
    Project p = deckHouse();
    p.foundation.kind = FoundationKind::Basement;
    p.foundation.walkout = Walkout::Back;
    Deck d = p.decks().front();
    d.railing = true;
    p.replaceDeck(d);
    return p;
}

double quantity(const std::vector<MaterialLine> &lines, const QString &start)
{
    double q = 0;
    for (const MaterialLine &l : lines)
        if (l.item.startsWith(start))
            q += l.quantity;
    return q;
}

} // namespace

class TestDecks : public QObject {
    Q_OBJECT
private slots:
    void sizesFromTheTables()
    {
        const Project p = highDeck();
        const DeckPlan plan = deckPlan(p, p.decks().front());
        QVERIFY(plan.valid);
        QVERIFY(plan.ledgered);
        QVERIFY(!plan.flushBeam);
        // 12' out: 2x8 at 16" spans 11' 10", so one beam row with a cantilever.
        QCOMPARE(plan.joistSize, QStringLiteral("2x8"));
        QCOMPARE(plan.beams.size(), size_t(1));
        QVERIFY(plan.span <= plan.allowedSpan);
        QVERIFY(plan.cantilever > 0 && plan.cantilever <= plan.maxCantilever + 1);
        QVERIFY(plan.beamSpan <= plan.allowedBeamSpan + 1);
        QVERIFY(plan.posts.size() >= 3);
        QCOMPARE(plan.posts.size(), plan.postBottoms.size());
        // On the walkout side the posts are tall and the footings go below frost.
        QVERIFY(plan.tallestPost > ft(5));
        QVERIFY(plan.footingDepth >= p.foundation.frostDepth - 1);
        QVERIFY(plan.footingDiameter >= units::inches(12));
        QVERIFY(plan.ledgerFasteners > 10);
        QVERIFY(plan.problems.isEmpty());
        QVERIFY(!plan.guards.empty());
    }

    void deeperDecksGetMoreBeams()
    {
        Project p = deckHouse(20);
        p.foundation.kind = FoundationKind::Basement;
        p.foundation.walkout = Walkout::Back;
        Deck d = p.decks().front();
        d.joists = DeckLumber::TwoBy8;
        p.replaceDeck(d);
        const DeckPlan plan = deckPlan(p, p.decks().front());
        QCOMPARE(plan.joistSize, QStringLiteral("2x8"));
        QVERIFY(plan.beams.size() >= 2);
        QVERIFY(plan.span <= plan.allowedSpan + 1);
        // Auto would rather span it with a deeper joist.
        d.joists = DeckLumber::Auto;
        p.replaceDeck(d);
        QVERIFY(deckPlan(p, p.decks().front()).joistDepth > units::inches(7.25));
    }

    void choicesAreChecked()
    {
        Project p = highDeck();
        Deck d = p.decks().front();
        d.joists = DeckLumber::TwoBy6;
        d.joistSpacing = units::inches(24);
        d.boards = DeckBoards::Composite;
        p.replaceDeck(d);
        DeckPlan plan = deckPlan(p, p.decks().front());
        // A 2x6 picked by hand: the plan adds beam rows to keep it in its span.
        QVERIFY(plan.beams.size() >= 2);
        QVERIFY(plan.problems.join(' ').contains(QStringLiteral("Composite")));
        d.railing = false;
        d.boards = DeckBoards::Wood;
        d.joistSpacing = units::inches(16);
        p.replaceDeck(d);
        plan = deckPlan(p, p.decks().front());
        QVERIFY(plan.guards.empty());
        QVERIFY(plan.problems.join(' ').contains(QStringLiteral("guards")));
        d.freestanding = true;
        d.railing = true;
        p.replaceDeck(d);
        plan = deckPlan(p, p.decks().front());
        QVERIFY(!plan.ledgered);
        QVERIFY(plan.ledger.empty());
        QVERIFY(plan.beams.size() >= 2);  // one along the house too
    }

    void lowDecksGoFlush()
    {
        const Project p = deckHouse();
        const DeckPlan plan = deckPlan(p, p.decks().front());
        QVERIFY(plan.flushBeam);
        QCOMPARE(plan.cantilever, 0.0);
        QVERIFY(plan.beamBottom > plan.joistBottom - plan.beamDepth);
        // A deck by a slab floor is too low to frame at all.
        Project slab = deckHouse();
        slab.foundation.kind = FoundationKind::Slab;
        QVERIFY(!deckPlan(slab, slab.decks().front()).problems.isEmpty());
    }

    void yardDecksUseTheirHeight()
    {
        Project p = deckHouse();
        Deck d = p.decks().front();
        for (Vec2 &v : d.boundary)
            v.y += ft(30);  // out in the yard
        d.height = ft(4);
        p.replaceDeck(d);
        QVERIFY(!deckAgainstHouse(p, p.decks().front()));
        const DeckPlan plan = deckPlan(p, p.decks().front());
        QVERIFY(!plan.ledgered);
        QVERIFY(std::abs(plan.highest - ft(4)) < 1);
    }

    void stairs()
    {
        Project p = highDeck();
        Deck d = p.decks().front();
        const DeckStair s = suggestDeckStair(p, d);
        QVERIFY(s.edge >= 0);
        QVERIFY(!deckEdgeAgainstHouse(p, d, size_t(s.edge)));
        d.stairs.push_back(s);
        p.replaceDeck(d);
        const DeckPlan plan = deckPlan(p, p.decks().front());
        QCOMPARE(plan.stairs.size(), size_t(1));
        const DeckStairPlan &sp = plan.stairs.front();
        QVERIFY(sp.riser <= units::inches(7.75) + 0.1);
        QVERIFY(std::abs(sp.riser * sp.risers - sp.rise) < 1);
        QCOMPARE(sp.tread, units::inches(10.5));
        QVERIFY(sp.handrail);
        QVERIFY(sp.guards);
        QVERIFY(sp.stringers >= 3);
        // The guard on that side stops for the stair.
        double guarded = 0;
        for (const DeckLine &g : plan.guards)
            guarded += distance(g.a, g.b);
        QVERIFY(guarded < ft(20 + 12 + 12) - sp.width + 10);
    }

    void materials()
    {
        Project p = highDeck();
        Deck d = p.decks().front();
        d.stairs.push_back(suggestDeckStair(p, d));
        p.replaceDeck(d);
        const DeckPlan plan = deckPlan(p, p.decks().front());
        const auto lines = materialsList(p);
        QCOMPARE(int(quantity(lines, QStringLiteral("2x8 joist hangers"))), int(plan.joists.size()));
        QCOMPARE(int(quantity(lines, QStringLiteral("Post bases"))), int(plan.posts.size()));
        QCOMPARE(int(quantity(lines, QStringLiteral("Concrete footings"))), int(plan.posts.size()));
        QCOMPARE(int(quantity(lines, QStringLiteral("1/2\" ledger lag"))), plan.ledgerFasteners);
        QCOMPARE(int(quantity(lines, QStringLiteral("Lateral load connectors"))), 2);
        QVERIFY(quantity(lines, QStringLiteral("2x12 x")) >= plan.stairs.front().stringers);
        QVERIFY(quantity(lines, QStringLiteral("Handrail")) >= 1);
        QVERIFY(quantity(lines, QStringLiteral("2x2 x 36\" balusters")) > 50);
        // Composite boards and cable rail swap their lines.
        d = p.decks().front();
        d.boards = DeckBoards::Composite;
        d.rail = DeckRail::Cable;
        p.replaceDeck(d);
        const auto other = materialsList(p);
        QVERIFY(quantity(other, QStringLiteral("Composite deck boards")) > 0);
        QCOMPARE(quantity(other, QStringLiteral("5/4x6 x 16' deck boards")), 0.0);
        QVERIFY(quantity(other, QStringLiteral("Stainless cable")) > 0);
        QCOMPARE(quantity(other, QStringLiteral("2x2 x 36\" balusters")), 0.0);
        // Every deck line has a typical price.
        for (const auto *list : {&lines, &other})
            for (const MaterialLine &l : *list)
                if (l.category == QLatin1String("Decks and porches"))
                    QVERIFY2(typicalUnitPrice(l) > 0, qPrintable(l.item));
    }

    void savesAndLoads()
    {
        Project p = highDeck();
        Deck d = p.decks().front();
        d.joists = DeckLumber::TwoBy10;
        d.joistSpacing = units::inches(12);
        d.beam = DeckBeam::Three2x10;
        d.post = DeckPost::FourByFour;
        d.boards = DeckBoards::Composite;
        d.rail = DeckRail::Aluminum;
        d.freestanding = true;
        d.stairs.push_back({2, ft(6), ft(4)});
        p.replaceDeck(d);
        Project back;
        QVERIFY(fromJson(toJson(p), back, nullptr));
        const Deck &e = back.decks().front();
        QCOMPARE(e.joists, d.joists);
        QCOMPARE(e.joistSpacing, d.joistSpacing);
        QCOMPARE(e.beam, d.beam);
        QCOMPARE(e.post, d.post);
        QCOMPARE(e.boards, d.boards);
        QCOMPARE(e.rail, d.rail);
        QCOMPARE(e.freestanding, true);
        QCOMPARE(e.stairs.size(), size_t(1));
        QVERIFY(e.stairs.front() == d.stairs.front());
    }

    void meshAndSheet()
    {
        Project p = highDeck();
        Deck d = p.decks().front();
        d.stairs.push_back(suggestDeckStair(p, d));
        p.replaceDeck(d);
        MeshOptions o;
        o.furniture = false;
        const Mesh full = buildMesh(p, 0, o);
        size_t railing = 0, deck = 0;
        for (const Triangle &t : full.triangles) {
            railing += t.surface == Surface::Railing;
            deck += t.surface == Surface::Deck;
        }
        QVERIFY(railing > 100);
        QVERIFY(deck > 20);
        o.framing = true;
        const Mesh framing = buildMesh(p, 0, o);
        QVERIFY(framing.triangles.size() > 0);

        QCOMPARE(framedDecks(p).size(), size_t(1));
        bool listed = false;
        for (const NumberedSheet &n : numberedSheets(p))
            listed |= n.sheet.kind == SheetKind::DeckFraming && n.number.startsWith(QLatin1String("S-"));
        QVERIFY(listed);
        Project none;
        addBox(none, none.levels().front().id, 0, 0, ft(30), ft(20));
        for (const NumberedSheet &n : numberedSheets(none))
            QVERIFY(n.sheet.kind != SheetKind::DeckFraming);
    }
};

QTEST_GUILESS_MAIN(TestDecks)
#include "test_decks.moc"
