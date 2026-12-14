#pragma once
// Room-by-room heating and cooling loads in the manner of ACCA Manual J:
// conduction through each room's exterior walls, windows, doors, ceiling and
// floor at the outdoor design temperatures, solar gain through the glass by
// the way it faces, air leakage from the blower door target, people and the
// kitchen, and duct losses. The envelope comes from the energy settings (R and
// U values), the design temperatures from the climate zone unless set. The
// totals size the equipment (Manual S: the next size up) and each room's share
// sets its airflow and supply registers on the heating and cooling plan.
// A designer's estimate, not a signed Manual J report.
#include "model.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace hewn {

struct DesignConditions {
    double heatingOutdoor = 5, coolingOutdoor = 90;  // °F, 99% and 1% design
    double heatingIndoor = 70, coolingIndoor = 75;
    double grains = 25;   // outdoor less indoor moisture at the cooling design, grains per lb
    bool fromZone = true; // worked out from the climate zone (not set by hand)
    int zone = 5;
    QString zoneText;     // "5A"
};
// Typical design temperatures for the climate zone; EnergySettings overrides them.
DesignConditions designConditions(const Project &project);

struct RoomLoad {
    Id room = 0;
    Id level = 0;
    QString name;
    double area = 0;              // sq ft
    double heating = 0;           // BTU/h
    double coolingSensible = 0, coolingLatent = 0;  // BTU/h
    double cfm = 0;               // supply air
    int registers = 1;
    QString registerSize;         // "4x12"
    QString branch;               // "7\"" flex
    double cooling() const { return coolingSensible + coolingLatent; }
    // Where the heat goes, for the report: walls, windows, doors, ceiling, floor, air, people, kitchen, ducts.
    struct Part {
        QString name;
        double heating = 0, cooling = 0;
    };
    std::vector<Part> parts;
};

struct LoadReport {
    DesignConditions design;
    std::vector<RoomLoad> rooms;
    double heating = 0, coolingSensible = 0, coolingLatent = 0;
    double infiltrationCfm = 0;
    double blowerCfm = 0;
    double coolingTons = 0;       // nominal equipment, to the half ton
    int heatingBtu = 0;           // heating equipment output, rounded up
    double cooling() const { return coolingSensible + coolingLatent; }
    bool empty() const { return rooms.empty(); }
    QStringList notes;
};
LoadReport manualJ(const Project &project);
// The report as a small HTML page and as CSV.
QString loadReportHtml(const Project &project, const LoadReport &report);
QString loadReportCsv(const LoadReport &report);

} // namespace hewn
