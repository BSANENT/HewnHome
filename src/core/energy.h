#pragma once
// The energy code check, like REScheck's: each part of the envelope with its
// area, its U-factor as built and the most the code allows, then the total
// heat loss (UA) of the house against the same house built to code. It goes
// by the 2021 IECC (Tables R402.1.2 and R402.1.3). Local amendments vary, so
// it is a designer's check, not the official compliance certificate.
#include "model.h"

#include <QString>
#include <vector>

namespace hewn {

// The climate zone used: the energy setting, else the number in Project
// information's climate zone ("5A", "Zone 4 Marine"), else 5.
int energyClimateZone(const Project &p, bool *marine = nullptr);

// 2021 IECC Table R402.1.2: the most each assembly may let through (U-factor).
struct CodeUFactors {
    double fenestration, skylight, ceiling, frameWall, floor, basementWall, crawlWall;
};
CodeUFactors codeUFactors(int zone, bool marine = false);

// 2021 IECC Table R402.1.3, in words, for the same parts ("R-60", "20+5ci or 13+10ci").
struct CodeRValues {
    QString ceiling, frameWall, floor, basementWall, slab, crawlWall;
};
CodeRValues codeRValues(int zone, bool marine = false);

// U-factor of a wood-framed wall (studs 16" apart) with cavity and continuous insulation.
double frameWallU(double cavityR, double continuousR, double studDepthInches);
double ceilingU(double r);
double framedFloorU(double r);
double belowGradeWallU(double r);  // basement or crawlspace wall, with the soil

struct EnergyAssembly {
    QString name;         // "Ceiling under attic", "Walls, 2x6 R-21", "Windows", ...
    double area = 0;      // square feet
    QString asBuilt;      // "R-49", "U-0.30"
    double u = 0;         // as built
    double codeU = 0;     // the most allowed
    QString codeR;        // the prescriptive R-value, in words
    double ua() const { return u * area; }
    double codeUA() const { return codeU * area; }
    bool passes() const { return u <= codeU + 1e-9; }
};

struct EnergyReport {
    int zone = 5;
    bool marine = false;
    std::vector<EnergyAssembly> assemblies;
    double ua = 0, codeUA = 0;  // BTU per hour per °F
    double conditionedArea = 0;  // square feet
    double wallArea = 0, windowArea = 0;  // gross exterior wall and window, square feet
    bool passesUA() const { return ua <= codeUA + 1e-9; }
    double marginPercent() const { return codeUA > 0 ? (codeUA - ua) / codeUA * 100 : 0; }
    double windowToWall() const { return wallArea > 0 ? windowArea / wallArea : 0; }
    // Mandatory items that the UA trade-off does not cover (slab edge, SHGC,
    // air leakage) and other notes, each a sentence; failures start with "Fails:".
    QStringList requirements;
    bool passes() const;  // UA, and none of the requirements fail
};

EnergyReport energyReport(const Project &project);

// When the UA check fails: single changes that would make it pass, cheapest
// sort first ("Add R-5 continuous insulation outside the wall sheathing").
QStringList energySuggestions(const Project &project);

// The report as a small HTML page (for printing or a PDF) and as CSV.
QString energyReportHtml(const Project &project, const EnergyReport &report);
QString energyReportCsv(const EnergyReport &report);

} // namespace hewn
