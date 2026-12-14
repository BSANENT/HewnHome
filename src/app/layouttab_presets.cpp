// The Layout tab's print presets: lay out a permit, framing or client set
// (the usual sheets, keeping only those the set needs). See core/library.
#include "layouttab.h"

#include "document.h"
#include "library.h"

#include <QMenu>
#include <QMessageBox>
#include <QToolButton>

using namespace hewn;

QWidget *LayoutTab::presetSetButton(QWidget *parent)
{
    auto *button = new QToolButton(parent);
    button->setText(tr("Lay out a set for…"));
    button->setToolTip(tr("The usual sheets cut down for who it's for: the building department, the framing crew or the owner"));
    button->setPopupMode(QToolButton::InstantPopup);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *menu = new QMenu(button);
    for (PrintPreset p : {PrintPreset::Permit, PrintPreset::Framing, PrintPreset::Client}) {
        QAction *a = menu->addAction(printPresetName(p), this, [this, p] { startPresetSet(int(p)); });
        a->setToolTip(printPresetDescription(p));
    }
    menu->addSeparator();
    menu->addAction(tr("Client presentation (kept beside this set)"), this, &LayoutTab::startClientPresentation)
        ->setToolTip(tr("A colour plan with furniture, 3D pictures and room sizes for the owners, made as a second set so the permit set stays as it is"));
    menu->setToolTipsVisible(true);
    button->setMenu(menu);
    return button;
}

void LayoutTab::startPresetSet(int preset)
{
    const Project &p = m_doc->project();
    const PrintPreset which = PrintPreset(preset);
    if (!p.layout.sheets.empty() &&
        QMessageBox::question(this, printPresetName(which),
                              tr("Replace the %n sheet(s) laid out now with the %1?", nullptr, int(p.layout.sheets.size()))
                                  .arg(printPresetName(which).toLower())) != QMessageBox::Yes)
        return;
    LayoutSettings s = p.layout;
    if (s.sheets.empty() && s.tmpl == LayoutTemplate())
        s.tmpl = defaultTemplate(&s.paper, &s.landscape);
    s.sheets = presetLayoutSheets(p, s, which);
    s.autoBase = {};  // not the plan set's own layout: "Lay out again" matches sheets by number
    if (which != PrintPreset::Everything)
        s.name = printPresetName(which);
    edit(tr("Lay out the %1").arg(printPresetName(which).toLower()), [s](LayoutSettings &l) { l = s; });
    setCurrentSheet(0);
    m_canvas->zoomToFit();
}
