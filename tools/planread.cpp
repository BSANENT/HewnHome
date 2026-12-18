// Reads a floor plan picture the way File > New plan from a picture does,
// saves what it found drawn over the picture, and optionally builds the plan.
// planread <picture> <overlay.png> [out.hewn] [width, like 56'] [dialog.png]
#include "planimport.h"
#include "drafting.h"
#include "serialization.h"

#include <QApplication>
#include <QImageReader>
#include <cstdio>

using namespace hewn;

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    if (argc < 3)
        return 2;
    QImageReader reader(QString::fromLocal8Bit(argv[1]));
    reader.setAutoTransform(true);
    double turned = 0;
    const QImage image = straightenPlanImage(reader.read(), &turned);
    if (image.isNull())
        return 1;
    const PlanReading r = readFloorPlan(toGrayImage(image));
    int ext = 0, doors = 0, windows = 0, swings = 0;
    for (const ReadWall &w : r.walls)
        ext += w.exterior;
    for (const ReadOpening &o : r.openings) {
        ++(o.window ? windows : doors);
        swings += o.swing.x != 0 || o.swing.y != 0;
    }
    std::printf("turned %.2f deg, outlined %d, wall %.1f px, %zu walls (%d outside), %d doors (%d swings), %d windows, %.0f x %.0f px\n",
                turned, int(r.outlinedWalls), r.wallThickness, r.walls.size(), ext, doors, swings, windows, r.width(), r.depth());
    drawPlanReading(image, r).save(QString::fromLocal8Bit(argv[2]));
    if (argc > 3) {
        Project p;
        double s = guessPlanScale(r, p);
        if (argc > 4)
            if (auto w = units::parseLength(QString::fromLocal8Bit(argv[4])))
                s = *w / r.width();
        const auto built = buildReadPlan(p, r, s, {-r.left * s, r.bottom * s});
        std::printf("built %d walls, %d doors, %d windows, %d rooms at %.2f mm/px, %s x %s\n", built.walls, built.doors, built.windows,
                    built.rooms, s, qPrintable(units::formatLength(r.width() * s)), qPrintable(units::formatLength(r.depth() * s)));
        for (const Room &room : p.rooms())
            std::printf("  %s %s\n", qPrintable(room.name), qPrintable(units::formatArea(room.area())));
        for (const PlanIssue &i : checkDrafting(p))
            std::printf("  issue: %s\n", qPrintable(i.category + ": " + i.text));
        saveProject(p, QString::fromLocal8Bit(argv[3]));
        if (argc > 5) {
            PlanImportDialog dialog(image, r, Project(), false);
            dialog.adjustSize();
            dialog.grab().save(QString::fromLocal8Bit(argv[5]));
        }
    }
    return 0;
}
