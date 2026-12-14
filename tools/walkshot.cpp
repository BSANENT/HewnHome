// Developer tool: renders the 3D view of a starter template (or a plan file)
// from inside, walking, and from outside, to PNGs, for checking the interior
// view and window glass without clicking through the app. Needs a display
// (on Linux, run it under xvfb-run).
//   walkshot <outdir> [ranch|twostory|adu|garage|file.hewn]
#include "document.h"
#include "stairs.h"
#include "templates.h"
#include "view3d.h"

#include <QApplication>
#include <QDir>
#include <cmath>
#include <cstdio>

using namespace hewn;

int main(int argc, char **argv)
{
    View3D::setDefaultSurfaceFormat();
    QApplication app(argc, argv);
    if (argc < 2)
        return 2;
    const QString out = QString::fromLocal8Bit(argv[1]);
    const QString which = argc > 2 ? QString::fromLocal8Bit(argv[2]) : QStringLiteral("ranch");
    QDir().mkpath(out);
    Document doc;
    if (which.endsWith(QLatin1String(".hewn"))) {
        QString error;
        if (!doc.load(which, &error))
            return 1;
    } else {
        StarterTemplate t = StarterTemplate::Ranch;
        if (which == QLatin1String("twostory"))
            t = StarterTemplate::TwoStory;
        else if (which == QLatin1String("adu"))
            t = StarterTemplate::Adu;
        else if (which == QLatin1String("garage"))
            t = StarterTemplate::Garage;
        doc.newProject(buildTemplate(t));
    }
    View3D view(&doc);
    view.resize(1280, 800);
    view.show();
    QApplication::processEvents();
    auto save = [&](const QString &name) {
        QApplication::processEvents();
        view.renderImage(1.0).save(out + QLatin1Char('/') + which.section(QLatin1Char('/'), -1) + QLatin1Char('-') + name +
                                   QStringLiteral(".png"));
    };
    // Outside, close to the front: windows should show the rooms behind them.
    view.frameHouse(-100, 12, 0.55f);
    save(QStringLiteral("outside"));
    view.setWalking(true);
    save(QStringLiteral("walk-start"));
    // Every room on the first floor: from one corner, looking across to the far corner.
    const Project &p = doc.project();
    int n = 0;
    for (const Room &r : p.rooms()) {
        if (r.boundary.size() < 3 || r.area() < 6e6)
            continue;
        Vec2 lo = r.boundary.front(), hi = lo;
        for (Vec2 v : r.boundary)
            lo = {std::min(lo.x, v.x), std::min(lo.y, v.y)}, hi = {std::max(hi.x, v.x), std::max(hi.y, v.y)};
        const Vec2 from = lo + (hi - lo) * 0.15, to = lo + (hi - lo) * 0.85;
        const float yaw = float(std::atan2(to.y - from.y, to.x - from.x) * 180 / M_PI);
        view.setWalkPose(from, r.level, yaw, -4);
        save(QStringLiteral("room%1-%2").arg(++n, 2, 10, QLatin1Char('0')).arg(r.name.simplified().replace(QLatin1Char(' '), QLatin1Char('_'))));
        view.setWalkPose(to, r.level, yaw + 180, -4);
        save(QStringLiteral("room%1-%2-back").arg(n, 2, 10, QLatin1Char('0')).arg(r.name.simplified().replace(QLatin1Char(' '), QLatin1Char('_'))));
    }
    // Halfway up the first stair looking up it, and from the floor above looking back down.
    if (!p.stairs().empty()) {
        const Stair &s = p.stairs().front();
        const StairLayout layout = layoutStair(p, s);
        if (layout.steps.size() > 2) {
            const float yaw = float(std::atan2(s.direction.y, s.direction.x) * 180 / M_PI);
            view.setWalkPose(centroid(layout.steps[layout.steps.size() / 2].footprint), s.level, yaw, 12);
            save(QStringLiteral("stair-up"));
            if (const Level *above = levelAbove(p, s.level)) {
                const Vec2 top = centroid(layout.steps.back().footprint) + s.direction * 900.0;
                view.setWalkPose(top, above->id, yaw + 180, -28);
                save(QStringLiteral("stair-down"));
            }
        }
    }
    std::printf("%d rooms\n", n);
    return 0;
}
