#include "detailsdialog.h"

#include "commands.h"
#include "details.h"
#include "document.h"
#include "sectionview.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

using namespace hewn;

DetailsDialog::DetailsDialog(Document *doc, QWidget *parent) : QDialog(parent), m_doc(doc)
{
    setWindowTitle(tr("Construction details"));
    resize(1180, 760);
    auto *layout = new QVBoxLayout(this);
    auto *intro = new QLabel(tr("Standard details for the permit set, drawn for this plan: its footing, frost depth, studs, joists and "
                                "roof slope. Tick the ones to print; they go on Construction details sheets, four to a sheet."),
                             this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto *split = new QSplitter(this);
    auto *left = new QWidget(split);
    auto *leftCol = new QVBoxLayout(left);
    leftCol->setContentsMargins(0, 0, 0, 0);
    m_search = new QLineEdit(left);
    m_search->setPlaceholderText(tr("Search: footing, ledger, R602.10…"));
    m_search->setClearButtonEnabled(true);
    leftCol->addWidget(m_search);
    m_tree = new QTreeWidget(left);
    m_tree->setHeaderHidden(true);
    m_tree->setColumnCount(1);
    leftCol->addWidget(m_tree, 1);
    m_count = new QLabel(left);
    leftCol->addWidget(m_count);

    auto *right = new QWidget(split);
    auto *rightCol = new QVBoxLayout(right);
    rightCol->setContentsMargins(0, 0, 0, 0);
    m_preview = new QLabel(right);
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setMinimumSize(640, 460);
    m_preview->setStyleSheet(QStringLiteral("background: white;"));
    rightCol->addWidget(m_preview, 1);
    m_info = new QLabel(right);
    m_info->setWordWrap(true);
    m_info->setTextFormat(Qt::RichText);
    rightCol->addWidget(m_info);
    split->addWidget(left);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    split->setSizes({360, 800});
    layout->addWidget(split, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton *suggest = buttons->addButton(tr("Add the ones this plan needs"), QDialogButtonBox::ActionRole);
    suggest->setToolTip(tr("Ticks the details that fit this plan's foundation, roof, garage, decks and stairs"));
    QPushButton *clear = buttons->addButton(tr("Clear all"), QDialogButtonBox::ActionRole);
    QPushButton *note = buttons->addButton(tr("Sheet note…"), QDialogButtonBox::ActionRole);
    note->setToolTip(tr("The note printed on every details sheet"));
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_search, &QLineEdit::textChanged, this, &DetailsDialog::fill);
    connect(suggest, &QPushButton::clicked, this, [this] {
        QStringList ids = m_doc->project().details;
        for (const QString &id : suggestedDetails(m_doc->project()))
            if (!ids.contains(id))
                ids << id;
        setOnSheets(ids, tr("Add suggested details"));
    });
    connect(clear, &QPushButton::clicked, this, [this] { setOnSheets({}, tr("Clear details")); });
    connect(note, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const QString text = QInputDialog::getMultiLineText(this, tr("Details sheet note"),
                                                            tr("Printed on every details sheet. Leave empty for the standard note."),
                                                            detailNote(m_doc->project()), &ok);
        if (!ok)
            return;
        Project before = m_doc->project();
        m_doc->project().detailNote = text.trimmed() == standardDetailNote() ? QString() : text.trimmed();
        m_doc->notifyChanged();
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Details sheet note"), std::move(before), m_doc->project()));
    });
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
        if (item && !item->data(0, Qt::UserRole).toString().isEmpty())
            showDetail(item->data(0, Qt::UserRole).toString());
    });
    connect(m_tree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item) {
        if (m_filling)
            return;
        const QString id = item->data(0, Qt::UserRole).toString();
        if (id.isEmpty())
            return;
        QStringList ids = m_doc->project().details;
        if (item->checkState(0) == Qt::Checked && !ids.contains(id))
            ids << id;
        else if (item->checkState(0) != Qt::Checked)
            ids.removeAll(id);
        setOnSheets(ids, item->checkState(0) == Qt::Checked ? tr("Add detail %1").arg(id) : tr("Remove detail %1").arg(id));
    });
    fill();
    if (QTreeWidgetItem *first = m_tree->topLevelItemCount() ? m_tree->topLevelItem(0)->child(0) : nullptr)
        m_tree->setCurrentItem(first);
}

void DetailsDialog::setOnSheets(const QStringList &ids, const QString &undoText)
{
    if (ids == m_doc->project().details)
        return;
    Project before = m_doc->project();
    m_doc->project().details = ids;
    m_doc->notifyChanged();
    m_doc->undoStack()->push(new SnapshotCommand(m_doc, undoText, std::move(before), m_doc->project()));
    fill();
}

void DetailsDialog::fill()
{
    m_filling = true;
    const QString was = m_tree->currentItem() ? m_tree->currentItem()->data(0, Qt::UserRole).toString() : QString();
    m_tree->clear();
    const QString q = m_search->text().trimmed();
    const Project &p = m_doc->project();
    std::map<QString, QTreeWidgetItem *> groups;
    QTreeWidgetItem *current = nullptr;
    int shown = 0;
    for (const DetailInfo &d : detailCatalog()) {
        if (!detailIsDrawn(d.id))
            continue;
        if (!q.isEmpty() && !d.id.contains(q, Qt::CaseInsensitive) && !d.title.contains(q, Qt::CaseInsensitive) &&
            !d.purpose.contains(q, Qt::CaseInsensitive) && !d.refs.contains(q, Qt::CaseInsensitive) &&
            !d.callouts.contains(q, Qt::CaseInsensitive))
            continue;
        QTreeWidgetItem *&group = groups[d.category];
        if (!group) {
            group = new QTreeWidgetItem(m_tree, {d.category});
            group->setFlags(Qt::ItemIsEnabled);
            group->setExpanded(true);
        }
        auto *item = new QTreeWidgetItem(group, {QStringLiteral("%1  %2").arg(d.id, d.title)});
        item->setData(0, Qt::UserRole, d.id);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        item->setCheckState(0, p.details.contains(d.id) ? Qt::Checked : Qt::Unchecked);
        item->setToolTip(0, d.purpose);
        if (d.id == was)
            current = item;
        ++shown;
    }
    m_tree->expandAll();
    const int drawn = int(drawnDetails().size());
    m_count->setText(tr("%1 of %2 details shown · %3 on the plan set").arg(shown).arg(drawn).arg(detailsOnSheets(p).size()));
    m_filling = false;
    if (current)
        m_tree->setCurrentItem(current);
}

void DetailsDialog::showDetail(const QString &id)
{
    m_preview->setPixmap(detailPreview(m_doc->project(), id, m_preview->size().expandedTo(QSize(640, 460)), devicePixelRatioF()));
    const DetailInfo *d = detailInfo(id);
    if (!d)
        return;
    const DetailRef ref = detailRef(m_doc->project(), id);
    m_info->setText(tr("<b>%1 %2</b><br>%3<br><span style='color:gray'>Calls out: %4<br>IRC 2021: %5%6</span>")
                        .arg(d->id, d->title.toHtmlEscaped(), d->purpose.toHtmlEscaped(), d->callouts.toHtmlEscaped(),
                             d->refs.toHtmlEscaped(),
                             ref.sheet.isEmpty() ? QString() : tr(" · On the plan set as %1/%2").arg(ref.number).arg(ref.sheet)));
}
