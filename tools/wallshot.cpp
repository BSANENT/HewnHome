// Renders wall framing elevations to PNG, for checking without the app.
// wallshot <out dir> [case filter]
#include "roofcases.h"
#include "wallframingview.h"
#include "pdfexport.h"

#include <QApplication>
#include <QDir>
#include <QImage>
#include <QPainter>

using namespace hewn;

// The sheet painter's title block lives with the PDF export; not needed here.
double paintTitleBlock(QPainter &, const QRectF &, const QStringList &, const QStringList &) { return 0; }
QPageSize sheetSize(units::System) { return QPageSize(QPageSize::Tabloid); }

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    const QString out = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral("wallshots");
    const QString filter = argc > 2 ? QString::fromLocal8Bit(argv[2]) : QStringLiteral("framing-details");
    QDir().mkpath(out);
    for (const RoofCase &c : roofCases()) {
        if (!c.name.contains(filter))
            continue;
        const auto walls = wallFramingElevations(c.project);
        for (const WallFramingElevation &e : walls) {
            const double k = 0.06;  // points per mm, drawn at 3x
            const QSizeF s = wallFramingSize(e, k, units::System::Imperial);
            QImage img(QSize(int(s.width() * 3) + 60, int(s.height() * 3) + 60), QImage::Format_RGB32);
            img.fill(Qt::white);
            QPainter p(&img);
            p.scale(3, 3);
            paintWallFraming(p, QPointF(10, 10), e, k, QStringLiteral("test"), units::System::Imperial);
            p.end();
            img.save(QStringLiteral("%1/%2-%3.png").arg(out, c.name, e.mark));
            printf("%s %s %s %.0f\n", qPrintable(c.name), qPrintable(e.mark), qPrintable(e.title), e.length);
        }
    }
    return 0;
}
