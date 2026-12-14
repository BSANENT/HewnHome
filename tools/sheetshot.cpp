// Lays out the plan set for a starter template (or a .hewn file) and saves
// each sheet as a PNG, plus the whole set as a PDF, for checking the sheets
// without clicking through the app.
// sheetshot <ranch|twostory|garage|adu|file.hewn> <outdir> [dpi] [sheet...]
#include "layout.h"
#include "layoutpaint.h"
#include "planscene.h"
#include "plansetlayout.h"
#include "serialization.h"
#include "templates.h"
#include "theme.h"

#include <QApplication>
#include <QDir>
#include <QImage>
#include <QPainter>

using namespace hewn;

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    if (argc < 3)
        return 2;
    const QString what = QString::fromLocal8Bit(argv[1]);
    Project p;
    if (what == QLatin1String("ranch")) p = buildTemplate(StarterTemplate::Ranch);
    else if (what == QLatin1String("twostory")) p = buildTemplate(StarterTemplate::TwoStory);
    else if (what == QLatin1String("garage")) p = buildTemplate(StarterTemplate::Garage);
    else if (what == QLatin1String("adu")) p = buildTemplate(StarterTemplate::Adu);
    else {
        QString error;
        if (!loadProject(what, p, &error)) {
            qWarning("%s", qPrintable(error));
            return 1;
        }
    }
    if (qEnvironmentVariableIsSet("SHEETSHOT_STATUS"))
        p.planSet.status = qEnvironmentVariable("SHEETSHOT_STATUS");
    if (qEnvironmentVariableIsSet("SHEETSHOT_PAPER"))
        p.planSet.paper = PaperSize(qEnvironmentVariableIntValue("SHEETSHOT_PAPER"));
    if (p.layout.sheets.empty())
        p.layout = planSetLayout(p, QStringLiteral("Sample Residence"), false);
    if (qEnvironmentVariableIsSet("SHEETSHOT_MARK"))
        p.layout.tmpl.dimensionMark = qEnvironmentVariableIntValue("SHEETSHOT_MARK");
    if (qEnvironmentVariableIsSet("SHEETSHOT_PLAIN")) {
        p.layout.tmpl.drafterWeights = p.layout.tmpl.wallPoche = p.layout.tmpl.fixedTextHeights = p.layout.tmpl.dimensionTextAbove = false;
    }
    if (qEnvironmentVariableIsSet("SHEETSHOT_CLIENT"))
        for (LayoutSheet &sh : p.layout.sheets)
            for (LayoutView &v : sh.views)
                v.clientColour = true;
    const QDir out(QString::fromLocal8Bit(argv[2]));
    QDir().mkpath(out.path());
    const double dpi = argc > 3 ? QString(argv[3]).toDouble() : 100;
    QStringList only;
    for (int i = 4; i < argc; ++i)
        only << QString::fromLocal8Bit(argv[i]);
    PlanScene scene;
    LayoutPaintContext ctx;
    ctx.project = &p;
    ctx.scene = &scene;
    ctx.title = QStringLiteral("Sample Residence");
    PrintColors light;
    for (int i = 0; i < int(p.layout.sheets.size()); ++i) {
        const LayoutSheet &sh = p.layout.sheets[size_t(i)];
        if (!only.isEmpty() && !only.contains(sh.number) && !only.contains(QString::number(i)))
            continue;
        const auto [W, H] = layoutSheetSize(p.layout);
        QImage img(int(W * dpi), int(H * dpi), QImage::Format_RGB32);
        img.fill(Qt::white);
        QPainter painter(&img);
        paintLayoutSheet(painter, QPointF(0, 0), dpi, ctx, i);
        painter.end();
        img.save(out.filePath(QStringLiteral("%1-%2.png").arg(i, 2, 10, QLatin1Char('0')).arg(QString(sh.number).replace(QLatin1Char(' '), QLatin1Char('_')))));
        printf("%d %s %s\n", i, qPrintable(sh.number), qPrintable(sh.title));
    }
    QString error;
    if (only.isEmpty() && !exportLayoutPdf(ctx, out.filePath(QStringLiteral("plan-set.pdf")), &error)) {
        qWarning("%s", qPrintable(error));
        return 1;
    }
    return 0;
}
