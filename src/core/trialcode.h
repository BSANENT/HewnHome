#pragma once

#include <QDate>
#include <QString>

// The 30-day trial. A trial build asks for a code the first time it opens; once the code
// is accepted, HewnHome works for kTrialDays counting that day, then stops.
//
// For now there is one code, "30dayfree", checked in codeAccepted(). When codes come from a
// server, replace that one function (and keep the rest): evaluate() only needs the date the
// trial started.
namespace hewn::trial {

inline constexpr int kTrialDays = 30;

// The one place a code is checked. Case, spaces and dashes don't matter.
bool codeAccepted(const QString &code);

enum class State { Unlocked, NeedCode, Expired };

struct Status {
    State state = State::NeedCode;
    QDate expires;           // the last day it works
    int daysLeft = 0;        // counting today, so 1 on the last day
    bool clockBack = false;  // the computer's date is earlier than one already seen
    QDate today;             // the date that counts (the later of the clock and lastSeen)
    QString message;
};

// started: the day the code was accepted (invalid if never). today: the computer's date.
// lastSeen: the latest date HewnHome has seen before (invalid if none). If the clock has
// been set back, the later date counts, so winding the clock back does not stretch a trial.
Status evaluate(const QDate &started, const QDate &today, const QDate &lastSeen);

} // namespace hewn::trial
