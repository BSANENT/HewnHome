#include "openingsizes.h"
#include "model.h"

#include <QRegularExpression>
#include <QStringList>
#include <cmath>

namespace hewn {

using units::feet;
using units::inches;

namespace {
// Whole inches, if the length is within a 1/16" of them.
std::optional<int> wholeInches(double mm)
{
    const double in = mm / units::kMmPerInch;
    const double r = std::round(in);
    if (std::abs(in - r) > 1.0 / 16)
        return std::nullopt;
    return int(r);
}

QString feetName(double mm)
{
    if (const auto in = wholeInches(mm); in && *in % 12 == 0)
        return QStringLiteral("%1'").arg(*in / 12);
    return units::formatLength(mm);
}

StandardSize make(double w, double h, bool code)
{
    StandardSize s;
    s.width = w;
    s.height = h;
    s.label = code ? QStringLiteral("%1  (%2 x %3)").arg(sizeName(w, h, true), units::formatLength(w), units::formatLength(h))
                   : sizeName(w, h, false);
    return s;
}

// Sizes in the trade code: "3068" is 3' 0" x 6' 8".
std::vector<StandardSize> codes(std::initializer_list<const char *> list)
{
    std::vector<StandardSize> out;
    for (const char *c : list) {
        const QString t = QString::fromLatin1(c);
        const double w = feet(t.at(0).digitValue()) + inches(t.at(1).digitValue());
        const double h = feet(t.at(2).digitValue()) + inches(t.at(3).digitValue());
        out.push_back(make(w, h, true));
    }
    return out;
}
// Sizes in whole feet: {9, 7} is 9' x 7'.
std::vector<StandardSize> inFeet(std::initializer_list<std::pair<int, int>> list)
{
    std::vector<StandardSize> out;
    for (auto [w, h] : list)
        out.push_back(make(feet(w), feet(h), false));
    return out;
}
} // namespace

bool usesSizeCode(SizeFamily f)
{
    switch (f) {
    case SizeFamily::GarageDoor:
    case SizeFamily::BarnOverhead:
    case SizeFamily::BarnSliding: return false;
    default: return true;
    }
}

std::vector<StandardSize> standardSizes(SizeFamily f)
{
    switch (f) {
    case SizeFamily::HouseDoor: return codes({"2068", "2468", "2668", "2868", "3068", "2880", "3080"});
    case SizeFamily::HouseDoubleDoor: return codes({"4068", "5068", "6068", "4080", "5080", "6080"});
    case SizeFamily::PatioDoor: return codes({"5068", "6068", "8068", "6080", "8080"});
    case SizeFamily::GarageDoor:
        return inFeet({{8, 7}, {9, 7}, {9, 8}, {10, 7}, {10, 8}, {12, 8}, {16, 7}, {16, 8}, {18, 7}, {18, 8}});
    case SizeFamily::HouseWindow:
        return codes({"2020", "2030", "2040", "2050", "2820", "2830", "2840", "2850", "3020", "3030", "3040", "3050", "3060",
                      "4030", "4040", "4050", "5030", "5040", "6030", "6040"});
    case SizeFamily::BarnOverhead:
        return inFeet({{8, 8}, {9, 8}, {10, 8}, {10, 10}, {12, 10}, {12, 12}, {12, 14}, {14, 12}, {14, 14}, {16, 8}, {16, 10},
                       {16, 12}, {16, 14}, {18, 8}, {20, 14}});
    case SizeFamily::BarnSliding:
        return inFeet({{8, 8}, {10, 10}, {12, 10}, {12, 12}, {14, 12}, {14, 14}, {16, 12}, {16, 14}, {20, 14}, {24, 14}});
    case SizeFamily::BarnWalkDoor: return codes({"3068", "3070", "4068", "6068"});
    case SizeFamily::BarnWindow: return codes({"2020", "3020", "3030", "3040", "4030", "4040", "6030"});
    }
    return {};
}

QString sizeName(double width, double height, bool code)
{
    const auto w = wholeInches(width), h = wholeInches(height);
    if (code && w && h && *w > 0 && *h > 0 && *w < 120 && *h < 120 && *w % 12 < 10 && *h % 12 < 10)
        return QStringLiteral("%1%2%3%4").arg(*w / 12).arg(*w % 12).arg(*h / 12).arg(*h % 12);
    return QStringLiteral("%1 x %2").arg(feetName(width), feetName(height));
}

std::optional<std::pair<double, double>> parseOpeningSize(const QString &input, units::System system)
{
    const QString text = input.trimmed();
    if (text.isEmpty())
        return std::nullopt;
    // A size from the list: keep what is in front of the bracket ("3050  (3' 0" x 5' 0")").
    const QString head = text.section(QLatin1Char('('), 0, 0).trimmed();
    static const QRegularExpression code(QStringLiteral(R"(^(\d)(\d)(\d)(\d)$)"));
    if (const auto m = code.match(head); m.hasMatch()) {
        const double w = feet(m.captured(1).toInt()) + inches(m.captured(2).toInt());
        const double h = feet(m.captured(3).toInt()) + inches(m.captured(4).toInt());
        if (w > 0 && h > 0)
            return std::make_pair(w, h);
        return std::nullopt;
    }
    static const QRegularExpression sep(QStringLiteral(R"(\s*(?:x|×|\*|\bby\b)\s*)"), QRegularExpression::CaseInsensitiveOption);
    const QStringList parts = head.split(sep, Qt::SkipEmptyParts);
    if (parts.size() != 2)
        return std::nullopt;
    auto one = [system](const QString &p) -> std::optional<double> {
        bool ok = false;
        const double bare = p.trimmed().toDouble(&ok);
        if (ok && system == units::System::Imperial)
            return bare > 20 ? inches(bare) : feet(bare);
        return units::parseLength(p, system);
    };
    const auto w = one(parts[0]), h = one(parts[1]);
    if (!w || !h || *w <= 0 || *h <= 0)
        return std::nullopt;
    return std::make_pair(*w, *h);
}

SizeFamily sizeFamily(const Opening &o)
{
    if (o.kind == OpeningKind::Window)
        return SizeFamily::HouseWindow;
    switch (o.doorStyle) {
    case DoorStyle::Double:
    case DoorStyle::DoubleBarn:
    case DoorStyle::DoublePocket:
    case DoorStyle::EntrySidelights: return SizeFamily::HouseDoubleDoor;
    case DoorStyle::Sliding:
    case DoorStyle::MultiSlide:
    case DoorStyle::FoldingPatio: return SizeFamily::PatioDoor;
    case DoorStyle::Garage: return SizeFamily::GarageDoor;
    default: return SizeFamily::HouseDoor;
    }
}

void setOpeningSize(Opening &o, double width, double height)
{
    const double head = o.sill + o.height;
    o.width = std::max(width, inches(12));
    o.height = std::max(height, inches(12));
    if (o.kind == OpeningKind::Window)
        o.sill = std::max(0.0, head - o.height);
}

} // namespace hewn
