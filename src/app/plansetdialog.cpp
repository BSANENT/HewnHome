#include "plansetdialog.h"
#include "library.h"

#include "pdfexport.h"
#include "planset.h"
#include "layersets.h"
#include "layersetui.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

using namespace hewn;

namespace {
bool isPlanSheet(SheetKind k)
{
    return k == SheetKind::Site || k == SheetKind::Floor || k == SheetKind::Foundation || k == SheetKind::Framing ||
           k == SheetKind::Plumbing || k == SheetKind::Hvac || k == SheetKind::Ceiling;
}
} // namespace

PlanSetDialog::PlanSetDialog(const Project &project, QWidget *parent) : QDialog(parent), m_project(project), m_settings(project.planSet)
{
    setWindowTitle(tr("Plan set"));
    m_settings.sheets = planSheets(project);
    auto *outer = new QVBoxLayout(this);
    auto *intro = new QLabel(tr("Set up the sheets you hand to the building department, the bank or the crew. "
                                "The title block goes on every sheet."), this);
    intro->setWordWrap(true);
    outer->addWidget(intro);
    auto *columns = new QHBoxLayout;
    outer->addLayout(columns, 1);

    // Left: paper and title block.
    auto *titleBox = new QGroupBox(tr("Paper and title block"), this);
    auto *form = new QFormLayout(titleBox);
    m_paper = new QComboBox(titleBox);
    for (PaperSize p : {PaperSize::Tabloid, PaperSize::ArchC, PaperSize::ArchD, PaperSize::Letter, PaperSize::A3, PaperSize::A1}) {
        m_paper->addItem(paperName(p), int(p));
        if (p == m_settings.paper)
            m_paper->setCurrentIndex(m_paper->count() - 1);
    }
    m_paper->setToolTip(tr("24 x 36 is the usual size for permit sets; 11 x 17 for half-size sets and the crew"));
    form->addRow(tr("Paper"), m_paper);
    auto line = [&](const QString &label, const QString &value, const QString &placeholder) {
        auto *e = new QLineEdit(value, titleBox);
        e->setPlaceholderText(placeholder);
        form->addRow(label, e);
        return e;
    };
    m_company = line(tr("Company"), m_settings.company, tr("Your company or name"));
    m_designer = line(tr("Drawn by"), m_settings.designer, tr("Designer"));
    m_contact = line(tr("Phone / licence"), m_settings.contact, tr("Phone, email or licence number"));
    m_projectName = line(tr("Project"), m_settings.projectName, tr("The plan's name"));
    m_client = line(tr("Client"), m_settings.client, tr("Owner's name"));
    m_address = line(tr("Site address"), m_settings.address, tr("Street, city, state"));
    m_revision = line(tr("Revision"), m_settings.revision, tr("Issued"));
    m_date = line(tr("Date"), m_settings.date, tr("Today"));
    m_status = new QComboBox(titleBox);
    m_status->setEditable(true);
    m_status->addItem(tr("None"), QString());
    for (const QString &st : planSetStatuses())
        m_status->addItem(st, st);
    if (m_settings.status.isEmpty())
        m_status->setCurrentIndex(0);
    else if (const int at = m_status->findData(m_settings.status); at >= 0)
        m_status->setCurrentIndex(at);
    else
        m_status->setEditText(m_settings.status);
    m_status->setToolTip(tr("A stamp above the title block on every sheet, such as PRELIMINARY - NOT FOR CONSTRUCTION. Type your own if you like."));
    form->addRow(tr("Status"), m_status);
    m_keyPlan = new QCheckBox(tr("Key plan in the title block"), titleBox);
    m_keyPlan->setChecked(m_settings.keyPlan);
    m_keyPlan->setToolTip(tr("A small plan of the house showing which floor, side or room each sheet covers"));
    form->addRow(QString(), m_keyPlan);
    m_stampBox = new QCheckBox(tr("Box for an engineer's or architect's stamp"), titleBox);
    m_stampBox->setChecked(m_settings.stampBox);
    form->addRow(QString(), m_stampBox);
    m_notes = new QPlainTextEdit(m_settings.generalNotes, titleBox);
    m_notes->setPlaceholderText(standardGeneralNotes().join(QLatin1Char('\n')));
    m_notes->setToolTip(tr("One note a line, for the cover sheet. Leave empty for the standard notes shown."));
    m_notes->setMinimumHeight(120);
    form->addRow(tr("General notes"), m_notes);
    auto *standard = new QPushButton(tr("Start from the standard notes"), titleBox);
    connect(standard, &QPushButton::clicked, this, [this] { m_notes->setPlainText(standardGeneralNotes().join(QLatin1Char('\n'))); });
    form->addRow(QString(), standard);
    columns->addWidget(titleBox, 1);

    // Right: the sheets.
    auto *sheetBox = new QGroupBox(tr("Sheets (tick to include, drag or use the arrows to reorder)"), this);
    auto *sheetLayout = new QVBoxLayout(sheetBox);
    m_sheets = new QListWidget(sheetBox);
    m_sheets->setDragDropMode(QAbstractItemView::InternalMove);
    sheetLayout->addWidget(m_sheets, 1);
    auto *arrows = new QHBoxLayout;
    auto *up = new QPushButton(tr("Move up"), sheetBox);
    auto *down = new QPushButton(tr("Move down"), sheetBox);
    auto *reset = new QPushButton(tr("Usual sheets"), sheetBox);
    reset->setToolTip(tr("Go back to the usual sheets for this house"));
    arrows->addWidget(up);
    arrows->addWidget(down);
    arrows->addStretch();
    auto *preset = new QComboBox(sheetBox);  // permit, framing and client sets (core/library)
    preset->addItem(tr("Pick a set…"), -1);
    for (PrintPreset p : {PrintPreset::Permit, PrintPreset::Framing, PrintPreset::Client, PrintPreset::Everything})
        preset->addItem(printPresetName(p), int(p)), preset->setItemData(preset->count() - 1, printPresetDescription(p), Qt::ToolTipRole);
    preset->setToolTip(tr("Tick the sheets for the building department, the framing crew or the owner"));
    connect(preset, &QComboBox::activated, this, [this, preset](int index) {
        if (const int p = preset->itemData(index).toInt(); p >= 0) {
            m_settings.sheets = presetSheets(m_project, PrintPreset(p));
            fillSheets();
        }
        preset->setCurrentIndex(0);
    });
    arrows->addWidget(preset);
    arrows->addWidget(reset);
    sheetLayout->addLayout(arrows);
    auto *sheetForm = new QFormLayout;
    m_sheetTitle = new QLineEdit(sheetBox);
    m_sheetTitle->setToolTip(tr("Leave empty for the usual name"));
    sheetForm->addRow(tr("Sheet title"), m_sheetTitle);
    m_scale = new QComboBox(sheetBox);
    m_scale->addItem(tr("Largest that fits"), -1);
    const auto scales = drawingScales(project.unitSystem);
    for (size_t i = 0; i < scales.size(); ++i)
        m_scale->addItem(scales[i].label, int(i));
    m_scale->setToolTip(tr("Permit plans are usually 1/4\" = 1'-0\"; site plans 1\" = 20' or 30'"));
    sheetForm->addRow(tr("Scale"), m_scale);
    m_layerSet = new QComboBox(sheetBox);
    m_layerSet->setToolTip(tr("Which layers this plan shows: a layer set (Permit, Client copy...) or the layers showing on screen. "
                              "The print presets above pick one for the floor plans."));
    sheetForm->addRow(tr("Layers"), m_layerSet);
    sheetLayout->addLayout(sheetForm);
    columns->addWidget(sheetBox, 1);

    connect(up, &QPushButton::clicked, this, [this] { moveSheet(-1); });
    connect(down, &QPushButton::clicked, this, [this] { moveSheet(1); });
    connect(reset, &QPushButton::clicked, this, [this] {
        m_settings.sheets = defaultPlanSheets(m_project);
        fillSheets();
    });
    connect(m_sheets, &QListWidget::currentRowChanged, this, &PlanSetDialog::showSheet);
    connect(m_sheets, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if (m_filling)
            return;
        const int row = m_sheets->row(item);
        if (row >= 0 && row < int(m_settings.sheets.size()))
            m_settings.sheets[size_t(row)].include = item->checkState() == Qt::Checked;
        fillSheets();
    });
    connect(m_sheets->model(), &QAbstractItemModel::rowsMoved, this, [this](const QModelIndex &, int from, int, const QModelIndex &, int to) {
        if (m_filling)
            return;
        auto &v = m_settings.sheets;
        if (from < 0 || from >= int(v.size()))
            return;
        PlanSheet s = v[size_t(from)];
        v.erase(v.begin() + from);
        const int at = std::clamp(to > from ? to - 1 : to, 0, int(v.size()));
        v.insert(v.begin() + at, s);
        QMetaObject::invokeMethod(this, [this, at] {
            fillSheets();
            m_sheets->setCurrentRow(at);
        }, Qt::QueuedConnection);
    });
    connect(m_sheetTitle, &QLineEdit::textEdited, this, [this](const QString &text) {
        const int row = m_sheets->currentRow();
        if (row < 0 || row >= int(m_settings.sheets.size()))
            return;
        m_settings.sheets[size_t(row)].title = text;
        const int keep = row;
        fillSheets();
        m_sheets->setCurrentRow(keep);
    });
    connect(m_layerSet, &QComboBox::activated, this, [this] {
        const int row = m_sheets->currentRow();
        if (row >= 0 && row < int(m_settings.sheets.size()))
            m_settings.sheets[size_t(row)].layerSet = m_layerSet->currentData().toString();
    });
    connect(m_scale, &QComboBox::activated, this, [this] {
        const int row = m_sheets->currentRow();
        if (row >= 0 && row < int(m_settings.sheets.size()))
            m_settings.sheets[size_t(row)].scale = m_scale->currentData().toInt();
    });

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    QPushButton *exportButton = buttons->addButton(tr("Export PDF…"), QDialogButtonBox::AcceptRole);
    exportButton->setDefault(true);
    connect(exportButton, &QPushButton::clicked, this, [this] { m_export = true; });
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(buttons);
    fillSheets();
    m_sheets->setCurrentRow(0);
    resize(1000, 640);
}

void PlanSetDialog::fillSheets()
{
    m_filling = true;
    const int current = m_sheets->currentRow();
    m_sheets->clear();
    // Number the included sheets the way the export will.
    Project numbered = m_project;
    numbered.planSet.sheets = m_settings.sheets;
    const auto numbers = numberedSheets(numbered);
    size_t next = 0;
    for (const PlanSheet &s : m_settings.sheets) {
        QString number;
        if (s.include && sheetHasContent(m_project, s) && next < numbers.size())
            number = numbers[next++].number;
        const QString label = sheetHasContent(m_project, s) ? QStringLiteral("%1   %2").arg(number.isEmpty() ? QStringLiteral("—") : number,
                                                                                             sheetName(m_project, s))
                                                           : tr("%1 (nothing to show yet)").arg(sheetName(m_project, s));
        auto *item = new QListWidgetItem(label, m_sheets);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsDragEnabled);
        item->setCheckState(s.include ? Qt::Checked : Qt::Unchecked);
        if (s.kind == SheetKind::Picture3D)
            item->setToolTip(tr("Pictures of the 3D view as it is now, from the front and the back corner"));
    }
    m_sheets->setCurrentRow(std::clamp(current, 0, m_sheets->count() - 1));
    m_filling = false;
}

void PlanSetDialog::showSheet(int row)
{
    if (row < 0 || row >= int(m_settings.sheets.size()))
        return;
    const PlanSheet &s = m_settings.sheets[size_t(row)];
    m_sheetTitle->setText(s.title);
    m_sheetTitle->setPlaceholderText(sheetName(m_project, PlanSheet{s.kind, s.level, true, -1, QString()}));
    m_scale->setEnabled(isPlanSheet(s.kind));
    m_scale->setCurrentIndex(std::max(0, m_scale->findData(s.scale)));
    fillLayerSetCombo(m_layerSet, m_project, tr("As on screen"), s.layerSet);
    m_layerSet->setEnabled(isPlanSheet(s.kind));
}

void PlanSetDialog::moveSheet(int step)
{
    const int row = m_sheets->currentRow();
    const int to = row + step;
    auto &v = m_settings.sheets;
    if (row < 0 || to < 0 || to >= int(v.size()))
        return;
    std::swap(v[size_t(row)], v[size_t(to)]);
    fillSheets();
    m_sheets->setCurrentRow(to);
}

PlanSetSettings PlanSetDialog::settings() const
{
    PlanSetSettings s = m_settings;
    s.paper = PaperSize(m_paper->currentData().toInt());
    s.company = m_company->text().trimmed();
    s.designer = m_designer->text().trimmed();
    s.contact = m_contact->text().trimmed();
    s.projectName = m_projectName->text().trimmed();
    s.client = m_client->text().trimmed();
    s.address = m_address->text().trimmed();
    s.revision = m_revision->text().trimmed();
    s.date = m_date->text().trimmed();
    const QString status = m_status->currentText().trimmed();
    s.status = status == m_status->itemText(0) ? QString() : status;
    s.keyPlan = m_keyPlan->isChecked();
    s.stampBox = m_stampBox->isChecked();
    s.generalNotes = m_notes->toPlainText().trimmed();
    if (s.sheets == defaultPlanSheets(m_project))
        s.sheets.clear();
    return s;
}
