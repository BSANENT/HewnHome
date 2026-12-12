#pragma once
#include <QDialog>

#include "costs.h"
#include "materials.h"

class Document;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QTableWidget;
class QPainter;
class QPdfWriter;

// Shows the materials takeoff for the plan with a cost estimate: unit prices
// you can change, a region, labour and markups, and CSV and PDF export.
// Price changes are kept with the plan (one undo step when the dialog closes).
class MaterialsDialog : public QDialog {
    Q_OBJECT
public:
    MaterialsDialog(Document *doc, const QString &planName, QWidget *parent = nullptr);

    void done(int result) override;

    // Writes the list as a printable PDF on letter paper.
    static bool writePdf(const QString &html, const QString &planName, const QString &path, QString *error);

    // The quantities only (plan sets); with `estimate`, unit prices, costs and totals too.
    static QString html(const std::vector<hewn::MaterialLine> &lines, const QString &planName,
                        const hewn::CostEstimate *estimate = nullptr, const hewn::CostSettings *settings = nullptr);

private:
    void rebuild();
    void priceEdited(int row, int column);
    void saveCsv();
    void savePdf();
    QString suggestedPath(const QString &extension) const;

    Document *m_doc;
    hewn::Project m_project;  // a working copy holding the cost settings being edited
    std::vector<hewn::MaterialLine> m_lines;
    hewn::CostEstimate m_estimate;
    QString m_planName;
    QTableWidget *m_table;
    QComboBox *m_region;
    QCheckBox *m_labor;
    QDoubleSpinBox *m_overhead, *m_contingency, *m_tax;
    QLabel *m_totals;
    bool m_rebuilding = false;
};

// Draws the materials list onto 11x17 plan-set pages, starting a new page as
// it fills one, each with a title block.
void paintMaterialsPages(QPainter &painter, QPdfWriter &pdf, const QRectF &printable, const hewn::Project &project,
                         const QString &title, const QString &sheet);
