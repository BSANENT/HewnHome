#pragma once

#include <QByteArray>
#include <QDate>
#include <QString>

// Trial codes: a code carries its own expiry date and is signed with the developer's
// private key, so HewnHome can check it offline with the public key in trialkey.h.
//
// A code is 71 bytes written in Crockford base32 (no I, L, O or U; case and dashes ignored)
// after "HH-":
//   byte 0      format version (1)
//   bytes 1-2   last day the code works, days after 2024-01-01, big-endian
//   bytes 3-6   a random number, so every code is different and can be looked up
//   bytes 7-70  Ed25519 signature of "HEWNHOME-TRIAL" + bytes 0-6
namespace hewn::trial {

inline constexpr int kVersion = 1;
inline const QDate kEpoch{2024, 1, 1};

struct Code {
    bool ok = false;
    QDate expires;          // the last day it works
    quint32 serial = 0;
    QString error;          // why it was refused, in plain words
};

// The compiled-in key, or empty when none has been set (then no code is needed).
QByteArray builtInPublicKey();

// Reads and checks a code against a 32-byte public key.
Code parse(const QString &text, const QByteArray &publicKey);

// Crockford base32, as used in codes (exposed for tests and tools).
QString encodeBase32(const QByteArray &bytes);
QByteArray decodeBase32(const QString &text, bool *ok = nullptr);
QString formatCode(const QByteArray &bytes);   // "HH-" and groups of six

enum class State { Unlocked, NeedCode, Expired, Invalid };

struct Status {
    State state = State::NeedCode;
    QDate expires;
    int daysLeft = 0;        // counting today, so 1 on the last day
    bool clockBack = false;  // the computer's date is earlier than one already seen
    QDate lastSeen;          // what to store as the latest date seen
    QString message;
};

// Decides whether HewnHome may open. today is the computer's date; lastSeen is the latest
// date HewnHome has seen before (invalid if none). If the clock has been set back, the
// later date counts, so winding the clock back does not stretch a trial.
Status evaluate(const QString &storedCode, const QDate &today, const QDate &lastSeen, const QByteArray &publicKey);

} // namespace hewn::trial
