#pragma once
// The Job menu: energy code check, bid package, change orders and the job
// folder. Each dialog edits the plan's ContractData through undoable steps
// and exports what it shows as a PDF (and CSV where a spreadsheet helps).
#include "changeorder.h"
#include "model.h"

#include <QDialog>
#include <functional>

class Document;
class QMainWindow;
class QTextBrowser;
class QTreeWidget;
class QLineEdit;
class QPlainTextEdit;
class QDoubleSpinBox;
class QSpinBox;
class QComboBox;
class QTableWidget;
class QLabel;

// Prints a small HTML page to a Letter-size PDF.
bool htmlToPdf(const QString &html, const QString &path, QString *error);

// Adds the Job menu to the window's menu bar.
void addJobMenu(QMainWindow *window, Document *doc);

class EnergyDialog : public QDialog {
    Q_OBJECT
public:
    EnergyDialog(Document *doc, QWidget *parent = nullptr);
    bool exportPdf(const QString &path, QString *error);
    QString reportHtml() const;

private:
    void load();
    void apply();
    void refresh();
    Document *m_doc;
    QComboBox *m_zone;
    QDoubleSpinBox *m_wallCavity, *m_wallCi, *m_ceiling, *m_floor, *m_basement, *m_crawl, *m_slabR, *m_slabDepth, *m_windowU, *m_shgc, *m_doorU, *m_ach;
    QTextBrowser *m_report;
    bool m_loading = false;
};

// Room-by-room heating and cooling loads (manualj.h), with the design
// temperatures to change, and the report as PDF or CSV.
class LoadsDialog : public QDialog {
    Q_OBJECT
public:
    LoadsDialog(Document *doc, QWidget *parent = nullptr);
    QString reportHtml() const;

private:
    void load();
    void apply();
    Document *m_doc;
    QDoubleSpinBox *m_heat, *m_cool;
    class QCheckBox *m_fromZone;
    QTextBrowser *m_report;
    bool m_loading = false;
};

class BidDialog : public QDialog {
    Q_OBJECT
public:
    BidDialog(Document *doc, QWidget *parent = nullptr);
    bool exportPdf(const QString &path, QString *error);
    bool exportCsv(const QString &path, QString *error);
    QString proposal() const;

private:
    void load();
    void apply();
    void refresh();
    Document *m_doc;
    QDoubleSpinBox *m_rate;
    QSpinBox *m_days;
    QPlainTextEdit *m_scope, *m_exclusions, *m_terms;
    QTableWidget *m_draws;
    QTextBrowser *m_preview;
    bool m_loading = false;
};

class ChangeOrderDialog : public QDialog {
    Q_OBJECT
public:
    ChangeOrderDialog(Document *doc, QWidget *parent = nullptr);
    // Compares against this plan instead of the contract plan.
    bool compareWithFile(const QString &path, QString *error);
    const hewn::ChangeOrder &order() const { return m_order; }
    bool exportPdf(const QString &path, QString *error);
    // Adds this change order to the job's list (one undo step).
    void record();
    int number() const;

private:
    void refresh();
    Document *m_doc;
    hewn::Project m_before;
    bool m_haveBefore = false;
    QString m_beforeName;
    hewn::ChangeOrder m_order;
    QLabel *m_against;
    QSpinBox *m_number;
    QLineEdit *m_description;
    QTextBrowser *m_preview;
};

class JobFolderDialog : public QDialog {
    Q_OBJECT
public:
    JobFolderDialog(Document *doc, QWidget *parent = nullptr);
    // Adds an entry (one undo step); a file is copied into the job folder first.
    bool addEntry(hewn::JobEntry entry, const QString &sourceFile, QString *error);
    bool removeEntry(const QString &id);
    bool exportPdf(const QString &path, QString *error);
    QTreeWidget *list() const { return m_list; }

private:
    void refresh();
    void showSelected();
    void saveSelected();
    QString selectedId() const;
    void addInteractive(hewn::JobEntryKind kind);
    Document *m_doc;
    QTreeWidget *m_list;
    QLabel *m_attention;
    QLineEdit *m_title, *m_date, *m_number, *m_issuer, *m_expires, *m_inspector;
    QComboBox *m_result;
    QPlainTextEdit *m_notes;
    QLabel *m_file;
    bool m_loading = false;
};
