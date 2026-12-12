#pragma once
#include <QDialog>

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
