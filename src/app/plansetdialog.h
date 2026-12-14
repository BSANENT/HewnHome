#pragma once
// The plan set: paper size, the title block on every sheet, general notes,
// and which sheets go in the set, in what order and at what scale.
#include "model.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;

class PlanSetDialog : public QDialog {
    Q_OBJECT
public:
    PlanSetDialog(const hewn::Project &project, QWidget *parent = nullptr);
    // The settings as edited. Sheets are left empty when they match the usual set.
    hewn::PlanSetSettings settings() const;
    // True when the dialog closed with Export PDF.
    bool exportRequested() const { return m_export; }

private:
    void fillSheets();
    void showSheet(int row);
    void moveSheet(int step);

    const hewn::Project &m_project;
    hewn::PlanSetSettings m_settings;
    bool m_export = false;
    bool m_filling = false;

    QComboBox *m_paper;
    QLineEdit *m_company, *m_designer, *m_contact, *m_projectName, *m_client, *m_address, *m_revision, *m_date;
    QComboBox *m_status;
    QCheckBox *m_keyPlan, *m_stampBox;
    QPlainTextEdit *m_notes;
    QListWidget *m_sheets;
    QLineEdit *m_sheetTitle;
    QComboBox *m_scale;
    QComboBox *m_layerSet = nullptr;  // plan sheets: which layers it shows
};
