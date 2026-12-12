#pragma once
#include <QDialog>

#include "materials.h"

class QTableWidget;

// Shows the materials takeoff for the plan, with CSV and PDF export.
class MaterialsDialog : public QDialog {
    Q_OBJECT
public:
    MaterialsDialog(const hewn::Project &project, const QString &planName, QWidget *parent = nullptr);

    // Writes the list as a printable PDF on letter paper.
    static bool writePdf(const std::vector<hewn::MaterialLine> &lines, const QString &planName, const QString &path,
                         QString *error);

private:
    void saveCsv();
    void savePdf();
    QString suggestedPath(const QString &extension) const;

    std::vector<hewn::MaterialLine> m_lines;
    QString m_planName;
    QTableWidget *m_table;
};
