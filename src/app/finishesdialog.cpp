#include "finishesdialog.h"

#include "finishes.h"

#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPainter>
#include <QPixmap>

using namespace hewn;

namespace {

QIcon swatch(unsigned rgb)
{
    QPixmap pm(28, 16);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QColor(0, 0, 0, 90));
    p.setBrush(QColor((rgb >> 16) & 0xff, (rgb >> 8) & 0xff, rgb & 0xff));
    p.drawRoundedRect(QRectF(0.5, 0.5, 27, 15), 3, 3);
    return QIcon(pm);
}

// A colour list with swatches, the current colour (added if it is not a
// preset) and "Custom colour…" at the end.
QComboBox *colourBox(QWidget *parent, const std::vector<ColorChoice> &choices, unsigned current, unsigned matchColour = 0)
{
    auto *box = new QComboBox(parent);
    box->setIconSize(QSize(28, 16));
    int index = -1;
    for (const ColorChoice &c : choices) {
        box->addItem(swatch(c.rgb ? c.rgb : matchColour), c.name, c.rgb);
        if (c.rgb == current)
            index = box->count() - 1;
    }
    if (index < 0) {
        box->insertItem(0, swatch(current), QObject::tr("Custom"), current);
        index = 0;
    }
    box->addItem(QObject::tr("Custom colour…"), QVariant());
    box->setCurrentIndex(index);
    QObject::connect(box, &QComboBox::activated, box, [box](int i) {
        if (box->itemData(i).isValid())
            return;
        int previous = 0;
        for (int k = 0; k < box->count(); ++k)
            if (box->itemData(k).isValid() && k != i) {
                previous = k;
                break;
            }
        const QColor picked = QColorDialog::getColor(Qt::white, box, QObject::tr("Pick a colour"));
        if (!picked.isValid()) {
            box->setCurrentIndex(previous);
            return;
        }
        const unsigned rgb = (unsigned(picked.red()) << 16) | (unsigned(picked.green()) << 8) | unsigned(picked.blue());
        box->insertItem(0, swatch(rgb), QObject::tr("Custom"), rgb);
        box->setCurrentIndex(0);
    });
    return box;
}

} // namespace

bool editExteriorFinish(QWidget *parent, ExteriorFinish &finish)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Outside finishes"));
    auto *form = new QFormLayout(&dialog);
    auto *intro = new QLabel(QObject::tr("What the outside of the house is covered with. The 3D view, elevations and "
                                         "materials list follow these choices."),
                             &dialog);
    intro->setWordWrap(true);
    form->addRow(intro);

    auto *siding = new QComboBox(&dialog);
    for (SidingKind k : {SidingKind::FiberCementLap, SidingKind::VinylLap, SidingKind::BoardAndBatten,
                         SidingKind::CedarShingle, SidingKind::Stucco, SidingKind::Brick}) {
        siding->addItem(sidingName(k), int(k));
        if (k == finish.siding)
            siding->setCurrentIndex(siding->count() - 1);
    }
    form->addRow(QObject::tr("Siding"), siding);
    QComboBox *sidingColour = colourBox(&dialog, sidingColors(), finish.sidingColor);
    form->addRow(QObject::tr("Siding colour"), sidingColour);

    auto *roofing = new QComboBox(&dialog);
    for (RoofingKind k : {RoofingKind::AsphaltShingle, RoofingKind::StandingSeamMetal, RoofingKind::ConcreteTile}) {
        roofing->addItem(roofingName(k), int(k));
        if (k == finish.roofing)
            roofing->setCurrentIndex(roofing->count() - 1);
    }
    form->addRow(QObject::tr("Roofing"), roofing);
    QComboBox *roofColour = colourBox(&dialog, roofColors(), finish.roofColor);
    form->addRow(QObject::tr("Roof colour"), roofColour);

    QComboBox *trimColour = colourBox(&dialog, trimColors(), finish.trimColor, finish.sidingColor);
    trimColour->setToolTip(QObject::tr("Fascia, corner boards and the casings around doors and windows"));
    form->addRow(QObject::tr("Trim colour"), trimColour);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);
    if (dialog.exec() != QDialog::Accepted)
        return false;

    finish.siding = SidingKind(siding->currentData().toInt());
    finish.sidingColor = sidingColour->currentData().toUInt();
    finish.roofing = RoofingKind(roofing->currentData().toInt());
    finish.roofColor = roofColour->currentData().toUInt();
    finish.trimColor = trimColour->currentData().toUInt();
    return true;
}
