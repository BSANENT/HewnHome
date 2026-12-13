#pragma once
// A bid package for the client, built on the cost estimate (costs.h): the
// price by trade with overhead, profit, tax and contingency spread over the
// trades, labor hours at the crew rate, the scope in plain words, what is
// left out, the terms and the payment schedule. The app prints it as a
// proposal PDF; the priced takeoff goes out as CSV.
#include "costs.h"

#include <QDate>
#include <QString>
#include <vector>

namespace hewn {

struct BidTrade {
    QString name;
    double material = 0, labor = 0;  // before markup
    double hours = 0;                // labor at the bid's crew rate
    double price = 0;                // to the client: its share of the total
};

struct BidPayment {
    QString name;
    double percent = 0, amount = 0;
};

struct BidPackage {
    CostEstimate estimate;
    std::vector<BidTrade> trades;
    std::vector<BidPayment> payments;
    double price = 0;        // the bid total (the estimate's total)
    double laborHours = 0;
    QString scope, exclusions, terms;
    QDate date, validUntil;
};

BidPackage bidPackage(const Project &project, QDate date = QDate::currentDate());

// The work in a paragraph, from the plan: size, floors, bedrooms and baths,
// foundation, framing, roof and siding.
QString describeScope(const Project &project);
QString defaultExclusions();
QString defaultTerms(int validDays);

QString proposalHtml(const Project &project, const BidPackage &bid);
// Every priced line with its labor and its price after markup, then the trades.
QString bidCsv(const BidPackage &bid);

} // namespace hewn
