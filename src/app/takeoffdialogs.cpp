#include "takeoffdialogs.h"

#include "commands.h"
#include "costs.h"
#include "document.h"
#include "phases.h"
#include "studpacks.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPageLayout>
#include <QPdfWriter>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTextDocument>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace hewn;

namespace {

QString documentsPath(const QString &name) { return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') + name; }

bool writeFile(QWidget *parent, const QString &title, const QString &path, const QByteArray &bytes)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) < 0 || !f.commit()) {
        QMessageBox::warning(parent, title, QObject::tr("Could not save %1: %2").arg(path, f.errorString()));
        return false;
    }
    return true;
}

bool savePdf(QWidget *parent, const QString &title, const QString &suggested, const QString &html)
{
    QString path = QFileDialog::getSaveFileName(parent, title, documentsPath(suggested), QObject::tr("PDF (*.pdf)"));
    if (path.isEmpty())
        return false;
    if (!path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
        path += QStringLiteral(".pdf");
    QPdfWriter writer(path);
    writer.setPageLayout(QPageLayout(QPageSize(QPageSize::Letter), QPageLayout::Portrait, QMarginsF(36, 36, 36, 36), QPageLayout::Point));
    writer.setCreator(QStringLiteral("HewnHome"));
    QTextDocument doc;
    doc.setDefaultStyleSheet(QStringLiteral("body { font-size: 8pt; }"));
    doc.setHtml(html);
    doc.print(&writer);
    return true;
}

} // namespace

// ---------------------------------------------------------------- stud packs

StudPacksDialog::StudPacksDialog(const Project &project, const QString &planName, QWidget *parent)
    : QDialog(parent), m_project(project), m_planName(planName)
{
    setWindowTitle(tr("Stud packs and cut lists"));
    resize(1000, 720);
    auto *layout = new QVBoxLayout(this);
    auto *intro = new QLabel(tr("Each wall's framing as a pack to pull, cut and drop at that wall, marked as on the wall framing elevations. "
                                "Long walls are split into panels at a stud, with the plates cut at the breaks and the cap plate lapping "
                                "them. Save the cut lists for the crew, or the panel schedule (every piece with its position) for a "
                                "panel shop."),
                             this);
    intro->setWordWrap(true);
    layout->addWidget(intro);
    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("Longest panel and plate"), this));
    m_maxPanel = new QDoubleSpinBox(this);
    m_maxPanel->setRange(kMinPanel / units::kMmPerFoot, kMaxPanel / units::kMmPerFoot);
    m_maxPanel->setDecimals(0);
    m_maxPanel->setSingleStep(2);
    m_maxPanel->setSuffix(QStringLiteral("'"));
    m_maxPanel->setValue(QSettings().value(QStringLiteral("studPacks/maxPanelFeet"), kDefaultMaxPanel / units::kMmPerFoot).toDouble());
    m_maxPanel->setToolTip(tr("16' for a framing crew's plates; panel shops often build up to 20' or 24'"));
    row->addWidget(m_maxPanel);
    row->addStretch(1);
    layout->addLayout(row);
    m_browser = new QTextBrowser(this);
    layout->addWidget(m_browser, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton *cut = buttons->addButton(tr("Save cut lists…"), QDialogButtonBox::ActionRole);
    cut->setToolTip(tr("A spreadsheet (CSV): every pack's cut list, then the stock to order by floor"));
    QPushButton *panels = buttons->addButton(tr("Save panel schedule…"), QDialogButtonBox::ActionRole);
    panels->setToolTip(tr("A spreadsheet (CSV) with every piece of every panel, its length and where it goes, and the rough openings"));
    QPushButton *pdf = buttons->addButton(tr("Save as PDF…"), QDialogButtonBox::ActionRole);
    const bool any = !wallFramingElevations(project).empty();
    for (QPushButton *b : {cut, panels, pdf})
        b->setEnabled(any);
    auto report = [this] { return studPacks(m_project, m_maxPanel->value() * units::kMmPerFoot); };
    connect(cut, &QPushButton::clicked, this, [this, report] {
        saveText(tr("Save cut lists"), tr(" stud packs.csv"), tr("Spreadsheet (*.csv)"), studPacksCsv(report(), m_project.unitSystem));
    });
    connect(panels, &QPushButton::clicked, this, [this, report] {
        saveText(tr("Save panel schedule"), tr(" panel schedule.csv"), tr("Spreadsheet (*.csv)"), panelScheduleCsv(report(), m_project.unitSystem));
    });
    connect(pdf, &QPushButton::clicked, this, [this, report] {
        savePdf(this, tr("Save stud packs"), m_planName + tr(" stud packs.pdf"), studPacksHtml(report(), m_planName, m_project.unitSystem));
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    connect(m_maxPanel, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        QSettings().setValue(QStringLiteral("studPacks/maxPanelFeet"), v);
        rebuild();
    });
    rebuild();
}

void StudPacksDialog::rebuild()
{
    m_browser->setHtml(studPacksHtml(studPacks(m_project, m_maxPanel->value() * units::kMmPerFoot), m_planName, m_project.unitSystem));
}

bool StudPacksDialog::saveText(const QString &title, const QString &suffix, const QString &filter, const QString &text)
{
    const QString path = QFileDialog::getSaveFileName(this, title, documentsPath(m_planName + suffix), filter);
    return !path.isEmpty() && writeFile(this, title, path, text.toUtf8());
}

// ---------------------------------------------------------------- by phase

namespace {
enum PhaseColumn { PhItem, PhQty, PhUnit, PhCost, PhTrade, PhPhase, PhColumns };
}

PhasedTakeoffDialog::PhasedTakeoffDialog(Document *doc, const QString &planName, QWidget *parent)
    : QDialog(parent), m_doc(doc), m_project(doc->project()), m_planName(planName)
{
    setWindowTitle(tr("Takeoff by phase"));
    resize(1080, 760);
    auto *layout = new QVBoxLayout(this);
    auto *intro = new QLabel(tr("The materials list and estimate sorted by when they're needed on the job: foundation, framing, dry-in "
                                "(roof, windows and exterior doors, wrap, and the rough-in pipe, wire boxes and duct) and finish. "
                                "Pick another phase for any item and it's kept with this plan. The draw schedule spreads tax, overhead "
                                "and profit and contingency over the phases, so the draws add up to the estimate."),
                             this);
    intro->setWordWrap(true);
    layout->addWidget(intro);
    auto *tabs = new QTabWidget(this);
    layout->addWidget(tabs, 1);
    m_draws = new QTextBrowser(this);
    tabs->addTab(m_draws, tr("Draw schedule and order by phase"));
    m_table = new QTableWidget(this);
    m_table->setColumnCount(PhColumns);
    m_table->setHorizontalHeaderLabels({tr("Item"), tr("Quantity"), tr("Unit"), tr("Cost"), tr("Trade"), tr("Phase")});
    m_table->verticalHeader()->hide();
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setWordWrap(false);
    tabs->addTab(m_table, tr("Move items between phases"));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_prices = new QCheckBox(tr("With prices"), this);
    m_prices->setChecked(true);
    m_prices->setToolTip(tr("Off: quantities only, to send a supplier for a quote"));
    buttons->addButton(m_prices, QDialogButtonBox::ActionRole);
    QPushButton *reset = buttons->addButton(tr("Usual phases"), QDialogButtonBox::ResetRole);
    reset->setToolTip(tr("Put every item back in the phase it usually goes in"));
    QPushButton *csv = buttons->addButton(tr("Save as spreadsheet (CSV)…"), QDialogButtonBox::ActionRole);
    QPushButton *pdf = buttons->addButton(tr("Save as PDF…"), QDialogButtonBox::ActionRole);
    connect(reset, &QPushButton::clicked, this, [this] {
        m_project.costs.phases.clear();
        rebuild();
    });
    connect(m_prices, &QCheckBox::toggled, this, &PhasedTakeoffDialog::rebuild);
    connect(csv, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, tr("Save takeoff by phase"), documentsPath(m_planName + tr(" takeoff by phase.csv")),
                                                          tr("Spreadsheet (*.csv)"));
        if (!path.isEmpty())
            writeFile(this, tr("Save takeoff by phase"), path, phasedTakeoffCsv(phasedTakeoff(m_project), m_prices->isChecked()).toUtf8());
    });
    connect(pdf, &QPushButton::clicked, this, [this] {
        savePdf(this, tr("Save takeoff by phase"), m_planName + tr(" takeoff by phase.pdf"),
                phasedTakeoffHtml(phasedTakeoff(m_project), m_planName, m_prices->isChecked()));
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    rebuild();
}

void PhasedTakeoffDialog::rebuild()
{
    m_rebuilding = true;
    const PhasedTakeoff t = phasedTakeoff(m_project);
    m_draws->setHtml(phasedTakeoffHtml(t, m_planName, m_prices->isChecked()));
    m_table->setRowCount(0);
    for (const PhaseGroup &g : t.phases)
        for (const CostLine &c : g.lines) {
            const int r = m_table->rowCount();
            m_table->insertRow(r);
            m_table->setItem(r, PhItem, new QTableWidgetItem(c.line.item));
            auto *qty = new QTableWidgetItem(formatQuantity(c.line.quantity));
            qty->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_table->setItem(r, PhQty, qty);
            m_table->setItem(r, PhUnit, new QTableWidgetItem(c.line.unit));
            auto *cost = new QTableWidgetItem(formatMoney(c.material + c.labor));
            cost->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_table->setItem(r, PhCost, cost);
            m_table->setItem(r, PhTrade, new QTableWidgetItem(c.line.category));
            auto *combo = new QComboBox(m_table);
            for (int k = 0; k < kBuildPhaseCount; ++k)
                combo->addItem(buildPhaseName(BuildPhase(k)));
            combo->setCurrentIndex(int(g.phase));
            const bool moved = m_project.costs.phases.count(c.line.item) > 0;
            if (moved)
                combo->setToolTip(tr("Moved for this job; usually %1").arg(buildPhaseName(defaultBuildPhase(c.line))));
            const MaterialLine line = c.line;
            connect(combo, &QComboBox::currentIndexChanged, this, [this, line](int k) {
                if (m_rebuilding || k < 0)
                    return;
                if (BuildPhase(k) == defaultBuildPhase(line))
                    m_project.costs.phases.erase(line.item);
                else
                    m_project.costs.phases[line.item] = k;
                QMetaObject::invokeMethod(this, &PhasedTakeoffDialog::rebuild, Qt::QueuedConnection);
            });
            m_table->setCellWidget(r, PhPhase, combo);
        }
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setSectionResizeMode(PhItem, QHeaderView::Stretch);
    m_rebuilding = false;
}

void PhasedTakeoffDialog::done(int result)
{
    if (!(m_project.costs == m_doc->project().costs)) {
        Project before = m_doc->project();
        m_doc->project().costs = m_project.costs;
        m_doc->notifyChanged();
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Move items between phases"), std::move(before), m_doc->project()));
    }
    QDialog::done(result);
}

// ---------------------------------------------------------------- price sheet

namespace {
enum SheetColumn { ScUse, ScSupplier, ScSku, ScSheetPrice, ScUnit, ScItem, ScNow, ScNew, ScChange, ScColumns };
const QString kNoMatch = QStringLiteral("(not matched)");
} // namespace

PriceSheetDialog::PriceSheetDialog(PriceSheet sheet, std::vector<MaterialLine> items, std::map<QString, double> current, QWidget *parent)
    : QDialog(parent), m_sheet(std::move(sheet)), m_items(std::move(items)), m_current(std::move(current))
{
    setWindowTitle(tr("Import price sheet: %1").arg(m_sheet.name));
    resize(1200, 760);
    auto *layout = new QVBoxLayout(this);
    auto *intro = new QLabel(tr("Check which columns hold the description and price, then the matches: each row of the sheet that "
                                "prices an item in this plan, with the price converted to the plan's unit (a price per lin ft or per "
                                "thousand board feet becomes a price per board). Change a match with its Plan item, untick any you "
                                "don't want. Matches you make are remembered for the next sheet from this supplier."),
                             this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    m_columns = guessPriceColumns(m_sheet);
    auto *form = new QHBoxLayout;
    auto column = [&](const QString &label, int current, bool optional) {
        auto *combo = new QComboBox(this);
        if (optional)
            combo->addItem(tr("(none)"), -1);
        const QStringList headers = m_sheet.headers();
        for (int k = 0; k < headers.size(); ++k)
            combo->addItem(headers[k], k);
        combo->setCurrentIndex(std::max(0, combo->findData(current)));
        form->addWidget(new QLabel(label, this));
        form->addWidget(combo, 1);
        return combo;
    };
    m_description = column(tr("Description"), m_columns.description, false);
    m_price = column(tr("Price"), m_columns.price, false);
    m_unit = column(tr("Unit"), m_columns.unit, true);
    m_sku = column(tr("SKU"), m_columns.sku, true);
    form->addWidget(new QLabel(tr("Header row"), this));
    m_headerRow = new QSpinBox(this);
    m_headerRow->setRange(0, std::min(50, int(m_sheet.rows.size())));
    m_headerRow->setSpecialValueText(tr("none"));
    m_headerRow->setValue(m_sheet.headerRow + 1);
    m_headerRow->setToolTip(tr("The row with the column names; rows above it are skipped"));
    form->addWidget(m_headerRow);
    layout->addLayout(form);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(ScColumns);
    m_table->setHorizontalHeaderLabels({tr("Use"), tr("Supplier item"), tr("SKU"), tr("Sheet price"), tr("Unit"), tr("Plan item"),
                                        tr("Now"), tr("New"), tr("Change")});
    m_table->verticalHeader()->hide();
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setWordWrap(false);
    layout->addWidget(m_table, 1);

    auto *bottom = new QHBoxLayout;
    m_unmatched = new QCheckBox(tr("Show rows with no match"), this);
    bottom->addWidget(m_unmatched);
    m_summary = new QLabel(this);
    bottom->addWidget(m_summary, 1);
    layout->addLayout(bottom);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    QPushButton *apply = buttons->addButton(tr("Update prices"), QDialogButtonBox::AcceptRole);
    apply->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    for (QComboBox *c : {m_description, m_price, m_unit, m_sku})
        connect(c, &QComboBox::currentIndexChanged, this, &PriceSheetDialog::rematch);
    connect(m_headerRow, &QSpinBox::valueChanged, this, &PriceSheetDialog::rematch);
    connect(m_unmatched, &QCheckBox::toggled, this, &PriceSheetDialog::fillTable);
    rematch();
}

void PriceSheetDialog::rematch()
{
    m_columns.description = m_description->currentData().toInt();
    m_columns.price = m_price->currentData().toInt();
    m_columns.unit = m_unit->currentData().toInt();
    m_columns.sku = m_sku->currentData().toInt();
    m_sheet.headerRow = m_headerRow->value() - 1;
    m_matches = matchPriceSheet(m_sheet, m_columns, m_items, rememberedMatches());
    fillTable();
}

void PriceSheetDialog::fillTable()
{
    m_filling = true;
    m_table->setRowCount(0);
    QStringList names;
    for (const MaterialLine &l : m_items)
        if (!names.contains(l.item))
            names << l.item;
    names.sort(Qt::CaseInsensitive);
    const QLocale us(QLocale::English, QLocale::UnitedStates);
    for (size_t i = 0; i < m_matches.size(); ++i) {
        const PriceMatch &m = m_matches[i];
        if (m.item.isEmpty() && !m_unmatched->isChecked())
            continue;
        const int r = m_table->rowCount();
        m_table->insertRow(r);
        auto *use = new QTableWidgetItem;
        use->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
        use->setCheckState(m.use ? Qt::Checked : Qt::Unchecked);
        use->setData(Qt::UserRole, int(i));
        m_table->setItem(r, ScUse, use);
        m_table->setItem(r, ScSupplier, new QTableWidgetItem(m.description));
        m_table->setItem(r, ScSku, new QTableWidgetItem(m.sku));
        auto money = [&](double v) {
            auto *cell = new QTableWidgetItem(v > 0 ? formatMoney(v, true) : QStringLiteral("—"));
            cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            return cell;
        };
        m_table->setItem(r, ScSheetPrice, money(m.sheetPrice));
        m_table->setItem(r, ScUnit, new QTableWidgetItem(m.unit));
        auto *combo = new QComboBox(m_table);
        combo->addItem(kNoMatch);
        combo->addItems(names);
        combo->setCurrentText(m.item.isEmpty() ? kNoMatch : m.item);
        combo->setToolTip(m.remembered ? tr("Matched before") : m.item.isEmpty() ? tr("Pick the item this row prices")
                                                                                 : tr("%1% alike").arg(std::lround(m.score * 100)));
        connect(combo, &QComboBox::currentTextChanged, this, [this, i](const QString &text) {
            if (m_filling)
                return;
            PriceMatch &m = m_matches[i];
            setMatchItem(m, text == kNoMatch ? QString() : text, m_items);
            m.remembered = false;
            m.score = 1.0;  // chosen by hand
            m.use = !m.item.isEmpty() && m.unitPrice > 0;
            // Only one row prices an item.
            if (m.use)
                for (size_t k = 0; k < m_matches.size(); ++k)
                    if (k != i && m_matches[k].item == m.item)
                        m_matches[k].use = false;
            QMetaObject::invokeMethod(this, &PriceSheetDialog::fillTable, Qt::QueuedConnection);
        });
        m_table->setCellWidget(r, ScItem, combo);
        const auto now = m.item.isEmpty() ? m_current.end() : m_current.find(m.item);
        const double before = now == m_current.end() ? 0.0 : now->second;
        m_table->setItem(r, ScNow, money(before));
        auto *after = money(m.unitPrice);
        if (!m.conversion.isEmpty())
            after->setToolTip(m.conversion);
        m_table->setItem(r, ScNew, after);
        QString change;
        if (before > 0 && m.unitPrice > 0)
            change = QStringLiteral("%1%2%").arg(m.unitPrice >= before ? QStringLiteral("+") : QString(),
                                                 us.toString((m.unitPrice - before) / before * 100, 'f', 0));
        else if (!m.item.isEmpty() && m.unitPrice <= 0)
            change = tr("Can't convert the unit");
        auto *changeCell = new QTableWidgetItem(change);
        changeCell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_table->setItem(r, ScChange, changeCell);
    }
    m_table->resizeColumnsToContents();
    m_table->setColumnWidth(ScSupplier, std::min(m_table->columnWidth(ScSupplier), 360));
    m_table->setColumnWidth(ScItem, std::min(std::max(m_table->columnWidth(ScItem), 260), 420));
    m_filling = false;
    disconnect(m_table, &QTableWidget::itemChanged, this, nullptr);
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *cell) {
        if (m_filling || cell->column() != ScUse)
            return;
        const int i = cell->data(Qt::UserRole).toInt();
        if (i < 0 || i >= int(m_matches.size()))
            return;
        PriceMatch &m = m_matches[size_t(i)];
        m.use = cell->checkState() == Qt::Checked && !m.item.isEmpty() && m.unitPrice > 0;
        if (m.use)
            for (size_t k = 0; k < m_matches.size(); ++k)
                if (int(k) != i && m_matches[k].item == m.item)
                    m_matches[k].use = false;
        QMetaObject::invokeMethod(this, &PriceSheetDialog::fillTable, Qt::QueuedConnection);
    });
    updateSummary();
}

void PriceSheetDialog::updateSummary()
{
    int rows = 0, matched = 0, changing = 0;
    for (const PriceMatch &m : m_matches) {
        ++rows;
        matched += !m.item.isEmpty();
    }
    const auto prices = this->prices();
    for (const auto &[item, price] : prices) {
        const auto now = m_current.find(item);
        if (now == m_current.end() || std::abs(now->second - price) > 0.005)
            ++changing;
    }
    if (!m_columns.valid())
        m_summary->setText(tr("Pick the columns with the description and the price."));
    else
        m_summary->setText(tr("%1 priced rows, %2 matched to this plan's items; %3 prices will change.").arg(rows).arg(matched).arg(changing));
}

std::map<QString, double> PriceSheetDialog::prices() const { return matchedPrices(m_matches); }

void PriceSheetDialog::accept()
{
    rememberMatches(m_matches);
    QDialog::accept();
}

std::map<QString, QString> PriceSheetDialog::rememberedMatches()
{
    std::map<QString, QString> out;
    const QVariantMap map = QSettings().value(QStringLiteral("pricing/matches")).toMap();
    for (auto it = map.begin(); it != map.end(); ++it)
        out[it.key()] = it.value().toString();
    return out;
}

void PriceSheetDialog::rememberMatches(const std::vector<PriceMatch> &matches)
{
    QSettings settings;
    QVariantMap map = settings.value(QStringLiteral("pricing/matches")).toMap();
    for (const PriceMatch &m : matches)
        if (m.use && !m.item.isEmpty())
            map.insert(priceSheetKey(m), m.item);
    settings.setValue(QStringLiteral("pricing/matches"), map);
}

bool PriceSheetDialog::importInto(QWidget *parent, const std::vector<MaterialLine> &items, const std::map<QString, double> &current,
                                  std::map<QString, double> *prices, QString *source)
{
    QSettings settings;
    const QString dir = settings.value(QStringLiteral("pricing/lastFolder"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).toString();
    const QString path = QFileDialog::getOpenFileName(parent, tr("Import price sheet"), dir,
                                                      tr("Price sheets (*.xlsx *.csv *.tsv *.txt);;All files (*)"));
    if (path.isEmpty())
        return false;
    settings.setValue(QStringLiteral("pricing/lastFolder"), QFileInfo(path).absolutePath());
    PriceSheet sheet = readPriceSheet(path);
    if (!sheet.error.isEmpty()) {
        QMessageBox::warning(parent, tr("Import price sheet"), sheet.error);
        return false;
    }
    PriceSheetDialog dialog(std::move(sheet), items, current, parent);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    *prices = dialog.prices();
    *source = QStringLiteral("%1, %2").arg(dialog.sheet().name, QLocale(QLocale::English).toString(QDate::currentDate(), QStringLiteral("MMM d, yyyy")));
    return true;
}
