#pragma once
// The builder's side of a job, saved with the plan: energy code inputs,
// how a bid is priced and paid, the contract plan that change orders are
// measured against, and the job folder (photos, permits, inspections, notes).
// Plain data; the working-out is in energy.h, bid.h, changeorder.h and jobfolder.h.
#include "units.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <map>
#include <vector>

namespace hewn {

// Insulation and windows as built, for the energy code check (energy.h).
// Zero means "work it out": the wall cavity from the framing, the climate zone
// from the project information.
struct EnergySettings {
    int climateZone = 0;          // 1 to 8; 0: read from Project information, else 5
    bool marine = false;          // zone 4 marine (4C) uses the zone 5 table
    double wallCavityR = 0;       // 0: R-21 in 2x6 walls, R-13 in 2x4
    double wallContinuousR = 0;   // foam or insulated sheathing outside the studs
    double ceilingR = 49;         // attic floor
    double floorR = 30;           // framed floor over a crawlspace or unheated space
    double basementWallR = 10;    // continuous, on the basement walls
    double crawlWallR = 0;        // a sealed crawlspace with insulated walls instead of an insulated floor
    double slabEdgeR = 10;
    double slabEdgeDepth = units::inches(48);
    double windowU = 0.30;
    double windowSHGC = 0.25;
    double doorU = 0.20;          // insulated steel or fibreglass entry door
    double ach50 = 3.0;           // blower door target, air changes per hour at 50 Pa
    // Outdoor design temperatures for the heating and cooling loads, °F;
    // kNoDesignTemp: the climate zone's usual (see manualj.h).
    static constexpr double kNoDesignTemp = -999;
    double heatingDesignF = kNoDesignTemp, coolingDesignF = kNoDesignTemp;
    std::map<std::uint64_t, double> openingU;  // a door or window's own U-factor, by its id
    bool operator==(const EnergySettings &) const = default;
};

struct PaymentDraw {
    QString name;
    double percent = 0;
    bool operator==(const PaymentDraw &) const = default;
};

// How a bid is put together on top of the cost estimate (costs.h).
struct BidSettings {
    double laborRate = 65;         // dollars an hour for a crew member, for labour hours
    int validDays = 30;            // the price holds this long
    QString scope;                 // the work in plain words; empty: written from the plan
    QString exclusions;            // empty: the usual list
    QString terms;                 // empty: the usual terms
    std::vector<PaymentDraw> draws;  // empty: the usual schedule
    bool operator==(const BidSettings &) const = default;
};
std::vector<PaymentDraw> defaultDraws();

// A change order already given to the client, kept for the job's running total.
struct ChangeOrderRecord {
    int number = 0;
    QString date;          // yyyy-MM-dd
    QString description;
    double amount = 0;     // dollars, negative for a credit
    bool operator==(const ChangeOrderRecord &) const = default;
};

// The plan as signed: change orders price the difference from it.
struct ContractBaseline {
    QByteArray json;       // the project as it was, compact JSON (without its own baseline)
    QString date;          // yyyy-MM-dd
    QString label;         // "Contract plan", "Rev B", ...
    double amount = 0;     // the contract price then
    std::vector<ChangeOrderRecord> changeOrders;
    bool empty() const { return json.isEmpty(); }
    bool operator==(const ContractBaseline &) const = default;
};

enum class JobEntryKind { Photo, Permit, Inspection, Note, Document };
constexpr JobEntryKind kLastJobEntryKind = JobEntryKind::Document;
QString jobEntryKindName(JobEntryKind k);

// One thing in the job folder. Files (photos, scans, PDFs) are copied into a
// folder beside the plan file; `file` is the name inside it.
struct JobEntry {
    QString id;            // stable, for edits
    JobEntryKind kind = JobEntryKind::Note;
    QString title;
    QString date;          // yyyy-MM-dd
    QString notes;
    QString file;          // in the job folder; empty for a note
    // Permits: number, who issued it, when it runs out. Inspections: type,
    // inspector, and the result ("Passed", "Failed", "Partial", "Scheduled").
    QString number, issuer, expires;
    QString inspector, result;
    bool operator==(const JobEntry &) const = default;
};

struct ContractData {
    EnergySettings energy;
    BidSettings bid;
    ContractBaseline baseline;
    std::vector<JobEntry> job;
    bool operator==(const ContractData &) const = default;
};

QJsonObject contractDataToJson(const ContractData &d);
ContractData contractDataFromJson(const QJsonObject &o);

} // namespace hewn
