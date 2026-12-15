// The 30-day trial: the trial code, when it runs out, and winding the clock back.
#include "trialcode.h"

#include <QTest>

using namespace hewn;
using trial::State;

class TestTrial : public QObject {
    Q_OBJECT
private slots:
    void theCode()
    {
        QVERIFY(trial::codeAccepted(QStringLiteral("30dayfree")));
        QVERIFY(trial::codeAccepted(QStringLiteral("  30DayFree \n")));
        QVERIFY(trial::codeAccepted(QStringLiteral("30-day-free")));
        QVERIFY(!trial::codeAccepted(QString()));
        QVERIFY(!trial::codeAccepted(QStringLiteral("30dayfre")));
        QVERIFY(!trial::codeAccepted(QStringLiteral("60dayfree")));
    }

    void needsACodeFirst()
    {
        const trial::Status s = trial::evaluate({}, QDate(2027, 1, 1), {});
        QCOMPARE(s.state, State::NeedCode);
        QCOMPARE(s.today, QDate(2027, 1, 1));
        QVERIFY(!s.message.isEmpty());
    }

    void thirtyDaysCountingTheFirst()
    {
        const QDate start(2027, 1, 1);
        trial::Status s = trial::evaluate(start, start, start);
        QCOMPARE(s.state, State::Unlocked);
        QCOMPARE(s.daysLeft, 30);
        QCOMPARE(s.expires, QDate(2027, 1, 30));

        s = trial::evaluate(start, QDate(2027, 1, 30), {});   // the last day still works
        QCOMPARE(s.state, State::Unlocked);
        QCOMPARE(s.daysLeft, 1);

        s = trial::evaluate(start, QDate(2027, 1, 31), {});
        QCOMPARE(s.state, State::Expired);
        QCOMPARE(s.daysLeft, 0);
        QVERIFY(!s.message.isEmpty());
    }

    void clockSetBackDoesNotStretchTheTrial()
    {
        // Started Jan 1, HewnHome saw Feb 5, and the clock is now wound back to Jan 10.
        trial::Status s = trial::evaluate(QDate(2027, 1, 1), QDate(2027, 1, 10), QDate(2027, 2, 5));
        QVERIFY(s.clockBack);
        QCOMPARE(s.state, State::Expired);
        QCOMPARE(s.today, QDate(2027, 2, 5));

        // A day back (time zones) is not counted as tampering.
        s = trial::evaluate(QDate(2027, 1, 1), QDate(2027, 1, 10), QDate(2027, 1, 11));
        QVERIFY(!s.clockBack);
        QCOMPARE(s.state, State::Unlocked);
        QCOMPARE(s.daysLeft, 20);
    }
};

QTEST_GUILESS_MAIN(TestTrial)
#include "test_trial.moc"
