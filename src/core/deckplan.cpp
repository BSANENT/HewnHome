#include "deckplan.h"

#include "decks.h"
#include "foundation.h"
#include "materials.h"
#include "mesh.h"
#include "terrain.h"
#include "units.h"

#include <QObject>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace hewn {

namespace {

constexpr double kIn = 25.4;
constexpr double kFt = 304.8;
constexpr double kBoardThickness = 25.4;  // 5/4 decking, 1"
constexpr double kStepDown = 25.4;        // the deck an inch below the floor inside
constexpr double kMaxRiser = 196.85;      // 7 3/4" (R311.7.5.1)
constexpr double kTreadRun = 266.7;       // 10 1/2": two 5/4x6 boards with a nosing

// IRC 2021 Table R507.6, southern pine, at 12", 16" and 24" on centre (feet).
struct JoistRow {
    DeckLumber size;
    const char *name;
    double depth;        // inches
    double span[3];      // feet
    double cantilever;   // feet, most past the beam
};
const JoistRow kJoists[] = {
    {DeckLumber::TwoBy6, "2x6", 5.5, {9.917, 9.0, 7.583}, 1.0},
    {DeckLumber::TwoBy8, "2x8", 7.25, {13.083, 11.833, 9.667}, 1.5},
    {DeckLumber::TwoBy10, "2x10", 9.25, {16.167, 14.0, 11.417}, 2.0},
    {DeckLumber::TwoBy12, "2x12", 11.25, {18.0, 16.5, 13.5}, 2.5},
};

// IRC 2021 Table R507.5, southern pine beams: allowed span (feet) for an effective
// joist span of 6' to 18' in 2' steps.
struct BeamRow {
    DeckBeam size;
    const char *key, *name, *board;
    int plies;
    double depth;  // inches
    double span[7];
};
const BeamRow kBeams[] = {
    {DeckBeam::Two2x8, "2-2x8", "(2) 2x8", "2x8", 2, 7.25, {8.75, 7.583, 6.75, 6.167, 5.75, 5.333, 5.0}},
    {DeckBeam::Two2x10, "2-2x10", "(2) 2x10", "2x10", 2, 9.25, {10.333, 9.0, 8.0, 7.333, 6.75, 6.333, 6.0}},
    {DeckBeam::Two2x12, "2-2x12", "(2) 2x12", "2x12", 2, 11.25, {12.167, 10.583, 9.417, 8.583, 8.0, 7.5, 7.0}},
    {DeckBeam::Three2x8, "3-2x8", "(3) 2x8", "2x8", 3, 7.25, {10.917, 9.5, 8.5, 7.75, 7.167, 6.667, 6.333}},
    {DeckBeam::Three2x10, "3-2x10", "(3) 2x10", "2x10", 3, 9.25, {12.917, 11.167, 10.0, 9.167, 8.5, 7.917, 7.5}},
    {DeckBeam::Three2x12, "3-2x12", "(3) 2x12", "2x12", 3, 11.25, {15.25, 13.25, 11.833, 10.75, 10.0, 9.333, 8.833}},
};

const JoistRow &joistRow(DeckLumber l)
{
    for (const JoistRow &r : kJoists)
        if (r.size == l)
            return r;
    return kJoists[1];
}

const BeamRow &beamRow(DeckBeam b)
{
    for (const BeamRow &r : kBeams)
        if (r.size == b)
            return r;
    return kBeams[1];
}

double allowedJoistSpan(const JoistRow &r, double spacing)
{
    const double in = spacing / kIn;
    double ft;
    if (in <= 12)
        ft = r.span[0];
    else if (in <= 16)
        ft = r.span[0] + (r.span[1] - r.span[0]) * (in - 12) / 4;
    else
        ft = r.span[1] + (r.span[2] - r.span[1]) * std::min(1.0, (in - 16) / 8);
    return ft * kFt;
}

double allowedBeamSpan(const BeamRow &r, double effectiveJoistSpan)
{
    const double ft = effectiveJoistSpan / kFt;
    const int col = std::clamp(int(std::ceil((ft - 6) / 2 - 1e-6)), 0, 6);  // the next column up
    return r.span[col] * kFt;
}

QString len(const Project &p, double mm) { return units::formatLength(mm, p.unitSystem); }

// Where the line dot(x, n) = c crosses the polygon: the lowest and highest dot(x, m).
bool chord(const Polygon &poly, Vec2 n, double c, Vec2 m, double &lo, double &hi)
{
    lo = std::numeric_limits<double>::infinity(), hi = -lo;
    for (size_t i = 0; i < poly.size(); ++i) {
        const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
        const double da = dot(a, n) - c, db = dot(b, n) - c;
        if ((da < 0) == (db < 0) && da != 0 && db != 0)
            continue;
        const double t = std::abs(da - db) < 1e-9 ? 0.0 : da / (da - db);
        const double v = dot(a + (b - a) * t, m);
        lo = std::min(lo, v), hi = std::max(hi, v);
    }
    return hi > lo + 1;
}

Vec2 outwardOf(const Polygon &poly, size_t i)
{
    const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
    Vec2 n = (b - a).normalized().perpendicular();
    if (containsPoint(poly, (a + b) * 0.5 + n * 10.0))
        n = n * -1.0;
    return n;
}

double roundFooting(double inches)
{
    for (double d : {12.0, 14.0, 16.0, 18.0, 20.0, 22.0, 24.0, 30.0, 36.0})
        if (inches <= d + 1e-6)
            return d;
    return 36.0;
}

} // namespace

QString deckLumberName(DeckLumber l)
{
    return l == DeckLumber::Auto ? QObject::tr("Auto") : QString::fromLatin1(joistRow(l).name);
}

QString deckBeamName(DeckBeam b)
{
    return b == DeckBeam::Auto ? QObject::tr("Auto") : QString::fromLatin1(beamRow(b).name);
}

QString deckRailName(DeckRail r)
{
    switch (r) {
    case DeckRail::Wood: return QObject::tr("Wood balusters");
    case DeckRail::Aluminum: return QObject::tr("Aluminum balusters");
    case DeckRail::Cable: return QObject::tr("Cable");
    }
    return {};
}

QString deckBoardsName(DeckBoards b)
{
    return b == DeckBoards::Composite ? QObject::tr("Composite") : QObject::tr("5/4 treated wood");
}

namespace {

// `flush`: beams flush with the joists, for a deck too low to set the joists on top.
DeckPlan planDeck(const Project &p, const Deck &deck, bool flush)
{
    DeckPlan plan;
    const size_t n = deck.boundary.size();
    if (deck.flatwork() || n < 3 || std::abs(area(deck.boundary)) < 1)
        return plan;
    plan.valid = true;
    const Polygon &poly = deck.boundary;


    // Which way things run: boards along the house, joists out from it.
    plan.along = deckBoardDirection(p, deck);
    plan.out = plan.along.perpendicular();
    std::vector<bool> house(n);
    Vec2 houseMid;
    bool against = false;
    for (size_t i = 0; i < n; ++i) {
        house[i] = deckEdgeAgainstHouse(p, deck, i);
        if (house[i] && !against) {
            against = true;
            houseMid = (poly[i] + poly[(i + 1) % n]) * 0.5;
        }
    }
    // Heights: against the house, an inch below the floor inside; out in the yard, its
    // height above the ground. The ground slopes on a walkout.
    // With no closed foundation yet, the ground is the deck's height below it.
    const bool known = !foundationPlan(p).empty();
    const double grade = known ? floorSystem(p).grade : 0.0;
    const GroundSlope slope = houseGround(p);
    const Level *lvl = p.level(deck.level);
    double unknownGround = 0;
    auto natural = [&](Vec2 at) { return slope.on ? slope.at(at) : known ? grade : unknownGround; };
    if (against) {
        plan.top = (lvl ? lvl->elevation : 0.0) - kStepDown;
        if (known)
            plan.top = std::max(plan.top, grade + 6.0);
        unknownGround = plan.top - deck.height;
    } else {
        double high = -std::numeric_limits<double>::infinity();
        for (Vec2 v : poly)
            high = std::max(high, natural(v));
        plan.top = high + std::max(deck.height, units::inches(6));
    }
    auto groundAt = [&](Vec2 at) { return std::min(natural(at), plan.top - 6.0); };
    if (against && dot(centroid(poly) - houseMid, plan.out) < 0)
        plan.out = plan.out * -1.0;
    plan.ledgered = against && !deck.freestanding;
    double s0 = std::numeric_limits<double>::infinity(), s1 = -s0, t0 = s0, t1 = -s0;
    for (Vec2 v : poly) {
        s0 = std::min(s0, dot(v, plan.out)), s1 = std::max(s1, dot(v, plan.out));
        t0 = std::min(t0, dot(v, plan.along)), t1 = std::max(t1, dot(v, plan.along));
    }
    plan.depth = s1 - s0;
    plan.length = t1 - t0;
    auto at = [&](double s, double t) { return plan.out * s + plan.along * t; };

    // Low decks: no room for joists on top of a beam, so the beam goes flush with the
    // joists (joists in hangers on its face) and there's no cantilever.
    double highGround = -std::numeric_limits<double>::infinity();
    for (Vec2 v : poly)
        highGround = std::max(highGround, groundAt(v));
    plan.flushBeam = flush;

    // Joists: the smallest size that spans with a beam near the outer edge, or the one picked.
    plan.spacing = std::clamp(deck.joistSpacing, units::inches(12), units::inches(24));
    const int ends = plan.ledgered ? 1 : 2;  // cantilevers: past the outer beam, and the inner one when free-standing
    auto layout = [&](const JoistRow &r, double &cant, int &rows, double &span) {
        const double allowed = allowedJoistSpan(r, plan.spacing);
        cant = plan.flushBeam ? 0.0 : std::min(r.cantilever * kFt, plan.depth / 5);
        const double back = plan.depth - ends * cant;
        rows = std::max(1, int(std::ceil(back / allowed - 1e-6)));
        span = back / rows;
    };
    const JoistRow *joist = nullptr;
    double cant = 0, span = 0;
    int rows = 1;
    // Under a low deck: room for a joist or flush beam over 2" of air above the ground.
    const double room = plan.top - highGround - kBoardThickness - units::inches(2);
    if (deck.joists == DeckLumber::Auto) {
        for (const JoistRow &r : kJoists) {
            if (joist && plan.flushBeam && r.depth * kIn > room)
                break;  // shallower joists and more beam rows fit a low deck
            layout(r, cant, rows, span);
            joist = &r;
            if (rows == 1)
                break;
        }
    } else {
        joist = &joistRow(deck.joists);
        layout(*joist, cant, rows, span);
    }
    plan.joistSize = QString::fromLatin1(joist->name);
    plan.joistDepth = joist->depth * kIn;
    plan.allowedSpan = allowedJoistSpan(*joist, plan.spacing);
    plan.cantilever = cant;
    plan.maxCantilever = joist->cantilever * kFt;
    plan.span = span;
    plan.joistTop = plan.top - kBoardThickness;
    plan.joistBottom = plan.joistTop - plan.joistDepth;

    // Ledger and rim, joists across them.
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = poly[i], b = poly[(i + 1) % n];
        if (house[i] && plan.ledgered)
            plan.ledger.push_back({a, b});
        else
            plan.rim.push_back({a, b});
    }
    std::vector<double> ts{t0 + 19};
    for (double t = t0 + plan.spacing; t < t1 - 70; t += plan.spacing)
        ts.push_back(t);
    ts.push_back(t1 - 19);
    for (double t : ts) {
        double lo, hi;
        if (chord(poly, plan.along, t, plan.out, lo, hi))
            plan.joists.push_back({at(lo + 38, t), at(hi - 38, t)});
    }

    // Beams: rows across the joists, the outer one in from the edge by the cantilever.
    std::vector<double> beamS;
    if (plan.ledgered)
        for (int k = 1; k <= rows; ++k)
            beamS.push_back(s0 + (plan.depth - cant) * k / rows);
    else
        for (int k = 0; k <= rows; ++k)
            beamS.push_back(s0 + cant + (plan.depth - 2 * cant) * k / rows);
    const double effective = span + cant;
    const BeamRow *beam = nullptr;
    double longestBeam = 0;
    for (double s : beamS) {
        double lo, hi;
        if (chord(poly, plan.out, s, plan.along, lo, hi))
            longestBeam = std::max(longestBeam, hi - lo);
    }
    if (deck.beam == DeckBeam::Auto) {
        const double want = std::min(units::feet(8), std::max(units::feet(4), longestBeam - units::feet(1)));
        for (const BeamRow &r : kBeams)
            if (allowedBeamSpan(r, effective) >= want - 1 && (!plan.flushBeam || r.depth * kIn <= room + 1)
                && (!beam || r.plies * r.depth < beam->plies * beam->depth))
                beam = &r;
        if (!beam && plan.flushBeam)  // nothing that deep fits: the shallowest, with posts closer together
            for (const BeamRow &r : kBeams)
                if (!beam || r.depth < beam->depth || (r.depth == beam->depth && r.plies > beam->plies))
                    beam = &r;
        if (!beam)
            beam = &kBeams[std::size(kBeams) - 1];
    } else {
        beam = &beamRow(deck.beam);
    }
    plan.beamSize = QString::fromLatin1(beam->key);
    plan.beamName = QString::fromLatin1(beam->name);
    plan.beamPlies = beam->plies;
    plan.beamDepth = beam->depth * kIn;
    plan.allowedBeamSpan = allowedBeamSpan(*beam, effective);
    plan.beamBottom = plan.flushBeam ? plan.joistTop - plan.beamDepth : plan.joistBottom - plan.beamDepth;
    plan.postSize = deck.post == DeckPost::FourByFour ? QStringLiteral("4x4") : QStringLiteral("6x6");
    plan.postWidth = (deck.post == DeckPost::FourByFour ? 3.5 : 5.5) * kIn;
    double worstTributary = 0;
    for (size_t r = 0; r < beamS.size(); ++r) {
        double lo, hi;
        if (!chord(poly, plan.out, beamS[r], plan.along, lo, hi))
            continue;
        plan.beams.push_back({{at(beamS[r], lo), at(beamS[r], hi)}, beamS[r] - s0});
        // Posts 6" in from the beam's ends and evenly between, no further apart than the table allows.
        const double inner = std::max(0.0, hi - lo - units::inches(12));
        const int bays = std::max(1, int(std::ceil(inner / plan.allowedBeamSpan - 1e-6)));
        plan.beamSpan = std::max(plan.beamSpan, inner / bays);
        for (int k = 0; k <= bays; ++k) {
            const Vec2 c = at(beamS[r], lo + units::inches(6) + inner * k / bays);
            plan.posts.push_back(c);
            plan.postBottoms.push_back(groundAt(c));
        }
        // What one post carries: half the joist span each side of the beam (or the cantilever) by its bay.
        const double inside = r == 0 ? (plan.ledgered ? beamS[0] - s0 : cant * 2) : beamS[r] - beamS[r - 1];
        const double outside = r + 1 < beamS.size() ? beamS[r + 1] - beamS[r] : cant * 2;
        worstTributary = std::max(worstTributary, (inside + outside) / 2 * (inner / bays));
    }
    for (size_t i = 0; i < plan.posts.size(); ++i)
        plan.tallestPost = std::max(plan.tallestPost, plan.beamBottom - plan.postBottoms[i]);

    // Footings: 50 psf on the tributary area over 1500 psf soil, below the frost line.
    const double tribSqft = worstTributary / (kFt * kFt);
    const double footingSqft = tribSqft * 50.0 / 1500.0;
    plan.footingDiameter = roundFooting(std::sqrt(4 * footingSqft / M_PI) * 12) * kIn;
    plan.footingDepth = std::max(units::inches(12), p.foundation.frostDepth);

    // Blocking over each beam, and at mid-span over 8'.
    for (double s : beamS) {
        double lo, hi;
        if (chord(poly, plan.out, s, plan.along, lo, hi))
            plan.blocking.push_back({at(s, lo), at(s, hi)});
    }
    if (span > units::feet(8)) {
        std::vector<double> supports = beamS;
        if (plan.ledgered)
            supports.insert(supports.begin(), s0);
        for (size_t k = 0; k + 1 < supports.size(); ++k) {
            const double s = (supports[k] + supports[k + 1]) / 2;
            double lo, hi;
            if (chord(poly, plan.out, s, plan.along, lo, hi))
                plan.blocking.push_back({at(s, lo), at(s, hi)});
        }
    }

    // Stairs down from the open edges.
    for (const DeckStair &st : deck.stairs) {
        if (st.edge < 0 || size_t(st.edge) >= n || house[size_t(st.edge)])
            continue;
        const Vec2 a = poly[size_t(st.edge)], b = poly[(size_t(st.edge) + 1) % n];
        const double edgeLen = distance(a, b);
        if (edgeLen < units::inches(36))
            continue;
        DeckStairPlan sp;
        const Vec2 dir = (b - a) * (1.0 / edgeLen);
        sp.width = std::min(st.width, edgeLen);
        const double mid = std::clamp(st.offset, sp.width / 2, edgeLen - sp.width / 2);
        sp.a = a + dir * (mid - sp.width / 2);
        sp.b = a + dir * (mid + sp.width / 2);
        sp.down = outwardOf(poly, size_t(st.edge));
        const Vec2 centre = (sp.a + sp.b) * 0.5;
        sp.bottom = groundAt(centre + sp.down * units::feet(3));
        for (int pass = 0; pass < 4; ++pass) {
            sp.rise = std::max(0.0, plan.top - sp.bottom);
            sp.risers = std::max(1, int(std::ceil(sp.rise / kMaxRiser - 1e-6)));
            sp.run = (sp.risers - 1) * kTreadRun;
            sp.bottom = groundAt(centre + sp.down * (sp.run + units::inches(18)));
        }
        sp.rise = std::max(0.0, plan.top - sp.bottom);
        sp.riser = sp.rise / sp.risers;
        sp.tread = kTreadRun;
        const double stringerGap = deck.boards == DeckBoards::Composite ? units::inches(12) : units::inches(16);
        sp.stringers = std::max(2, int(std::ceil((sp.width - units::inches(3)) / stringerGap - 1e-6)) + 1);
        sp.stringerLength = std::hypot(sp.rise, sp.run + kTreadRun);
        sp.handrail = sp.risers >= 4;
        sp.guards = sp.rise >= units::inches(30);
        sp.footprint = {sp.a, sp.b, sp.b + sp.down * sp.run, sp.a + sp.down * sp.run};
        sp.landing = {sp.a + sp.down * sp.run, sp.b + sp.down * sp.run, sp.b + sp.down * (sp.run + units::inches(36)),
                      sp.a + sp.down * (sp.run + units::inches(36))};
        plan.stairs.push_back(sp);
    }

    // Guards along the open edges, with gaps where the stairs go down.
    for (const Vec2 v : poly)
        plan.highest = std::max(plan.highest, plan.top - groundAt(v));
    if (deck.railing)
        for (size_t i = 0; i < n; ++i) {
            if (house[i])
                continue;
            const Vec2 a = poly[i], b = poly[(i + 1) % n];
            const double l = distance(a, b);
            if (l < 1)
                continue;
            const Vec2 dir = (b - a) * (1.0 / l);
            std::vector<std::pair<double, double>> gaps;
            for (size_t k = 0; k < deck.stairs.size() && k < plan.stairs.size(); ++k) {
                const DeckStairPlan &sp = plan.stairs[k];
                if (distance(closestPointOnSegment(sp.a, a, b), sp.a) < 1 && distance(closestPointOnSegment(sp.b, a, b), sp.b) < 1)
                    gaps.push_back({std::min(dot(sp.a - a, dir), dot(sp.b - a, dir)), std::max(dot(sp.a - a, dir), dot(sp.b - a, dir))});
            }
            std::sort(gaps.begin(), gaps.end());
            double from = 0;
            for (const auto &[g0, g1] : gaps) {
                if (g0 > from + units::inches(6))
                    plan.guards.push_back({a + dir * from, a + dir * g0});
                from = std::max(from, g1);
            }
            if (l > from + units::inches(6))
                plan.guards.push_back({a + dir * from, b});
        }

    // Ledger fasteners: 1/2" lags staggered, closer for longer joists (R507.9.1.3).
    if (plan.ledgered) {
        const double spanFt = span / kFt;
        const double spacingIn = spanFt <= 6 ? 30 : spanFt <= 8 ? 23 : spanFt <= 10 ? 18 : spanFt <= 12 ? 15 : spanFt <= 14 ? 13 : spanFt <= 16 ? 11 : 10;
        plan.ledgerFastenerSpacing = spacingIn * kIn;
        for (const DeckLine &l : plan.ledger)
            plan.ledgerFasteners += int(std::ceil(distance(l.a, l.b) / plan.ledgerFastenerSpacing - 1e-6)) + 1;
    }

    // In words, for the plan sheet and Details.
    const QString J = plan.joistSize;
    plan.notes << QObject::tr("Joists: %1 treated at %2 on centre, spanning %3 (%4 allowed, IRC R507.6), cantilever %5 (%6 max)")
                      .arg(J, units::formatInches(plan.spacing, p.unitSystem), len(p, span), len(p, plan.allowedSpan), len(p, cant), len(p, plan.maxCantilever));
    if (plan.ledgered)
        plan.notes << QObject::tr("Ledger: %1 treated, on the house rim through the sheathing, with 1/2\" lag screws staggered at %2 on centre "
                                  "(%3 in all, R507.9.1.3); flashing over it; joist hangers at each joist; two lateral load connectors (R507.9.2)")
                          .arg(J, units::formatInches(plan.ledgerFastenerSpacing, p.unitSystem))
                          .arg(plan.ledgerFasteners);
    else
        plan.notes << QObject::tr("Free-standing: a beam on posts along the house carries the joists; nothing is fastened to the house");
    if (plan.flushBeam)
        plan.notes << QObject::tr("Beam: %1 treated, %n row(s), flush with the joists (a low deck), joists in hangers on its face; posts %2 on "
                                  "centre at most (%3 allowed, R507.5)", nullptr, int(plan.beams.size()))
                          .arg(plan.beamName, len(p, plan.beamSpan), len(p, plan.allowedBeamSpan));
    else
        plan.notes << QObject::tr("Beam: %1 treated, %n row(s), posts %2 on centre at most (%3 allowed, R507.5); hurricane ties joist to beam",
                                  nullptr, int(plan.beams.size()))
                          .arg(plan.beamName, len(p, plan.beamSpan), len(p, plan.allowedBeamSpan));
    plan.notes << QObject::tr("Posts: %1 treated on post bases with post caps, %2 tall at most (R507.4)").arg(plan.postSize, len(p, plan.tallestPost));
    plan.notes << QObject::tr("Footings: %1 round, bottom %2 below grade, for 1500 psf soil (R507.3)")
                      .arg(units::formatInches(plan.footingDiameter), len(p, plan.footingDepth));
    plan.notes << (span > units::feet(8) ? QObject::tr("Solid blocking over the beams and at mid-span") : QObject::tr("Solid blocking over the beams"));
    plan.notes << (deck.boards == DeckBoards::Composite
                       ? QObject::tr("Decking: composite boards on joists %1 on centre or closer, gapped and fastened per the maker")
                             .arg(units::formatInches(plan.spacing, p.unitSystem))
                       : QObject::tr("Decking: 5/4x6 treated boards, 1/8\" gaps, two screws at each joist"));
    if (!plan.guards.empty())
        plan.notes << QObject::tr("Guards: %1, 36\" high, openings under 4\" (R312.1), posts bolted through the rim").arg(deckRailName(deck.rail).toLower());
    for (const DeckStairPlan &sp : plan.stairs)
        if (sp.risers < 2)
            plan.notes << QObject::tr("Step: one %1 step down, %2 wide, onto a landing pad 36\" deep").arg(units::formatInches(sp.riser), len(p, sp.width));
        else
        plan.notes << QObject::tr("Stair: %1 risers at %2 and %3 treads at %4, %5 wide on %6 2x12 stringers; %7landing pad 36\" deep")
                          .arg(sp.risers)
                          .arg(units::formatInches(sp.riser))
                          .arg(sp.risers - 1)
                          .arg(units::formatInches(sp.tread), len(p, sp.width))
                          .arg(sp.stringers)
                          .arg(sp.handrail ? QObject::tr("handrail 34\" to 38\" up (R311.7.8); ") : QString());

    if (plan.flushBeam && plan.beamBottom < highGround + units::inches(2))
        plan.problems << QObject::tr("The deck is only %1 above the ground, too low for %2 joists and a %3 beam even set flush. "
                                     "A framed deck needs about 9\" under its surface; build this one as a patio, or raise the house floor.")
                             .arg(len(p, plan.top - highGround), J, plan.beamName);
    if (span > plan.allowedSpan + 1)
        plan.problems << QObject::tr("%1 joists at %2 can't span %3: pick a deeper joist, closer spacing or let Auto add a beam.")
                             .arg(J, len(p, plan.spacing), len(p, span));
    if (effective > units::feet(18))
        plan.problems << QObject::tr("The joists span past what the beam table covers (18'); add a beam row.");
    if (deck.post == DeckPost::FourByFour && plan.tallestPost > units::feet(8))
        plan.problems << QObject::tr("4x4 posts are limited to 8' tall (R507.4); these reach %1. Use 6x6.").arg(len(p, plan.tallestPost));
    if (plan.tallestPost > units::feet(14))
        plan.problems << QObject::tr("Posts over 14' tall are past the IRC table; have them engineered.");
    if (deck.boards == DeckBoards::Composite && plan.spacing > units::inches(16) + 1)
        plan.problems << QObject::tr("Composite boards want joists 16\" on centre or closer.");
    if (plan.footingDiameter > units::inches(24) + 1)
        plan.problems << QObject::tr("Footings come out %1 across: add posts or a beam row to share the load.").arg(units::formatInches(plan.footingDiameter));
    if (!deck.railing && plan.highest >= kGuardHeight)
        plan.problems << QObject::tr("The deck is %1 above the ground: it needs guards (R312.1).").arg(len(p, plan.highest));
    for (const DeckStairPlan &sp : plan.stairs)
        if (sp.risers >= 4 && sp.rise > units::feet(12))
            plan.problems << QObject::tr("A stair over 12' high needs a landing part way down (R311.7.3).");
    return plan;
}

} // namespace

DeckPlan deckPlan(const Project &p, const Deck &deck)
{
    DeckPlan plan = planDeck(p, deck, false);
    // Joists on top of the beam need the posts at least 2" tall; lower than that, set the beams flush.
    for (size_t i = 0; i < plan.posts.size(); ++i)
        if (plan.beamBottom - plan.postBottoms[i] < units::inches(2))
            return planDeck(p, deck, true);
    return plan;
}

namespace {

// A box from a to b (any slope), `halfW` either side across and `halfH` up and down.
void strut(Mesh &m, Vec3 a, Vec3 b, double halfW, double halfH, Surface s, unsigned color = 0)
{
    const Vec3 d = normalize(b - a);
    Vec3 side = cross(d, Vec3{0, 0, 1});
    if (std::sqrt(side.x * side.x + side.y * side.y + side.z * side.z) < 1e-6)
        side = {1, 0, 0};
    side = normalize(side) * halfW;
    const Vec3 up = normalize(cross(side, d)) * halfH;
    const Vec3 c[8] = {a - side - up, a + side - up, a + side + up, a - side + up, b - side - up, b + side - up, b + side + up, b - side + up};
    auto quad = [&](int i, int j, int k, int l) {
        Vec3 nn = normalize(cross(c[j] - c[i], c[k] - c[i]));
        m.triangles.push_back({{c[i], c[j], c[k]}, nn, s, color});
        m.triangles.push_back({{c[i], c[k], c[l]}, nn, s, color});
    };
    quad(0, 1, 2, 3);
    quad(5, 4, 7, 6);
    quad(0, 4, 5, 1);
    quad(3, 2, 6, 7);
    quad(1, 5, 6, 2);
    quad(0, 3, 7, 4);
}

void box(Mesh &m, Vec2 a, Vec2 b, double halfWidth, double z0, double z1, Surface s, unsigned color = 0)
{
    const size_t first = m.triangles.size();
    addBeam(m, a, b, halfWidth, z0, z1, s);
    for (size_t i = first; i < m.triangles.size(); ++i)
        m.triangles[i].color = color;
}

// A guard along a to b at the deck surface `z`, in the deck's railing style.
void guard(Mesh &m, Vec2 a, Vec2 b, Vec2 inward, double z, DeckRail style)
{
    constexpr double kRail = 914.4;  // 36"
    const double len = distance(a, b);
    if (len < 50)
        return;
    const Vec2 dir = (b - a) * (1.0 / len);
    const Vec2 a2 = a + inward * 45, b2 = b + inward * 45;
    const Surface R = Surface::Railing;
    const unsigned metal = 0x2a2a2a, steel = 0xa8adb2;
    const double postGap = style == DeckRail::Cable ? units::feet(4) : units::feet(6);
    const int spans = std::max(1, int(std::ceil(len / postGap - 1e-6)));
    for (int k = 0; k <= spans; ++k) {
        const Vec2 q = a2 + (b2 - a2) * (double(k) / spans);
        box(m, q - dir * 44, q + dir * 44, 44, z, z + kRail - 38, R);
    }
    box(m, a2, b2, 70, z + kRail - 38, z + kRail, R);  // cap
    if (style == DeckRail::Cable) {
        for (double h = units::inches(3.5); h < kRail - 60; h += units::inches(3))
            box(m, a2, b2, 3, z + h - 3, z + h + 3, R, steel);
        return;
    }
    box(m, a2, b2, 19, z + kRail - 38 - 89, z + kRail - 38, R);  // top rail
    box(m, a2, b2, 19, z + 89, z + 178, R);                        // bottom rail
    const double spindle = style == DeckRail::Aluminum ? 19.0 : 38.0, gap = style == DeckRail::Aluminum ? 88.9 : 101.6;
    for (int k = 0; k < spans; ++k) {
        const double s0 = len * k / spans + 44, s1 = len * (k + 1) / spans - 44;
        const int count = std::max(0, int(std::floor((s1 - s0 - gap) / (spindle + gap))));
        const double used = count * spindle + (count + 1) * gap, start = s0 + (s1 - s0 - used) / 2 + gap;
        for (int q = 0; q < count; ++q) {
            const Vec2 c = a2 + dir * (start + q * (spindle + gap) + spindle / 2);
            box(m, c - dir * (spindle / 2), c + dir * (spindle / 2), spindle / 2, z + 178, z + kRail - 38 - 89, R,
                style == DeckRail::Aluminum ? metal : 0u);
        }
    }
}

} // namespace

void addDeckPlanToMesh(const Project &p, const Deck &deck, const DeckPlan &plan, Mesh &mesh, bool framing)
{
    Q_UNUSED(p);
    if (!plan.valid)
        return;
    const Polygon &poly = deck.boundary;
    const Surface L = framing ? Surface::Lumber : Surface::Deck;
    const double jt = plan.joistTop, jb = plan.joistBottom;
    const bool ccw = signedArea(poly) > 0;

    // Ledger and rim around the edge, inside the outline; the outer rim doubled.
    for (const auto *lines : {&plan.ledger, &plan.rim})
        for (const DeckLine &l : *lines) {
            const Vec2 in = (l.b - l.a).normalized().perpendicular() * (ccw ? 1.0 : -1.0);
            box(mesh, l.a + in * 19, l.b + in * 19, 19, jb, framing ? jt : plan.top - 0.5, L);
        }
    for (const DeckLine &j : plan.joists)
        box(mesh, j.a, j.b, 19, jb, jt, L);
    for (const DeckLine &bl : plan.blocking)
        box(mesh, bl.a, bl.b, 19, jb + 25, jt - 25, L);
    const double plyW = 38.1 * plan.beamPlies;
    for (const DeckBeamRow &b : plan.beams)
        box(mesh, b.line.a, b.line.b, plyW / 2, plan.beamBottom, plan.flushBeam ? jt : jb, L);
    for (size_t i = 0; i < plan.posts.size(); ++i) {
        const Vec2 c = plan.posts[i], u = plan.along * (plan.postWidth / 2);
        const double ground = plan.postBottoms[i];
        if (plan.beamBottom - ground > 1)
            box(mesh, c - u, c + u, plan.postWidth / 2, ground, plan.beamBottom, L);
        if (framing) {
            const Vec2 f = plan.along * (plan.footingDiameter / 2);
            box(mesh, c - f, c + f, plan.footingDiameter / 2, ground - plan.footingDepth, ground + units::inches(2), Surface::Concrete);
        }
    }
    // Stairs: stringers, then treads, risers, handrail and guards, and the landing pad.
    for (const DeckStairPlan &sp : plan.stairs) {
        const Vec2 across = (sp.b - sp.a).normalized();
        for (int k = 0; k < sp.stringers; ++k) {
            const double t = sp.stringers > 1 ? double(k) / (sp.stringers - 1) : 0.5;
            const Vec2 at = sp.a + across * (19 + (sp.width - 38) * t);
            const Vec3 top{at.x, at.y, sp.bottom + sp.rise - sp.riser - 25};
            const Vec2 foot = at + sp.down * (sp.run + sp.tread * 0.5);
            strut(mesh, top, {foot.x, foot.y, sp.bottom + 60}, 19, 120, L);
        }
        if (!framing) {
            for (int k = 1; k < sp.risers; ++k) {
                const double z = sp.bottom + sp.rise - k * sp.riser;
                const Vec2 front = (sp.a + sp.b) * 0.5 + sp.down * ((k - 1) * sp.tread), back = front + sp.down * (sp.tread + 25);
                box(mesh, front - sp.down * 10, back, sp.width / 2, z - 25, z, Surface::Deck);
                box(mesh, front - sp.down * 2, front + sp.down * 18, sp.width / 2, z, z + sp.riser - 25, Surface::Deck);
            }
            const Polygon &pad = sp.landing;
            if (pad.size() == 4)
                box(mesh, (pad[0] + pad[1]) * 0.5, (pad[2] + pad[3]) * 0.5, sp.width / 2, sp.bottom - 100, sp.bottom + 10, Surface::Concrete);
            auto sideRail = [&](Vec2 at, double h, double half, bool posts) {
                const Vec3 a{at.x, at.y, plan.top + h}, b{at.x + sp.down.x * sp.run, at.y + sp.down.y * sp.run, sp.bottom + sp.riser + h};
                strut(mesh, a, b, half, half, Surface::Railing);
                if (posts)
                    for (const Vec3 &q : {a, b})
                        box(mesh, {q.x, q.y}, Vec2{q.x, q.y} + sp.down * 89, 44, q.z - h, q.z + 38, Surface::Railing);
            };
            if (sp.guards) {
                for (Vec2 side : {sp.a + across * 45, sp.b - across * 45}) {
                    sideRail(side, units::inches(36), 35, true);
                    sideRail(side, units::inches(5), 19, false);
                }
            } else if (sp.handrail) {
                sideRail(sp.b - across * 45, units::inches(36), 30, true);
            }
        }
    }
    if (framing)
        return;

    // Boards, and the guards.
    for (const auto &t : triangulate(poly)) {
        Vec3 a{poly[t[0]].x, poly[t[0]].y, plan.top}, b{poly[t[1]].x, poly[t[1]].y, plan.top}, c{poly[t[2]].x, poly[t[2]].y, plan.top};
        if (cross(b - a, c - a).z < 0)
            std::swap(b, c);
        mesh.triangles.push_back({{a, b, c}, {0, 0, 1}, Surface::Deck});
    }
    for (const DeckLine &g : plan.guards) {
        const Vec2 in = (g.b - g.a).normalized().perpendicular() * (ccw ? 1.0 : -1.0);
        guard(mesh, g.a, g.b, in, plan.top, deck.rail);
    }
}

bool deckAgainstHouse(const Project &p, const Deck &deck)
{
    for (size_t i = 0; i < deck.boundary.size(); ++i)
        if (deckEdgeAgainstHouse(p, deck, i))
            return true;
    return false;
}

std::vector<Id> framedDecks(const Project &p)
{
    std::vector<Id> out;
    for (const Deck &d : p.decks())
        if (!d.flatwork() && d.boundary.size() >= 3)
            out.push_back(d.id);
    return out;
}

DeckStair suggestDeckStair(const Project &p, const Deck &deck)
{
    DeckStair st;
    st.edge = -1;
    double best = 0;
    for (size_t i = 0; i < deck.boundary.size(); ++i) {
        if (deckEdgeAgainstHouse(p, deck, i))
            continue;
        const double l = distance(deck.boundary[i], deck.boundary[(i + 1) % deck.boundary.size()]);
        if (l > best + 1 && l >= units::inches(36)) {
            best = l;
            st.edge = int(i);
            st.offset = l / 2;
        }
    }
    st.width = std::min(st.width, best);
    return st;
}

void addDeckMaterials(const Project &p, std::vector<MaterialLine> &lines)
{
    const QString cat = QStringLiteral("Decks and porches");
    auto add = [&](const QString &item, double qty, const QString &unit, const QString &note = {}) {
        if (qty > 0)
            lines.push_back({cat, item, qty, unit, note});
    };
    auto up = [](double x) { return std::ceil(x - 1e-9); };
    auto ft = [](double mm) { return mm / kFt; };
    auto stock = [&](double mm) {  // the shortest common length that covers mm, in feet
        for (int f : {8, 10, 12, 14, 16, 20})
            if (ft(mm) <= f + 1e-6)
                return f;
        return 20;
    };
    constexpr double kWaste = 1.1;
    double woodArea = 0, compositeArea = 0, railLf = 0, cableLf = 0, aluLf = 0, ledgerLf = 0, rimLf = 0, flashLf = 0, concreteCuft = 0;
    int railPosts = 0, cablePosts = 0, lateral = 0, ledgerLags = 0;
    std::map<QString, std::map<int, int>> joists;  // size -> stock length -> count
    std::map<QString, double> rimBySize, blockingBySize;
    std::map<QString, int> hangers, beamBoards, postBases, ties;
    std::map<std::pair<QString, int>, int> posts;
    std::map<int, int> footingsBySize, stringers, treadBoards;
    int risers = 0;
    double handrailLf = 0;
    for (const Deck &d : p.decks()) {
        if (d.flatwork())
            continue;  // see addFlatworkMaterials
        const DeckPlan plan = deckPlan(p, d);
        if (!plan.valid)
            continue;
        const double a = std::abs(area(d.boundary)) / (kFt * kFt);
        (d.boards == DeckBoards::Composite ? compositeArea : woodArea) += a;
        for (const DeckLine &j : plan.joists)
            ++joists[plan.joistSize][stock(distance(j.a, j.b))];
        for (const DeckLine &l : plan.ledger)
            ledgerLf += ft(distance(l.a, l.b));
        for (const DeckLine &l : plan.ledger)
            flashLf += ft(distance(l.a, l.b));
        for (const DeckLine &l : plan.rim)
            // Sides along the joists are the end joists, counted with them.
            if (std::abs(dot((l.b - l.a).normalized(), plan.out)) < 0.7)
                rimBySize[plan.joistSize] += ft(distance(l.a, l.b));
        for (const DeckLine &l : plan.blocking)
            blockingBySize[plan.joistSize] += ft(distance(l.a, l.b));
        if (plan.ledgered) {
            hangers[plan.joistSize] += int(plan.joists.size());
            lateral += 2;
            ledgerLags += plan.ledgerFasteners;
        }
        for (const DeckBeamRow &b : plan.beams)
            beamBoards[QStringLiteral("%1 x %2'").arg(plan.beamSize.section(QLatin1Char('-'), 1)).arg(stock(distance(b.line.a, b.line.b)))] +=
                plan.beamPlies;
        if (plan.flushBeam) {
            // Joists hang on the beam's faces: one side at an edge, both sides inside.
            for (const DeckBeamRow &b : plan.beams)
                hangers[plan.joistSize] += int(plan.joists.size()) * (b.s < 1 || b.s > plan.depth - 1 ? 1 : 2);
        } else {
            ties[QStringLiteral("all")] += int(plan.joists.size() * plan.beams.size());
        }
        for (size_t i = 0; i < plan.posts.size(); ++i) {
            const double h = plan.beamBottom - plan.postBottoms[i];
            ++posts[{plan.postSize, std::max(8, stock(h + units::inches(6)))}];
        }
        postBases[plan.postSize] += int(plan.posts.size());
        footingsBySize[int(std::lround(plan.footingDiameter / kIn))] += int(plan.posts.size());
        const double r = plan.footingDiameter / 2 / kFt;
        concreteCuft += plan.posts.size() * M_PI * r * r * (plan.footingDepth / kFt);
        double guardLf = 0;
        for (const DeckLine &g : plan.guards)
            guardLf += ft(distance(g.a, g.b));
        for (const DeckStairPlan &sp : plan.stairs) {
            stringers[stock(sp.stringerLength + units::inches(6))] += sp.stringers;
            treadBoards[std::max(4, int(std::ceil(ft(sp.width))))] += 2 * (sp.risers - 1);
            risers += sp.risers;
            if (sp.guards)
                guardLf += 2 * ft(std::hypot(sp.run, sp.rise));
            if (sp.handrail)
                handrailLf += ft(std::hypot(sp.run, sp.rise)) + 1;
            concreteCuft += ft(sp.width) * 3.0 * (4.0 / 12.0);  // the landing pad, 4" thick
        }
        switch (d.rail) {
        case DeckRail::Wood: railLf += guardLf; break;
        case DeckRail::Aluminum: aluLf += guardLf; break;
        case DeckRail::Cable: cableLf += guardLf; break;
        }
        for (const DeckLine &g : plan.guards)
            (d.rail == DeckRail::Cable ? cablePosts : railPosts) +=
                int(std::ceil(distance(g.a, g.b) / units::feet(d.rail == DeckRail::Cable ? 4 : 6) - 1e-6)) + 1;
    }
    if (woodArea + compositeArea <= 0)
        return;
    if (woodArea > 0)
        add(QStringLiteral("5/4x6 x 16' deck boards, treated"), up(woodArea * 12.0 / 5.75 * kWaste / 16), QStringLiteral("pcs"),
            QObject::tr("%1 sq ft of deck, with 10% extra").arg(formatQuantity(std::round(woodArea))));
    if (compositeArea > 0) {
        add(QStringLiteral("Composite deck boards, 16'"), up(compositeArea * 12.0 / 5.75 * kWaste / 16), QStringLiteral("pcs"),
            QObject::tr("%1 sq ft of deck, with 10% extra").arg(formatQuantity(std::round(compositeArea))));
        add(QStringLiteral("Hidden deck fasteners, box of 90"), up(compositeArea / 50), QStringLiteral("boxes"));
    }
    for (const auto &[size, byLength] : joists)
        for (const auto &[l, count] : byLength)
            add(QStringLiteral("%1 x %2' joists, treated").arg(size).arg(l), count, QStringLiteral("pcs"), QObject::tr("Including the end joists"));
    for (const auto &[size, lf] : rimBySize)
        add(QStringLiteral("%1 x 16' rim joist, treated").arg(size), up(lf * kWaste / 16), QStringLiteral("pcs"), QObject::tr("Doubled at the outer edge"));
    if (ledgerLf > 0)
        add(QStringLiteral("%1 x 16' ledger, treated").arg(joists.empty() ? QStringLiteral("2x8") : joists.begin()->first),
            up(ledgerLf * kWaste / 16), QStringLiteral("pcs"));
    for (const auto &[size, lf] : blockingBySize)
        add(QStringLiteral("%1 x 12' blocking, treated").arg(size), up(lf * kWaste / 12), QStringLiteral("pcs"), QObject::tr("Over the beams"));
    for (const auto &[what, count] : beamBoards)
        add(QStringLiteral("%1 beam stock, treated").arg(what), count, QStringLiteral("pcs"), QObject::tr("Plies nailed or bolted together"));
    for (const auto &[key, count] : posts)
        add(QStringLiteral("%1 x %2' posts, treated").arg(key.first).arg(key.second), count, QStringLiteral("pcs"));
    for (const auto &[size, count] : postBases) {
        add(QStringLiteral("Post bases, %1").arg(size), count, QStringLiteral("pcs"), QObject::tr("Anchored to the footing"));
        add(QStringLiteral("Post caps, %1").arg(size), count, QStringLiteral("pcs"), QObject::tr("Post to beam"));
    }
    for (const auto &[dia, count] : footingsBySize) {
        add(QStringLiteral("Concrete footings, %1\" round").arg(dia), count, QStringLiteral("pcs"), QObject::tr("Dug below the frost line"));
        add(QStringLiteral("Footing form tubes, %1\"").arg(dia), count, QStringLiteral("pcs"));
    }
    add(QStringLiteral("Concrete mix, 80 lb bags"), up(concreteCuft / 0.6 * 1.1), QStringLiteral("bags"), QObject::tr("Footings and stair landings"));
    for (const auto &[size, count] : hangers)
        add(QStringLiteral("%1 joist hangers").arg(size), count, QStringLiteral("pcs"));
    add(QStringLiteral("Hurricane ties"), ties[QStringLiteral("all")], QStringLiteral("pcs"), QObject::tr("Joists to beams"));
    add(QStringLiteral("1/2\" ledger lag screws or LedgerLOKs"), ledgerLags, QStringLiteral("pcs"), QObject::tr("Staggered, per the ledger table"));
    add(QStringLiteral("Ledger flashing, 10'"), up(flashLf * kWaste / 10), QStringLiteral("pcs"));
    add(QStringLiteral("Lateral load connectors"), lateral, QStringLiteral("pcs"), QObject::tr("Two per ledgered deck, through to the floor joists"));
    add(QStringLiteral("Deck screws, 5 lb box"), up(woodArea / 100), QStringLiteral("boxes"));
    for (const auto &[l, count] : stringers)
        add(QStringLiteral("2x12 x %1' stair stringers, treated").arg(l), count, QStringLiteral("pcs"));
    for (const auto &[l, count] : treadBoards)
        add(QStringLiteral("5/4x6 x %1' stair treads, treated").arg(l), count, QStringLiteral("pcs"), QObject::tr("Two boards a tread"));
    add(QStringLiteral("Riser boards, 1x8 treated"), risers, QStringLiteral("pcs"));
    add(QStringLiteral("Handrail, graspable, 8'"), up(handrailLf / 8), QStringLiteral("pcs"), QObject::tr("With brackets"));
    if (railLf > 0) {
        add(QStringLiteral("4x4 x 4' railing posts, treated"), railPosts, QStringLiteral("pcs"));
        add(QStringLiteral("2x4 x 12' rails"), up(railLf * 2 * kWaste / 12), QStringLiteral("pcs"), QObject::tr("Top and bottom rails"));
        add(QStringLiteral("2x6 x 12' rail cap"), up(railLf * kWaste / 12), QStringLiteral("pcs"));
        add(QStringLiteral("2x2 x 36\" balusters"), up(railLf * 12 / 5.5), QStringLiteral("pcs"), QObject::tr("Under 4\" apart"));
    }
    if (aluLf > 0) {
        add(QStringLiteral("4x4 x 4' railing posts, treated"), railPosts, QStringLiteral("pcs"), QObject::tr("For the aluminum railing"));
        add(QStringLiteral("2x4 x 12' rails"), up(aluLf * 2 * kWaste / 12), QStringLiteral("pcs"), QObject::tr("Top and bottom rails"));
        add(QStringLiteral("2x6 x 12' rail cap"), up(aluLf * kWaste / 12), QStringLiteral("pcs"));
        add(QStringLiteral("Aluminum balusters, 32\""), up(aluLf * 12 / 4.5), QStringLiteral("pcs"), QObject::tr("With connectors, under 4\" apart"));
    }
    if (cableLf > 0) {
        add(QStringLiteral("4x4 x 4' railing posts, treated"), cablePosts, QStringLiteral("pcs"), QObject::tr("Cable rail: 4' apart at most"));
        add(QStringLiteral("2x6 x 12' rail cap"), up(cableLf * kWaste / 12), QStringLiteral("pcs"));
        add(QStringLiteral("Stainless cable, 1/8\""), up(cableLf * 11 * 1.05), QStringLiteral("lin ft"), QObject::tr("11 runs at 3\" apart"));
        add(QStringLiteral("Cable tensioners and end fittings"), up(cableLf / 16 + 1) * 11, QStringLiteral("pairs"));
    }
}

} // namespace hewn
