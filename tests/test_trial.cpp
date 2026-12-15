// Trial codes: the Ed25519 check against RFC 8032 vectors, and codes made by
// tools/trialcodes/hewn_trial.py with a throwaway test key (seed 00 01 02 … 1f).
#include "ed25519.h"
#include "trialcode.h"

#include <QTest>

using namespace hewn;

namespace {
QByteArray hex(const char *s) { return QByteArray::fromHex(s); }

const QByteArray kTestKey = hex("03a107bff3ce10be1d70dd18e74bc09967e4d6309ba50d5f1ddc8664125531b8");
// Works through 2027-01-14, serial 12345678.
const QString kCode = QStringLiteral(
    "HH-0425A4-HMASW1-4HM0EF-02EYWR-JC81YY-NM1RAP-XGPB6Q-2RE41Y-DCCE2Y-522VEQ-7K78HN-B9D25E-8VP5ZE-JY1J3P-5F2976-1EQ2QV-FE3QCR-A93D9A-C2E418");
// Same date, signed with a different key.
const QString kForeign = QStringLiteral(
    "HH-0425A0-00000M-CEM7Y2-5FRYBZ-N1J37J-2GBTQ6-DTDVCM-3FAKZP-RW3072-V31E3D-4S8QGH-N2C62J-0QV181-5R4WKH-KJRRE3-XFKR7S-FFC6Z0-S555MT-1FSM08");
} // namespace

class TestTrial : public QObject {
    Q_OBJECT
private slots:
    void rfc8032Vectors()
    {
        const QByteArray pk1 = hex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a");
        const QByteArray sig1 = hex("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b");
        QVERIFY(ed25519::verify(pk1, {}, sig1));
        QVERIFY(!ed25519::verify(pk1, "x", sig1));

        const QByteArray pk3 = hex("fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025");
        const QByteArray sig3 = hex("6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a");
        QVERIFY(ed25519::verify(pk3, hex("af82"), sig3));
        QVERIFY(!ed25519::verify(pk1, hex("af82"), sig3));
        QByteArray bent = sig3;
        bent[10] = char(bent[10] ^ 1);
        QVERIFY(!ed25519::verify(pk3, hex("af82"), bent));
        QVERIFY(!ed25519::verify(pk3, hex("af82"), sig3.left(63)));
    }

    void base32RoundTrip()
    {
        const QByteArray bytes = hex("00ff10203040506070");
        bool ok = false;
        QCOMPARE(trial::decodeBase32(trial::encodeBase32(bytes), &ok), bytes);
        QVERIFY(ok);
        trial::decodeBase32(QStringLiteral("ABCU"), &ok);   // U is not a digit
        QVERIFY(!ok);
    }

    void readsAGoodCode()
    {
        const trial::Code c = trial::parse(kCode, kTestKey);
        QVERIFY2(c.ok, qPrintable(c.error));
        QCOMPARE(c.expires, QDate(2027, 1, 14));
        QCOMPARE(c.serial, 0x12345678u);
    }

    void forgivingAboutHowItIsTyped()
    {
        QString loose = kCode.toLower();
        loose.remove(QLatin1Char('-'));
        loose = QStringLiteral("  ") + loose.left(40) + QStringLiteral("\n") + loose.mid(40) + QStringLiteral(" ");
        QVERIFY(trial::parse(loose, kTestKey).ok);
        QString noPrefix = kCode.mid(3);
        QVERIFY(trial::parse(noPrefix, kTestKey).ok);
        QString confusable = kCode;   // O for 0 and l for 1 still read right
        confusable.replace(QLatin1Char('0'), QLatin1Char('O')).replace(QLatin1Char('1'), QLatin1Char('l'));
        confusable.replace(0, 2, QStringLiteral("HH"));
        QVERIFY(trial::parse(confusable, kTestKey).ok);
    }

    void refusesBadCodes()
    {
        QVERIFY(!trial::parse(QString(), kTestKey).ok);
        QVERIFY(!trial::parse(kCode.left(kCode.size() - 6), kTestKey).ok);
        QVERIFY(!trial::parse(kForeign, kTestKey).ok);
        // Change the date digits: the signature no longer matches.
        QString edited = kCode;
        edited[5] = edited[5] == QLatin1Char('B') ? QLatin1Char('C') : QLatin1Char('B');
        QVERIFY(!trial::parse(edited, kTestKey).ok);
    }

    void evaluateStates()
    {
        using trial::State;
        // No key built in: open as normal.
        QCOMPARE(trial::evaluate({}, QDate(2027, 1, 1), {}, {}).state, State::Unlocked);
        QCOMPARE(trial::evaluate({}, QDate(2027, 1, 1), {}, kTestKey).state, State::NeedCode);
        QCOMPARE(trial::evaluate(QStringLiteral("HH-NOPE"), QDate(2027, 1, 1), {}, kTestKey).state, State::Invalid);

        trial::Status s = trial::evaluate(kCode, QDate(2026, 12, 16), {}, kTestKey);
        QCOMPARE(s.state, State::Unlocked);
        QCOMPARE(s.daysLeft, 30);
        QCOMPARE(s.lastSeen, QDate(2026, 12, 16));

        s = trial::evaluate(kCode, QDate(2027, 1, 14), {}, kTestKey);   // the last day still works
        QCOMPARE(s.state, State::Unlocked);
        QCOMPARE(s.daysLeft, 1);

        s = trial::evaluate(kCode, QDate(2027, 1, 15), {}, kTestKey);
        QCOMPARE(s.state, State::Expired);
        QVERIFY(!s.message.isEmpty());
    }

    void clockSetBackDoesNotStretchTheTrial()
    {
        // HewnHome saw Jan 20; the clock is now wound back to Jan 1.
        trial::Status s = trial::evaluate(kCode, QDate(2027, 1, 1), QDate(2027, 1, 20), kTestKey);
        QVERIFY(s.clockBack);
        QCOMPARE(s.state, trial::State::Expired);
        QCOMPARE(s.lastSeen, QDate(2027, 1, 20));

        // A day back (time zones) is not counted as tampering.
        s = trial::evaluate(kCode, QDate(2027, 1, 1), QDate(2027, 1, 2), kTestKey);
        QVERIFY(!s.clockBack);
        QCOMPARE(s.state, trial::State::Unlocked);
        QCOMPARE(s.daysLeft, 13);
    }
};

QTEST_GUILESS_MAIN(TestTrial)
#include "test_trial.moc"
