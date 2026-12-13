#pragma once
#include <QDialog>

#include "elevation.h"

namespace hewn { class Project; }

// Shows the four exterior elevations in tabs, with PDF export.
class ElevationsDialog : public QDialog {
    Q_OBJECT
public:
    ElevationsDialog(const hewn::Project &project, const QString &planName, QWidget *parent = nullptr);

private:
    const hewn::Project &m_project;
    QString m_planName;
};

// One elevation from the elevation camera: from anywhere, looking any way,
// cut away behind the viewer. Can be saved as a picture.
class CameraElevationDialog : public QDialog {
    Q_OBJECT
public:
    CameraElevationDialog(const hewn::Project &project, const ElevationCamera &camera, const QString &title,
                          QWidget *parent = nullptr);
};
