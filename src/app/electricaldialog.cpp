#include "electricaldialog.h"

#include "commands.h"
#include "document.h"
#include "electrical.h"

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QMessageBox>
#include <QUndoStack>
#include <QVBoxLayout>

using namespace hewn;

bool runElectricalDialog(Document *doc, QWidget *parent)
{
    const Project &cur = doc->project();
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Electrical plan"));
    auto *lay = new QVBoxLayout(&dlg);
    const Level *lvl = cur.level(cur.activeLevel());
    auto *intro = new QLabel(QObject::tr("Lays out %1 from its rooms. Rooms that already have outlets, lights or switches keep them. "
                                         "Name your rooms (Kitchen, Bath, Bedroom, Hall) so each gets what it needs.")
                                 .arg(lvl ? lvl->name : QObject::tr("this floor")));
    intro->setWordWrap(true);
    lay->addWidget(intro);
    ElectricalOptions o;
    auto box = [&](const QString &text, bool on) {
        auto *c = new QCheckBox(text);
        c->setChecked(on);
        lay->addWidget(c);
        return c;
    };
    auto *outlets = box(QObject::tr("Wall outlets: no point along a wall more than 6' from one (NEC 210.52)"), true);
    auto *counters = box(QObject::tr("GFCI outlets along counters every 4', at the island and by bath sinks"), true);
    auto *lights = box(QObject::tr("Lights and fans: recessed in kitchens and living rooms, fans in bedrooms, bath fan and vanity light"), true);
    auto *switches = box(QObject::tr("Switches at the doors, wired to the lights (3-way where a room has two doors)"), true);
    auto *smoke = box(QObject::tr("Smoke alarms in bedrooms, the halls outside them and on every floor"), true);
    auto *replace = box(QObject::tr("Start over: remove this floor's outlets, switches, lights and alarms first"), false);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    lay->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted)
        return false;
    o.outlets = outlets->isChecked();
    o.counters = counters->isChecked();
    o.lights = lights->isChecked();
    o.switches = switches->isChecked();
    o.smoke = smoke->isChecked();
    o.replace = replace->isChecked();
    const ElectricalLayout layout = autoElectrical(cur, cur.activeLevel(), o);
    if (layout.add.empty() && layout.remove.empty()) {
        QMessageBox::information(parent, QObject::tr("Electrical plan"), QObject::tr("Nothing to add: every room already has what was asked for."));
        return false;
    }
    Project before = cur;
    Project &p = doc->project();
    applyElectrical(p, layout);
    doc->notifyChanged();
    doc->undoStack()->push(new SnapshotCommand(doc, QObject::tr("Electrical plan"), std::move(before), p));
    QMessageBox::information(parent, QObject::tr("Electrical plan"),
                             layout.notes.join(QLatin1Char('\n')) +
                                 QObject::tr("\n\nView > Show switch wiring draws the switch legs. Pick a light to change which switch it is on."));
    return true;
}
