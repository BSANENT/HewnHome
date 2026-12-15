#include "dialogtab.h"

#include "document.h"

#include <QAbstractItemView>
#include <QDialog>
#include <QDialogButtonBox>
#include <QKeyEvent>
#include <QListWidget>
#include <QPushButton>
#include <QTabWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

DialogTab::DialogTab(Document *doc, Factory make, bool live, QWidget *parent)
    : QWidget(parent), m_doc(doc), m_make(std::move(make)), m_live(live)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(400);  // edits come in bursts while dragging
    connect(m_timer, &QTimer::timeout, this, [this] {
        if (isVisible())
            build();
    });
    if (!m_live)
        connect(m_doc, &Document::changed, this, [this] {
            m_dirty = true;
            if (isVisible())
                m_timer->start();
        });
}

void DialogTab::rebuild()
{
    m_dirty = true;
    if (isVisible())
        build();
}

void DialogTab::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (m_dirty || !m_dialog)
        build();
}

bool DialogTab::eventFilter(QObject *watched, QEvent *event)
{
    // Esc would close the window and leave the tab empty.
    if (watched == m_dialog && event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape)
        return true;
    return QWidget::eventFilter(watched, event);
}

void DialogTab::build()
{
    m_dirty = false;
    // What was picked inside the old window: its tabs and its list rows, in order.
    std::vector<int> tabs, rows;
    if (m_dialog) {
        for (QTabWidget *t : m_dialog->findChildren<QTabWidget *>())
            tabs.push_back(t->currentIndex());
        for (QAbstractItemView *v : m_dialog->findChildren<QAbstractItemView *>())
            rows.push_back(v->currentIndex().isValid() ? v->currentIndex().row() : -1);
        m_dialog->hide();
        m_dialog->deleteLater();
    }
    QDialog *d = m_make(this);
    if (!d)
        return;
    m_dialog = d;
    d->setWindowFlags(Qt::Widget);  // a part of the tab, not a window of its own
    d->setSizeGripEnabled(false);
    d->installEventFilter(this);
    // Its Close button has nothing to close: the tab's own × does that.
    for (QDialogButtonBox *box : d->findChildren<QDialogButtonBox *>())
        if (QPushButton *close = box->button(QDialogButtonBox::Close))
            close->hide();
    connect(d, &QDialog::finished, this, [this, d] {
        if (m_dialog == d)
            d->show();  // stays in the tab
    });
    layout()->addWidget(d);
    const auto newTabs = d->findChildren<QTabWidget *>();
    for (size_t i = 0; i < tabs.size() && i < size_t(newTabs.size()); ++i)
        if (tabs[i] >= 0 && tabs[i] < newTabs[int(i)]->count())
            newTabs[int(i)]->setCurrentIndex(tabs[i]);
    const auto views = d->findChildren<QAbstractItemView *>();
    for (size_t i = 0; i < rows.size() && i < size_t(views.size()); ++i) {
        QAbstractItemView *v = views[int(i)];
        if (rows[i] >= 0 && v->model() && rows[i] < v->model()->rowCount())
            v->setCurrentIndex(v->model()->index(rows[i], 0));
    }
    d->show();
}
