#pragma once
// Unit conversion and plain-language formatting.
// The model always stores millimetres; only display changes with the unit system.
#include <QString>
#include <optional>
#include <utility>

namespace hewn::units {

constexpr double kMmPerInch = 25.4;
constexpr double kMmPerFoot = 304.8;

constexpr double inches(double v) { return v * kMmPerInch; }
constexpr double feet(double v) { return v * kMmPerFoot; }

enum class System { Imperial, Metric };

// 4572 mm -> 15' 0"  (rounded to the nearest 1/4 inch by default)
QString formatLength(double mm, System system = System::Imperial, int inchFraction = 4);

// 13.94 m^2 -> "150 sq ft"
// Inches only, for stock sizes: 36", 1 1/2" (metric as formatLength).
QString formatInches(double mm, System system = System::Imperial);
QString formatArea(double mm2, System system = System::Imperial);

// Parses what a user types in a dimension box: 12', 12'6", 12' 6 1/2", 150", 3.5m, 350cm, 3500mm, 12.5
// A bare number is read as feet (imperial) or millimetres (metric).
std::optional<double> parseLength(const QString &text, System system = System::Imperial);

// Parses a room size such as 12x14, 12' 6" x 14', 12 by 14 or 3.5m x 4m.
// Returns {width, depth} in millimetres.
std::optional<std::pair<double, double>> parseSize(const QString &text, System system = System::Imperial);

} // namespace hewn::units
