#pragma once
// The job's information (ProjectInfo in model.h): its fields by name for the
// form and the cover sheet, an area summary from the rooms, and JSON.
#include "model.h"

#include <QJsonObject>
#include <QString>
#include <vector>

namespace hewn {

struct InfoField {
    const char *key;      // "owner"
    const char *label;    // "Owner"
    const char *group;    // "Job", "Code and loads", "Permits and utilities", "Team"
    QString ProjectInfo::*member;
};
const std::vector<InfoField> &projectInfoFields();

// The value shown for a field: its own, or worked out (the project name from
// the plan set, the frost depth from the foundation).
QString projectInfoValue(const Project &p, const InfoField &field);

// Areas for the cover: heated floor area per floor and in all, garage, porches and decks.
struct AreaLine {
    QString name;
    double area = 0;  // mm²
};
struct AreaSummary {
    std::vector<AreaLine> floors;   // living area per floor
    double living = 0, garage = 0, porches = 0, decks = 0;
};
AreaSummary areaSummary(const Project &p);

QJsonObject projectInfoToJson(const ProjectInfo &info);
ProjectInfo projectInfoFromJson(const QJsonObject &o);

} // namespace hewn
