#include "trialcode.h"

#include <QLocale>
#include <QObject>

namespace hewn::trial {

bool codeAccepted(const QString &code)
{
    QString plain;
    for (const QChar c : code)
        if (!c.isSpace() && c != QLatin1Char('-'))
            plain += c.toLower();
    return plain == QLatin1String("30dayfree");
}

Status evaluate(const QDate &started, const QDate &today, const QDate &lastSeen)
{
    Status s;
    QDate now = today;
    // A day of slack covers time zones and travel.
    if (lastSeen.isValid() && today.isValid() && today < lastSeen.addDays(-1))
        s.clockBack = true;
    if (lastSeen.isValid() && (!now.isValid() || lastSeen > now))
        now = lastSeen;
    s.today = now;

    if (!started.isValid()) {
        s.state = State::NeedCode;
        s.message = QObject::tr("Enter your trial code to start your free %1-day trial of HewnHome.").arg(kTrialDays);
        return s;
    }
    s.expires = started.addDays(kTrialDays - 1);
    s.daysLeft = int(now.daysTo(s.expires)) + 1;
    if (s.daysLeft <= 0) {
        s.state = State::Expired;
        s.daysLeft = 0;
        s.message = QObject::tr("Your free trial of HewnHome ended on %1. Thank you for trying it.\n\n"
                                "Please delete this copy of HewnHome (drag it from Applications to the Trash) "
                                "and get the updated version.")
                        .arg(QLocale().toString(s.expires, QLocale::LongFormat));
        if (s.clockBack)
            s.message += QLatin1Char(' ')
                         + QObject::tr("(Your computer's date is set earlier than HewnHome last saw, so the later date counts.)");
        return s;
    }
    s.state = State::Unlocked;
    return s;
}

} // namespace hewn::trial
