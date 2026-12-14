// Opens a starter template in the real, themed window and saves a picture of
// the whole window, for checking how the app looks without clicking through it.
// uishot <out.png> [tab] [width height] [ranch|twostory|garage|adu] [light]
//   tab: the title of a view tab, like "Plan + 3D", "Plan", "3D" or "Front elevation";
//        or "menu:Edit" to open a menu, or "dialog:new" for the New project dialog
//   light: draw the plan on white paper instead of the dark plan
#include "mainwindow.h"
#include "newprojectdialog.h"
#include "planview.h"
#include "serialization.h"
#include "templates.h"
#include "theme.h"
#include "view3d.h"

#include <QApplication>
#include <QDir>
#include <QImage>
#include <QMenu>
#include <QMenuBar>
#include <QScreen>
#include <QSettings>
#include <QTabBar>
#include <QTemporaryDir>
#include <QThread>

#include <memory>

int main(int argc, char **argv)
{
    View3D::setDefaultSurfaceFormat();
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("HewnHomeShots"));
    QApplication::setApplicationName(QStringLiteral("uishot"));
    applyTheme(app);
    if (argc < 2)
        return 2;
    const QString out = QString::fromLocal8Bit(argv[1]);
    const QString tab = argc > 2 ? QString::fromLocal8Bit(argv[2]) : QStringLiteral("Plan + 3D");
    const int width = argc > 4 ? QString::fromLocal8Bit(argv[3]).toInt() : 1600;
    const int height = argc > 4 ? QString::fromLocal8Bit(argv[4]).toInt() : 1000;
    const QString which = argc > 5 ? QString::fromLocal8Bit(argv[5]) : QStringLiteral("ranch");
    const bool light = argc > 6 && QString::fromLocal8Bit(argv[6]) == QLatin1String("light");
    QSettings().setValue(QStringLiteral("darkPlan"), !light);

    hewn::StarterTemplate kind = hewn::StarterTemplate::Ranch;
    if (which == QLatin1String("twostory"))
        kind = hewn::StarterTemplate::TwoStory;
    else if (which == QLatin1String("garage"))
        kind = hewn::StarterTemplate::Garage;
    else if (which == QLatin1String("adu"))
        kind = hewn::StarterTemplate::Adu;
    QTemporaryDir dir;
    const QString file = dir.filePath(QStringLiteral("shot.hewn"));
    if (!hewn::saveProject(hewn::buildTemplate(kind), file))
        return 1;

    MainWindow w;
    w.resize(width, height);
    if (!w.openFile(file))
        return 1;
    w.show();
    // Pick the view tab whose title matches, like "Plan + 3D" or "Front elevation".
    for (QTabBar *bar : w.findChildren<QTabBar *>())
        for (int i = 0; i < bar->count(); ++i)
            if (bar->tabText(i).compare(tab, Qt::CaseInsensitive) == 0)
                bar->setCurrentIndex(i);
    for (int i = 0; i < 20; ++i) {
        QApplication::processEvents();
        QThread::msleep(50);
    }
    if (auto *view = w.findChild<PlanView *>())
        view->zoomToFit();
    for (int i = 0; i < 20; ++i) {
        QApplication::processEvents();
        QThread::msleep(50);
    }
    // A menu or dialog over the window, to see popups in the theme too.
    std::unique_ptr<NewProjectDialog> dialog;
    if (tab.startsWith(QLatin1String("menu:"))) {
        for (QAction *a : w.menuBar()->actions())
            if (a->menu() && a->text().remove(QLatin1Char('&')) == tab.mid(5))
                a->menu()->popup(w.mapToGlobal(w.menuBar()->actionGeometry(a).bottomLeft()));
    } else if (tab == QLatin1String("dialog:new")) {
        dialog = std::make_unique<NewProjectDialog>(&w);
        dialog->show();
    }
    for (int i = 0; i < 10; ++i) {
        QApplication::processEvents();
        QThread::msleep(50);
    }
    // The screen's own pixels, so the OpenGL 3D view and any popup are in the picture too.
    const QRect frame = w.frameGeometry();
    const QImage shot = w.screen()->grabWindow(0, frame.x(), frame.y(), frame.width(), frame.height()).toImage();
    return shot.save(out) ? 0 : 1;
}
