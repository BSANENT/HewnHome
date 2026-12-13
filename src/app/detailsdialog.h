#pragma once
// The construction detail library: browse the details by category, see each
// one drawn for this plan, and pick the ones that go on the plan set.
#include <QDialog>

class Document;
class QLabel;
class QLineEdit;
class QTreeWidget;
class QTreeWidgetItem;

class DetailsDialog : public QDialog {
    Q_OBJECT
public:
    DetailsDialog(Document *doc, QWidget *parent = nullptr);

private:
    void fill();
    void showDetail(const QString &id);
    void setOnSheets(const QStringList &ids, const QString &undoText);

    Document *m_doc;
    QLineEdit *m_search = nullptr;
    QTreeWidget *m_tree = nullptr;
    QLabel *m_preview = nullptr;
    QLabel *m_info = nullptr;
    QLabel *m_count = nullptr;
    bool m_filling = false;
};
