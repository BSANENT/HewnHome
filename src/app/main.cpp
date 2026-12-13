#include "mainwindow.h"
#include "newprojectdialog.h"
#include "theme.h"
#include "view3d.h"

#include <QApplication>
#include <QFileOpenEvent>
#include <QPointer>
#include <QTimer>

namespace {
// On a Mac, double-clicking a .hewn file in Finder sends a FileOpen event
// instead of passing the path on the command line.
class App : public QApplication {
public:
    using QApplication::QApplication;
    QPointer<MainWindow> window;
    QString pending;
    bool event(QEvent *e) override
    {
        if (e->type() == QEvent::FileOpen) {
            const QString path = static_cast<QFileOpenEvent *>(e)->file();
            if (window)
                window->openFile(path);
            else
                pending = path;
            return true;
        }
        return QApplication::event(e);
    }
};
} // namespace

int main(int argc, char *argv[])
{
    View3D::setDefaultSurfaceFormat();
    App app(argc, argv);
    applyTheme(app);
    QApplication::setApplicationName(QStringLiteral("HewnHome"));
    QApplication::setOrganizationName(QStringLiteral("HewnHome"));
    QApplication::setApplicationVersion(QStringLiteral(HEWN_VERSION));

    MainWindow window;
    app.window = &window;
    window.show();
    QTimer::singleShot(0, &window, [&] {
        if (!app.pending.isEmpty())
            window.openFile(app.pending);
        else if (argc > 1)
            window.openFile(QString::fromLocal8Bit(argv[1]));
        else if (!window.offerRecovery() && NewProjectDialog::showAtStartup())
            window.newProject(true);  // nothing to open: the guided start
    });
    return app.exec();
}
