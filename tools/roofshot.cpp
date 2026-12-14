// Developer tool: renders roofs of test footprints to PNGs with a small
// software rasteriser (no OpenGL needed), for checking the roof engine.
//   roofshot <outdir> [case-name-filter]
// SURF=1 draws siding red and bare wall blue; CULL=1 hides back faces.
#include "mesh.h"
#include "roof.h"
#include "model.h"
#include "units.h"
#include "roofcases.h"

#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QDir>
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace hewn;

namespace {

unsigned colorOf(Surface s)
{
    switch (s) {
    case Surface::Roof: return 0x6b5f57;
    case Surface::Fascia: return 0xeeeeea;
    case Surface::Siding: return 0xc9c2a8;
    case Surface::Wall: return 0xb8b0a0;
    case Surface::Glass: return 0x7fa6c4;
    case Surface::Floor: return 0xa08060;
    case Surface::Concrete: return 0x999999;
    case Surface::Lumber: return 0xd9b77e;
    case Surface::Sheathing: return 0xc8a870;
    default: return 0xaaaaaa;
    }
}

struct Cam {
    Vec3 eye, fwd, right, up;
    double scale;  // pixels per mm (orthographic)
    double cx, cy;
};

QImage render(const Mesh &m, double yawDeg, double pitchDeg, int W, int H, const Vec3 *focus = nullptr, double zoom = 1)
{
    const double yaw = yawDeg * M_PI / 180, pit = pitchDeg * M_PI / 180;
    Vec3 fwd{std::cos(pit) * std::cos(yaw), std::cos(pit) * std::sin(yaw), -std::sin(pit)};
    Vec3 right = normalize(cross(fwd, Vec3{0, 0, 1}));
    Vec3 up = cross(right, fwd);
    // Fit the bounding box.
    double minU = 1e18, maxU = -1e18, minV = 1e18, maxV = -1e18;
    for (const Triangle &t : m.triangles)
        for (const Vec3 &p : t.p) {
            const double u = p.x * right.x + p.y * right.y + p.z * right.z;
            const double v = p.x * up.x + p.y * up.y + p.z * up.z;
            minU = std::min(minU, u), maxU = std::max(maxU, u), minV = std::min(minV, v), maxV = std::max(maxV, v);
        }
    const double scale = zoom * 0.92 * std::min(W / (maxU - minU), H / (maxV - minV));
    double cu = (minU + maxU) / 2, cv = (minV + maxV) / 2;
    if (focus) {
        cu = focus->x * right.x + focus->y * right.y + focus->z * right.z;
        cv = focus->x * up.x + focus->y * up.y + focus->z * up.z;
    }
    QImage img(W, H, QImage::Format_RGB32);
    img.fill(QColor(0xdde8f0));
    std::vector<double> zb(size_t(W) * H, 1e18);
    const Vec3 light = normalize(Vec3{-0.4, -0.7, 0.9});
    for (const Triangle &t : m.triangles) {
        double sx[3], sy[3], sz[3];
        for (int i = 0; i < 3; ++i) {
            const Vec3 &p = t.p[size_t(i)];
            sx[i] = W / 2.0 + ((p.x * right.x + p.y * right.y + p.z * right.z) - cu) * scale;
            sy[i] = H / 2.0 - ((p.x * up.x + p.y * up.y + p.z * up.z) - cv) * scale;
            sz[i] = p.x * fwd.x + p.y * fwd.y + p.z * fwd.z;
        }
        Vec3 n = normalize(cross(t.p[1] - t.p[0], t.p[2] - t.p[0]));
        const double facing = n.x * fwd.x + n.y * fwd.y + n.z * fwd.z;
        if (facing > 0 && std::getenv("CULL") && t.normal.x * fwd.x + t.normal.y * fwd.y + t.normal.z * fwd.z > 0.01)
            continue;
        if (facing > 0)
            n = n * -1.0;  // two-sided
        double lum = 0.45 + 0.55 * std::max(0.0, n.x * light.x + n.y * light.y + n.z * light.z);
        const unsigned c = std::getenv("SURF") ? (t.surface == Surface::Siding ? 0xc04040u : t.surface == Surface::Wall ? 0x4040c0u : colorOf(t.surface)) : t.color ? t.color : colorOf(t.surface);
        const QRgb rgb = qRgb(int(((c >> 16) & 255) * lum), int(((c >> 8) & 255) * lum), int((c & 255) * lum));
        const int x0 = std::max(0, int(std::floor(std::min({sx[0], sx[1], sx[2]})))), x1 = std::min(W - 1, int(std::ceil(std::max({sx[0], sx[1], sx[2]}))));
        const int y0 = std::max(0, int(std::floor(std::min({sy[0], sy[1], sy[2]})))), y1 = std::min(H - 1, int(std::ceil(std::max({sy[0], sy[1], sy[2]}))));
        const double den = (sy[1] - sy[2]) * (sx[0] - sx[2]) + (sx[2] - sx[1]) * (sy[0] - sy[2]);
        if (std::abs(den) < 1e-9)
            continue;
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const double px = x + 0.5, py = y + 0.5;
                const double a = ((sy[1] - sy[2]) * (px - sx[2]) + (sx[2] - sx[1]) * (py - sy[2])) / den;
                const double b = ((sy[2] - sy[0]) * (px - sx[2]) + (sx[0] - sx[2]) * (py - sy[2])) / den;
                const double c2 = 1 - a - b;
                if (a < -1e-9 || b < -1e-9 || c2 < -1e-9)
                    continue;
                const double z = a * sz[0] + b * sz[1] + c2 * sz[2] - (t.surface == Surface::Fascia ? 3.0 : 0.0);
                double &d = zb[size_t(y) * W + x];
                if (z < d) {
                    d = z;
                    img.setPixel(x, y, rgb);
                }
            }
    }
    return img;
}

QImage plan(const RoofModel &r, int W, int H)
{
    double x0 = 1e18, x1 = -1e18, y0 = 1e18, y1 = -1e18;
    for (Vec2 v : r.eaves)
        x0 = std::min(x0, v.x), x1 = std::max(x1, v.x), y0 = std::min(y0, v.y), y1 = std::max(y1, v.y);
    const double s = 0.9 * std::min(W / (x1 - x0), H / (y1 - y0));
    auto P = [&](Vec2 v) { return QPointF(W / 2.0 + (v.x - (x0 + x1) / 2) * s, H / 2.0 - (v.y - (y0 + y1) / 2) * s); };
    QImage img(W, H, QImage::Format_RGB32);
    img.fill(Qt::white);
    QPainter g(&img);
    g.setRenderHint(QPainter::Antialiasing);
    // Faces shaded by height.
    for (const RoofFace &f : r.faces) {
        QPolygonF poly;
        double zs = 0;
        for (const Vec3 &v : f.outline)
            poly << P({v.x, v.y}), zs += v.z;
        zs /= f.outline.size();
        const double t = std::clamp((zs - r.eaveHeight) / std::max(1.0, r.ridgeHeight - r.eaveHeight), 0.0, 1.0);
        g.setBrush(QColor::fromHsvF(0.6 - 0.6 * t, 0.35, 0.95));
        g.setPen(QPen(QColor(0, 0, 0, 40), 0.5));
        g.drawPolygon(poly);
    }
    g.setPen(QPen(Qt::black, 1.5));
    g.setBrush(Qt::NoBrush);
    QPolygonF wall;
    for (Vec2 v : r.wallOutline)
        wall << P(v);
    g.drawPolygon(wall);
    g.setPen(QPen(QColor(200, 0, 0), 2));
    const auto kinds = roofLineKinds(r);
    for (size_t i = 0; i < r.lines.size(); ++i) {
        g.setPen(QPen(kinds[i] == RoofLineKind::Valley ? QColor(0, 0, 200) : kinds[i] == RoofLineKind::Ridge ? QColor(200, 0, 0) : QColor(0, 140, 0), 2));
        g.drawLine(P(r.lines[i].first), P(r.lines[i].second));
    }
    g.setPen(QPen(Qt::darkGray, 1, Qt::DashLine));
    QPolygonF e;
    for (Vec2 v : r.eaves)
        e << P(v);
    g.drawPolygon(e);
    return img;
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    const QString out = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral("roofshots");
    const QString filter = argc > 2 ? QString::fromLocal8Bit(argv[2]) : QString();
    QDir().mkpath(out);
    for (const RoofCase &c : roofCases()) {
        if (!filter.isEmpty() && !c.name.contains(filter))
            continue;
        const RoofModel r = buildRoof(c.project);
        MeshOptions o;
        o.furniture = false;
        o.framing = std::getenv("FRAMING") != nullptr;
        Mesh m = buildMesh(c.project, 0, o);
        // Drop the ground and floors for clarity.
        std::vector<Triangle> keep;
        for (const Triangle &t : m.triangles)
            if (t.surface != Surface::Floor && !(t.surface == Surface::Concrete && t.p[0].z < 600 && t.p[1].z < 600 && t.p[2].z < 600))
                keep.push_back(t);
        m.triangles = keep;
        const int W = 900, H = 600;
        QImage sheet(2 * W, 2 * H, QImage::Format_RGB32);
        QPainter g(&sheet);
        g.drawImage(0, 0, render(m, 45 + 180, 30, W, H));
        g.drawImage(W, 0, render(m, -45 + 180 + 90, 30, W, H));
        g.drawImage(0, H, render(m, 45, 30, W, H));
        g.drawImage(W, H, plan(r, W, H));
        g.setPen(Qt::black);
        g.drawText(10, 20, c.name + QStringLiteral("  faces %1 lines %2%3").arg(r.faces.size()).arg(r.lines.size()).arg(r.simplified ? QStringLiteral(" SIMPLIFIED") : QString()));
        g.end();
        sheet.save(out + QLatin1Char('/') + c.name + QStringLiteral(".png"));
        if (argc > 5) {  // close-up: roofshot out filter x y yaw pitch zoom (feet, degrees)
            const double f = units::feet(1);
            const Vec3 at{atof(argv[3]) * f, atof(argv[4]) * f, r.eaveHeight};
            const QImage z = render(m, atof(argv[5]), argc > 6 ? atof(argv[6]) : 20, 1400, 1000, &at, argc > 7 ? atof(argv[7]) : 4);
            z.save(out + QLatin1Char('/') + c.name + QStringLiteral("-zoom.png"));
        }
        std::printf("%s: faces %zu lines %zu ridge %.0f\n", qPrintable(c.name), r.faces.size(), r.lines.size(), r.ridgeHeight);
    }
    return 0;
}
