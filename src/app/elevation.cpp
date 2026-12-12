#include "elevation.h"

#include "mesh.h"
#include "roof.h"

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

Projected project(Facing f, const Vec3 &v)
{
    switch (f) {
    case Facing::South: return {v.x, v.z, v.y};   // standing south, looking north
    case Facing::North: return {-v.x, v.z, -v.y};
    case Facing::East: return {v.y, v.z, -v.x};   // standing east, looking west
    case Facing::West: return {-v.y, v.z, v.x};
    }
    return {};
}

Vec3 towardViewer(Facing f)
{
    switch (f) {
    case Facing::South: return {0, -1, 0};
    case Facing::North: return {0, 1, 0};
    case Facing::East: return {1, 0, 0};
    case Facing::West: return {-1, 0, 0};
    }
    return {};
}

QColor fillFor(Surface s, double light)
{
    QColor base;
    switch (s) {
    case Surface::Roof: base = QColor(200, 194, 188); break;
    case Surface::Glass: base = QColor(205, 222, 235); break;
    case Surface::Cabinet:
    case Surface::Counter:
    case Surface::Appliance:
    case Surface::Porcelain:
    case Surface::Stair:
    case Surface::Floor: base = QColor(235, 235, 232); break;
    default: base = QColor(255, 255, 255); break;
    }
    const double k = 0.86 + 0.14 * light;
    return QColor(int(base.red() * k), int(base.green() * k), int(base.blue() * k));
}

} // namespace

Elevation renderElevation(const Project &project, Facing facing, double pxPerMm)
{
    Elevation e;
    e.facing = facing;
    const Mesh mesh = buildMesh(project);
    if (mesh.empty())
        return e;

    // Extents of the whole building, so every view shares the same heights.
    double hMin = 1e18, hMax = -1e18;
    for (const Triangle &t : mesh.triangles)
        for (const Vec3 &v : t.p) {
            const Projected q = ::project(facing, v);
            hMin = std::min(hMin, q.h);
            hMax = std::max(hMax, q.h);
        }
    e.hMin = hMin;
    e.hMax = hMax;
    e.zMin = mesh.min.z;
    e.zMax = mesh.max.z;

    const int w = std::max(1, int(std::ceil((hMax - hMin) * pxPerMm)) + 2);
    const int h = std::max(1, int(std::ceil((e.zMax - e.zMin) * pxPerMm)) + 2);
    std::vector<float> depth(size_t(w) * h, std::numeric_limits<float>::infinity());
    std::vector<int> group(size_t(w) * h, -1);
    std::vector<QRgb> colour(size_t(w) * h, 0);

    // Surfaces in the same plane with the same finish share a group, so the
    // triangles inside one wall face draw no lines between them.
    std::map<std::tuple<int, long, long, long, long>, int> groups;
    const Vec3 eye = towardViewer(facing);
    for (const Triangle &t : mesh.triangles) {
        const Vec3 n = normalize(t.normal);
        const double facingAmount = n.x * eye.x + n.y * eye.y + n.z * eye.z;
        Projected q[3];
        for (int i = 0; i < 3; ++i)
            q[i] = ::project(facing, t.p[i]);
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
        const QRgb rgb = fillFor(t.surface, light).rgba();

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
                const size_t i = size_t(y) * w + x;
                if (dz < depth[i] - 0.5f) {
                    depth[i] = dz;
                    group[i] = id;
                    colour[i] = rgb;
                }
            }
    }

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
            line[x] = edge ? ink : colour[i];
        }
    }
    e.image = img;
    return e;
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
    painter.drawLine(QPointF(target.left() - over, yAt(grade)), QPointF(target.right() + over, yAt(grade)));

    // Floor and wall-top markers to the right.
    QFont font = painter.font();
    font.setPointSizeF(fontPoints);
    painter.setFont(font);
    const QFontMetricsF fm(font);
    QPen dashed(QColor(90, 90, 90), 0.6, Qt::DashLine);
    const double x0 = target.right() + over * 0.4, x1 = target.right() + over * 1.2;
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

namespace {
struct Scale {
    double paperInchesPerFoot;
    const char *label;
};
constexpr Scale kScales[] = {
    {0.25, "1/4\" = 1'-0\""}, {3.0 / 16.0, "3/16\" = 1'-0\""}, {0.125, "1/8\" = 1'-0\""}, {3.0 / 32.0, "3/32\" = 1'-0\""},
    {1.0 / 16.0, "1/16\" = 1'-0\""},
};
} // namespace

bool exportElevationsPdf(const Project &project, const QString &title, const QString &path, QString *error)
{
    const Facing order[] = {Facing::South, Facing::East, Facing::North, Facing::West};
    // Measure first at low resolution to pick a scale.
    double maxW = 0, maxH = 0;
    for (Facing f : order) {
        const Elevation probe = renderElevation(project, f, 0.002);
        if (probe.empty()) {
            if (error)
                *error = QObject::tr("There is nothing to show yet. Draw some walls first.");
            return false;
        }
        maxW = std::max(maxW, probe.width());
        maxH = std::max(maxH, probe.height());
    }

    QPdfWriter pdf(path);
    pdf.setResolution(72);
    pdf.setPageLayout(QPageLayout(QPageSize(QPageSize::Tabloid), QPageLayout::Landscape, QMarginsF(36, 36, 36, 36)));
    pdf.setTitle(title);
    pdf.setCreator(QStringLiteral("HewnHome"));
    QPainter painter;
    if (!painter.begin(&pdf)) {
        if (error)
            *error = QObject::tr("Could not write the PDF to %1.").arg(path);
        return false;
    }
    const QRectF page = pdf.pageLayout().paintRect(QPageLayout::Point);
    const QRectF printable(0, 0, page.width(), page.height());
    const double titleBlock = 72;
    const QRectF area = printable.adjusted(0, 0, 0, -titleBlock - 12);
    const QSizeF cell(area.width() / 2, area.height() / 2);
    const double captionH = 24, markerRoom = 150, ground = units::feet(3);

    const Scale *chosen = &kScales[std::size(kScales) - 1];
    for (const Scale &s : kScales) {
        const double k = s.paperInchesPerFoot * 72.0 / units::kMmPerFoot;
        if ((maxW + 2 * ground) * k + markerRoom <= cell.width() - 12 && maxH * k + captionH + 16 <= cell.height()) {
            chosen = &s;
            break;
        }
    }
    const double k = chosen->paperInchesPerFoot * 72.0 / units::kMmPerFoot;
    const double pxPerMm = k * 200.0 / 72.0;  // images at about 200 dpi on paper

    for (int i = 0; i < 4; ++i) {
        const Elevation e = renderElevation(project, order[i], pxPerMm);
        const QPointF cellTop(area.left() + (i % 2) * cell.width(), area.top() + (i / 2) * cell.height());
        const double drawW = (e.width() + 2 * ground) * k + markerRoom;
        const double left = cellTop.x() + std::max(0.0, (cell.width() - drawW) / 2) + ground * k;
        const double bottom = cellTop.y() + cell.height() - captionH - 6;
        paintElevation(painter, QPointF(left, bottom - e.height() * k), k, e, project, 7);
        QFont f = painter.font();
        f.setPointSizeF(11);
        f.setBold(true);
        painter.setFont(f);
        painter.setPen(Qt::black);
        painter.drawText(QRectF(cellTop.x(), bottom + 4, cell.width(), captionH), Qt::AlignHCenter | Qt::AlignTop,
                         QStringLiteral("%1 %2").arg(i + 1).arg(facingName(order[i]).toUpper()));
    }

    // Title block, as on the plan sheet.
    const QRectF block(0, printable.height() - titleBlock, printable.width(), titleBlock);
    painter.setPen(QPen(Qt::black, 1.0));
    painter.drawRect(block);
    const double col = block.width() / 4;
    for (int i = 1; i < 4; ++i)
        painter.drawLine(QPointF(block.left() + col * i, block.top()), QPointF(block.left() + col * i, block.bottom()));
    auto cellText = [&](int i, const QString &caption, const QString &value) {
        const QRectF r(block.left() + col * i + 10, block.top() + 8, col - 20, block.height() - 16);
        QFont f = painter.font();
        f.setBold(false);
        f.setPointSizeF(8);
        painter.setFont(f);
        painter.drawText(r, Qt::AlignLeft | Qt::AlignTop, caption.toUpper());
        f.setPointSizeF(14);
        f.setBold(true);
        painter.setFont(f);
        painter.drawText(r, Qt::AlignLeft | Qt::AlignBottom, value);
    };
    cellText(0, QObject::tr("Project"), title);
    cellText(1, QObject::tr("Sheet"), QObject::tr("A-2  Elevations"));
    cellText(2, QObject::tr("Scale"), QString::fromLatin1(chosen->label));
    cellText(3, QObject::tr("Date"), QDate::currentDate().toString(Qt::ISODate));
    painter.end();
    return true;
}
