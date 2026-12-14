#include "units.h"

#include <QRegularExpression>
#include <cmath>
#include <numeric>

namespace hewn::units {

QString formatLength(double mm, System system, int inchFraction)
{
    if (system == System::Metric) {
        if (std::abs(mm) >= 1000.0)
            return QString::number(mm / 1000.0, 'f', 2) + QStringLiteral(" m");
        return QString::number(std::lround(mm)) + QStringLiteral(" mm");
    }

    const bool negative = mm < 0;
    const long long steps = std::llround(std::abs(mm) / kMmPerInch * inchFraction);
    const long long stepsPerFoot = 12LL * inchFraction;
    const long long ft = steps / stepsPerFoot;
    const long long rem = steps % stepsPerFoot;
    const long long wholeIn = rem / inchFraction;
    long long num = rem % inchFraction;
    long long den = inchFraction;
    if (num) {
        const long long g = std::gcd(num, den);
        num /= g;
        den /= g;
    }

    QString inchPart = QString::number(wholeIn);
    if (num)
        inchPart += QStringLiteral(" %1/%2").arg(num).arg(den);

    QString out = ft ? QStringLiteral("%1' %2\"").arg(ft).arg(inchPart) : inchPart + QLatin1Char('"');
    return negative ? QLatin1Char('-') + out : out;
}

QString formatInches(double mm, System system)
{
    if (system == System::Metric)
        return formatLength(mm, system);
    const long long eighths = std::llround(mm / kMmPerInch * 8);
    const long long whole = eighths / 8;
    long long num = eighths % 8, den = 8;
    if (!num)
        return QStringLiteral("%1\"").arg(whole);
    const long long g = std::gcd(num, den);
    num /= g;
    den /= g;
    return whole ? QStringLiteral("%1 %2/%3\"").arg(whole).arg(num).arg(den) : QStringLiteral("%1/%2\"").arg(num).arg(den);
}

QString formatArea(double mm2, System system)
{
    if (system == System::Metric)
        return QString::number(mm2 / 1e6, 'f', 1) + QStringLiteral(" m²");
    const double sqft = mm2 / (kMmPerFoot * kMmPerFoot);
    return QString::number(std::lround(sqft)) + QStringLiteral(" sq ft");
}

namespace {

// One length as typed, without any sums: 12', 12'6", 6 1/2", 3.5m, 14.
std::optional<double> parseSimple(const QString &input, System system)
{
    const QString text = input.trimmed().toLower();
    if (text.isEmpty())
        return std::nullopt;

    // Metric with explicit unit.
    static const QRegularExpression metricRe(QStringLiteral(R"(^(-?\d+(?:\.\d+)?)\s*(mm|cm|m)$)"));
    if (auto m = metricRe.match(text); m.hasMatch()) {
        const double v = m.captured(1).toDouble();
        const QString unit = m.captured(2);
        if (unit == QLatin1String("m"))
            return v * 1000.0;
        if (unit == QLatin1String("cm"))
            return v * 10.0;
        return v;
    }

    // Imperial: optional feet, optional inches with optional fraction.
    static const QRegularExpression imperialRe(QStringLiteral(
        R"(^(?:(\d+(?:\.\d+)?)\s*(?:'|ft))?\s*-?\s*(?:(\d+(?:\.\d+)?)?\s*(?:(\d+)\s*/\s*(\d+))?\s*(?:"|in))?$)"));
    if (auto m = imperialRe.match(text); m.hasMatch() && (m.capturedLength(1) || m.capturedLength(2) || m.capturedLength(3))) {
        double total = 0.0;
        if (m.capturedLength(1))
            total += m.captured(1).toDouble() * kMmPerFoot;
        if (m.capturedLength(2))
            total += m.captured(2).toDouble() * kMmPerInch;
        if (m.capturedLength(3)) {
            const double den = m.captured(4).toDouble();
            if (den == 0.0)
                return std::nullopt;
            total += m.captured(3).toDouble() / den * kMmPerInch;
        }
        return total;
    }

    bool ok = false;
    const double bare = text.toDouble(&ok);
    if (!ok)
        return std::nullopt;
    return system == System::Imperial ? bare * kMmPerFoot : bare;
}

std::optional<double> plainNumber(const QString &text)
{
    bool ok = false;
    const double v = text.trimmed().toDouble(&ok);
    return ok ? std::optional<double>(v) : std::nullopt;
}

// Lengths with sums: 12' 6" + 3', 14' - 6" (spaced), 10'/2 and 3 * 2' 6".
// A hyphen with no spaces round it stays part of the length (12'-6" is 12' 6").
std::optional<double> parseExpression(const QString &input, System system, int depth)
{
    const QString text = input.trimmed();
    if (text.isEmpty() || depth > 12)
        return std::nullopt;
    auto split = [&](qsizetype i, auto combine) -> std::optional<double> {
        const QString left = text.left(i), right = text.mid(i + 1);
        if (left.trimmed().isEmpty() || right.trimmed().isEmpty())
            return std::nullopt;
        return combine(left, right);
    };
    auto addSub = [&](bool spacedOnly) -> std::optional<double> {
        for (qsizetype i = text.size() - 1; i > 0; --i) {
            const QChar c = text.at(i);
            const bool spaced = i + 1 < text.size() && text.at(i - 1).isSpace() && text.at(i + 1).isSpace();
            if (c != QLatin1Char('+') && !(c == QLatin1Char('-') && (spaced || !spacedOnly)))
                continue;
            const auto v = split(i, [&](const QString &l, const QString &r) -> std::optional<double> {
                const auto a = parseExpression(l, system, depth + 1);
                const auto b = parseExpression(r, system, depth + 1);
                if (!a || !b)
                    return std::nullopt;
                return c == QLatin1Char('+') ? *a + *b : *a - *b;
            });
            if (v)
                return v;
        }
        return std::nullopt;
    };
    if (auto v = addSub(true))
        return v;
    if (auto v = parseSimple(text, system))
        return v;
    if (auto v = addSub(false))
        return v;
    // Times and divide: a length and a plain number.
    for (qsizetype i = text.size() - 1; i > 0; --i) {
        const QChar c = text.at(i);
        if (c != QLatin1Char('*') && c != QChar(0x00D7) && c != QLatin1Char('/'))
            continue;
        const auto v = split(i, [&](const QString &l, const QString &r) -> std::optional<double> {
            if (c == QLatin1Char('/')) {
                const auto a = parseExpression(l, system, depth + 1);
                const auto b = plainNumber(r);
                if (!a || !b || *b == 0)
                    return std::nullopt;
                return *a / *b;
            }
            if (const auto b = plainNumber(r))
                if (const auto a = parseExpression(l, system, depth + 1))
                    return *a * *b;
            if (const auto a = plainNumber(l))
                if (const auto b = parseExpression(r, system, depth + 1))
                    return *a * *b;
            return std::nullopt;
        });
        if (v)
            return v;
    }
    return std::nullopt;
}

} // namespace

std::optional<double> parseLength(const QString &input, System system)
{
    QString text = input.trimmed();
    if (text.startsWith(QLatin1Char('=')))
        text = text.mid(1);
    return parseExpression(text, system, 0);
}

std::optional<double> parseLengthChange(const QString &input, double current, System system)
{
    const QString text = input.trimmed();
    if (text.size() > 1 && (text.front() == QLatin1Char('+') || text.front() == QLatin1Char('-'))) {
        const auto change = parseLength(text.mid(1), system);
        if (!change)
            return std::nullopt;
        return text.front() == QLatin1Char('+') ? current + *change : current - *change;
    }
    return parseLength(text, system);
}

std::optional<std::pair<double, double>> parseSize(const QString &text, System system)
{
    static const QRegularExpression sep(QStringLiteral(R"(\s*(?:x|×|\*|\bby\b)\s*)"),
                                        QRegularExpression::CaseInsensitiveOption);
    const QStringList parts = text.trimmed().split(sep, Qt::SkipEmptyParts);
    if (parts.size() != 2)
        return std::nullopt;
    const auto w = parseLength(parts.at(0), system);
    const auto d = parseLength(parts.at(1), system);
    if (!w || !d || *w <= 0 || *d <= 0)
        return std::nullopt;
    return std::make_pair(*w, *d);
}

} // namespace hewn::units
