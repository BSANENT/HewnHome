#pragma once
// A view tab that holds one of the drawing windows (elevations, sections,
// interior elevations, wall framing, plumbing risers, details, schedules)
// in the main window instead of over it. The window is built inside the tab
// and built again when the plan changes, while the tab is on screen, keeping
// which of its own tabs and list rows was picked.
#include <QPointer>
#include <QWidget>
#include <functional>

class Document;
class QDialog;
class QTimer;

class DialogTab : public QWidget {
    Q_OBJECT
public:
    using Factory = std::function<QDialog *(QWidget *parent)>;
    // `live`: the window follows the plan by itself (it edits it), so it is never rebuilt.
    DialogTab(Document *doc, Factory make, bool live, QWidget *parent = nullptr);

    // Builds the window again now (or when next shown).
    void rebuild();
    QDialog *dialog() const { return m_dialog; }

protected:
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void build();

    Document *m_doc;
    Factory m_make;
    bool m_live = false;
    bool m_dirty = true;
    QPointer<QDialog> m_dialog;
    QTimer *m_timer = nullptr;
};
