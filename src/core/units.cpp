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

std::optional<double> parseLength(const QString &input, System system)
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
