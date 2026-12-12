#include "mainwindow.h"
#include "view3d.h"

#include <QApplication>
#include <QTimer>

int main(int argc, char *argv[])
{
    View3D::setDefaultSurfaceFormat();
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("HewnHome"));
    QApplication::setOrganizationName(QStringLiteral("HewnHome"));
    QApplication::setApplicationVersion(QStringLiteral("0.1.0"));

    MainWindow window;
    window.show();
    if (argc > 1)
        window.openFile(QString::fromLocal8Bit(argv[1]));
    else
        QTimer::singleShot(0, &window, &MainWindow::offerRecovery);
    return app.exec();
}
