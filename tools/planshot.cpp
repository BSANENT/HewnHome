// Opens a plan file in the real window and saves the plan view as a PNG, for
// checking drawings without clicking through the app.
// planshot <file.hewn> <out.png> [width height]
#include "mainwindow.h"
#include "planview.h"

#include <QApplication>
#include <QImage>
#include <QTimer>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    if (argc < 3)
        return 2;
    MainWindow w;
    w.resize(argc > 4 ? QString(argv[3]).toInt() : 1600, argc > 4 ? QString(argv[4]).toInt() : 1100);
    if (!w.openFile(QString::fromLocal8Bit(argv[1])))
        return 1;
    w.show();
    QApplication::processEvents();
    auto *view = w.findChild<PlanView *>();
    view->zoomToFit();
    QApplication::processEvents();
    return view->viewport()->grab().toImage().save(QString::fromLocal8Bit(argv[2])) ? 0 : 1;
}
