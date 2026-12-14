#pragma once
// The guided start for a new project: what it is (a house plan or a pole
// barn), how it starts (blank, from a brief or a template; or an empty barn,
// a shop or an equipment shed), and its size, floors and foundation.
#include "newproject.h"

#include <QDialog>

class QAbstractButton;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
class LengthEdit;

class NewProjectDialog : public QDialog {
    Q_OBJECT
public:
    explicit NewProjectDialog(QWidget *parent = nullptr, bool atStartup = false);

    hewn::ProjectType type() const;
    hewn::NewHouseOptions houseOptions() const;
    hewn::barn::NewBarnOptions barnOptions() const;

    // The steps, for tests: 0 what, 1 how it starts, 2 size and foundation.
    int step() const;
    void setType(hewn::ProjectType type);
    void setHouseStart(hewn::HouseStart start, hewn::StarterTemplate starter = hewn::StarterTemplate::Ranch);
    void setBarnStart(hewn::barn::BarnStart start);
    void next();
    void back();

    // A recent project picked to open instead of starting a new one (empty if none).
    QString openPath() const { return m_openPath; }
    void openRecent(int row);  // for tests: picks that row of the recent list and opens it

    // Whether to offer it when HewnHome starts with nothing to open (on by default).
    static bool showAtStartup();

    void accept() override;  // remembers the choices for next time

private:
    void updatePage();
    void updateFoundationFields();
    void readFoundationFields();
    void loadSettings();

    QStackedWidget *m_pages = nullptr;
    QPushButton *m_back = nullptr, *m_next = nullptr;
    QLabel *m_stepLabel = nullptr;
    // Step 1
    QAbstractButton *m_houseButton = nullptr, *m_barnButton = nullptr;
    QLineEdit *m_name = nullptr;
    QCheckBox *m_atStartup = nullptr;
    QListWidget *m_recent = nullptr;
    QString m_openPath;
    // Step 2, house and barn
    QStackedWidget *m_startPages = nullptr;
    QButtonGroup *m_houseStart = nullptr, *m_barnStart = nullptr;
    QListWidget *m_templates = nullptr;
    // Step 3, house
    QStackedWidget *m_sizePages = nullptr;
    QLabel *m_templateSize = nullptr;
    QWidget *m_footprint = nullptr;
    LengthEdit *m_width = nullptr, *m_depth = nullptr, *m_wallHeight = nullptr;
    QComboBox *m_stories = nullptr;
    QCheckBox *m_outline = nullptr;
    QComboBox *m_foundation = nullptr;
    LengthEdit *m_fWall = nullptr, *m_fExposed = nullptr, *m_footingWidth = nullptr, *m_footingDepth = nullptr,
               *m_frost = nullptr;
    QLabel *m_fWallLabel = nullptr, *m_foundationNote = nullptr;
    hewn::FoundationSettings m_found;  // the foundation fields, kept per kind as it changes
    int m_shownKind = -1;
    // Step 3, barn
    LengthEdit *m_barnWidth = nullptr, *m_barnLength = nullptr, *m_eave = nullptr;
    QDoubleSpinBox *m_pitch = nullptr;
    QCheckBox *m_barnSlab = nullptr;
};
