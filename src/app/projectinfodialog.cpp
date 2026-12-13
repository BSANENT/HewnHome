#include "projectinfodialog.h"

#include "commands.h"
#include "document.h"
#include "projectinfo.h"

#include <QDate>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QTableWidget>
#include <QUndoStack>
#include <QVBoxLayout>
#include <map>

using namespace hewn;

bool editProjectInfo(Document *doc, QWidget *parent)
{
    const Project &p = doc->project();
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Project information"));
    dlg.resize(620, 760);
    auto *outer = new QVBoxLayout(&dlg);
    auto *scroll = new QScrollArea(&dlg);
    scroll->setWidgetResizable(true);
    auto *body = new QWidget(scroll);
    scroll->setWidget(body);
    auto *col = new QVBoxLayout(body);
    outer->addWidget(scroll, 1);

    auto *hint = new QLabel(QObject::tr("Filled in here, these show in the title block and on the cover sheet. Blank ones show as a line to write on where the cover lists them."), body);
    hint->setWordWrap(true);
    col->addWidget(hint);

    std::map<QString, QFormLayout *> groups;
    std::map<const InfoField *, QLineEdit *> edits;
    for (const InfoField &f : projectInfoFields()) {
        const QString group = QString::fromLatin1(f.group);
        if (!groups.count(group)) {
            auto *box = new QGroupBox(QObject::tr(f.group), body);
            groups[group] = new QFormLayout(box);
            col->addWidget(box);
        }
        auto *edit = new QLineEdit(p.info.*f.member, body);
        const QString shown = projectInfoValue(p, f);
        if ((p.info.*f.member).isEmpty() && !shown.isEmpty())
            edit->setPlaceholderText(shown);  // worked out: the plan set's name, the foundation's frost depth
        groups[group]->addRow(QObject::tr(f.label), edit);
        edits[&f] = edit;
    }
    // The designer's own details, kept with the plan set settings.
    QFormLayout *team = groups[QStringLiteral("Team")];
    auto *company = new QLineEdit(p.planSet.company, body);
    auto *contact = new QLineEdit(p.planSet.contact, body);
    contact->setPlaceholderText(QObject::tr("Phone, email or licence number"));
    team->addRow(QObject::tr("Company"), company);
    team->addRow(QObject::tr("Contact / licence"), contact);

    // Areas, worked out from the rooms.
    const AreaSummary areas = areaSummary(p);
    QStringList lines;
    for (const AreaLine &a : areas.floors)
        lines << QStringLiteral("%1: %2").arg(a.name, units::formatArea(a.area, p.unitSystem));
    lines << QObject::tr("Living, in all: %1").arg(units::formatArea(areas.living, p.unitSystem));
    if (areas.garage > 0)
        lines << QObject::tr("Garage: %1").arg(units::formatArea(areas.garage, p.unitSystem));
    if (areas.porches + areas.decks > 0)
        lines << QObject::tr("Porches and decks: %1").arg(units::formatArea(areas.porches + areas.decks, p.unitSystem));
    auto *areaBox = new QGroupBox(QObject::tr("Areas (from the rooms)"), body);
    auto *areaLayout = new QVBoxLayout(areaBox);
    areaLayout->addWidget(new QLabel(lines.join(QLatin1Char('\n')), areaBox));
    col->addWidget(areaBox);

    // Revisions.
    auto *revBox = new QGroupBox(QObject::tr("Revisions"), body);
    auto *revLayout = new QVBoxLayout(revBox);
    auto *revs = new QTableWidget(0, 3, revBox);
    revs->setHorizontalHeaderLabels({QObject::tr("No."), QObject::tr("Date"), QObject::tr("What changed")});
    revs->horizontalHeader()->setStretchLastSection(true);
    revs->verticalHeader()->hide();
    revs->setMinimumHeight(110);
    for (const Revision &r : p.info.revisions) {
        const int row = revs->rowCount();
        revs->insertRow(row);
        revs->setItem(row, 0, new QTableWidgetItem(r.number));
        revs->setItem(row, 1, new QTableWidgetItem(r.date));
        revs->setItem(row, 2, new QTableWidgetItem(r.description));
    }
    auto *revButtons = new QHBoxLayout;
    auto *addRev = new QPushButton(QObject::tr("Add revision"), revBox);
    auto *delRev = new QPushButton(QObject::tr("Remove"), revBox);
    revButtons->addWidget(addRev);
    revButtons->addWidget(delRev);
    revButtons->addStretch(1);
    QObject::connect(addRev, &QPushButton::clicked, revs, [revs] {
        const int row = revs->rowCount();
        revs->insertRow(row);
        revs->setItem(row, 0, new QTableWidgetItem(QString::number(row + 1)));
        revs->setItem(row, 1, new QTableWidgetItem(QDate::currentDate().toString(Qt::ISODate)));
        revs->setItem(row, 2, new QTableWidgetItem());
        revs->editItem(revs->item(row, 2));
    });
    QObject::connect(delRev, &QPushButton::clicked, revs, [revs] {
        if (revs->currentRow() >= 0)
            revs->removeRow(revs->currentRow());
    });
    revLayout->addWidget(revs);
    revLayout->addLayout(revButtons);
    col->addWidget(revBox);

    // Notes and the disclaimer.
    auto *notesBox = new QGroupBox(QObject::tr("General notes (one a line; empty: the standard notes)"), body);
    auto *notesLayout = new QVBoxLayout(notesBox);
    auto *notes = new QPlainTextEdit(p.planSet.generalNotes, notesBox);
    notes->setMinimumHeight(110);
    notesLayout->addWidget(notes);
    col->addWidget(notesBox);
    auto *discBox = new QGroupBox(QObject::tr("Disclaimer and notices (under the notes on the cover)"), body);
    auto *discLayout = new QVBoxLayout(discBox);
    auto *disclaimer = new QPlainTextEdit(p.info.disclaimer, discBox);
    disclaimer->setMinimumHeight(90);
    discLayout->addWidget(disclaimer);
    col->addWidget(discBox);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    outer->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted)
        return false;

    Project before = doc->project();
    Project &q = doc->project();
    for (const auto &[f, edit] : edits)
        q.info.*f->member = edit->text().trimmed();
    q.planSet.company = company->text().trimmed();
    q.planSet.contact = contact->text().trimmed();
    q.planSet.generalNotes = notes->toPlainText().trimmed();
    q.info.disclaimer = disclaimer->toPlainText().trimmed();
    q.info.revisions.clear();
    for (int row = 0; row < revs->rowCount(); ++row) {
        auto text = [&](int c) { return revs->item(row, c) ? revs->item(row, c)->text().trimmed() : QString(); };
        if (!text(0).isEmpty() || !text(2).isEmpty())
            q.info.revisions.push_back({text(0), text(1), text(2)});
    }
    if (q.info == before.info && q.planSet == before.planSet)
        return false;
    doc->notifyChanged();
    doc->undoStack()->push(new SnapshotCommand(doc, QObject::tr("Change project information"), std::move(before), q));
    return true;
}
