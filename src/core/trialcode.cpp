#include "trialcode.h"

#include "ed25519.h"
#include "trialkey.h"

#include <QLocale>
#include <QObject>
#include <QStringList>

namespace hewn::trial {
namespace {
const char kAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
const QByteArray kDomain = QByteArrayLiteral("HEWNHOME-TRIAL");
constexpr int kPayload = 7;
constexpr int kTotal = kPayload + 64;

int digitValue(QChar c)
{
    const char u = c.toUpper().toLatin1();
    if (u == 'O')
        return 0;
    if (u == 'I' || u == 'L')
        return 1;
    for (int i = 0; i < 32; ++i)
        if (kAlphabet[i] == u)
            return i;
    return -1;
}
} // namespace

QByteArray builtInPublicKey()
{
    QByteArray key(reinterpret_cast<const char *>(kTrialPublicKey), 32);
    if (key.count('\0') == 32)
        return {};
    return key;
}

QString encodeBase32(const QByteArray &bytes)
{
    QString out;
    quint32 buffer = 0;
    int bits = 0;
    for (const char ch : bytes) {
        buffer = (buffer << 8) | quint8(ch);
        bits += 8;
        while (bits >= 5) {
            out += QLatin1Char(kAlphabet[(buffer >> (bits - 5)) & 31]);
            bits -= 5;
        }
    }
    if (bits > 0)
        out += QLatin1Char(kAlphabet[(buffer << (5 - bits)) & 31]);
    return out;
}

QByteArray decodeBase32(const QString &text, bool *ok)
{
    QByteArray out;
    quint32 buffer = 0;
    int bits = 0;
    bool good = true;
    for (const QChar c : text) {
        if (c == QLatin1Char('-') || c.isSpace())
            continue;
        const int v = digitValue(c);
        if (v < 0) {
            good = false;
            break;
        }
        buffer = (buffer << 5) | quint32(v);
        bits += 5;
        if (bits >= 8) {
            out += char((buffer >> (bits - 8)) & 0xff);
            bits -= 8;
        }
    }
    if (ok)
        *ok = good;
    return good ? out : QByteArray();
}

QString formatCode(const QByteArray &bytes)
{
    const QString digits = encodeBase32(bytes);
    QStringList groups;
    for (int i = 0; i < digits.size(); i += 6)
        groups << digits.mid(i, 6);
    return QStringLiteral("HH-") + groups.join(QLatin1Char('-'));
}

Code parse(const QString &text, const QByteArray &publicKey)
{
    Code code;
    QString body;
    for (const QChar c : text)
        if (c != QLatin1Char('-') && !c.isSpace())
            body += c;
    // The "HH" in front is optional (114 digits without it).
    if (body.size() == 116 && body.startsWith(QLatin1String("HH"), Qt::CaseInsensitive))
        body = body.mid(2);
    bool ok = false;
    const QByteArray bytes = decodeBase32(body, &ok);
    if (body.isEmpty()) {
        code.error = QObject::tr("Type or paste your trial code.");
        return code;
    }
    if (!ok || bytes.size() != kTotal) {
        code.error = QObject::tr("That doesn't look like a whole trial code. Check that it was copied in full.");
        return code;
    }
    if (quint8(bytes[0]) != kVersion) {
        code.error = QObject::tr("This trial code is for a different version of HewnHome.");
        return code;
    }
    const QByteArray payload = bytes.left(kPayload);
    if (!ed25519::verify(publicKey, kDomain + payload, bytes.mid(kPayload))) {
        code.error = QObject::tr("That trial code isn't valid. Check it for typos.");
        return code;
    }
    const int days = (quint8(bytes[1]) << 8) | quint8(bytes[2]);
    code.expires = kEpoch.addDays(days);
    code.serial = (quint32(quint8(bytes[3])) << 24) | (quint32(quint8(bytes[4])) << 16)
                  | (quint32(quint8(bytes[5])) << 8) | quint32(quint8(bytes[6]));
    code.ok = true;
    return code;
}

Status evaluate(const QString &storedCode, const QDate &today, const QDate &lastSeen, const QByteArray &publicKey)
{
    Status s;
    QDate now = today;
    // A day of slack covers time zones and travel.
    if (lastSeen.isValid() && today.isValid() && today < lastSeen.addDays(-1))
        s.clockBack = true;
    if (lastSeen.isValid() && (!now.isValid() || lastSeen > now))
        now = lastSeen;
    s.lastSeen = now;

    if (publicKey.isEmpty()) {
        s.state = State::Unlocked;
        return s;
    }
    if (storedCode.trimmed().isEmpty()) {
        s.state = State::NeedCode;
        s.message = QObject::tr("Enter your trial code to start using HewnHome.");
        return s;
    }
    const Code code = parse(storedCode, publicKey);
    if (!code.ok) {
        s.state = State::Invalid;
        s.message = code.error;
        return s;
    }
    s.expires = code.expires;
    s.daysLeft = int(now.daysTo(code.expires)) + 1;
    if (s.daysLeft <= 0) {
        s.state = State::Expired;
        s.daysLeft = 0;
        s.message = QObject::tr("Your HewnHome trial ended on %1. Enter a new code to keep going.")
                        .arg(QLocale().toString(code.expires, QLocale::LongFormat));
        if (s.clockBack)
            s.message += QLatin1Char(' ')
                         + QObject::tr("(Your computer's date is set earlier than HewnHome last saw, so the later date counts.)");
        return s;
    }
    s.state = State::Unlocked;
    return s;
}

} // namespace hewn::trial
