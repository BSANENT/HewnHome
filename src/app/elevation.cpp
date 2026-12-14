#include "elevation.h"
#include "catalog.h"

#include "finishes.h"

#include "mesh.h"
#include "pdfexport.h"
#include "roof.h"
#include "storypole.h"

#include <QDate>
#include <QFontMetricsF>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

using namespace hewn;

QString facingName(Facing f)
{
    switch (f) {
    case Facing::South: return QObject::tr("Front (south)");
    case Facing::North: return QObject::tr("Back (north)");
    case Facing::East: return QObject::tr("Right side (east)");
    case Facing::West: return QObject::tr("Left side (west)");
    }
    return {};
}

namespace {

struct Projected {
    double h, z, depth;  // across, up, away from the viewer
};

QColor fromRgb(unsigned rgb) { return QColor((rgb >> 16) & 0xff, (rgb >> 8) & 0xff, rgb & 0xff); }

// A chosen finish colour, softened toward white so the drawing's lines stay readable.
QColor softened(unsigned rgb)
{
    const QColor c = fromRgb(rgb);
    auto mix = [](int v) { return int(v * 0.6 + 255 * 0.4); };
    return QColor(mix(c.red()), mix(c.green()), mix(c.blue()));
}

QColor fillFor(Surface s, double light, const ExteriorFinish &ext)
{
    QColor base;
    const unsigned trim = ext.trimColor ? ext.trimColor : ext.sidingColor;
    switch (s) {
    case Surface::Siding: base = softened(ext.sidingColor); break;
    case Surface::Trim:
    case Surface::Fascia: base = softened(trim); break;
    case Surface::Roof: base = softened(ext.roofColor); break;
    case Surface::Glass: base = QColor(205, 222, 235); break;
    case Surface::Deck: base = QColor(225, 218, 208); break;
    case Surface::Furniture: base = QColor(200, 185, 165); break;
    case Surface::Fabric: base = QColor(205, 208, 210); break;
    case Surface::Concrete: base = QColor(214, 212, 207); break;
    case Surface::Sheathing: base = QColor(222, 206, 176); break;
    case Surface::Cabinet:
    case Surface::Counter:
    case Surface::Appliance:
    case Surface::Porcelain:
    case Surface::Stair:
    case Surface::Floor: base = QColor(235, 235, 232); break;
    default: base = QColor(255, 255, 255); break;
    }
    // A colour painted onto this kind of part (a deck, railings, ...) shows here too.
    if (s != Surface::Siding && s != Surface::Trim && s != Surface::Fascia && s != Surface::Roof)
        if (auto it = ext.partColors.find(surfaceKey(s)); it != ext.partColors.end())
            base = softened(it->second);
    const double k = 0.86 + 0.14 * light;
    return QColor(int(base.red() * k), int(base.green() * k), int(base.blue() * k));
}

Vec2 lookFor(Facing f)
{
    switch (f) {
    case Facing::South: return {0, 1};   // standing south, looking north
    case Facing::North: return {0, -1};
    case Facing::East: return {-1, 0};   // standing east, looking west
    case Facing::West: return {1, 0};
    }
    return {0, 1};
}

} // namespace

Elevation renderElevation(const Project &project, Facing facing, double pxPerMm)
{
    ElevationCamera camera;
    camera.look = lookFor(facing);
    Elevation e = renderElevation(project, camera, pxPerMm);
    e.facing = facing;
    return e;
}

Elevation renderElevation(const Project &project, const ElevationCamera &camera, double pxPerMm)
{
    Elevation e;
    const Vec2 look = camera.look.normalized();
    const Vec2 right{look.y, -look.x};
    auto toView = [&](const Vec3 &v) { return Projected{v.x * right.x + v.y * right.y, v.z, v.x * look.x + v.y * look.y}; };
    // Standing at a point inside or beside the house: what is behind the viewer is cut away.
    const bool cutting = camera.at.has_value();
    const double cut = cutting ? dot(*camera.at, look) : 0.0;
    const Mesh mesh = buildMesh(project);
    if (mesh.empty())
        return e;

    // Extents of what is seen; the whole building, so every view shares the same heights.
    double hMin = 1e18, hMax = -1e18;
    for (const Triangle &t : mesh.triangles) {
        if (cutting && std::max({toView(t.p[0]).depth, toView(t.p[1]).depth, toView(t.p[2]).depth}) < cut)
            continue;
        for (const Vec3 &v : t.p) {
            const Projected q = toView(v);
            hMin = std::min(hMin, q.h);
            hMax = std::max(hMax, q.h);
        }
    }
    if (hMin > hMax)
        return e;
    e.hMin = hMin;
    e.hMax = hMax;
    e.zMin = std::max(mesh.min.z, mesh.lowestGround());  // below grade is hidden by the ground
    e.zMax = mesh.max.z;

    const int w = std::max(1, int(std::ceil((hMax - hMin) * pxPerMm)) + 2);
    const int h = std::max(1, int(std::ceil((e.zMax - e.zMin) * pxPerMm)) + 2);
    std::vector<float> depth(size_t(w) * h, std::numeric_limits<float>::infinity());
    std::vector<int> group(size_t(w) * h, -1);
    std::vector<QRgb> colour(size_t(w) * h, 0);
    std::vector<signed char> surface(size_t(w) * h, -1);

    // Surfaces in the same plane with the same finish share a group, so the
    // triangles inside one wall face draw no lines between them.
    std::map<std::tuple<int, long, long, long, long>, int> groups;
    const Vec3 eye{-look.x, -look.y, 0};
    const QRgb poche = qRgb(150, 150, 146);  // cut walls and floors, filled as on a section
    const int cutGroup = 1 << 30;
    for (const Triangle &t : mesh.triangles) {
        const Vec3 n = normalize(t.normal);
        const double facingAmount = n.x * eye.x + n.y * eye.y + n.z * eye.z;
        Projected q[3];
        for (int i = 0; i < 3; ++i)
            q[i] = toView(t.p[i]);
        if (cutting && std::max({q[0].depth, q[1].depth, q[2].depth}) < cut)
            continue;
        // Seen from inside a solid that the cut opened up: the back of its far face.
        const bool inside = cutting && facingAmount < -0.01;
        const double area2 = (q[1].h - q[0].h) * (q[2].z - q[0].z) - (q[2].h - q[0].h) * (q[1].z - q[0].z);
        if (std::abs(area2) < 1e-6)
            continue;  // seen edge-on
        // Faces both ways count as one surface (walls are boxes with outward normals).
        const Vec3 s = facingAmount < 0 ? n * -1.0 : n;
        const double d = s.x * t.p[0].x + s.y * t.p[0].y + s.z * t.p[0].z;
        const auto key = std::make_tuple(int(t.surface), std::lround(s.x * 1000), std::lround(s.y * 1000),
                                         std::lround(s.z * 1000), std::lround(d / 5.0));
        const int id = groups.emplace(key, int(groups.size())).first->second;
        const double light = std::clamp(std::abs(facingAmount) * 0.6 + std::max(0.0, s.z) * 0.4, 0.0, 1.0);
        const QRgb rgb = fillFor(t.surface, light, project.exterior).rgba();

        double px[3], py[3];
        for (int i = 0; i < 3; ++i) {
            px[i] = (q[i].h - hMin) * pxPerMm + 1;
            py[i] = (e.zMax - q[i].z) * pxPerMm + 1;
        }
        const int x0 = std::max(0, int(std::floor(std::min({px[0], px[1], px[2]}))));
        const int x1 = std::min(w - 1, int(std::ceil(std::max({px[0], px[1], px[2]}))));
        const int y0 = std::max(0, int(std::floor(std::min({py[0], py[1], py[2]}))));
        const int y1 = std::min(h - 1, int(std::ceil(std::max({py[0], py[1], py[2]}))));
        const double den = (py[1] - py[2]) * (px[0] - px[2]) + (px[2] - px[1]) * (py[0] - py[2]);
        if (std::abs(den) < 1e-12)
            continue;
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const double cx = x + 0.5, cy = y + 0.5;
                const double a = ((py[1] - py[2]) * (cx - px[2]) + (px[2] - px[1]) * (cy - py[2])) / den;
                const double b = ((py[2] - py[0]) * (cx - px[2]) + (px[0] - px[2]) * (cy - py[2])) / den;
                const double c = 1 - a - b;
                if (a < -1e-9 || b < -1e-9 || c < -1e-9)
                    continue;
                const float dz = float(a * q[0].depth + b * q[1].depth + c * q[2].depth);
                if (cutting && dz < cut)
                    continue;
                const size_t i = size_t(y) * w + x;
                if (dz < depth[i] - 0.5f) {
                    // Inside a solid just past the cut: a wall, floor or cabinet cut through.
                    const bool cutThrough = inside && dz - cut < 600.0;
                    depth[i] = dz;
                    group[i] = cutThrough ? cutGroup : id;
                    colour[i] = cutThrough ? poche : rgb;
                    // Cap shingles are drawn plain: their pieces outline themselves.
                    const bool cap = t.surface == Surface::Roof && t.finish == kRidgeCapFinish;
                    surface[i] = cutThrough || cap ? -1 : static_cast<signed char>(t.surface);
                }
            }
    }

    // On a slope, what is below the ground where it stands is hidden, and the grade
    // line follows the ground at the nearest face of the house.
    if (mesh.slope.on) {
        auto worldAt = [&](int x, double d) {
            const double hh = hMin + (x + 0.5 - 1) / pxPerMm;
            return right * hh + look * d;
        };
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const size_t i = size_t(y) * w + x;
                if (group[i] < 0 || group[i] == cutGroup)
                    continue;
                const double z = e.zMax - (y + 0.5 - 1) / pxPerMm;
                if (z < mesh.groundAt(worldAt(x, depth[i])) - 2) {
                    group[i] = -1;
                    depth[i] = std::numeric_limits<float>::infinity();
                }
            }
        for (int x = 0; x < w; ++x) {
            float nearest = std::numeric_limits<float>::infinity();
            for (int y = 0; y < h; ++y)
                if (group[size_t(y) * w + x] >= 0)
                    nearest = std::min(nearest, depth[size_t(y) * w + x]);
            if (std::isfinite(nearest))
                e.grade.push_back({hMin + (x + 0.5 - 1) / pxPerMm, mesh.groundAt(worldAt(x, nearest))});
        }
    }

    // Siding courses, battens, brick and roofing drawn as fine lines, as on a drafted elevation.
    const FinishPattern sidingP = sidingPattern(project.exterior);
    const FinishPattern roofP = roofingPattern(project.exterior);
    auto fit = [pxPerMm](double spacing, double minPx) {
        if (spacing <= 0)
            return 0.0;
        const double k = std::ceil(minPx / (spacing * pxPerMm));
        return spacing * std::max(1.0, k);
    };
    const double sideCourse = fit(sidingP.courses, 3), sideBoard = sidingP.staggered ? (sidingP.boards * pxPerMm >= 4 ? sidingP.boards : 0) : fit(sidingP.boards, 4);
    const double roofCourse = fit(roofP.courses, 3), roofBoard = roofP.staggered ? (roofP.boards * pxPerMm >= 4 ? roofP.boards : 0) : fit(roofP.boards, 4);
    auto patterned = [&](int x, int y, size_t i) -> QRgb {
        double course = 0, board = 0;
        bool stagger = false;
        if (surface[i] == int(Surface::Siding)) {
            course = sideCourse;
            board = sideBoard;
            stagger = sidingP.staggered;
        } else if (surface[i] == int(Surface::Roof)) {
            course = roofCourse;
            board = roofBoard;
            stagger = roofP.staggered;
        } else {
            return colour[i];
        }
        const double z0 = e.zMax - (y + 0.5) / pxPerMm, z1 = e.zMax - (y + 1.5) / pxPerMm;
        const double h0 = hMin + (x - 0.5) / pxPerMm, h1 = hMin + (x + 0.5) / pxPerMm;
        bool line = false;
        long row = 0;
        if (course > 0) {
            row = long(std::floor(z0 / course));
            line = row != long(std::floor(z1 / course));
        }
        if (!line && board > 0) {
            const double shift = stagger && (row & 1) ? board / 2 : 0;
            line = std::floor((h0 + shift) / board) != std::floor((h1 + shift) / board);
        }
        if (!line)
            return colour[i];
        const QColor c = QColor::fromRgb(colour[i]);
        return qRgb(int(c.red() * 0.72 + 40 * 0.28), int(c.green() * 0.72 + 40 * 0.28), int(c.blue() * 0.72 + 40 * 0.28));
    };

    // Lines where one surface meets another, or meets the sky.
    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    const QRgb ink = qRgb(40, 40, 40);
    for (int y = 0; y < h; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * w + x;
            if (group[i] < 0)
                continue;
            bool edge = false;
            for (auto [dx, dy] : {std::pair{1, 0}, std::pair{0, 1}, std::pair{-1, 0}, std::pair{0, -1}}) {
                const int nx = x + dx, ny = y + dy;
                if (nx < 0 || ny < 0 || nx >= w || ny >= h) {
                    edge = true;
                    break;
                }
                const size_t j = size_t(ny) * w + nx;
                // Draw each line once, on the nearer side of a change.
                if (group[j] != group[i] && (group[j] < 0 || depth[i] <= depth[j] + 1.0f)) {
                    edge = true;
                    break;
                }
            }
            line[x] = edge ? ink : patterned(x, y, i);
        }
    }
    e.image = img;
    for (size_t i = 0; i < surface.size(); ++i)
        if (group[i] < 0)
            surface[i] = -1;

    // For callouts: the pixel of each surface nearest its middle, kept off the surface's edges.
    struct Sum { double x = 0, y = 0; long n = 0; };
    std::map<int, Sum> sums;
    for (int y = 1; y + 1 < h; ++y)
        for (int x = 1; x + 1 < w; ++x) {
            const size_t i = size_t(y) * w + x;
            if (surface[i] < 0 || surface[i - 1] != surface[i] || surface[i + 1] != surface[i] || surface[i - w] != surface[i] ||
                surface[i + w] != surface[i])
                continue;
            Sum &s = sums[surface[i]];
            s.x += x, s.y += y, ++s.n;
        }
    for (const auto &[kind, sum] : sums) {
        if (sum.n < 6)
            continue;
        const double cx = sum.x / sum.n, cy = sum.y / sum.n;
        double best = 1e18;
        int bx = -1, by = -1;
        for (int y = 2; y + 2 < h; ++y)
            for (int x = 2; x + 2 < w; ++x) {
                const size_t i = size_t(y) * w + x;
                if (surface[i] != kind || surface[i - 2] != kind || surface[i + 2] != kind || surface[i - 2 * w] != kind ||
                    surface[i + 2 * w] != kind)
                    continue;
                const double d = (x - cx) * (x - cx) + (y - cy) * (y - cy);
                if (d < best)
                    best = d, bx = x, by = y;
            }
        if (bx >= 0)
            e.spots.push_back({Surface(kind), hMin + (bx + 0.5 - 1) / pxPerMm, e.zMax - (by + 0.5 - 1) / pxPerMm});
    }
    e.surfaces = std::move(surface);
    return e;
}

void paintElevationCallouts(QPainter &painter, QPointF origin, double unitsPerMm, const Elevation &e, const Project &project,
                            double fontPoints, double width)
{
    if (e.empty() || e.spots.empty() || width <= 10)
        return;
    struct Callout {
        QPointF at;
        QString text;
        double y = 0;
    };
    std::vector<Callout> list;
    for (const Elevation::Spot &s : e.spots) {
        QString text;
        switch (s.surface) {
        case Surface::Roof: text = roofingCallout(project.exterior); break;
        case Surface::Siding: text = sidingCallout(project.exterior); break;
        case Surface::Trim: text = trimCallout(project.exterior); break;
        case Surface::Fascia: text = QObject::tr("Fascia and soffit"); break;
        case Surface::Glass: text = QObject::tr("Windows, see schedule"); break;
        case Surface::Concrete: text = QObject::tr("Concrete foundation"); break;
        case Surface::Railing: text = QObject::tr("Guard rail, 36\" min."); break;
        case Surface::Deck: text = QObject::tr("Deck"); break;
        default: break;
        }
        if (!text.isEmpty())
            list.push_back({QPointF(origin.x() + (s.h - e.hMin) * unitsPerMm, origin.y() + (e.zMax - s.z) * unitsPerMm), text.toUpper()});
    }
    if (list.empty())
        return;
    std::sort(list.begin(), list.end(), [](const Callout &a, const Callout &b) { return a.at.y() < b.at.y(); });
    QFont font = painter.font();
    font.setPointSizeF(fontPoints);
    const QFontMetricsF fm(font);
    const double right = origin.x() - units::feet(3) * unitsPerMm - fontPoints * 0.8;  // past the ground line's end
    const double left = right - width;
    // Each callout's height, wrapped to the column; then spread so none overlap.
    std::vector<double> heights;
    for (const Callout &c : list)
        heights.push_back(fm.boundingRect(QRectF(0, 0, width, 1000), Qt::AlignRight | Qt::TextWordWrap, c.text).height());
    const double gap = fontPoints * 0.5;
    double y = origin.y() - fontPoints;
    for (size_t i = 0; i < list.size(); ++i) {
        list[i].y = std::max(list[i].at.y() - heights[i] / 2, y);
        y = list[i].y + heights[i] + gap;
    }
    // Pulled back up if they ran off the bottom of the drawing.
    const double bottom = origin.y() + e.height() * unitsPerMm + fontPoints * 2;
    for (size_t i = list.size(); i-- > 0;) {
        const double limit = i + 1 < list.size() ? list[i + 1].y - gap : bottom;
        if (list[i].y + heights[i] > limit)
            list[i].y = limit - heights[i];
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setFont(font);
    const double lw = std::max(0.35, fontPoints * 0.06);
    for (size_t i = 0; i < list.size(); ++i) {
        const Callout &c = list[i];
        const QRectF box(left, c.y, width, heights[i]);
        painter.setPen(Qt::black);
        painter.drawText(box, Qt::AlignRight | Qt::AlignTop | Qt::TextWordWrap, c.text);
        // A short shoulder from the text, then the leader to the arrow.
        const QPointF from(right + fontPoints * 0.3, c.y + fm.ascent() * 0.6), knee(from.x() + fontPoints * 0.8, from.y());
        painter.setPen(QPen(Qt::black, lw));
        painter.drawLine(from, knee);
        painter.drawLine(knee, c.at);
        const QPointF d = c.at - knee;
        const double len = std::hypot(d.x(), d.y());
        if (len > 1) {
            const QPointF u = d / len, n(-u.y(), u.x());
            const double head = fontPoints * 0.75;
            QPolygonF tri;
            tri << c.at << c.at - u * head + n * head * 0.3 << c.at - u * head - n * head * 0.3;
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::black);
            painter.drawPolygon(tri);
            painter.setBrush(Qt::NoBrush);
        }
    }
    painter.restore();
}

double storyPoleWidth(const std::vector<std::pair<double, QString>> &marks, double fontPoints)
{
    QFont font;
    font.setPointSizeF(fontPoints);
    const QFontMetricsF fm(font);
    double widest = 0;
    for (const auto &m : marks)
        widest = std::max(widest, fm.horizontalAdvance(m.second));
    return fontPoints * 2.9 + widest;
}

double paintStoryPole(QPainter &painter, double x, const std::function<double(double)> &yAt,
                      const std::vector<std::pair<double, QString>> &marks, double fontPoints, units::System system)
{
    if (marks.empty())
        return 0;
    painter.save();
    QFont font = painter.font();
    font.setPointSizeF(fontPoints);
    painter.setFont(font);
    const QFontMetricsF fm(font);
    const double poleX = x + fontPoints * 1.5, tick = fontPoints * 0.4;
    const QPen line(Qt::black, std::max(0.5, fontPoints * 0.07));
    painter.setPen(line);
    painter.drawLine(QPointF(poleX, yAt(marks.front().first)), QPointF(poleX, yAt(marks.back().first)));
    // Ticks and the distance between each pair of marks, written up the pole.
    QFont small = font;
    small.setPointSizeF(fontPoints * 0.85);
    const QFontMetricsF fs(small);
    for (size_t i = 0; i < marks.size(); ++i) {
        const double y = yAt(marks[i].first);
        painter.setPen(line);
        painter.drawLine(QPointF(poleX - tick, y + tick), QPointF(poleX + tick, y - tick));
        painter.drawLine(QPointF(poleX - tick * 1.5, y), QPointF(poleX + fontPoints * 0.9, y));
        if (i == 0)
            continue;
        const double y0 = yAt(marks[i - 1].first), gap = y0 - y;
        const QString text = units::formatLength(marks[i].first - marks[i - 1].first, system);
        const double tw = fs.horizontalAdvance(text);
        if (gap < fs.height() * 0.9)
            continue;  // too close to write: the labels give both heights
        painter.setFont(small);
        painter.save();
        painter.translate(poleX - fontPoints * 0.3, (y + y0) / 2);
        painter.rotate(-90);
        if (tw <= gap - 2)
            painter.drawText(QPointF(-tw / 2, 0), text);
        else {
            // Short gap: smaller, still centred.
            QFont tiny = small;
            tiny.setPointSizeF(std::max(3.0, small.pointSizeF() * (gap - 2) / tw));
            painter.setFont(tiny);
            painter.drawText(QPointF(-QFontMetricsF(tiny).horizontalAdvance(text) / 2, 0), text);
        }
        painter.restore();
        painter.setFont(font);
    }
    // Labels to the right, pushed apart so none overlap.
    const double lx = poleX + fontPoints * 1.2, h = fm.height() * 0.95;
    std::vector<double> want, at;
    for (const auto &m : marks)
        want.push_back(yAt(m.first));
    at = want;
    for (size_t i = 1; i < at.size(); ++i)  // bottom to top: each label at least h above the one below
        at[i] = std::min(at[i], at[i - 1] - h);
    double widest = 0;
    for (size_t i = 0; i < marks.size(); ++i) {
        painter.setPen(QPen(QColor(90, 90, 90), 0.4));
        if (std::abs(at[i] - want[i]) > 0.5)
            painter.drawLine(QPointF(poleX + fontPoints * 0.9, want[i]), QPointF(lx - 1, at[i]));
        painter.setPen(Qt::black);
        painter.drawText(QPointF(lx, at[i] + fm.ascent() / 2 - 1), marks[i].second);
        widest = std::max(widest, fm.horizontalAdvance(marks[i].second));
    }
    painter.restore();
    return lx - x + widest;
}

double paintElevation(QPainter &painter, QPointF origin, double unitsPerMm, const Elevation &e, const Project &project,
                      double fontPoints)
{
    if (e.empty())
        return 0;
    const QRectF target(origin, QSizeF(e.width() * unitsPerMm, e.height() * unitsPerMm));
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(target, e.image);

    auto yAt = [&](double z) { return origin.y() + (e.zMax - z) * unitsPerMm; };
    // Ground line, a little wider than the house.
    const double over = units::feet(3) * unitsPerMm;
    QPen ground(Qt::black, std::max(1.5, units::inches(3) * unitsPerMm));
    painter.setPen(ground);
    const double grade = std::min(0.0, e.zMin);
    if (e.grade.size() >= 2) {
        // A sloping grade: along the face of the house, carried out level past its ends.
        auto xAt = [&](double hh) { return origin.x() + (hh - e.hMin) * unitsPerMm; };
        QPolygonF line;
        line << QPointF(target.left() - over, yAt(e.grade.front().second));
        for (const auto &[hh, z] : e.grade)
            line << QPointF(xAt(hh), yAt(z));
        line << QPointF(target.right() + over, yAt(e.grade.back().second));
        painter.drawPolyline(line);
    } else {
        painter.drawLine(QPointF(target.left() - over, yAt(grade)), QPointF(target.right() + over, yAt(grade)));
    }

    // Floor and wall-top markers to the right.
    QFont font = painter.font();
    font.setPointSizeF(fontPoints);
    painter.setFont(font);
    const QFontMetricsF fm(font);
    QPen dashed(QColor(90, 90, 90), 0.6, Qt::DashLine);
    const double x0 = target.right() + over * 0.4, x1 = target.right() + over * 1.2;
    // The story pole, when it's on: every height from the footing to the ridge.
    if (const auto pole = storyPole(project); !pole.empty()) {
        std::vector<std::pair<double, QString>> marks;
        for (const StoryMark &m : pole)
            marks.push_back({m.z, QStringLiteral("%1  %2").arg(m.label, units::formatLength(m.z, project.unitSystem))});
        painter.setPen(dashed);
        for (const auto &m : marks)
            painter.drawLine(QPointF(target.right() + 2, yAt(m.first)), QPointF(x0 + fontPoints * 1.5, yAt(m.first)));
        const double used = paintStoryPole(painter, x0, yAt, marks, fontPoints, project.unitSystem);
        painter.restore();
        return x0 - target.left() + used;
    }
    double widest = 0;
    auto marker = [&](double z, const QString &text) {
        painter.setPen(dashed);
        painter.drawLine(QPointF(x0, yAt(z)), QPointF(x1, yAt(z)));
        painter.setPen(Qt::black);
        const QString label = QStringLiteral("%1  %2").arg(text, units::formatLength(z, project.unitSystem));
        painter.drawText(QPointF(x1 + fontPoints * 0.4, yAt(z) + fm.ascent() / 2 - 1), label);
        widest = std::max(widest, fm.horizontalAdvance(label));
    };
    double lastZ = -1e18;
    for (const Level &l : project.levels()) {
        if (std::abs(l.elevation - lastZ) * unitsPerMm < fontPoints * 1.4)
            continue;
        marker(l.elevation, l.name);
        lastZ = l.elevation;
    }
    const RoofModel roof = buildRoof(project);
    if (roof.valid()) {
        if ((roof.wallTop - lastZ) * unitsPerMm >= fontPoints * 1.4)
            marker(roof.wallTop, QObject::tr("Top of wall"));
        marker(roof.ridgeHeight, QObject::tr("Ridge"));
    }
    painter.restore();
    return (x1 - target.left()) + fontPoints * 0.4 + widest;
}

bool paintElevationsSheet(QPainter &painter, const QRectF &printable, const Project &project, const QString &title,
                          const QString &sheet)
{
    const Facing order[] = {Facing::South, Facing::East, Facing::North, Facing::West};
    // Measure first at low resolution to pick a scale.
    double maxW = 0, maxH = 0;
    for (Facing f : order) {
        const Elevation probe = renderElevation(project, f, 0.002);
        if (probe.empty())
            return false;
        maxW = std::max(maxW, probe.width());
        maxH = std::max(maxH, probe.height());
    }
    const double notesH = 18;
    const QRectF area = printable.adjusted(0, 0, 0, -kTitleBlockHeight - 12 - notesH);
    const QSizeF cell(area.width() / 2, area.height() / 2);
    const double captionH = 24, ground = units::feet(3);
    // Room for the story pole (or the height marks) to the right, and below grade for the footing.
    double markerRoom = 150, poleBottom = 0;
    if (const auto pole = storyPole(project); !pole.empty()) {
        std::vector<std::pair<double, QString>> marks;
        for (const StoryMark &m : pole)
            marks.push_back({m.z, QStringLiteral("%1  %2").arg(m.label, units::formatLength(m.z, project.unitSystem))});
        markerRoom = storyPoleWidth(marks, 7) + 12;
        poleBottom = pole.front().z;
    }

    const auto scales = drawingScales(project.unitSystem);
    const DrawingScale *chosen = &scales.back();
    for (const DrawingScale &s : scales)
        if ((maxW + 2 * ground) * s.ptPerMm + markerRoom <= cell.width() - 12 &&
            (maxH + units::feet(6)) * s.ptPerMm + captionH + 16 <= cell.height()) {
            chosen = &s;
            break;
        }
    const double k = chosen->ptPerMm;
    const double pxPerMm = k * 200.0 / 72.0;  // images at about 200 dpi on paper

    painter.save();
    for (int i = 0; i < 4; ++i) {
        const Elevation e = renderElevation(project, order[i], pxPerMm);
        const QPointF cellTop(area.left() + (i % 2) * cell.width(), area.top() + (i / 2) * cell.height());
        const double drawW = (e.width() + 2 * ground) * k + markerRoom;
        const double left = cellTop.x() + std::max(0.0, (cell.width() - drawW) / 2) + ground * k;
        const double below = std::max(0.0, e.zMin - poleBottom) * k;  // the pole runs down to the footing
        const double bottom = cellTop.y() + cell.height() - captionH - 6 - below;
        paintElevation(painter, QPointF(left, bottom - e.height() * k), k, e, project, 7);
        QFont f = painter.font();
        f.setPointSizeF(11);
        f.setBold(true);
        painter.setFont(f);
        painter.setPen(Qt::black);
        painter.drawText(QRectF(cellTop.x(), bottom + below + 4, cell.width(), captionH), Qt::AlignHCenter | Qt::AlignTop,
                         QStringLiteral("%1 %2").arg(i + 1).arg(facingName(order[i]).toUpper()));
    }
    // Finish notes across the bottom of the drawings.
    QFont nf = painter.font();
    nf.setPointSizeF(9);
    nf.setBold(false);
    painter.setFont(nf);
    painter.drawText(QRectF(area.left(), area.bottom() + 2, area.width(), notesH), Qt::AlignLeft | Qt::AlignVCenter,
                     QObject::tr("FINISHES   %1").arg(exteriorFinishSummary(project.exterior)));
    painter.restore();
    paintTitleBlock(painter, printable, {QObject::tr("Project"), QObject::tr("Sheet"), QObject::tr("Scale"), QObject::tr("Date")},
                    {title, QStringLiteral("%1  %2").arg(sheet, QObject::tr("Elevations")), chosen->label,
                     QDate::currentDate().toString(Qt::ISODate)});
    return true;
}

bool exportElevationsPdf(const Project &project, const QString &title, const QString &path, QString *error)
{
    if (renderElevation(project, Facing::South, 0.002).empty()) {
        if (error)
            *error = QObject::tr("There is nothing to show yet. Draw some walls first.");
        return false;
    }
    QPdfWriter pdf(path);
    pdf.setResolution(72);
    pdf.setPageLayout(QPageLayout(sheetSize(project.unitSystem), QPageLayout::Landscape, QMarginsF(36, 36, 36, 36)));
    pdf.setTitle(title);
    pdf.setCreator(QStringLiteral("HewnHome"));
    QPainter painter;
    if (!painter.begin(&pdf)) {
        if (error)
            *error = QObject::tr("Could not write the PDF to %1.").arg(path);
        return false;
    }
    const QRectF page = pdf.pageLayout().paintRect(QPageLayout::Point);
    paintElevationsSheet(painter, QRectF(0, 0, page.width(), page.height()), project, title, QStringLiteral("A-2"));
    painter.end();
    return true;
}
