#pragma once
// Span checks for the framing: floor joists, ceiling joists, rafters, headers
// and girders, worked out the way the IRC span tables are (2021 IRC Tables
// R502.3.1(2), R802.4.1(1) to (8), R802.5.1(1) and R602.7(1), which come from
// the AWC span tables): allowable bending, shear and deflection of #2 lumber
// of the chosen species, with the size, repetitive-member and load-duration
// factors of the NDS. Spans are horizontal clear spans between bearings.
// Engineered and steel beams use typical published design values. For layout
// and permits; the lumber yard, truss maker or an engineer confirms the final
// sizes.
#include "drafting.h"  // PlanIssue
#include "model.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace hewn {

// ------------------------------------------------------------ lumber and loads

enum class LumberSpecies { DouglasFirLarch, HemFir, SouthernPine, SprucePineFir };
constexpr LumberSpecies kLastLumberSpecies = LumberSpecies::SprucePineFir;
QString lumberSpeciesName(LumberSpecies s);  // "Douglas fir-larch #2"
// The framing lumber written in Project Info (loosely: "DF", "hem fir", "SYP",
// "SPF"); Douglas fir-larch when it is empty or not recognised.
LumberSpecies lumberSpecies(const Project &project);
LumberSpecies parseLumberSpecies(const QString &text);

// Reference design values for #2 dimension lumber (NDS Supplement Tables 4A
// and 4B), psi. `fb` includes the size factor for that depth.
struct LumberValues {
    double fb = 0, fv = 0, e = 0, fcPerp = 0;
};
// `nominalDepth`: 4, 6, 8, 10 or 12 (a 2x10 is 10).
LumberValues lumberValues(LumberSpecies species, int nominalDepth);
double actualDepthIn(int nominalDepth);  // 2x10: 9.25

// The loads the checks use, psf. Snow is the ground snow load from Project
// Info, applied to the roof as the IRC rafter tables do; the roof live load
// (20 psf) governs where it is larger.
struct DesignLoads {
    double groundSnow = 0;     // 0 when Project Info has none
    bool snowGiven = false;
    double roofLive = 20, roofDead = 10;  // roof dead 20 under concrete tile
    double ceilingDead = 10;
    double floorLive = 40, floorDead = 10;
    double atticLive = 20, atticDead = 10;  // ceiling joists: attic with limited storage
    double wallDead = 10;      // per square foot of wall above a header
    double roofLoad() const { return std::max(groundSnow, roofLive); }
    double roofDuration() const { return groundSnow > roofLive ? 1.15 : 1.25; }  // CD: snow, or roof live
};
DesignLoads designLoads(const Project &project);
// "30 psf", "30", "1.4 kPa" -> psf; 0 when nothing can be read.
double parsePsf(const QString &text);

// One member's loads: live and dead psf over its spacing, the load-duration
// factor and the deflection limit (L/x on the live load).
struct MemberLoad {
    double live = 40, dead = 10;
    double duration = 1.0;
    double deflection = 360;
};
// Allowable horizontal clear span, inches, of one sawn #2 joist or rafter at
// `spacingIn` on centre (repetitive member).
double sawnSpanIn(LumberSpecies species, int nominalDepth, double spacingIn, const MemberLoad &load);

// A beam or header's section and design values (psi, in, in³, in⁴, in²).
struct BeamSection {
    double fb = 0, fv = 0, e = 0, fcPerp = 625;
    double s = 0, i = 0, area = 0;
    double width = 0, depth = 0;
    bool steel = false;  // no load-duration factor
};
BeamSection headerSection(const Project &project, const QString &headerName);  // a HeaderOption name
BeamSection girderSection(const Project &project, const QString &beamKey);     // a BeamSize key
// Allowable clear span, inches, for a uniform line load (plf): total load for
// bending and shear, `livePlf` for deflection at L/`deflection`.
double beamSpanIn(const BeamSection &b, double totalPlf, double livePlf, double duration, double deflection);

// ------------------------------------------------------------ sizes picked from the tables

// The smallest sawn size ("2x8") at `spacing` that spans `clearSpan` with the
// project's loads, or the next thing to do when 2x12 won't ("2x12" all the same:
// the check flags it).
QString rafterSizeFor(const Project &project, double clearSpan, double spacing = units::inches(16));
QString floorJoistSizeFor(const Project &project, double clearSpan, double spacing = units::inches(16));
QString ceilingJoistSizeFor(const Project &project, double clearSpan, double spacing = units::inches(16));

// What a door or window header carries, as a uniform load along it (plf).
struct HeaderLoad {
    double total = 0, live = 0;  // plf
    double duration = 1.15;
    double deflection = 240;
    bool bearing = false;        // carries joists, rafters or trusses (else only the wall over it)
    QString carries;             // "roof and ceiling, 14' 2\" of it", "floor above and roof"
};
HeaderLoad headerLoad(const Project &project, const Opening &opening);
// The smallest header that carries it (worked out, not the opening's own choice).
QString autoHeaderFor(const Project &project, const Opening &opening);

// ------------------------------------------------------------ the checks

enum class SpanKind { FloorJoists, CeilingJoists, Rafters, Header, Girder };
QString spanKindName(SpanKind k);  // "Floor joists"

struct SpanCheck {
    SpanKind kind = SpanKind::FloorJoists;
    Id level = 0;          // the storey the members are over (headers: the wall's storey)
    Id id = 0;             // headers: the opening; girders: the beam (0 when worked out)
    QString member;        // "2x10 @ 16\" o.c.", "(2) 2x10"
    double span = 0;       // clear span on the plan, mm
    double allowed = 0;    // what the member can span, mm (0 with checked = false)
    Vec2 a, b;             // the span drawn on the plan
    bool checked = true;   // false: trusses and I-joists, sized by their maker
    QString basis;         // "40 psf live, 10 dead, L/360"
    QString needs;         // the smallest that works, when this one doesn't
    QString note;          // anything else worth saying: "2 jack studs each end"
    bool ok() const { return !checked || span <= allowed + 1.0; }
    QString label(units::System system) const;   // for the plan: "2x10 @ 16\": 13' 4\" of 15' 7\""
    QString summary(units::System system) const; // a sentence for the checker
};

// The longest clear span of the members over a storey, and where it is.
struct ClearSpan {
    double span = 0;   // clear, between faces of the bearing walls (mm)
    Vec2 a, b;         // along the members, at the bearing wall faces
    bool valid = false;
};
ClearSpan longestClearSpan(const Project &project, Id level);

// Everything on one storey (0: every storey, plus the girders under the first floor).
std::vector<SpanCheck> spanChecks(const Project &project, Id level = 0);
// Failing checks as plan issues ("Structure"), each with a fix where there is one.
std::vector<PlanIssue> spanIssues(const Project &project);
// Fix for a header issue: gives the opening the header it needs.
bool fixHeaderSpan(Project &project, Id opening);

} // namespace hewn
