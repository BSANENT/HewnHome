#pragma once
// Ordering and pricing tools on top of the materials list:
//  - stud packs and cut lists per wall (studpacks.h), for the framing crew or a panel shop;
//  - the takeoff and estimate by build phase (phases.h), for ordering and draws;
//  - importing a supplier's price sheet (pricesheet.h) into the plan's prices.
#include "model.h"
#include "pricesheet.h"

#include <QDialog>
#include <map>
#include <vector>

class Document;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;
class QTableWidget;
class QTextBrowser;

class StudPacksDialog : public QDialog {
    Q_OBJECT
public:
    StudPacksDialog(const hewn::Project &project, const QString &planName, QWidget *parent = nullptr);

private:
    void rebuild();
    bool saveText(const QString &title, const QString &suffix, const QString &filter, const QString &text);

    const hewn::Project &m_project;
    QString m_planName;
    QDoubleSpinBox *m_maxPanel;
    QTextBrowser *m_browser;
};

// Items by phase in a table, with the phase of any item changeable for this
// job, and the draw schedule. Changes are one undo step when it closes.
class PhasedTakeoffDialog : public QDialog {
    Q_OBJECT
public:
    PhasedTakeoffDialog(Document *doc, const QString &planName, QWidget *parent = nullptr);
    void done(int result) override;

private:
    void rebuild();

    Document *m_doc;
    hewn::Project m_project;
    QString m_planName;
    QTableWidget *m_table;
    QTextBrowser *m_draws;
    QCheckBox *m_prices;
    bool m_rebuilding = false;
};

// Reads a supplier's price sheet, lets the columns and matches be checked and
// changed, and previews the new prices against the plan's current ones.
class PriceSheetDialog : public QDialog {
    Q_OBJECT
public:
    // `items` are the plan's materials list lines; `current` the unit price each has now.
    PriceSheetDialog(hewn::PriceSheet sheet, std::vector<hewn::MaterialLine> items, std::map<QString, double> current,
                     QWidget *parent = nullptr);

    // The prices to apply: item -> unit price.
    std::map<QString, double> prices() const;
    const hewn::PriceSheet &sheet() const { return m_sheet; }

    // Remembered supplier rows -> items, kept between plans in the app's settings.
    static std::map<QString, QString> rememberedMatches();
    static void rememberMatches(const std::vector<hewn::PriceMatch> &matches);

    // Picks a file, reads it and runs the dialog. Returns false if cancelled or unreadable.
    static bool importInto(QWidget *parent, const std::vector<hewn::MaterialLine> &items, const std::map<QString, double> &current,
                           std::map<QString, double> *prices, QString *source);

    void accept() override;

private:
    void rematch();
    void fillTable();
    void updateSummary();

    hewn::PriceSheet m_sheet;
    std::vector<hewn::MaterialLine> m_items;
    std::map<QString, double> m_current;
    std::vector<hewn::PriceMatch> m_matches;
    hewn::PriceColumns m_columns;
    QComboBox *m_description, *m_price, *m_unit, *m_sku;
    QSpinBox *m_headerRow;
    QCheckBox *m_unmatched;
    QTableWidget *m_table;
    QLabel *m_summary;
    bool m_filling = false;
};
