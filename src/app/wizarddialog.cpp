#include "wizarddialog.h"

#include <QCheckBox>
#include <algorithm>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

using namespace hewn;

std::optional<HouseBrief> askHouseBrief(QWidget *parent, const std::optional<HouseBrief> &start)
{
    QSettings settings;
    HouseBrief b = start.value_or(HouseBrief{});
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("New house from a brief"));
    auto *lay = new QVBoxLayout(&dlg);
    auto *intro = new QLabel(QObject::tr("Describe the house and HewnHome draws a first plan: walls, rooms, doors, windows, kitchen and baths, "
                                         "stairs and a roof. Then change anything."));
    intro->setWordWrap(true);
    lay->addWidget(intro);
    auto *form = new QFormLayout;
    lay->addLayout(form);
    auto feet = [&](double v, double lo, double hi) {
        auto *s = new QDoubleSpinBox;
        s->setRange(lo, hi);
        s->setDecimals(1);
        s->setSingleStep(1);
        s->setSuffix(QStringLiteral(" ft"));
        s->setValue(v);
        return s;
    };
    auto count = [&](int v, int lo, int hi) {
        auto *s = new QSpinBox;
        s->setRange(lo, hi);
        s->setValue(v);
        return s;
    };
    auto *width = feet(start ? b.width : settings.value(QStringLiteral("wizard/width"), b.width).toDouble(), 24, 120);
    auto *depth = feet(start ? b.depth : settings.value(QStringLiteral("wizard/depth"), b.depth).toDouble(), 22, 60);
    auto *stories = new QComboBox;
    stories->addItems({QObject::tr("One story"), QObject::tr("Two story, bedrooms upstairs")});
    stories->setCurrentIndex(std::clamp(b.stories, 1, 2) - 1);
    auto *beds = count(b.bedrooms, 1, 6);
    auto *baths = count(b.fullBaths, 1, 4);
    auto *halves = count(b.halfBaths, 0, 2);
    auto *garage = new QComboBox;
    garage->addItems({QObject::tr("None"), QObject::tr("1 car"), QObject::tr("2 car"), QObject::tr("3 car")});
    garage->setCurrentIndex(2);
    auto *side = new QComboBox;
    side->addItems({QObject::tr("Right, as you face the front"), QObject::tr("Left, as you face the front")});
    auto *roof = new QComboBox;
    roof->addItems({QObject::tr("Gable"), QObject::tr("Hip")});
    auto *pitch = count(6, 3, 12);
    pitch->setSuffix(QObject::tr(" in 12"));
    form->addRow(QObject::tr("Width (front)"), width);
    form->addRow(QObject::tr("Depth"), depth);
    form->addRow(QObject::tr("Floors"), stories);
    form->addRow(QObject::tr("Bedrooms"), beds);
    form->addRow(QObject::tr("Full baths"), baths);
    form->addRow(QObject::tr("Half baths"), halves);
    form->addRow(QObject::tr("Garage"), garage);
    form->addRow(QObject::tr("Garage side"), side);
    form->addRow(QObject::tr("Roof"), roof);
    form->addRow(QObject::tr("Roof pitch"), pitch);
    auto box = [&](const QString &text, bool on) {
        auto *c = new QCheckBox(text);
        c->setChecked(on);
        form->addRow(QString(), c);
        return c;
    };
    auto *suite = box(QObject::tr("Primary suite with its own bath and walk-in closet"), true);
    auto *office = box(QObject::tr("Office"), false);
    auto *laundry = box(QObject::tr("Laundry room"), true);
    auto *mud = box(QObject::tr("Mudroom by the garage"), false);
    auto *pantry = box(QObject::tr("Walk-in pantry"), false);
    auto *island = box(QObject::tr("Kitchen island with seating"), true);
    auto *note = new QLabel(QObject::tr("If the rooms don't fit the width, the house is made wider and you're told."));
    note->setWordWrap(true);
    lay->addWidget(note);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QObject::tr("Draw the house"));
    lay->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted)
        return std::nullopt;
    b.width = width->value();
    b.depth = depth->value();
    b.stories = stories->currentIndex() + 1;
    b.bedrooms = beds->value();
    b.fullBaths = baths->value();
    b.halfBaths = halves->value();
    b.garageCars = garage->currentIndex();
    b.garageLeft = side->currentIndex() == 1;
    b.roof = roof->currentIndex() == 1 ? RoofStyle::Hip : RoofStyle::Gable;
    b.pitch = pitch->value();
    b.primarySuite = suite->isChecked();
    b.office = office->isChecked();
    b.laundry = laundry->isChecked();
    b.mudroom = mud->isChecked();
    b.pantry = pantry->isChecked();
    b.island = island->isChecked();
    settings.setValue(QStringLiteral("wizard/width"), b.width);
    settings.setValue(QStringLiteral("wizard/depth"), b.depth);
    return b;
}
