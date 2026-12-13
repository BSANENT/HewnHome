#include "survey.h"

#include "foundation.h"

#include <QRegularExpression>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <map>

namespace hewn {

namespace {
bool isNumber(const QString &s, double *v = nullptr)
{
    bool ok = false;
    const double d = s.toDouble(&ok);
    if (ok && v)
        *v = d;
    return ok;
}
} // namespace

std::vector<RawSurveyPoint> parseSurveyCsv(const QString &text, double unitMm, QString *order, QString *error)
{
    std::vector<RawSurveyPoint> out;
    QString use = order ? order->toUpper() : QString();
    int colN = -1, colE = -1, colZ = -1, colD = -1;
    static const QRegularExpression split(QStringLiteral("\\s*[,;\\t]\\s*|\\s+"));
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        // Comma, semicolon or tab files keep spaces inside descriptions.
        const bool delimited = line.contains(QLatin1Char(',')) || line.contains(QLatin1Char('\t')) || line.contains(QLatin1Char(';'));
        QStringList t = delimited ? line.split(QRegularExpression(QStringLiteral("\\s*[,;\\t]\\s*"))) : line.split(split, Qt::SkipEmptyParts);
        for (QString &x : t)
            x = x.trimmed().remove(QLatin1Char('"'));
        // A header names the columns.
        int numeric = 0;
        for (const QString &x : t)
            numeric += isNumber(x);
        if (numeric < 3) {
            if (out.empty() && colN < 0) {
                for (int i = 0; i < t.size(); ++i) {
                    const QString h = t[i].toLower();
                    if (h.startsWith(QLatin1String("north")) || h == QLatin1String("n") || h == QLatin1String("y"))
                        colN = i;
                    else if (h.startsWith(QLatin1String("east")) || h == QLatin1String("e") || h == QLatin1String("x"))
                        colE = i;
                    else if (h.startsWith(QLatin1String("elev")) || h == QLatin1String("z") || h.startsWith(QLatin1String("height")))
                        colZ = i;
                    else if (h.startsWith(QLatin1String("desc")) || h.startsWith(QLatin1String("code")) || h == QLatin1String("d"))
                        colD = i;
                }
                if (colN >= 0 && colE >= 0 && colZ >= 0 && use.isEmpty())
                    use = QStringLiteral("HEADER");
            }
            continue;
        }
        if (use.isEmpty()) {
            // Without a header: a leading whole number is the point number.
            bool whole = false;
            const int first = t[0].toInt(&whole);
            (void)first;
            use = (whole && numeric >= 4) ? QStringLiteral("PNEZD") : QStringLiteral("NEZD");
        }
        int n = 1, e = 2, z = 3, d = 4;
        if (use == QLatin1String("HEADER"))
            n = colN, e = colE, z = colZ, d = colD;
        else if (use == QLatin1String("PENZD"))
            n = 2, e = 1, z = 3, d = 4;
        else if (use == QLatin1String("NEZD"))
            n = 0, e = 1, z = 2, d = 3;
        else if (use == QLatin1String("ENZD"))
            n = 1, e = 0, z = 2, d = 3;
        RawSurveyPoint p;
        if (n < 0 || e < 0 || z < 0 || n >= t.size() || e >= t.size() || z >= t.size() || !isNumber(t[n], &p.northing) ||
            !isNumber(t[e], &p.easting) || !isNumber(t[z], &p.z))
            continue;
        p.northing *= unitMm, p.easting *= unitMm, p.z *= unitMm;
        if (d >= 0 && d < t.size())
            p.code = t.mid(d).join(QLatin1Char(' ')).trimmed();
        out.push_back(p);
    }
    if (order)
        *order = use == QLatin1String("HEADER") ? QStringLiteral("named columns") : use;
    if (out.empty() && error)
        *error = QObject::tr("No points were found. Each line needs a northing, an easting and an elevation.");
    return out;
}

std::vector<RawSurveyPoint> parseSurveyDxf(const QByteArray &dxf, QString *error)
{
    std::vector<RawSurveyPoint> out;
    const QList<QByteArray> lines = dxf.split('\n');
    std::vector<std::pair<int, QString>> pairs;
    for (int i = 0; i + 1 < lines.size(); i += 2) {
        bool ok = false;
        const int code = lines[i].trimmed().toInt(&ok);
        if (!ok) {
            --i;  // out of step: try the next line as a code
            continue;
        }
        pairs.push_back({code, QString::fromLatin1(lines[i + 1].trimmed())});
    }
    // Units: $INSUNITS 1 inches, 2 feet, 4 mm, 5 cm, 6 m.
    double unit = 304.8;
    for (size_t i = 0; i + 1 < pairs.size(); ++i)
        if (pairs[i].first == 9 && pairs[i].second == QLatin1String("$INSUNITS")) {
            switch (pairs[i + 1].second.toInt()) {
            case 1: unit = 25.4; break;
            case 4: unit = 1; break;
            case 5: unit = 10; break;
            case 6: unit = 1000; break;
            default: break;
            }
        }
    // Walk the entities.
    QString kind, layer;
    double x = 0, y = 0, z = 0, elevation = 0;
    bool haveZ = false;
    std::vector<std::pair<double, double>> vertices;
    auto flush = [&] {
        if (kind == QLatin1String("POINT") || kind == QLatin1String("INSERT") || kind == QLatin1String("VERTEX")) {
            if (haveZ && std::abs(z) > 1e-9)
                out.push_back({y * unit, x * unit, z * unit, layer});
        } else if (kind == QLatin1String("LWPOLYLINE") && std::abs(elevation) > 1e-9) {
            // A contour: its vertices, thinned, at its elevation.
            for (size_t k = 0; k < vertices.size(); k += std::max<size_t>(1, vertices.size() / 40))
                out.push_back({vertices[k].second * unit, vertices[k].first * unit, elevation * unit, layer});
        }
        kind.clear(), layer.clear();
        x = y = z = elevation = 0;
        haveZ = false;
        vertices.clear();
    };
    bool inEntities = false;
    for (size_t i = 0; i < pairs.size(); ++i) {
        const auto &[code, value] = pairs[i];
        if (code == 2 && value == QLatin1String("ENTITIES"))
            inEntities = true;
        if (!inEntities)
            continue;
        if (code == 0) {
            flush();
            kind = value;
            if (value == QLatin1String("ENDSEC"))
                inEntities = false;
            continue;
        }
        switch (code) {
        case 8: layer = value; break;
        case 10:
            x = value.toDouble();
            if (kind == QLatin1String("LWPOLYLINE"))
                vertices.push_back({x, 0});
            break;
        case 20:
            y = value.toDouble();
            if (kind == QLatin1String("LWPOLYLINE") && !vertices.empty())
                vertices.back().second = y;
            break;
        case 30: z = value.toDouble(), haveZ = true; break;
        case 38: elevation = value.toDouble(); break;
        default: break;
        }
    }
    flush();
    if (out.empty() && error)
        *error = QObject::tr("No points with elevations were found in the drawing. Points, blocks or contour lines need a height (Z or elevation).");
    return out;
}

std::vector<SurveyPoint> placeSurveyPoints(const std::vector<RawSurveyPoint> &raw, const SiteSettings &site, Vec2 lotCentre,
                                           const RawSurveyPoint *anchor, Vec2 to)
{
    std::vector<SurveyPoint> out;
    if (raw.empty())
        return out;
    // North on the plan is turned clockwise by northAngle from straight up.
    const double a = site.northAngle * M_PI / 180.0;
    const Vec2 north{std::sin(a), std::cos(a)}, east{std::cos(a), -std::sin(a)};
    auto map = [&](const RawSurveyPoint &r) { return north * r.northing + east * r.easting; };
    Vec2 shift;
    if (anchor) {
        shift = to - map(*anchor);
    } else {
        Vec2 lo{1e300, 1e300}, hi{-1e300, -1e300};
        for (const RawSurveyPoint &r : raw) {
            const Vec2 v = map(r);
            lo = {std::min(lo.x, v.x), std::min(lo.y, v.y)}, hi = {std::max(hi.x, v.x), std::max(hi.y, v.y)};
        }
        shift = lotCentre - (lo + hi) * 0.5;
    }
    for (const RawSurveyPoint &r : raw)
        out.push_back({map(r) + shift, r.z, r.code});
    return out;
}

std::vector<std::array<int, 3>> delaunay(const std::vector<Vec2> &pts)
{
    // Bowyer-Watson, with a big triangle around everything to start.
    std::vector<std::array<int, 3>> tris;
    const int n = int(pts.size());
    if (n < 3)
        return tris;
    Vec2 lo{1e300, 1e300}, hi{-1e300, -1e300};
    for (Vec2 p : pts)
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)}, hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
    const double d = std::max(hi.x - lo.x, hi.y - lo.y) * 20 + 1;
    const Vec2 mid = (lo + hi) * 0.5;
    std::vector<Vec2> all = pts;
    all.push_back({mid.x - d, mid.y - d});
    all.push_back({mid.x + d, mid.y - d});
    all.push_back({mid.x, mid.y + d});
    struct Tri {
        int a, b, c;
        Vec2 centre;
        double r2;
    };
    auto make = [&](int a, int b, int c) {
        const Vec2 A = all[size_t(a)], B = all[size_t(b)], C = all[size_t(c)];
        const double D = 2 * (A.x * (B.y - C.y) + B.x * (C.y - A.y) + C.x * (A.y - B.y));
        Tri t{a, b, c, {}, 1e300};
        if (std::abs(D) > 1e-12) {
            const double a2 = A.x * A.x + A.y * A.y, b2 = B.x * B.x + B.y * B.y, c2 = C.x * C.x + C.y * C.y;
            t.centre = {(a2 * (B.y - C.y) + b2 * (C.y - A.y) + c2 * (A.y - B.y)) / D,
                        (a2 * (C.x - B.x) + b2 * (A.x - C.x) + c2 * (B.x - A.x)) / D};
            const Vec2 r = A - t.centre;
            t.r2 = r.x * r.x + r.y * r.y;
        }
        return t;
    };
    std::vector<Tri> work{make(n, n + 1, n + 2)};
    for (int i = 0; i < n; ++i) {
        const Vec2 p = all[size_t(i)];
        std::vector<std::pair<int, int>> edges;
        std::vector<Tri> keep;
        keep.reserve(work.size());
        for (const Tri &t : work) {
            const Vec2 r = p - t.centre;
            if (r.x * r.x + r.y * r.y < t.r2 * (1 + 1e-12)) {
                edges.push_back({t.a, t.b}), edges.push_back({t.b, t.c}), edges.push_back({t.c, t.a});
            } else {
                keep.push_back(t);
            }
        }
        // The hole's outline: edges not shared by two removed triangles.
        std::map<std::pair<int, int>, int> count;
        for (auto [a, b] : edges)
            ++count[{std::min(a, b), std::max(a, b)}];
        for (auto [a, b] : edges)
            if (count[{std::min(a, b), std::max(a, b)}] == 1)
                keep.push_back(make(a, b, i));
        work = std::move(keep);
    }
    for (const Tri &t : work)
        if (t.a < n && t.b < n && t.c < n)
            tris.push_back({t.a, t.b, t.c});
    return tris;
}

namespace {
struct Surface {
    std::vector<Vec2> pts;
    std::vector<double> z;
    std::vector<std::array<int, 3>> tris;
};
// The survey's triangles, cached by the points they were made from.
const Surface &surfaceFor(const SiteSettings &site)
{
    thread_local Surface cached;
    thread_local std::vector<SurveyPoint> key;
    if (key != site.surveyPoints) {
        key = site.surveyPoints;
        cached = {};
        for (const SurveyPoint &s : site.surveyPoints) {
            // Drop exact repeats: they make no triangle.
            if (std::any_of(cached.pts.begin(), cached.pts.end(), [&](Vec2 q) { return distance(q, s.at) < 1; }))
                continue;
            cached.pts.push_back(s.at);
            cached.z.push_back(s.z);
        }
        cached.tris = delaunay(cached.pts);
        // Long thin triangles across the hull's edges make false ground: drop those over 3x the median edge.
        std::vector<double> lens;
        for (const auto &t : cached.tris)
            for (int k = 0; k < 3; ++k)
                lens.push_back(distance(cached.pts[size_t(t[k])], cached.pts[size_t(t[(k + 1) % 3])]));
        if (lens.size() > 30) {
            std::nth_element(lens.begin(), lens.begin() + long(lens.size() / 2), lens.end());
            const double limit = lens[lens.size() / 2] * 4;
            cached.tris.erase(std::remove_if(cached.tris.begin(), cached.tris.end(),
                                             [&](const std::array<int, 3> &t) {
                                                 for (int k = 0; k < 3; ++k)
                                                     if (distance(cached.pts[size_t(t[k])], cached.pts[size_t(t[(k + 1) % 3])]) > limit)
                                                         return true;
                                                 return false;
                                             }),
                              cached.tris.end());
        }
    }
    return cached;
}
} // namespace

std::optional<double> groundElevation(const SiteSettings &site, Vec2 at)
{
    const Surface &s = surfaceFor(site);
    for (const auto &t : s.tris) {
        const Vec2 A = s.pts[size_t(t[0])], B = s.pts[size_t(t[1])], C = s.pts[size_t(t[2])];
        const double den = (B.y - C.y) * (A.x - C.x) + (C.x - B.x) * (A.y - C.y);
        if (std::abs(den) < 1e-9)
            continue;
        const double l1 = ((B.y - C.y) * (at.x - C.x) + (C.x - B.x) * (at.y - C.y)) / den;
        const double l2 = ((C.y - A.y) * (at.x - C.x) + (A.x - C.x) * (at.y - C.y)) / den;
        const double l3 = 1 - l1 - l2;
        if (l1 >= -1e-9 && l2 >= -1e-9 && l3 >= -1e-9)
            return l1 * s.z[size_t(t[0])] + l2 * s.z[size_t(t[1])] + l3 * s.z[size_t(t[2])];
    }
    return std::nullopt;
}

std::vector<ContourLine> surveyContours(const SiteSettings &site, double interval)
{
    std::vector<ContourLine> out;
    const Surface &s = surfaceFor(site);
    if (s.tris.empty() || interval <= 0)
        return out;
    const double lo = *std::min_element(s.z.begin(), s.z.end()), hi = *std::max_element(s.z.begin(), s.z.end());
    if ((hi - lo) / interval > 400)
        return out;
    for (double z = std::ceil(lo / interval) * interval; z <= hi + 1e-6; z += interval) {
        ContourLine c;
        c.elevation = z;
        c.major = std::lround(z / interval) % 5 == 0;
        for (const auto &t : s.tris) {
            std::vector<Vec2> cut;
            for (int j = 0; j < 3; ++j) {
                const int a = t[j], b = t[(j + 1) % 3];
                const double ha = s.z[size_t(a)], hb = s.z[size_t(b)];
                if ((ha - z) * (hb - z) < 0 || (ha == z && hb != z))
                    cut.push_back(s.pts[size_t(a)] + (s.pts[size_t(b)] - s.pts[size_t(a)]) * ((z - ha) / (hb - ha)));
            }
            if (cut.size() >= 2 && distance(cut[0], cut[1]) > 1)
                c.segments.push_back({cut[0], cut[1]});
        }
        if (!c.segments.empty())
            out.push_back(std::move(c));
    }
    return out;
}

HouseGrades houseGrades(const Project &p)
{
    HouseGrades g;
    const FoundationPlan plan = foundationPlan(p);
    if (plan.empty() || p.site.surveyPoints.size() < 3)
        return g;
    g.highest = -1e300, g.lowest = 1e300;
    for (Vec2 c : plan.outline) {
        const auto z = groundElevation(p.site, c);
        if (!z)
            continue;
        g.corners.push_back({c, *z});
        g.highest = std::max(g.highest, *z);
        g.lowest = std::min(g.lowest, *z);
    }
    if (g.corners.empty())
        return g;
    g.valid = true;
    // The floor clears the highest ground by the foundation's height above
    // grade, and never less than 8" (wood clear of the earth).
    const double above = std::max(floorSystem(p).aboveGrade(), units::inches(8));
    g.suggestedFloor = g.highest + above;
    g.suggestedGarage = g.suggestedFloor - usualStepDown(p);
    return g;
}

} // namespace hewn
