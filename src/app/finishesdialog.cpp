#include "finishesdialog.h"

#include "finishes.h"
#include "catalog.h"

#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QSignalBlocker>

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

} // namespace

static void fillColourChooser(QComboBox *box, const std::vector<ColorChoice> &choices, unsigned current, unsigned matchColour)
{
    QSignalBlocker block(box);
    box->clear();
    int index = -1;
    for (const ColorChoice &c : choices) {
        box->addItem(swatch(c.rgb ? c.rgb : matchColour), c.name, c.rgb);
        if (c.rgb == current && index < 0)
            index = box->count() - 1;
    }
    if (index < 0) {
        box->insertItem(0, swatch(current), QObject::tr("Custom"), current);
        index = 0;
    }
    box->addItem(QObject::tr("Custom colour…"), QVariant());
    box->setCurrentIndex(index);
}

QComboBox *colourChooser(QWidget *parent, const std::vector<ColorChoice> &choices, unsigned current, unsigned matchColour)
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

bool editExteriorFinish(QWidget *parent, ExteriorFinish &finish)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Exterior finishes"));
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
    auto *sidingProductBox = new QComboBox(&dialog);
    sidingProductBox->setToolTip(QObject::tr("A maker's product line: its exposure, coverage, price and colour names go to the 3D view, "
                                             "drawings and materials list"));
    form->addRow(QObject::tr("Siding product"), sidingProductBox);
    QComboBox *sidingColour = colourChooser(&dialog, sidingColors(), finish.sidingColor);
    form->addRow(QObject::tr("Siding colour"), sidingColour);

    auto *roofing = new QComboBox(&dialog);
    for (RoofingKind k : {RoofingKind::AsphaltShingle, RoofingKind::StandingSeamMetal, RoofingKind::ConcreteTile}) {
        roofing->addItem(roofingName(k), int(k));
        if (k == finish.roofing)
            roofing->setCurrentIndex(roofing->count() - 1);
    }
    form->addRow(QObject::tr("Roofing"), roofing);
    auto *roofProductBox = new QComboBox(&dialog);
    form->addRow(QObject::tr("Roofing product"), roofProductBox);
    QComboBox *roofColour = colourChooser(&dialog, roofColors(), finish.roofColor);
    form->addRow(QObject::tr("Roof colour"), roofColour);

    // Products for the chosen kind; picking one offers its colour range.
    auto colourChoices = [](const CatalogProduct *product, const std::vector<ColorChoice> &generic) {
        if (!product)
            return generic;
        std::vector<ColorChoice> out;
        for (const CatalogColor &c : product->colors)
            out.push_back({c.name, c.rgb});
        return out;
    };
    auto fillProducts = [](QComboBox *box, ProductPart part, int kind, const QString &current) {
        QSignalBlocker block(box);
        box->clear();
        box->addItem(QObject::tr("Generic (any brand)"), QString());
        for (const CatalogProduct *p : catalogProducts(part)) {
            if ((part == ProductPart::Siding ? int(p->siding) : int(p->roofing)) != kind)
                continue;
            box->addItem(p->displayName(), p->id);
            if (p->id == current)
                box->setCurrentIndex(box->count() - 1);
        }
        box->setEnabled(box->count() > 1);
    };
    fillProducts(sidingProductBox, ProductPart::Siding, int(finish.siding), finish.sidingProduct);
    fillProducts(roofProductBox, ProductPart::Roofing, int(finish.roofing), finish.roofProduct);
    fillColourChooser(sidingColour, colourChoices(catalogProduct(sidingProductBox->currentData().toString()), sidingColors()),
                      finish.sidingColor, 0);
    fillColourChooser(roofColour, colourChoices(catalogProduct(roofProductBox->currentData().toString()), roofColors()),
                      finish.roofColor, 0);
    QObject::connect(siding, &QComboBox::currentIndexChanged, &dialog, [=] {
        fillProducts(sidingProductBox, ProductPart::Siding, siding->currentData().toInt(), sidingProductBox->currentData().toString());
        fillColourChooser(sidingColour, colourChoices(catalogProduct(sidingProductBox->currentData().toString()), sidingColors()),
                          sidingColour->currentData().toUInt(), 0);
    });
    QObject::connect(roofing, &QComboBox::currentIndexChanged, &dialog, [=] {
        fillProducts(roofProductBox, ProductPart::Roofing, roofing->currentData().toInt(), roofProductBox->currentData().toString());
        fillColourChooser(roofColour, colourChoices(catalogProduct(roofProductBox->currentData().toString()), roofColors()),
                          roofColour->currentData().toUInt(), 0);
    });
    // A new product starts on the nearest colour of its range.
    auto nearest = [](const CatalogProduct *product, unsigned rgb) {
        if (!product || product->colors.empty())
            return rgb;
        auto dist = [rgb](unsigned c) {
            const int dr = int((c >> 16) & 0xff) - int((rgb >> 16) & 0xff), dg = int((c >> 8) & 0xff) - int((rgb >> 8) & 0xff),
                      db = int(c & 0xff) - int(rgb & 0xff);
            return dr * dr + dg * dg + db * db;
        };
        unsigned best = product->colors.front().rgb;
        for (const CatalogColor &c : product->colors)
            if (dist(c.rgb) < dist(best))
                best = c.rgb;
        return best;
    };
    QObject::connect(sidingProductBox, &QComboBox::currentIndexChanged, &dialog, [=] {
        const CatalogProduct *product = catalogProduct(sidingProductBox->currentData().toString());
        fillColourChooser(sidingColour, colourChoices(product, sidingColors()), nearest(product, sidingColour->currentData().toUInt()), 0);
    });
    QObject::connect(roofProductBox, &QComboBox::currentIndexChanged, &dialog, [=] {
        const CatalogProduct *product = catalogProduct(roofProductBox->currentData().toString());
        fillColourChooser(roofColour, colourChoices(product, roofColors()), nearest(product, roofColour->currentData().toUInt()), 0);
    });
    auto *colourNote = new QLabel(QObject::tr("Screen colours are close matches. Check a real sample before ordering."), &dialog);
    colourNote->setWordWrap(true);
    form->addRow(colourNote);

    QComboBox *trimColour = colourChooser(&dialog, trimColors(), finish.trimColor, finish.sidingColor);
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
    finish.sidingProduct = sidingProductBox->currentData().toString();
    finish.roofProduct = roofProductBox->currentData().toString();
    return true;
}
