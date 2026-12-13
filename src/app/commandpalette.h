#pragma once
// Cmd+K: type a few letters of any command (menu items, tools, dialogs) and
// press Return to run it, without hunting through the menus.
#include <QDialog>
#include <vector>

class QLineEdit;
class QListWidget;
class QMenuBar;
class QAction;

class CommandPalette : public QDialog {
    Q_OBJECT
public:
    CommandPalette(QMenuBar *menus, const QList<QAction *> &extra, QWidget *parent = nullptr);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void filter(const QString &text);
    void runCurrent();

    struct Entry {
        QAction *action;
        QString label;  // "Edit › Align and space › Align left edges"
        QString words;  // label and tooltip, lower case, for matching
    };
    std::vector<Entry> m_entries;
    QLineEdit *m_search = nullptr;
    QListWidget *m_list = nullptr;
};
