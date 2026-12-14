#include "floorcopydialog.h"

#include "commands.h"
#include "document.h"
#include "floorcopy.h"

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QUndoStack>
#include <QVBoxLayout>

using namespace hewn;

bool copyFloorUpDialog(Document *doc, QWidget *parent)
{
    const Project &p = doc->project();
    const Id from = p.activeLevel();
    const Level *level = p.level(from);
    if (!level)
        return false;
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("copyFloorDialog"));
    dlg.setWindowTitle(QObject::tr("Copy this floor up"));
    auto *col = new QVBoxLayout(&dlg);
    auto *intro = new QLabel(QObject::tr("Starts a new floor above the top one from the %1: its outline and as much of the rest as you want. "
                                         "The roof moves up to the new floor.")
                                 .arg(level->name.toLower()),
                             &dlg);
    intro->setWordWrap(true);
    col->addWidget(intro);
    auto box = [&](const QString &text, bool on, const QString &tip) {
        auto *b = new QCheckBox(text, &dlg);
        b->setChecked(on);
        b->setToolTip(tip);
        col->addWidget(b);
        return b;
    };
    const CopyFloorOptions usual;
    QCheckBox *exterior = box(QObject::tr("Exterior walls (the outline)"), usual.exteriorWalls, QObject::tr("The new floor's shape, stacked on the walls below"));
    QCheckBox *windows = box(QObject::tr("Windows, stacked over the ones below"), usual.windows, {});
    QCheckBox *interior = box(QObject::tr("Interior walls"), usual.interiorWalls, QObject::tr("Bearing walls usually stack; move or delete the rest"));
    QCheckBox *doors = box(QObject::tr("Interior doors and openings"), usual.doors, {});
    QCheckBox *rooms = box(QObject::tr("Rooms, with their names"), usual.rooms, QObject::tr("Garages and porches stay downstairs"));
    QCheckBox *outline = box(QObject::tr("Otherwise one room over the whole floor, to split up with walls"), usual.outlineRoom, {});
    QCheckBox *fixtures = box(QObject::tr("Cabinets and plumbing fixtures (stacked baths)"), usual.fixtures, {});
    auto *count = new QLabel(&dlg);
    count->setObjectName(QStringLiteral("copyFloorCount"));
    count->setWordWrap(true);
    col->addWidget(count);
    auto options = [&] {
        CopyFloorOptions o;
        o.exteriorWalls = exterior->isChecked();
        o.windows = windows->isChecked() && o.exteriorWalls;
        o.interiorWalls = interior->isChecked();
        o.doors = doors->isChecked() && o.interiorWalls;
        o.rooms = rooms->isChecked();
        o.outlineRoom = outline->isChecked() && !o.rooms;
        o.fixtures = fixtures->isChecked();
        return o;
    };
    auto update = [&] {
        windows->setEnabled(exterior->isChecked());
        doors->setEnabled(interior->isChecked());
        outline->setEnabled(!rooms->isChecked() && exterior->isChecked());
        const CopyFloorSummary s = copyFloorSummary(p, from, options());
        count->setText(QObject::tr("Brings %1 exterior and %2 interior walls, %3 windows, %4 doors, %5 rooms and %6 fixtures.")
                           .arg(s.exteriorWalls)
                           .arg(s.interiorWalls)
                           .arg(s.windows)
                           .arg(s.doors)
                           .arg(s.rooms)
                           .arg(s.fixtures));
    };
    for (QCheckBox *b : {exterior, windows, interior, doors, rooms, outline, fixtures})
        QObject::connect(b, &QCheckBox::toggled, &dlg, update);
    update();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(QObject::tr("Copy up"));
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    col->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted)
        return false;
    const CopyFloorOptions o = options();
    Project before = p;
    const Id id = copyFloorUp(doc->project(), from, o);
    if (!id)
        return false;
    doc->project().setActiveLevel(id);
    doc->notifyChanged();
    doc->undoStack()->push(new SnapshotCommand(doc, QObject::tr("Copy floor up"), std::move(before), doc->project()));
    return true;
}
