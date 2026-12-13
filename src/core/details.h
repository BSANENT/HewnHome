#pragma once
// The construction detail library: standard details a permit set needs
// (footings, sills, headers, portal frames, uplift connectors, deck ledgers,
// stairs, fire separation), each drawn from HewnHome's own geometry and sized
// from the plan: footing and frost depth, wall and joist sizes, roof slope.
//
// Every drawing here is original. Connectors are shown generically with the
// capacity they need, never as a maker's model, and every sheet carries a
// note to check the details against the code the jurisdiction has adopted.
#include "section.h"

#include <QString>
#include <QStringList>
#include <map>
#include <vector>

namespace hewn {

// One entry of the catalog: what a detail is and what it must say.
struct DetailInfo {
    QString id;        // "FD-01"
    QString category;  // "Foundations"
    QString title;     // "Continuous footing at exterior bearing wall"
    QString purpose;
    QString callouts;  // what the detail has to call out
    QString refs;      // 2021 IRC sections
    int tier = 1;      // 1 core, 2 common, 3 specialty
};

// Every detail in the catalog, drawn or not, in catalog order.
const std::vector<DetailInfo> &detailCatalog();
const DetailInfo *detailInfo(const QString &id);
// The details HewnHome can draw so far.
bool detailIsDrawn(const QString &id);
QStringList drawnDetails();

// Draws a detail for this project. Empty when it isn't drawn yet.
SectionDrawing buildDetail(const Project &project, const QString &id);

// The details this plan most likely needs on its permit set, from what is in it:
// the foundation kind, a garage, decks, stairs, and so on. Only drawn ones.
QStringList suggestedDetails(const Project &project);

// The note every details sheet carries, unless the plan has its own.
QString standardDetailNote();
QString detailNote(const Project &project);

// How many details go on one sheet.
constexpr int kDetailsPerSheet = 4;

// The plan's details that can be drawn, in sheet order.
QStringList detailsOnSheets(const Project &project);
// Where a detail is in the plan set: its number on its sheet (1-4) and the
// sheet number ("A-7"), for detail bubbles. Empty sheet when it isn't on one.
struct DetailRef {
    int number = 0;
    QString sheet;
};
DetailRef detailRef(const Project &project, const QString &id);
// All of them at once (one pass over the plan set).
std::map<QString, DetailRef> detailRefs(const Project &project);

} // namespace hewn
