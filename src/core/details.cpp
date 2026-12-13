#include "details.h"

#include "foundation.h"
#include "finishes.h"
#include "framing.h"
#include "planset.h"
#include "units.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>

namespace hewn {

namespace {

double I(double inches) { return units::inches(inches); }

// The plan's sizes a detail is drawn with.
struct Inputs {
    units::System sys = units::System::Imperial;
    double stud = I(5.5);          // stud depth
    QString studName = QStringLiteral("2x6");
    double wallHeight = I(108);
    double footW = I(16), footT = I(8), frost = I(30);
    double stemT = I(8), stemAbove = I(24), slabT = I(4), slabAbove = I(8);
    double joistD = I(9.25);
    QString joistName = QStringLiteral("2x10");
    double joistSpacing = I(16);
    QString subfloor;
    double pitch = 6;
    double overhang = I(12);
    QString siding, roofing;
    bool trusses = true;
    QString len(double mm) const { return units::formatLength(mm, sys); }
};

Inputs inputsOf(const Project &p)
{
    Inputs in;
    in.sys = p.unitSystem;
    const bool six = p.defaults.exteriorWallThickness >= I(6);
    in.stud = I(six ? 5.5 : 3.5);
    in.studName = six ? QStringLiteral("2x6") : QStringLiteral("2x4");
    in.wallHeight = p.defaults.wallHeight;
    const FoundationSettings &f = p.foundation;
    in.footW = f.footingWidth;
    in.footT = f.footingDepth;
    in.frost = std::max(f.frostDepth, I(12));
    in.stemT = f.wallThickness;
    in.stemAbove = std::max(f.stemHeight, I(8));
    in.slabT = std::max(f.slabThickness, I(3.5));
    in.slabAbove = std::max(f.slabAboveGrade, I(6));
    in.joistD = floorJoistDepth(f.joist);
    in.joistName = floorJoistName(f.joist);
    in.joistSpacing = f.joistSpacing;
    in.subfloor = subfloorName(f.subfloorThickness);
    in.pitch = p.roof.pitch > 0 ? p.roof.pitch : 6;
    in.overhang = p.roof.overhang;
    in.siding = sidingName(p.exterior.siding);
    in.roofing = roofingName(p.exterior.roofing);
    in.trusses = p.roof.framing == RoofFraming::Trusses;
    return in;
}

// Drawing helpers, in model millimetres with y up.
struct Pen {
    SectionDrawing &d;
    void shape(SectionPart part, Polygon poly) { d.shapes.push_back({part, std::move(poly)}); }
    void rect(SectionPart part, double x0, double y0, double x1, double y1)
    {
        shape(part, {{std::min(x0, x1), std::min(y0, y1)}, {std::max(x0, x1), std::min(y0, y1)},
                     {std::max(x0, x1), std::max(y0, y1)}, {std::min(x0, x1), std::max(y0, y1)}});
    }
    void line(Vec2 a, Vec2 b) { d.lines.push_back({a, b}); }
    void dash(Vec2 a, Vec2 b) { d.dashed.push_back({a, b}); }
    void note(Vec2 at, const QString &text, bool left = false) { d.callouts.push_back({at, text, left}); }
    void dim(Vec2 a, Vec2 b, double offset, const QString &text = {}) { d.dims.push_back({a, b, offset, text}); }
    // A zig-zag break line across x0..x1 at height y.
    void breakX(double x0, double x1, double y)
    {
        const double m = (x0 + x1) / 2, h = I(1.5);
        line({x0 - I(1), y}, {m - h / 2, y});
        line({m - h / 2, y}, {m - h / 4, y + h});
        line({m - h / 4, y + h}, {m + h / 4, y - h});
        line({m + h / 4, y - h}, {m + h / 2, y});
        line({m + h / 2, y}, {x1 + I(1), y});
    }
    void breakY(double y0, double y1, double x)
    {
        const double m = (y0 + y1) / 2, h = I(1.5);
        line({x, y0 - I(1)}, {x, m - h / 2});
        line({x, m - h / 2}, {x + h, m - h / 4});
        line({x + h, m - h / 4}, {x - h, m + h / 4});
        line({x - h, m + h / 4}, {x, m + h / 2});
        line({x, m + h / 2}, {x, y1 + I(1)});
    }
    // Two rebar dots (end view) at height y between x0 and x1.
    void rebarEnds(double x0, double x1, double y, int count)
    {
        for (int i = 0; i < count; ++i) {
            const double x = count == 1 ? (x0 + x1) / 2 : x0 + (x1 - x0) * i / (count - 1);
            rect(SectionPart::Steel, x - I(0.25), y - I(0.25), x + I(0.25), y + I(0.25));
        }
    }
    // An anchor bolt standing in concrete from y0 up to y1 at x, with a hook, washer and nut.
    void anchorBolt(double x, double y0, double y1, double washerAt)
    {
        rect(SectionPart::Steel, x - I(0.25), y0, x + I(0.25), y1);
        rect(SectionPart::Steel, x - I(0.25), y0, x + I(2), y0 + I(0.5));
        rect(SectionPart::Steel, x - I(1.5), washerAt, x + I(1.5), washerAt + I(0.25));
        rect(SectionPart::Steel, x - I(0.5), washerAt + I(0.25), x + I(0.5), washerAt + I(0.75));
    }
    // A stud wall seen in section above a sill line at y, its outside face at x
    // (outside to the left), `tall` high, with sheathing, siding, insulation and drywall.
    void wallStub(const Inputs &in, double x, double y, double tall, bool plate = true)
    {
        const double s = in.stud;
        double base = y;
        if (plate) {
            rect(SectionPart::LumberEnd, x, base, x + s, base + I(1.5));
            base += I(1.5);
        }
        rect(SectionPart::Framing, x, base, x + s, y + tall);
        rect(SectionPart::Insulation, x + I(0.5), base + I(2), x + s - I(0.5), y + tall);
        rect(SectionPart::Board, x - I(0.5), y - I(1), x, y + tall);           // sheathing
        rect(SectionPart::Siding, x - I(1.25), y + I(1), x - I(0.5), y + tall); // cladding
        rect(SectionPart::Board, x + s, base, x + s + I(0.5), y + tall);       // drywall
        breakX(x - I(1.5), x + s + I(0.5), y + tall);
    }
};

const QString kVerify = QStringLiteral("Verify against the code edition and amendments adopted by the jurisdiction.");

// ------------------------------------------------------------- foundations

void continuousFooting(const Project &, const Inputs &in, Pen &d)
{
    // Stem wall centred on the footing; grade at y = 0, outside to the left.
    const double W = in.footW, T = in.footT, t = in.stemT;
    const double bottom = -in.frost, top = in.stemAbove;
    d.rect(SectionPart::Earth, -W / 2 - I(14), bottom - I(6), W / 2 + I(14), 0);
    d.rect(SectionPart::Concrete, -W / 2, bottom, W / 2, bottom + T);
    d.rect(SectionPart::Concrete, -t / 2, bottom + T, t / 2, top);
    d.rebarEnds(-W / 2 + I(3), W / 2 - I(3), bottom + I(3), 2);
    d.rect(SectionPart::Steel, -I(0.25), bottom + I(3), I(0.25), bottom + T + I(16));  // vertical dowel
    d.line({-W / 2 - I(14), 0}, {-t / 2, 0});
    d.line({t / 2, 0}, {W / 2 + I(14), 0});
    d.anchorBolt(0, top - I(7), top + I(2.5), top + I(1.5));
    d.rect(SectionPart::LumberEnd, -t / 2, top, -t / 2 + in.stud, top + I(1.5));
    d.wallStub(in, -t / 2, top + I(1.5), I(14), false);
    d.dim({-W / 2, bottom}, {W / 2, bottom}, -I(4));
    d.dim({W / 2, bottom}, {W / 2, bottom + T}, -I(4));
    d.dim({-W / 2 - I(14), 0}, {-W / 2 - I(14), bottom}, -I(3), in.len(in.frost) + QStringLiteral(" min."));
    d.dim({t / 2 + I(8), 0}, {t / 2 + I(8), top}, -I(2));
    d.note({-W / 2 + I(2), bottom + T / 2},
           QStringLiteral("Concrete footing %1 wide x %2 thick, on undisturbed soil or compacted fill; 2,500 psi min.")
               .arg(in.len(W), in.len(T)), true);
    d.note({-W / 2 + I(3), bottom + I(3)}, QStringLiteral("(2) #4 bars continuous, 3\" clear of the soil"), true);
    d.note({-W / 2 - I(10), -I(4)}, QStringLiteral("Bottom of footing %1 below grade min. (frost depth), and 12\" min. below undisturbed soil")
                                        .arg(in.len(in.frost)), true);
    d.note({t / 2, top - I(10)}, QStringLiteral("%1 concrete stem wall").arg(in.len(t)));
    d.note({I(0.25), bottom + T + I(10)}, QStringLiteral("#4 dowel at 48\" o.c. where required, hooked into footing"));
    d.note({I(0), top + I(1)}, QStringLiteral("1/2\" anchor bolt, 7\" min. embedment, at 6' o.c. max. and 12\" from plate ends"));
    d.note({-t / 2 + in.stud / 2, top + I(0.75)}, QStringLiteral("Preservative-treated sill plate on sill gasket"));
    d.note({-t / 2 + I(1), I(1)}, QStringLiteral("Finish grade sloped away 6\" in the first 10'"), true);
}

void monoSlab(const Project &, const Inputs &in, Pen &d)
{
    const double top = in.slabAbove, slab = in.slabT;
    const double edgeW = std::max(in.footW, I(12));
    const double bottom = std::min(-in.frost, top - I(12));
    const double gravel = I(4);
    const double run = I(48);
    d.rect(SectionPart::Earth, -I(16), bottom - I(6), run, 0);
    d.rect(SectionPart::Earth, edgeW, bottom - I(6), run, top - slab - gravel);
    d.rect(SectionPart::Gravel, edgeW + I(4), top - slab - gravel, run, top - slab);
    d.shape(SectionPart::Concrete, {{0, bottom}, {edgeW, bottom}, {edgeW + I(4), top - slab - gravel}, {edgeW + I(4), top - slab},
                                    {run, top - slab}, {run, top}, {0, top}});
    d.line({-I(16), 0}, {0, 0});
    d.line({edgeW + I(4), top - slab}, {run, top - slab});  // vapor retarder
    d.rebarEnds(I(3), edgeW - I(3), bottom + I(3), 2);
    d.rebarEnds(I(3), edgeW - I(3), top - I(3), 2);
    d.anchorBolt(I(1.75) + in.stud / 2, top - I(7), top + I(2.5), top + I(1.5));
    d.wallStub(in, 0, top, I(16));
    d.breakY(top - slab - I(8), top + I(2), run);
    d.dim({0, bottom}, {edgeW, bottom}, -I(4));
    d.dim({-I(16), 0}, {-I(16), bottom}, -I(3), in.len(-bottom) + QStringLiteral(" min."));
    d.dim({run - I(8), top - slab}, {run - I(8), top}, I(2));
    d.dim({-I(6), 0}, {-I(6), top}, -I(2));
    d.note({I(2), bottom + I(6)}, QStringLiteral("Thickened edge %1 wide, poured with the slab; bottom %2 below grade min.")
                                      .arg(in.len(edgeW), in.len(-bottom)), true);
    d.note({I(3), bottom + I(3)}, QStringLiteral("(2) #4 bars top and bottom, continuous"), true);
    d.note({run - I(12), top - slab / 2}, QStringLiteral("%1 concrete slab (3 1/2\" min.)").arg(in.len(slab)));
    d.note({run - I(12), top - slab}, QStringLiteral("6 mil polyethylene vapor retarder, laps 6\" min."));
    d.note({run - I(16), top - slab - gravel / 2}, QStringLiteral("4\" clean gravel or crushed stone base"));
    d.note({run - I(20), top - slab - gravel - I(4)}, QStringLiteral("Compacted subgrade"));
    d.note({I(1.75) + in.stud / 2, top + I(1)}, QStringLiteral("1/2\" anchor bolts, 7\" embedment, 6' o.c. max., 12\" from plate ends"));
    d.note({-I(1), top - I(2)}, QStringLiteral("Top of slab %1 above grade (8\" min. to wood framing and siding)").arg(in.len(top)), true);
}

void stemWallSlab(const Project &, const Inputs &in, Pen &d)
{
    const double W = in.footW, T = in.footT, t = in.stemT;
    const double top = in.slabAbove, slab = in.slabT, gravel = I(4);
    const double bottom = -in.frost;
    const double xi = t;  // inside face of the stem wall; outside face at x = 0
    const double run = xi + I(40);
    d.rect(SectionPart::Earth, -I(16), bottom - I(6), run, 0);
    d.rect(SectionPart::Earth, xi, bottom - I(6), run, top - slab - gravel);
    d.rect(SectionPart::Gravel, xi + I(1), top - slab - gravel, run, top - slab);
    d.rect(SectionPart::Concrete, t / 2 - W / 2, bottom, t / 2 + W / 2, bottom + T);
    d.rect(SectionPart::Concrete, 0, bottom + T, t, top - slab);
    d.rect(SectionPart::Rigid, xi, top - slab - I(24), xi + I(1), top - slab);
    d.rect(SectionPart::Rigid, xi + I(1), top - slab - gravel - I(1), xi + I(24), top - slab - gravel);
    d.rect(SectionPart::Concrete, 0, top - slab, run, top);
    d.line({-I(16), 0}, {0, 0});
    d.line({xi + I(1), top - slab}, {run, top - slab});
    d.rebarEnds(t / 2 - W / 2 + I(3), t / 2 + W / 2 - I(3), bottom + I(3), 2);
    d.rect(SectionPart::Steel, t / 2 - I(0.25), bottom + I(3), t / 2 + I(0.25), top - slab - I(2));
    d.anchorBolt(I(1.75) + in.stud / 2, top - I(7), top + I(2.5), top + I(1.5));
    d.wallStub(in, 0, top, I(16));
    d.breakY(top - slab - I(8), top + I(2), run);
    d.dim({t / 2 - W / 2, bottom}, {t / 2 + W / 2, bottom}, -I(4));
    d.dim({-I(16), 0}, {-I(16), bottom}, -I(3), in.len(in.frost) + QStringLiteral(" min."));
    d.dim({0, bottom + T}, {t, bottom + T}, -I(2));
    d.note({t / 2 - W / 2 + I(2), bottom + T / 2}, QStringLiteral("Footing %1 x %2 with (2) #4 continuous").arg(in.len(W), in.len(T)), true);
    d.note({I(1), top - slab - I(10)}, QStringLiteral("%1 concrete stem wall, #4 vertical at 48\" o.c.").arg(in.len(t)), true);
    d.note({xi + I(0.5), top - slab - I(12)}, QStringLiteral("Slab edge insulation, rigid foam, R-value per climate zone, 24\" down or across"));
    d.note({run - I(10), top - slab / 2}, QStringLiteral("%1 slab, second pour, on 6 mil vapor retarder").arg(in.len(slab)));
    d.note({run - I(14), top - slab - gravel / 2}, QStringLiteral("4\" gravel base on compacted fill"));
    d.note({I(1.75) + in.stud / 2, top + I(1)}, QStringLiteral("1/2\" anchor bolts, 7\" embedment, 6' o.c. max."));
}

void crawlVented(const Project &, const Inputs &in, Pen &d)
{
    const double W = in.footW, T = in.footT, t = in.stemT;
    const double bottom = -in.frost, top = std::max(in.stemAbove, I(18));
    const double inside = I(60);
    d.rect(SectionPart::Earth, -I(16), bottom - I(6), inside, 0);
    d.rect(SectionPart::Concrete, t / 2 - W / 2, bottom, t / 2 + W / 2, bottom + T);
    d.rect(SectionPart::Concrete, 0, bottom + T, t, top);
    d.line({-I(16), 0}, {0, 0});
    d.line({t, 0}, {inside, 0});
    d.line({t, I(0.1)}, {inside, I(0.1)});  // ground vapor retarder
    d.rebarEnds(t / 2 - W / 2 + I(3), t / 2 + W / 2 - I(3), bottom + I(3), 2);
    // Foundation vent, beyond.
    const double vb = top - I(8.5);
    d.dash({0, vb}, {t, vb});
    d.dash({0, top - I(1)}, {t, top - I(1)});
    // Sill, rim and joists.
    double y = top;
    d.anchorBolt(I(1.75) + I(2.75), top - I(7), top + I(2.5), top + I(1.5));
    d.rect(SectionPart::LumberEnd, I(0.5), y, I(0.5) + I(5.5), y + I(1.5));
    y += I(1.5);
    d.rect(SectionPart::Lumber, I(0.5), y, I(2), y + in.joistD);  // rim
    d.rect(SectionPart::Lumber, I(2), y, inside, y + in.joistD);  // joist, along the drawing
    d.rect(SectionPart::Insulation, I(2), y + I(1), I(10), y + in.joistD - I(1));
    y += in.joistD;
    d.rect(SectionPart::Board, I(0.5), y, inside, y + I(0.75));
    y += I(0.75);
    d.wallStub(in, I(0.5), y, I(14));
    d.breakY(top - I(2), y, inside);
    d.dim({t + I(20), 0}, {t + I(20), top + I(1.5)}, -I(2), QStringLiteral("18\" min. to joists"));
    d.dim({-I(16), 0}, {-I(16), bottom}, -I(3), in.len(in.frost) + QStringLiteral(" min."));
    d.note({t / 2 - W / 2 + I(2), bottom + T / 2}, QStringLiteral("Footing %1 x %2 with (2) #4 continuous").arg(in.len(W), in.len(T)), true);
    d.note({I(0), top - I(5)}, QStringLiteral("Foundation vent beyond: 1 sq ft net per 150 sq ft of crawlspace (1 per 1,500 with a ground vapor retarder), one within 3' of each corner, screened"), true);
    d.note({I(1), I(6)}, QStringLiteral("%1 concrete foundation wall, %2 above grade").arg(in.len(t), in.len(top)), true);
    d.note({inside - I(16), I(0.1)}, QStringLiteral("6 mil polyethylene ground vapor retarder, laps 6\""));
    d.note({I(1.25), top + I(1.5) + in.joistD / 2}, QStringLiteral("%1 rim").arg(in.joistName), true);
    d.note({inside - I(10), top + I(1.5) + in.joistD / 2}, QStringLiteral("%1 floor joists at %2 o.c.").arg(in.joistName, in.len(in.joistSpacing)));
    d.note({I(6), top + I(1.5) + in.joistD / 2}, QStringLiteral("Rim insulation and air seal"));
    d.note({inside - I(12), top + I(1.5) + in.joistD + I(0.4)}, QStringLiteral("%1 subfloor, glued and nailed").arg(in.subfloor));
    d.note({I(3), top + I(0.75)}, QStringLiteral("Treated 2x6 sill on sill gasket; 1/2\" anchor bolts at 6' o.c."), true);
}

void anchorSill(const Project &, const Inputs &in, Pen &d)
{
    const double t = in.stemT, top = 0;
    d.rect(SectionPart::Concrete, 0, top - I(12), t, top);
    d.breakX(0, t, top - I(12));
    d.rect(SectionPart::Membrane, 0, top, I(5.5), top + I(0.25));
    d.rect(SectionPart::LumberEnd, 0, top + I(0.25), I(5.5), top + I(1.75));
    d.anchorBolt(I(2.75), top - I(7), top + I(3), top + I(1.75));
    d.rect(SectionPart::Framing, 0, top + I(1.75), I(5.5), top + I(6));
    d.breakX(0, I(5.5), top + I(6));
    d.dim({t + I(1), top}, {t + I(1), top - I(7)}, I(-2), QStringLiteral("7\" min."));
    d.note({I(2.75), top + I(2.2)}, QStringLiteral("3\" x 3\" x 0.229\" square plate washer and nut (round washer where allowed)"));
    d.note({I(4.5), top + I(1)}, QStringLiteral("2x6 preservative-treated or decay-resistant sill plate"));
    d.note({I(1), top + I(0.1)}, QStringLiteral("Foam sill gasket"), true);
    d.note({I(2.75), top - I(5)}, QStringLiteral("1/2\" anchor bolt, 7\" min. into concrete"), true);
    d.note({t / 2, top - I(10)}, QStringLiteral("Foundation wall or thickened slab edge"), true);
    d.note({I(4), top + I(5)}, QStringLiteral("Bolts at 6' o.c. max., within 12\" of each plate end and splice, 2 per plate piece min. "
                                             "Bolt centred in the plate, 1 3/4\" from its edges min."));
}

void padFooting(const Project &, const Inputs &in, Pen &d)
{
    const double W = I(24), T = I(10);
    const double bottom = -std::max(in.frost, I(12));
    d.rect(SectionPart::Earth, -W / 2 - I(10), bottom - I(6), W / 2 + I(10), 0);
    d.rect(SectionPart::Concrete, -W / 2, bottom, W / 2, bottom + T);
    d.rect(SectionPart::Concrete, -I(5), bottom + T, I(5), I(2));  // pier
    d.rebarEnds(-W / 2 + I(3), W / 2 - I(3), bottom + I(3), 3);
    d.line({-W / 2 - I(10), 0}, {-I(5), 0});
    d.line({I(5), 0}, {W / 2 + I(10), 0});
    d.rect(SectionPart::Steel, -I(2.75), I(2), I(2.75), I(3.25));  // post base
    d.rect(SectionPart::Steel, -I(3), I(3.25), -I(2.75), I(7));
    d.rect(SectionPart::Steel, I(2.75), I(3.25), I(3), I(7));
    d.rect(SectionPart::Lumber, -I(2.75), I(3.25), I(2.75), I(30));
    d.breakX(-I(2.75), I(2.75), I(30));
    d.dim({-W / 2, bottom}, {W / 2, bottom}, -I(4));
    d.dim({W / 2, bottom}, {W / 2, bottom + T}, -I(4));
    d.dim({-W / 2 - I(10), 0}, {-W / 2 - I(10), bottom}, -I(3), in.len(-bottom) + QStringLiteral(" min."));
    d.note({-W / 2 + I(2), bottom + T / 2}, QStringLiteral("Pad footing %1 x %1 x %2 thick min. (size for the post load and soil bearing)")
                                                .arg(in.len(W), in.len(T)), true);
    d.note({-W / 2 + I(3), bottom + I(3)}, QStringLiteral("#4 bars at 8\" o.c. each way"), true);
    d.note({I(4), I(1)}, QStringLiteral("Concrete pier, 1\" min. above floor or grade"));
    d.note({I(2.9), I(5)}, QStringLiteral("Post base connector rated for the post's load and uplift; separates the wood from the concrete"));
    d.note({0, I(20)}, QStringLiteral("6x6 or 4x4 post, treated where within 8\" of the ground"), true);
}

// ------------------------------------------------------------- floors and walls

void sillRimJoist(const Project &, const Inputs &in, Pen &d)
{
    const double t = in.stemT, top = 0;
    d.rect(SectionPart::Concrete, 0, top - I(14), t, top);
    d.breakX(0, t, top - I(14));
    d.anchorBolt(I(2.75), top - I(7), top + I(2.5), top + I(1.5));
    double y = top;
    d.rect(SectionPart::Membrane, 0, y, I(5.5), y + I(0.25));
    d.rect(SectionPart::LumberEnd, 0, y + I(0.25), I(5.5), y + I(1.75));
    y += I(1.75);
    d.rect(SectionPart::Lumber, 0, y, I(1.5), y + in.joistD);
    d.rect(SectionPart::Lumber, I(1.5), y, I(36), y + in.joistD);
    d.rect(SectionPart::Rigid, I(1.5), y + I(0.5), I(3.5), y + in.joistD - I(0.5));
    d.rect(SectionPart::Insulation, I(3.5), y + I(0.5), I(9), y + in.joistD - I(0.5));
    d.breakY(top - I(2), y + in.joistD + I(1), I(36));
    y += in.joistD;
    d.rect(SectionPart::Board, 0, y, I(36), y + I(0.75));
    y += I(0.75);
    d.rect(SectionPart::Board, -I(0.5), top + I(1.75), 0, y + I(10));  // sheathing lapping the rim and sill
    d.rect(SectionPart::LumberEnd, 0, y, in.stud, y + I(1.5));
    d.rect(SectionPart::Framing, 0, y + I(1.5), in.stud, y + I(10));
    d.breakX(-I(0.5), in.stud, y + I(10));
    const double rimMid = top + I(1.75) + in.joistD / 2;
    d.note({I(0.75), rimMid}, QStringLiteral("%1 rim joist, toe-nailed to sill with 8d at 6\" o.c.").arg(in.joistName), true);
    d.note({I(20), rimMid}, QStringLiteral("%1 floor joists at %2 o.c., (3) 8d toe-nails to sill each").arg(in.joistName, in.len(in.joistSpacing)));
    d.note({I(2.5), rimMid + I(2)}, QStringLiteral("Rigid foam or spray foam at the rim, sealed to the sill and subfloor (air barrier)"));
    d.note({I(6), rimMid - I(2)}, QStringLiteral("Rim insulation, R-value per climate zone"));
    d.note({I(24), y - I(0.4)}, QStringLiteral("%1 subfloor, glued, 8d at 6\" edges / 12\" field").arg(in.subfloor));
    d.note({in.stud / 2, y + I(0.75)}, QStringLiteral("%1 bottom plate, 16d at 16\" o.c. through subfloor into joists or rim").arg(in.studName));
    d.note({-I(0.25), y + I(6)}, QStringLiteral("Wall sheathing lapped over the rim onto the sill"), true);
    d.note({I(2), top + I(1)}, QStringLiteral("Treated sill on gasket, 1/2\" anchor bolts at 6' o.c."), true);
    d.dim({I(36), top + I(1.75)}, {I(36), top + I(1.75) + in.joistD}, -I(3));
}

void headerOpening(const Project &, const Inputs &in, Pen &d)
{
    // Elevation of a window opening in an exterior wall. Floor at y = 0.
    const double ro = I(36.5), roH = I(48.5), head = I(82.5);
    const double H = in.wallHeight;
    const QString header = headerSize(ro, true);
    const double hd = header.contains(QLatin1String("12")) ? I(11.25) : header.contains(QLatin1String("10")) ? I(9.25)
                      : header.contains(QLatin1String("8"))  ? I(7.25) : I(5.5);
    const double x0 = 0, x1 = ro;  // rough opening
    const double plate = I(1.5);
    d.rect(SectionPart::Lumber, x0 - I(20), 0, x1 + I(20), plate);
    d.rect(SectionPart::Lumber, x0 - I(20), H - plate * 2, x1 + I(20), H - plate);
    d.rect(SectionPart::Lumber, x0 - I(20), H - plate, x1 + I(20), H);
    auto stud = [&](double x, double y0, double y1) { d.rect(SectionPart::Lumber, x, y0, x + I(1.5), y1); };
    stud(x0 - I(3), plate, H - plate * 2);       // king
    stud(x1 + I(1.5), plate, H - plate * 2);     // king
    stud(x0 - I(1.5), plate, head);              // jack
    stud(x1, plate, head);                       // jack
    d.rect(SectionPart::Lumber, x0 - I(1.5), head, x1 + I(1.5), head + hd);  // header
    const double sill = head - roH;
    d.rect(SectionPart::Lumber, x0, sill - plate, x1, sill);
    for (double x = x0 + I(14.5); x < x1 - I(1); x += I(16)) {
        stud(x, plate, sill - plate);
        stud(x, head + hd, H - plate * 2);
    }
    stud(x0 - I(19), plate, H - plate * 2);
    stud(x1 + I(17.5), plate, H - plate * 2);
    d.dim({x0, head}, {x1, head}, I(4) + hd, QStringLiteral("R.O. %1").arg(in.len(ro)));
    d.dim({x1, sill}, {x1, head}, -I(6), QStringLiteral("R.O. %1").arg(in.len(roH)));
    d.dim({x0 - I(20), 0}, {x0 - I(20), head}, I(3));
    d.note({x0 + ro / 2, head + hd / 2}, QStringLiteral("Header: %1 for this opening (Table R602.7(1)); size each opening for its span and load").arg(header));
    d.note({x0 - I(0.75), head - I(12)}, QStringLiteral("Jack studs: 1 for openings to 6' (more by table)"), true);
    d.note({x0 - I(2.25), H - I(20)}, QStringLiteral("King studs full height, by Table R602.7.5"), true);
    d.note({x0 + I(14.5) + I(0.75), H - I(6)}, QStringLiteral("Cripples at stud spacing"));
    d.note({x0 + ro / 2, sill - plate / 2}, QStringLiteral("Flat sill, (2) for openings over 4' (optional)"));
    d.note({x0 + I(15), sill - I(12)}, QStringLiteral("Cripples under the sill at stud spacing"));
    d.note({x0 + I(10), H - plate}, QStringLiteral("Double top plate, lapped 24\" min. at splices"));
}

void portalFrame(const Project &, const Inputs &in, Pen &d)
{
    // Portal frame with hold-downs (PFH) beside a garage door. Elevation; floor at y = 0.
    const double door = I(96), H = std::min(in.wallHeight, I(120)), panel = I(24);
    const double head = I(84);
    const double hd = I(11.25), plate = I(1.5);
    const double x0 = 0, x1 = panel, x2 = x1 + door, x3 = x2 + panel;
    d.rect(SectionPart::Concrete, x0 - I(6), -I(10), x3 + I(6), 0);
    d.rect(SectionPart::Lumber, x0, 0, x1, plate);
    d.rect(SectionPart::Lumber, x2, 0, x3, plate);
    d.rect(SectionPart::Lumber, x0, H - plate * 2, x3, H);
    d.line({x0, H - plate}, {x3, H - plate});
    // Header, continuous over the panels and the opening.
    d.rect(SectionPart::Lumber, x0, head, x3, head + hd);
    auto stud = [&](double x, double y0, double y1) { d.rect(SectionPart::Lumber, x, y0, x + I(1.5), y1); };
    for (double x : {x0, x0 + I(1.5)})
        stud(x, plate, head);  // double end post with hold-down
    for (double x : {x3 - I(3), x3 - I(1.5)})
        stud(x, plate, head);
    stud(x1 - I(3), plate, head);  // king beside the opening
    stud(x1 - I(1.5), plate, head);  // jack
    stud(x2, plate, head);
    stud(x2 + I(1.5), plate, head);
    for (double x = x0 + I(14.5); x < x3 - I(3); x += I(16))
        stud(x, head + hd, H - plate * 2);
    // Hold-downs and straps.
    d.rect(SectionPart::Steel, x0 + I(3), plate, x0 + I(3.4), plate + I(14));
    d.rect(SectionPart::Steel, x3 - I(3.4), plate, x3 - I(3), plate + I(14));
    d.rect(SectionPart::Steel, x0 + I(3), -I(8), x0 + I(3.4), plate + I(1));
    d.rect(SectionPart::Steel, x3 - I(3.4), -I(8), x3 - I(3), plate + I(1));
    d.rect(SectionPart::Steel, x1 - I(3), head - I(12), x1 - I(2.6), head + I(6));
    d.rect(SectionPart::Steel, x2 + I(2.6), head - I(12), x2 + I(3), head + I(6));
    // Sheathing panels, dashed nailing grid on the header.
    d.dash({x0, plate}, {x0, H});
    d.dash({x1, plate}, {x1, H});
    d.dash({x2, plate}, {x2, H});
    d.dash({x3, plate}, {x3, H});
    for (double y = head + I(3); y < head + hd; y += I(3))
        d.dash({x0, y}, {x1, y}), d.dash({x2, y}, {x3, y});
    d.dim({x0, 0}, {x1, 0}, -I(16), QStringLiteral("%1 min.").arg(in.len(panel)));
    d.dim({x1, 0}, {x2, 0}, -I(16), QStringLiteral("Opening 18' max."));
    d.dim({x3, 0}, {x3, H}, -I(4), QStringLiteral("%1 (10' max.)").arg(in.len(H)));
    d.note({x0 + panel / 2, head + hd / 2}, QStringLiteral("Header 3\" x 11 1/4\" net min. (built-up or engineered), continuous over the panels; "
                                                          "sheathing nailed to it at 3\" o.c. in a grid"), true);
    d.note({x0 + I(3.2), plate + I(10)}, QStringLiteral("Hold-down each end, 3,500 lb min. (one story or top story; 4,200 lb on the first of two stories under the 2021 IRC; verify edition), to a 5/8\" anchor in the footing"), true);
    d.note({x1 - I(2.8), head - I(6)}, QStringLiteral("Strap, header to jack and king, 1,000 lb min., on the side opposite the sheathing"));
    d.note({x0 + panel / 2, head / 2}, QStringLiteral("7/16\" wood structural panel, one piece full height, 8d common at 3\" o.c. edges, 12\" field"), true);
    d.note({x0 + I(1.5), H - plate}, QStringLiteral("Top plate to header: (2) rows 16d sinkers at 3\" o.c."), true);
    d.note({x2 + I(0.75), head / 2}, QStringLiteral("Jack and king studs, double 2x min."));
    d.note({(x0 + x3) / 2, -I(5)}, QStringLiteral("Footing and anchorage continuous under the panels per foundation plan"));
}

// ------------------------------------------------------------- roof

void trussToPlate(const Project &, const Inputs &in, Pen &d)
{
    const double s = in.stud;
    const double plateTop = 0;
    d.rect(SectionPart::Framing, 0, -I(30), s, plateTop - I(3));
    d.rect(SectionPart::LumberEnd, 0, plateTop - I(3), s, plateTop - I(1.5));
    d.rect(SectionPart::LumberEnd, 0, plateTop - I(1.5), s, plateTop);
    d.rect(SectionPart::Board, -I(0.5), -I(30), 0, plateTop + I(1));
    d.rect(SectionPart::Siding, -I(1.25), -I(30), -I(0.5), plateTop - I(1));
    d.rect(SectionPart::Board, s, -I(30), s + I(0.5), plateTop - I(3));
    d.breakX(-I(1.25), s + I(0.5), -I(30));
    // Truss heel: top chord at the roof slope, bottom chord flat.
    const double slope = in.pitch / 12.0;
    const double cd = I(3.5);
    const double len = I(40);
    d.rect(SectionPart::Lumber, -I(1.25), plateTop, len, plateTop + cd);
    const double topY = plateTop + cd;  // heel height at the outside face, standard heel
    const double over = -std::max(in.overhang, I(6));
    const double rise = cd / std::cos(std::atan(slope));
    d.shape(SectionPart::Lumber, {{over, topY + slope * (over - 0) - I(1)}, {len, topY + slope * len - I(1)},
                                  {len, topY + slope * len - I(1) + rise}, {over, topY + slope * over - I(1) + rise}});
    d.shape(SectionPart::Steel, {{I(2), plateTop + I(1)}, {I(14), plateTop + I(1) + slope * I(12)}, {I(14), plateTop + I(3) + slope * I(12)},
                                 {I(2), plateTop + I(3)}});  // gusset plate
    // Uplift connector on the inside face.
    d.rect(SectionPart::Steel, s + I(0.5), plateTop - I(6), s + I(0.65), plateTop + I(3));
    d.breakY(topY - I(2), topY + slope * len + rise, len);
    d.note({s + I(0.6), plateTop}, QStringLiteral("Uplift connector at each truss, truss to top plate: rated for the uplift in Table R802.11 "
                                                  "for this wind speed, span and exposure (___ lb), or as the truss drawings require"));
    d.note({I(2), plateTop - I(0.75)}, QStringLiteral("Double top plate; connector or strap continuing to the studs for a load path to the foundation"), true);
    d.note({I(10), plateTop + I(2)}, QStringLiteral("Truss heel bearing on the plate: (3) 16d toe-nails min. per Table R602.3(1), plus connector"));
    d.note({len - I(10), topY + slope * (len - I(10)) + rise / 2}, QStringLiteral("Roof trusses at 24\" o.c., %1/12 slope, by truss maker's design").arg(in.pitch));
    d.note({s / 2, -I(20)}, QStringLiteral("%1 studs at 16\" o.c.").arg(in.studName), true);
}

// ------------------------------------------------------------- decks

void deckLedger(const Project &, const Inputs &in, Pen &d)
{
    // House rim on the right, deck ledger and joist to the left. Top of subfloor at y = 0.
    const double rimD = in.joistD;
    const double rim0 = -rimD - I(0.75);
    d.rect(SectionPart::Lumber, 0, rim0, I(1.5), rim0 + rimD);              // house rim
    d.rect(SectionPart::Lumber, I(1.5), rim0, I(20), rim0 + rimD);          // house joist
    d.rect(SectionPart::Board, 0, -I(0.75), I(20), 0);
    d.rect(SectionPart::Board, -I(0.5), rim0 - I(4), 0, I(12));             // sheathing
    d.breakY(rim0 - I(1), I(12), I(20));
    // WRB and flashing.
    d.rect(SectionPart::Membrane, -I(0.6), rim0 - I(4), -I(0.5), I(12));
    const double ledgerTop = -I(1.5);
    const double ledgerD = I(9.25);
    d.rect(SectionPart::Lumber, -I(0.5) - I(1.5), ledgerTop - ledgerD, -I(0.5), ledgerTop);
    d.shape(SectionPart::Membrane, {{-I(0.5), ledgerTop + I(4)}, {-I(0.4), ledgerTop + I(4)}, {-I(0.4), ledgerTop + I(0.1)},
                                    {-I(2.6), ledgerTop + I(0.1)}, {-I(2.6), ledgerTop - I(0.6)}, {-I(2.5), ledgerTop - I(0.6)},
                                    {-I(2.5), ledgerTop}, {-I(0.5), ledgerTop}});
    // Deck joist in a hanger.
    d.rect(SectionPart::Lumber, -I(40), ledgerTop - I(7.25) - I(0.5), -I(2), ledgerTop - I(0.5));
    d.rect(SectionPart::Steel, -I(4.5), ledgerTop - I(8), -I(2), ledgerTop - I(7.75));
    d.rect(SectionPart::Steel, -I(4.5), ledgerTop - I(7.75), -I(4.25), ledgerTop - I(2));
    d.rect(SectionPart::Lumber, -I(40), ledgerTop - I(0.5), -I(2.5), ledgerTop + I(0.5));  // decking
    d.breakY(ledgerTop - I(9), ledgerTop + I(1), -I(40));
    // Through-bolts or lag screws, two rows staggered.
    for (double y : {ledgerTop - I(2), ledgerTop - ledgerD + I(2)}) {
        d.rect(SectionPart::Steel, -I(2.5), y - I(0.25), I(2.25), y + I(0.25));
        d.rect(SectionPart::Steel, -I(2.75), y - I(0.6), -I(2.5), y + I(0.6));
    }
    d.dim({-I(2), ledgerTop}, {-I(2), ledgerTop - I(2)}, -I(2), QStringLiteral("2\" min."));
    d.dim({-I(2), ledgerTop - ledgerD + I(2)}, {-I(2), ledgerTop - ledgerD}, -I(2), QStringLiteral("3/4\"-2\""));
    d.note({-I(1.25), ledgerTop - ledgerD / 2}, QStringLiteral("2x8 min. treated ledger, not narrower than the deck joists"), true);
    d.note({-I(0.25), ledgerTop - I(2)}, QStringLiteral("1/2\" through-bolts with washers, or 1/2\" lag screws, spacing per Table R507.9.1.3(1); "
                                                         "staggered in 2 rows, 2\" from the top and ends"), true);
    d.note({-I(1.5), ledgerTop + I(0.1)}, QStringLiteral("Corrosion-resistant flashing over the ledger, tucked under the WRB above, with a drip"), true);
    d.note({I(0.75), rim0 + rimD / 2}, QStringLiteral("House rim or band joist, %1 min. 2x. Do not fasten to brick veneer, cantilevers or I-joist rims without blocking").arg(in.joistName));
    d.note({-I(20), ledgerTop - I(4)}, QStringLiteral("Deck joist in a hanger rated for the joist, hot-dip galvanized or stainless"), true);
    d.note({-I(20), ledgerTop}, QStringLiteral("Decking, 1/8\" to 1/4\" below the door sill"), true);
    d.note({-I(0.55), I(8)}, QStringLiteral("WRB lapped over the flashing, shingle style"));
}

void deckFooting(const Project &, const Inputs &in, Pen &d)
{
    const double W = I(18), T = I(8);
    const double bottom = -std::max(in.frost, I(12));
    d.rect(SectionPart::Earth, -W / 2 - I(10), bottom - I(6), W / 2 + I(10), 0);
    d.rect(SectionPart::Concrete, -W / 2, bottom, W / 2, bottom + T);
    d.rect(SectionPart::Concrete, -I(5), bottom + T, I(5), I(2));
    d.line({-W / 2 - I(10), 0}, {-I(5), 0});
    d.line({I(5), 0}, {W / 2 + I(10), 0});
    d.rect(SectionPart::Steel, -I(2.75), I(2), I(2.75), I(3));
    d.rect(SectionPart::Steel, -I(0.25), I(-6), I(0.25), I(2));
    d.rect(SectionPart::Steel, -I(3), I(3), -I(2.75), I(7));
    d.rect(SectionPart::Steel, I(2.75), I(3), I(3), I(7));
    d.rect(SectionPart::Lumber, -I(2.75), I(3), I(2.75), I(30));
    d.breakX(-I(2.75), I(2.75), I(30));
    d.dim({-W / 2, bottom}, {W / 2, bottom}, -I(4));
    d.dim({-W / 2 - I(10), 0}, {-W / 2 - I(10), bottom}, -I(3), in.len(-bottom) + QStringLiteral(" min."));
    d.note({-W / 2 + I(2), bottom + T / 2}, QStringLiteral("Footing size per Table R507.3.1 for the tributary area and soil bearing (%1 shown)").arg(in.len(W)), true);
    d.note({-I(4), -I(4)}, QStringLiteral("Bottom of footing below frost depth and 12\" min. below grade"), true);
    d.note({I(3), I(5)}, QStringLiteral("Post base with uplift resistance, hot-dip galvanized or stainless, cast in or anchored"));
    d.note({0, I(20)}, QStringLiteral("6x6 treated post (Table R507.4 for height); 4x4 only where the table allows"), true);
}

// ------------------------------------------------------------- stairs

void stairSection(const Project &p, const Inputs &in, Pen &d)
{
    const double floorToFloor = p.defaults.wallHeight + p.defaults.floorStructure;
    const int risers = std::max(2, int(std::ceil(floorToFloor / p.defaults.maxRiser - 1e-6)));
    const double rise = floorToFloor / risers, run = std::max(p.defaults.treadDepth, I(10));
    const int treads = risers - 1;
    const double nosing = I(1);
    // Floors.
    d.rect(SectionPart::Board, -I(36), -I(1), 0, 0);
    d.rect(SectionPart::Board, treads * run, floorToFloor - I(1), treads * run + I(36), floorToFloor);
    d.rect(SectionPart::Lumber, treads * run, floorToFloor - I(1) - in.joistD, treads * run + I(36), floorToFloor - I(1));
    // Treads and risers.
    for (int i = 0; i < treads; ++i) {
        const double x = i * run, y = (i + 1) * rise;
        d.rect(SectionPart::Lumber, x - nosing, y - I(1), x + run, y);
        d.rect(SectionPart::Board, x - I(0.75), y - rise, x, y - I(1));
    }
    d.rect(SectionPart::Board, treads * run - I(0.75), floorToFloor - rise, treads * run, floorToFloor - I(1));
    // Stringer line and handrail.
    d.shape(SectionPart::Framing, {{0, 0}, {I(10), 0}, {treads * run, floorToFloor - rise - I(10)}, {treads * run, floorToFloor - I(1) - in.joistD},
                                   {treads * run - I(2), floorToFloor - I(1) - in.joistD}, {0, I(2)}});
    const double railH = I(36);
    d.line({-nosing, rise + railH}, {treads * run - run - nosing, floorToFloor - rise + railH});
    d.line({-nosing, rise + railH + I(1.5)}, {treads * run - run - nosing, floorToFloor - rise + railH + I(1.5)});
    // Headroom.
    d.dash({0, I(80) + rise}, {treads * run, floorToFloor + I(80) - rise});
    d.dim({-nosing, 0}, {-nosing, rise}, I(6), in.len(rise));
    d.dim({0, rise}, {run, rise}, I(4) + rise, in.len(run));
    d.dim({treads * run + I(36), 0}, {treads * run + I(36), floorToFloor}, -I(6),
          QStringLiteral("%1 risers = %2").arg(risers).arg(in.len(floorToFloor)));
    d.note({run * 0.5, rise}, QStringLiteral("Riser %1 (7 3/4\" max.), tread %2 (10\" min.); largest and smallest within 3/8\"")
                                  .arg(in.len(rise), in.len(run)), true);
    d.note({run * 1.5, 2 * rise + railH}, QStringLiteral("Handrail 34\" to 38\" above the nosings, graspable (1 1/4\" to 2\" round), 1 1/2\" from the wall, "
                                                         "continuous, ends returned"));
    d.note({run * 3, I(80) + rise + 3 * rise}, QStringLiteral("6' 8\" min. headroom, measured from the nosing line"));
    d.note({-nosing, rise - I(0.5)}, QStringLiteral("Nosing 3/4\" to 1 1/4\" where treads are under 11\"; open risers no 4\" sphere"), true);
    d.note({run * 2, rise}, QStringLiteral("2x12 stringers, 3 1/2\" min. throat; 36\" min. clear width"));
    d.note({run * 4, 4 * rise - I(10)}, QStringLiteral("Enclosed space under the stair: 1/2\" gypsum on walls, under the stair and soffits"), true);
}

// ------------------------------------------------------------- fire separation

void garageWall(const Project &, const Inputs &in, Pen &d)
{
    // Plan-section through the wall between the garage (left) and the house (right).
    const double s = I(3.5);
    d.rect(SectionPart::Board, -I(0.5), 0, 0, I(30));         // garage side gypsum
    d.rect(SectionPart::Framing, 0, 0, s, I(30));
    for (double y : {I(1), I(17)})
        d.rect(SectionPart::LumberEnd, 0, y, s, y + I(1.5));
    d.rect(SectionPart::Insulation, I(0.25), I(3), s - I(0.25), I(16.5));
    d.rect(SectionPart::Insulation, I(0.25), I(19), s - I(0.25), I(30));
    d.rect(SectionPart::Board, s, 0, s + I(0.5), I(30));
    d.breakX(-I(0.5), s + I(0.5), 0);
    d.breakX(-I(0.5), s + I(0.5), I(30));
    d.note({-I(0.25), I(8)}, QStringLiteral("Garage side: 1/2\" gypsum board min., joints taped (5/8\" Type X on a ceiling with habitable rooms above)"), true);
    d.note({s / 2, I(1.75)}, QStringLiteral("2x studs at 16\" o.c."));
    d.note({s / 2, I(10)}, QStringLiteral("Insulation where the wall separates the garage from conditioned space"));
    d.note({s + I(0.25), I(24)}, QStringLiteral("House side: 1/2\" gypsum board"));
    d.note({-I(0.25), I(26)}, QStringLiteral("Door to the house: solid wood or solid-core 1 3/8\" min., or 20-minute rated; self-closing where required. "
                                             "No openings into a sleeping room. Ducts through the wall 26 gage steel, no openings into the garage"), true);
    (void)in;
}

struct Drawer {
    const char *id;
    std::function<void(const Project &, const Inputs &, Pen &)> draw;
};

const std::vector<Drawer> &drawers()
{
    static const std::vector<Drawer> list = {
        {"FD-01", continuousFooting}, {"FD-02", monoSlab},     {"FD-03", stemWallSlab}, {"FD-04", crawlVented},
        {"FD-10", anchorSill},        {"FD-13", padFooting},   {"FL-01", sillRimJoist}, {"WF-02", headerOpening},
        {"BR-02", portalFrame},       {"RF-01", trussToPlate}, {"DK-01", deckLedger},   {"DK-06", deckFooting},
        {"ST-01", stairSection},      {"FS-01", garageWall},
    };
    return list;
}

} // namespace

const std::vector<DetailInfo> &detailCatalog()
{
    static const std::vector<DetailInfo> list = {
#include "detailcatalog.inc"
    };
    return list;
}

const DetailInfo *detailInfo(const QString &id)
{
    for (const DetailInfo &d : detailCatalog())
        if (d.id == id)
            return &d;
    return nullptr;
}

bool detailIsDrawn(const QString &id)
{
    return std::any_of(drawers().begin(), drawers().end(), [&](const Drawer &d) { return id == QLatin1String(d.id); });
}

QStringList drawnDetails()
{
    QStringList out;
    for (const DetailInfo &d : detailCatalog())
        if (detailIsDrawn(d.id))
            out << d.id;
    return out;
}

SectionDrawing buildDetail(const Project &project, const QString &id)
{
    SectionDrawing d;
    d.unitSystem = project.unitSystem;
    for (const Drawer &dr : drawers())
        if (id == QLatin1String(dr.id)) {
            Pen pen{d};
            dr.draw(project, inputsOf(project), pen);
            d.fit();
            const double pad = I(3);
            d.xMin -= pad, d.xMax += pad, d.yMin -= pad, d.yMax += pad;
            break;
        }
    return d;
}

QStringList suggestedDetails(const Project &p)
{
    QStringList ids;
    auto add = [&](const char *id) {
        if (detailIsDrawn(QString::fromLatin1(id)) && !ids.contains(QString::fromLatin1(id)))
            ids << QString::fromLatin1(id);
    };
    switch (p.foundation.kind) {
    case FoundationKind::Slab: add("FD-02"); break;
    case FoundationKind::StemWallSlab: add("FD-03"); add("FD-01"); break;
    case FoundationKind::Crawlspace: add("FD-04"); add("FL-01"); add("FD-13"); break;
    case FoundationKind::Basement: add("FD-01"); add("FL-01"); add("FD-13"); break;
    }
    add("FD-10");
    add("WF-02");
    if (p.roof.enabled && p.roof.framing == RoofFraming::Trusses)
        add("RF-01");
    const bool garage = std::any_of(p.rooms().begin(), p.rooms().end(), [](const Room &r) { return roomTypeOf(r) == RoomType::Garage; });
    const bool garageDoor = std::any_of(p.openings().begin(), p.openings().end(),
                                        [](const Opening &o) { return o.kind == OpeningKind::Door && o.doorStyle == DoorStyle::Garage; });
    if (garage || garageDoor) {
        add("FS-01");
        add("BR-02");
    }
    const bool decks = std::any_of(p.decks().begin(), p.decks().end(), [](const Deck &d) { return d.kind == OutdoorKind::Deck; });
    if (decks) {
        add("DK-01");
        add("DK-06");
    }
    if (!p.stairs().empty())
        add("ST-01");
    return ids;
}

QString standardDetailNote()
{
    return QStringLiteral("These details are prescriptive guidance drawn for this plan. %1 Items marked by design, and anything "
                          "outside the IRC's prescriptive limits, need a design professional. Connector capacities are minimums; "
                          "use a listed product that meets them and install it per its listing.")
        .arg(kVerify);
}

QString detailNote(const Project &p) { return p.detailNote.trimmed().isEmpty() ? standardDetailNote() : p.detailNote; }

QStringList detailsOnSheets(const Project &p)
{
    QStringList out;
    for (const QString &id : p.details)
        if (detailIsDrawn(id) && !out.contains(id))
            out << id;
    return out;
}

DetailRef detailRef(const Project &p, const QString &id)
{
    DetailRef ref;
    const int index = int(detailsOnSheets(p).indexOf(id));
    if (index < 0)
        return ref;
    ref.number = index % kDetailsPerSheet + 1;
    for (const NumberedSheet &n : numberedSheets(p))
        if (n.sheet.kind == SheetKind::Details) {
            const QString first = n.number.section(QLatin1Char(' '), 0, 0);
            const QChar prefix = first.at(0);
            const int start = first.mid(2).toInt();
            ref.sheet = QStringLiteral("%1-%2").arg(prefix).arg(start + index / kDetailsPerSheet);
        }
    return ref;
}

} // namespace hewn
