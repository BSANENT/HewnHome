#include "commandpalette.h"

#include <QAction>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QVBoxLayout>
#include <QTimer>

namespace {

QString plain(QString text)
{
    text.remove(QLatin1Char('&'));
    text.replace(QStringLiteral("…"), QString());
    return text.trimmed();
}

// How well `words` matches every word typed: 0 is no match, higher is better.
int score(const QString &label, const QString &words, const QStringList &typed)
{
    int s = 1;
    for (const QString &t : typed) {
        if (!words.contains(t))
            return 0;
        const QString lower = label.toLower();
        if (lower.section(QStringLiteral(" › "), -1).startsWith(t))
            s += 6;
        else if (lower.contains(QLatin1Char(' ') + t) || lower.startsWith(t))
            s += 3;
        else if (lower.contains(t))
            s += 2;
    }
    return s;
}

} // namespace

CommandPalette::CommandPalette(QMenuBar *menus, const QList<QAction *> &extra, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Find a command"));
    setWindowFlags(windowFlags() | Qt::FramelessWindowHint);
    resize(560, 420);
    auto *layout = new QVBoxLayout(this);
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Type a command: wall, roof, align, details, PDF…"));
    m_search->setClearButtonEnabled(true);
    layout->addWidget(m_search);
    m_list = new QListWidget(this);
    layout->addWidget(m_list, 1);

    std::function<void(QMenu *, const QString &)> walk = [&](QMenu *menu, const QString &path) {
        for (QAction *a : menu->actions()) {
            if (a->isSeparator() || plain(a->text()).isEmpty())
                continue;
            const QString label = path.isEmpty() ? plain(a->text()) : path + QStringLiteral(" › ") + plain(a->text());
            if (a->menu()) {
                walk(a->menu(), label);
                continue;
            }
            m_entries.push_back({a, label, (label + QLatin1Char(' ') + a->toolTip()).toLower()});
        }
    };
    for (QAction *top : menus->actions())
        if (top->menu())
            walk(top->menu(), plain(top->text()));
    for (QAction *a : extra) {
        const bool known = std::any_of(m_entries.begin(), m_entries.end(), [a](const Entry &e) { return e.action == a; });
        if (!known && !a->menu() && !a->isSeparator() && !plain(a->text()).isEmpty())
            m_entries.push_back({a, tr("Tool › %1").arg(plain(a->text())), (plain(a->text()) + QLatin1Char(' ') + a->toolTip()).toLower()});
    }

    connect(m_search, &QLineEdit::textChanged, this, &CommandPalette::filter);
    connect(m_search, &QLineEdit::returnPressed, this, &CommandPalette::runCurrent);
    connect(m_list, &QListWidget::itemActivated, this, &CommandPalette::runCurrent);
    m_search->installEventFilter(this);
    filter({});
    m_search->setFocus();
}

void CommandPalette::filter(const QString &text)
{
    m_list->clear();
    const QStringList typed = text.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    std::vector<std::pair<int, const Entry *>> hits;
    for (const Entry &e : m_entries) {
        if (!e.action->isEnabled() || !e.action->isVisible())
            continue;
        const int s = typed.isEmpty() ? 1 : score(e.label, e.words, typed);
        if (s > 0)
            hits.push_back({s, &e});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    for (const auto &[s, e] : hits) {
        QString text = e->label;
        if (!e->action->shortcut().isEmpty())
            text += QStringLiteral("    ") + e->action->shortcut().toString(QKeySequence::NativeText);
        auto *item = new QListWidgetItem(text, m_list);
        item->setData(Qt::UserRole, QVariant::fromValue(static_cast<void *>(e->action)));
        item->setToolTip(e->action->toolTip());
    }
    if (m_list->count())
        m_list->setCurrentRow(0);
}

void CommandPalette::runCurrent()
{
    QListWidgetItem *item = m_list->currentItem();
    if (!item)
        return;
    auto *action = static_cast<QAction *>(item->data(Qt::UserRole).value<void *>());
    accept();
    // Run after the palette has closed, so a dialog the command opens comes up on its own.
    QTimer::singleShot(0, action, [action] { action->trigger(); });
}

bool CommandPalette::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_search && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Down || key->key() == Qt::Key_Up) {
            const int row = std::clamp(m_list->currentRow() + (key->key() == Qt::Key_Down ? 1 : -1), 0, m_list->count() - 1);
            m_list->setCurrentRow(row);
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}
