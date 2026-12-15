#include "mainwindow.h"
#include "newprojectdialog.h"
#include "theme.h"
#include "trialdialog.h"
#include "view3d.h"

#include <QApplication>
#include <QFileOpenEvent>
#include <QPointer>
#include <QStatusBar>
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

    // A trial build asks for the trial code once, then stops working after 30 days.
    int trialDaysLeft = 0;
    if (!TrialDialog::ensureUnlocked(&trialDaysLeft))
        return 0;

    MainWindow window;
    app.window = &window;
    window.show();
    QTimer::singleShot(0, &window, [&] {
        if (!app.pending.isEmpty())
            window.openFile(app.pending);
        else if (argc > 1)
            window.openFile(QString::fromLocal8Bit(argv[1]));
        else
            window.startup();  // recover a crash, reopen the last project, or the guided start (Settings)
        if (trialDaysLeft > 0 && trialDaysLeft <= 7)
            window.statusBar()->showMessage(QObject::tr("Your HewnHome trial has %n day(s) left.", nullptr, trialDaysLeft), 15000);
    });
    return app.exec();
}
