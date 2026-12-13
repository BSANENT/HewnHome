#pragma once
// Door and window schedules: every door and window grouped by type and size,
// with a mark (D1, W1, ...) that also labels it on the floor plan.
#include "model.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace hewn {

struct ScheduleEntry {
    QString mark;        // "D1", "W3"
    OpeningKind kind = OpeningKind::Door;
    QString type;        // "Hinged door", "Double hung window"
    double width = 0, height = 0, sill = 0;
    bool exterior = false;  // in an exterior wall
    QString header;      // the header over it
    int count = 0;
    QStringList locations;  // rooms it opens into, "Kitchen / Hall"
    QString notes;       // "Exterior, insulated, keyed lock", "Tempered: in a bathroom"
    std::vector<Id> openings;
};

std::vector<ScheduleEntry> doorSchedule(const Project &project);
std::vector<ScheduleEntry> windowSchedule(const Project &project);
// The schedule mark for a door or window, or empty.
QString scheduleMark(const Project &project, Id opening);
// Cabinets grouped by order code, door style and finish.
struct CabinetEntry {
    QString code;          // "B24", "W3030"
    QString name;          // "Base cabinet"
    double width = 0, depth = 0, height = 0;
    QString doors;         // "Shaker"
    QString top;           // "Quartz, tile backsplash"
    int count = 0;
    QStringList rooms;
    QString notes;         // "End panel left, crown"
};
std::vector<CabinetEntry> cabinetSchedule(const Project &project);

// Room finishes: floor, base, walls and ceiling for every named room.
struct RoomFinishEntry {
    QString number;       // "101"
    QString name;
    QString level;
    double area = 0;
    QString floor, base, walls, ceiling;
    double ceilingHeight = 0;
    QString notes;
};
std::vector<RoomFinishEntry> roomFinishSchedule(const Project &project);

// One schedule as an HTML table: "doors", "windows", "cabinets" or "rooms".
QString scheduleHtml(const Project &project, const QString &part);
// The schedules a layout view can show, as (key, name).
std::vector<std::pair<QString, QString>> schedulePartNames();

// The schedules as comma-separated text, for a spreadsheet.
QString schedulesCsv(const Project &project);
// The schedules as HTML tables, for the screen and the plan set.
QString schedulesHtml(const Project &project, const QString &title);

} // namespace hewn
