#include "contractordialogs.h"

#include "bid.h"
#include "commands.h"
#include "costs.h"
#include "document.h"
#include "energy.h"
#include "jobfolder.h"
#include "serialization.h"
#include "manualj.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPageLayout>
#include <QPageSize>
#include <QPdfWriter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTextBrowser>
#include <QAbstractTextDocumentLayout>
#include <QTextDocument>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

using namespace hewn;

namespace {

// One undoable edit of the plan's contract data.
void editContract(Document *doc, const QString &text, const std::function<void(ContractData &)> &change)
{
    Project before = doc->project();
    change(doc->project().contract);
    if (doc->project().contract == before.contract)
        return;
    doc->undoStack()->push(new SnapshotCommand(doc, text, std::move(before), doc->project()));
    doc->notifyChanged();
}

QString defaultName(Document *doc, const QString &suffix, const QString &ext)
{
    const QString base = doc->filePath().isEmpty() ? QStringLiteral("Plan") : QFileInfo(doc->filePath()).completeBaseName();
    const QString dir = doc->filePath().isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                                                  : QFileInfo(doc->filePath()).absolutePath();
    return QDir(dir).filePath(QStringLiteral("%1 %2.%3").arg(base, suffix, ext));
}

bool writeText(const QString &path, const QString &text, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error)
            *error = QObject::tr("Could not write %1.").arg(QFileInfo(path).fileName());
        return false;
    }
    f.write(text.toUtf8());
    return true;
}

QDoubleSpinBox *spin(double lo, double hi, double step, int decimals, const QString &prefix = {}, const QString &suffix = {})
{
    auto *s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setSingleStep(step);
    s->setDecimals(decimals);
    s->setPrefix(prefix);
    s->setSuffix(suffix);
    s->setKeyboardTracking(false);
    return s;
}

void exportInteractive(QWidget *parent, const QString &title, const QString &path0, const QString &filter,
                       const std::function<bool(const QString &, QString *)> &write)
{
    const QString path = QFileDialog::getSaveFileName(parent, title, path0, filter);
    if (path.isEmpty())
        return;
    QString error;
    if (!write(path, &error))
        QMessageBox::warning(parent, title, error);
    else
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

} // namespace

bool htmlToPdf(const QString &html, const QString &path, QString *error)
{
    QPdfWriter pdf(path);
    if (!QFileInfo(path).absoluteDir().exists()) {
        if (error)
            *error = QObject::tr("The folder for %1 does not exist.").arg(QFileInfo(path).fileName());
        return false;
    }
    pdf.setPageSize(QPageSize(QPageSize::Letter));
    pdf.setPageMargins(QMarginsF(15, 15, 15, 15), QPageLayout::Millimeter);
    pdf.setResolution(300);
    pdf.setCreator(QStringLiteral("HewnHome"));
    QTextDocument doc;
    // Lay the text out in the PDF's own units, so 10pt prints as 10pt.
    doc.documentLayout()->setPaintDevice(&pdf);
    doc.setHtml(html);
    doc.setPageSize(QSizeF(pdf.width(), pdf.height()));
    doc.print(&pdf);
    if (QFileInfo(path).size() <= 0) {
        if (error)
            *error = QObject::tr("Could not write %1.").arg(QFileInfo(path).fileName());
        return false;
    }
    return true;
}

// ------------------------------------------------------------------ energy

EnergyDialog::EnergyDialog(Document *doc, QWidget *parent) : QDialog(parent), m_doc(doc)
{
    setWindowTitle(tr("Energy code check"));
    resize(1100, 720);
    auto *form = new QFormLayout;
    m_zone = new QComboBox;
    m_zone->addItem(tr("From project information"), 0);
    for (int z = 1; z <= 8; ++z)
        m_zone->addItem(tr("Zone %1").arg(z), z);
    m_zone->addItem(tr("Zone 4 marine (4C)"), 40);
    form->addRow(tr("Climate zone"), m_zone);
    form->addRow(tr("Wall cavity"), m_wallCavity = spin(0, 40, 1, 0, QStringLiteral("R-")));
    m_wallCavity->setSpecialValueText(tr("From the framing"));
    form->addRow(tr("Wall continuous (ci)"), m_wallCi = spin(0, 40, 2.5, 1, QStringLiteral("R-")));
    form->addRow(tr("Attic floor"), m_ceiling = spin(0, 100, 1, 0, QStringLiteral("R-")));
    form->addRow(tr("Floor over crawl or garage"), m_floor = spin(0, 80, 1, 0, QStringLiteral("R-")));
    form->addRow(tr("Basement walls (ci)"), m_basement = spin(0, 40, 1, 0, QStringLiteral("R-")));
    form->addRow(tr("Crawlspace walls (ci)"), m_crawl = spin(0, 40, 1, 0, QStringLiteral("R-")));
    m_crawl->setSpecialValueText(tr("None: insulate the floor"));
    form->addRow(tr("Slab edge"), m_slabR = spin(0, 40, 1, 0, QStringLiteral("R-")));
    form->addRow(tr("Slab edge depth"), m_slabDepth = spin(0, 8, 0.5, 1, {}, tr(" ft")));
    form->addRow(tr("Window U-factor"), m_windowU = spin(0.1, 1.5, 0.01, 2, QStringLiteral("U-")));
    form->addRow(tr("Window SHGC"), m_shgc = spin(0.1, 1.0, 0.01, 2));
    form->addRow(tr("Door U-factor"), m_doorU = spin(0.1, 1.5, 0.01, 2, QStringLiteral("U-")));
    form->addRow(tr("Air leakage target"), m_ach = spin(0.5, 15, 0.5, 1, {}, tr(" ACH50")));
    auto *note = new QLabel(tr("A door or window can have its own U-factor: select it on the plan and set it in Details."));
    note->setWordWrap(true);
    form->addRow(note);
    auto *left = new QWidget;
    left->setLayout(form);
    m_report = new QTextBrowser;
    auto *split = new QSplitter;
    split->addWidget(left);
    split->addWidget(m_report);
    split->setStretchFactor(1, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *pdf = buttons->addButton(tr("Export PDF…"), QDialogButtonBox::ActionRole);
    auto *csv = buttons->addButton(tr("Export CSV…"), QDialogButtonBox::ActionRole);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(pdf, &QPushButton::clicked, this, [this] {
        exportInteractive(this, tr("Export energy check"), defaultName(m_doc, tr("energy check"), QStringLiteral("pdf")), tr("PDF (*.pdf)"),
                          [this](const QString &p, QString *e) { return exportPdf(p, e); });
    });
    connect(csv, &QPushButton::clicked, this, [this] {
        exportInteractive(this, tr("Export energy check"), defaultName(m_doc, tr("energy check"), QStringLiteral("csv")), tr("CSV (*.csv)"),
                          [this](const QString &p, QString *e) { return writeText(p, energyReportCsv(energyReport(m_doc->project())), e); });
    });
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(split, 1);
    layout->addWidget(buttons);

    load();
    for (QDoubleSpinBox *s : {m_wallCavity, m_wallCi, m_ceiling, m_floor, m_basement, m_crawl, m_slabR, m_slabDepth, m_windowU, m_shgc, m_doorU, m_ach})
        connect(s, &QDoubleSpinBox::valueChanged, this, &EnergyDialog::apply);
    connect(m_zone, &QComboBox::currentIndexChanged, this, &EnergyDialog::apply);
    connect(doc, &Document::changed, this, [this] {
        load();
        refresh();
    });
    refresh();
}

void EnergyDialog::load()
{
    m_loading = true;
    const EnergySettings &e = m_doc->project().contract.energy;
    m_zone->setCurrentIndex(std::max(0, m_zone->findData(e.marine && e.climateZone == 4 ? 40 : e.climateZone)));
    m_wallCavity->setValue(e.wallCavityR);
    m_wallCi->setValue(e.wallContinuousR);
    m_ceiling->setValue(e.ceilingR);
    m_floor->setValue(e.floorR);
    m_basement->setValue(e.basementWallR);
    m_crawl->setValue(e.crawlWallR);
    m_slabR->setValue(e.slabEdgeR);
    m_slabDepth->setValue(e.slabEdgeDepth / 304.8);
    m_windowU->setValue(e.windowU);
    m_shgc->setValue(e.windowSHGC);
    m_doorU->setValue(e.doorU);
    m_ach->setValue(e.ach50);
    m_loading = false;
}

void EnergyDialog::apply()
{
    if (m_loading)
        return;
    editContract(m_doc, tr("Change energy settings"), [this](ContractData &c) {
        EnergySettings &e = c.energy;
        const int zone = m_zone->currentData().toInt();
        e.climateZone = zone == 40 ? 4 : zone;
        e.marine = zone == 40;
        e.wallCavityR = m_wallCavity->value();
        e.wallContinuousR = m_wallCi->value();
        e.ceilingR = m_ceiling->value();
        e.floorR = m_floor->value();
        e.basementWallR = m_basement->value();
        e.crawlWallR = m_crawl->value();
        e.slabEdgeR = m_slabR->value();
        e.slabEdgeDepth = m_slabDepth->value() * 304.8;
        e.windowU = m_windowU->value();
        e.windowSHGC = m_shgc->value();
        e.doorU = m_doorU->value();
        e.ach50 = m_ach->value();
    });
}

QString EnergyDialog::reportHtml() const { return energyReportHtml(m_doc->project(), energyReport(m_doc->project())); }

void EnergyDialog::refresh() { m_report->setHtml(reportHtml()); }

bool EnergyDialog::exportPdf(const QString &path, QString *error) { return htmlToPdf(reportHtml(), path, error); }

// ------------------------------------------------------------------ heating and cooling loads

LoadsDialog::LoadsDialog(Document *doc, QWidget *parent) : QDialog(parent), m_doc(doc)
{
    setWindowTitle(tr("Heating and cooling loads"));
    resize(1000, 700);
    auto *form = new QFormLayout;
    m_fromZone = new QCheckBox(tr("Typical for the climate zone"));
    form->addRow(tr("Design temperatures"), m_fromZone);
    form->addRow(tr("Winter outdoor"), m_heat = spin(-60, 70, 1, 0, {}, tr(" °F")));
    form->addRow(tr("Summer outdoor"), m_cool = spin(60, 125, 1, 0, {}, tr(" °F")));
    auto *note = new QLabel(tr("Walls, ceiling, floor, windows, doors and air leakage come from Job > Energy code check; the climate zone and "
                               "location from Project info. The heating and cooling plan sizes its registers, branches, trunk and "
                               "equipment from these loads."));
    note->setWordWrap(true);
    form->addRow(note);
    auto *left = new QWidget;
    left->setLayout(form);
    m_report = new QTextBrowser;
    auto *split = new QSplitter;
    split->addWidget(left);
    split->addWidget(m_report);
    split->setStretchFactor(1, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *pdf = buttons->addButton(tr("Export PDF…"), QDialogButtonBox::ActionRole);
    auto *csv = buttons->addButton(tr("Export CSV…"), QDialogButtonBox::ActionRole);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(pdf, &QPushButton::clicked, this, [this] {
        exportInteractive(this, tr("Export loads"), defaultName(m_doc, tr("heating and cooling loads"), QStringLiteral("pdf")), tr("PDF (*.pdf)"),
                          [this](const QString &p, QString *e) { return htmlToPdf(reportHtml(), p, e); });
    });
    connect(csv, &QPushButton::clicked, this, [this] {
        exportInteractive(this, tr("Export loads"), defaultName(m_doc, tr("heating and cooling loads"), QStringLiteral("csv")), tr("CSV (*.csv)"),
                          [this](const QString &p, QString *e) { return writeText(p, loadReportCsv(manualJ(m_doc->project())), e); });
    });
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(split, 1);
    layout->addWidget(buttons);
    load();
    connect(m_fromZone, &QCheckBox::toggled, this, &LoadsDialog::apply);
    for (QDoubleSpinBox *s : {m_heat, m_cool})
        connect(s, &QDoubleSpinBox::valueChanged, this, &LoadsDialog::apply);
    connect(doc, &Document::changed, this, &LoadsDialog::load);
}

void LoadsDialog::load()
{
    m_loading = true;
    const DesignConditions d = designConditions(m_doc->project());
    m_fromZone->setChecked(d.fromZone);
    m_heat->setValue(d.heatingOutdoor);
    m_cool->setValue(d.coolingOutdoor);
    m_heat->setEnabled(!d.fromZone);
    m_cool->setEnabled(!d.fromZone);
    m_report->setHtml(reportHtml());
    m_loading = false;
}

void LoadsDialog::apply()
{
    if (m_loading)
        return;
    const bool zone = m_fromZone->isChecked();
    const double heat = m_heat->value(), cool = m_cool->value();
    editContract(m_doc, tr("Change design temperatures"), [&](ContractData &c) {
        c.energy.heatingDesignF = zone ? EnergySettings::kNoDesignTemp : heat;
        c.energy.coolingDesignF = zone ? EnergySettings::kNoDesignTemp : cool;
    });
}

QString LoadsDialog::reportHtml() const { return loadReportHtml(m_doc->project(), manualJ(m_doc->project())); }

// ------------------------------------------------------------------ bid

BidDialog::BidDialog(Document *doc, QWidget *parent) : QDialog(parent), m_doc(doc)
{
    setWindowTitle(tr("Bid package"));
    resize(1150, 780);
    auto *form = new QFormLayout;
    form->addRow(tr("Crew rate"), m_rate = spin(0, 500, 5, 0, QStringLiteral("$"), tr(" an hour")));
    m_days = new QSpinBox;
    m_days->setRange(1, 365);
    m_days->setSuffix(tr(" days"));
    form->addRow(tr("Price good for"), m_days);
    m_scope = new QPlainTextEdit;
    m_scope->setPlaceholderText(describeScope(doc->project()));
    form->addRow(tr("Scope"), m_scope);
    m_exclusions = new QPlainTextEdit;
    m_exclusions->setPlaceholderText(defaultExclusions());
    form->addRow(tr("Not included"), m_exclusions);
    m_terms = new QPlainTextEdit;
    m_terms->setPlaceholderText(defaultTerms(30));
    form->addRow(tr("Terms"), m_terms);
    m_draws = new QTableWidget(0, 2);
    m_draws->setHorizontalHeaderLabels({tr("Payment"), tr("%")});
    m_draws->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_draws->verticalHeader()->hide();
    form->addRow(tr("Payments"), m_draws);
    auto *drawButtons = new QHBoxLayout;
    auto *addDraw = new QPushButton(tr("Add payment"));
    auto *removeDraw = new QPushButton(tr("Remove"));
    auto *resetDraws = new QPushButton(tr("Usual schedule"));
    drawButtons->addWidget(addDraw);
    drawButtons->addWidget(removeDraw);
    drawButtons->addWidget(resetDraws);
    form->addRow(QString(), drawButtons);
    auto *left = new QWidget;
    left->setLayout(form);
    m_preview = new QTextBrowser;
    auto *split = new QSplitter;
    split->addWidget(left);
    split->addWidget(m_preview);
    split->setStretchFactor(1, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *pdf = buttons->addButton(tr("Proposal PDF…"), QDialogButtonBox::ActionRole);
    auto *csv = buttons->addButton(tr("Priced takeoff CSV…"), QDialogButtonBox::ActionRole);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(pdf, &QPushButton::clicked, this, [this] {
        exportInteractive(this, tr("Export proposal"), defaultName(m_doc, tr("proposal"), QStringLiteral("pdf")), tr("PDF (*.pdf)"),
                          [this](const QString &p, QString *e) { return exportPdf(p, e); });
    });
    connect(csv, &QPushButton::clicked, this, [this] {
        exportInteractive(this, tr("Export priced takeoff"), defaultName(m_doc, tr("bid"), QStringLiteral("csv")), tr("CSV (*.csv)"),
                          [this](const QString &p, QString *e) { return exportCsv(p, e); });
    });
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(split, 1);
    layout->addWidget(buttons);

    load();
    connect(m_rate, &QDoubleSpinBox::valueChanged, this, &BidDialog::apply);
    connect(m_days, &QSpinBox::valueChanged, this, &BidDialog::apply);
    for (QPlainTextEdit *t : {m_scope, m_exclusions, m_terms})
        connect(t, &QPlainTextEdit::textChanged, this, &BidDialog::refresh);
    connect(m_draws, &QTableWidget::itemChanged, this, &BidDialog::apply);
    connect(addDraw, &QPushButton::clicked, this, [this] {
        editContract(m_doc, tr("Add a payment"), [](ContractData &c) {
            if (c.bid.draws.empty())
                c.bid.draws = defaultDraws();
            c.bid.draws.push_back({QObject::tr("Payment"), 0});
        });
    });
    connect(removeDraw, &QPushButton::clicked, this, [this] {
        const int row = m_draws->currentRow();
        editContract(m_doc, tr("Remove a payment"), [row](ContractData &c) {
            if (c.bid.draws.empty())
                c.bid.draws = defaultDraws();
            if (row >= 0 && row < int(c.bid.draws.size()))
                c.bid.draws.erase(c.bid.draws.begin() + row);
        });
    });
    connect(resetDraws, &QPushButton::clicked, this, [this] {
        editContract(m_doc, tr("Usual payment schedule"), [](ContractData &c) { c.bid.draws.clear(); });
    });
    connect(doc, &Document::changed, this, [this] {
        load();
        refresh();
    });
    // The text boxes save when they lose focus, and when the dialog closes.
    connect(this, &QDialog::finished, this, &BidDialog::apply);
    refresh();
}

void BidDialog::load()
{
    m_loading = true;
    const BidSettings &b = m_doc->project().contract.bid;
    m_rate->setValue(b.laborRate);
    m_days->setValue(b.validDays);
    if (!m_scope->hasFocus() && m_scope->toPlainText() != b.scope)
        m_scope->setPlainText(b.scope);
    if (!m_exclusions->hasFocus() && m_exclusions->toPlainText() != b.exclusions)
        m_exclusions->setPlainText(b.exclusions);
    if (!m_terms->hasFocus() && m_terms->toPlainText() != b.terms)
        m_terms->setPlainText(b.terms);
    const std::vector<PaymentDraw> draws = b.draws.empty() ? defaultDraws() : b.draws;
    m_draws->setRowCount(int(draws.size()));
    for (int i = 0; i < int(draws.size()); ++i) {
        m_draws->setItem(i, 0, new QTableWidgetItem(draws[size_t(i)].name));
        m_draws->setItem(i, 1, new QTableWidgetItem(QString::number(draws[size_t(i)].percent)));
    }
    m_loading = false;
}

void BidDialog::apply()
{
    if (m_loading)
        return;
    editContract(m_doc, tr("Change bid settings"), [this](ContractData &c) {
        BidSettings &b = c.bid;
        b.laborRate = m_rate->value();
        b.validDays = m_days->value();
        b.scope = m_scope->toPlainText().trimmed();
        b.exclusions = m_exclusions->toPlainText().trimmed();
        b.terms = m_terms->toPlainText().trimmed();
        std::vector<PaymentDraw> draws;
        for (int i = 0; i < m_draws->rowCount(); ++i) {
            const QTableWidgetItem *name = m_draws->item(i, 0), *pct = m_draws->item(i, 1);
            draws.push_back({name ? name->text() : QString(), pct ? std::clamp(pct->text().remove(QLatin1Char('%')).toDouble(), 0.0, 100.0) : 0.0});
        }
        if (draws != defaultDraws())
            b.draws = draws;
        else
            b.draws.clear();
    });
}

QString BidDialog::proposal() const
{
    Project p = m_doc->project();
    // Show what is typed before it is saved.
    p.contract.bid.scope = m_scope->toPlainText().trimmed();
    p.contract.bid.exclusions = m_exclusions->toPlainText().trimmed();
    p.contract.bid.terms = m_terms->toPlainText().trimmed();
    return proposalHtml(p, bidPackage(p));
}

void BidDialog::refresh()
{
    m_preview->setHtml(proposal());
}

bool BidDialog::exportPdf(const QString &path, QString *error)
{
    apply();
    return htmlToPdf(proposal(), path, error);
}

bool BidDialog::exportCsv(const QString &path, QString *error)
{
    apply();
    return writeText(path, bidCsv(bidPackage(m_doc->project())), error);
}

// ------------------------------------------------------------------ change orders

ChangeOrderDialog::ChangeOrderDialog(Document *doc, QWidget *parent) : QDialog(parent), m_doc(doc)
{
    setWindowTitle(tr("Change order"));
    resize(1000, 760);
    auto *top = new QFormLayout;
    m_against = new QLabel;
    m_against->setWordWrap(true);
    auto *pick = new QPushButton(tr("Compare with another plan file…"));
    auto *againstRow = new QHBoxLayout;
    againstRow->addWidget(m_against, 1);
    againstRow->addWidget(pick);
    top->addRow(tr("Compared with"), againstRow);
    m_number = new QSpinBox;
    m_number->setRange(1, 999);
    m_number->setValue(number());
    top->addRow(tr("Number"), m_number);
    m_description = new QLineEdit;
    m_description->setPlaceholderText(tr("What the client asked for, in a line"));
    top->addRow(tr("Description"), m_description);
    m_preview = new QTextBrowser;
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *pdf = buttons->addButton(tr("Export PDF…"), QDialogButtonBox::ActionRole);
    auto *rec = buttons->addButton(tr("Add to the job's change orders"), QDialogButtonBox::ActionRole);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(pdf, &QPushButton::clicked, this, [this] {
        exportInteractive(this, tr("Export change order"), defaultName(m_doc, tr("change order %1").arg(m_number->value()), QStringLiteral("pdf")),
                          tr("PDF (*.pdf)"), [this](const QString &p, QString *e) { return exportPdf(p, e); });
    });
    connect(rec, &QPushButton::clicked, this, [this] {
        record();
        QMessageBox::information(this, windowTitle(), tr("Change order %1 is on the job's list.").arg(m_number->value() - 1));
    });
    connect(pick, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Compare with"), QFileInfo(m_doc->filePath()).absolutePath(),
                                                          tr("HewnHome plans (*.hewn)"));
        QString error;
        if (!path.isEmpty() && !compareWithFile(path, &error))
            QMessageBox::warning(this, windowTitle(), error);
    });
    connect(m_description, &QLineEdit::textChanged, this, &ChangeOrderDialog::refresh);
    connect(m_number, &QSpinBox::valueChanged, this, &ChangeOrderDialog::refresh);
    connect(doc, &Document::changed, this, &ChangeOrderDialog::refresh);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(top);
    layout->addWidget(m_preview, 1);
    layout->addWidget(buttons);

    m_haveBefore = contractBaseline(doc->project(), m_before);
    const ContractBaseline &b = doc->project().contract.baseline;
    m_beforeName = m_haveBefore ? tr("%1 of %2").arg(b.label.isEmpty() ? tr("The contract plan") : b.label, b.date) : QString();
    refresh();
}

int ChangeOrderDialog::number() const
{
    int n = 1;
    for (const ChangeOrderRecord &r : m_doc->project().contract.baseline.changeOrders)
        n = std::max(n, r.number + 1);
    return n;
}

bool ChangeOrderDialog::compareWithFile(const QString &path, QString *error)
{
    Project p;
    if (!loadProject(path, p, error))
        return false;
    m_before = std::move(p);
    m_haveBefore = true;
    m_beforeName = QFileInfo(path).fileName();
    refresh();
    return true;
}

void ChangeOrderDialog::refresh()
{
    if (!m_haveBefore) {
        m_against->setText(tr("No contract plan yet. Use Job > Save as contract plan when the client signs, or compare with another plan file."));
        m_order = {};
        m_preview->setHtml(QString());
        return;
    }
    m_against->setText(m_beforeName);
    m_order = compareProjects(m_before, m_doc->project());
    m_preview->setHtml(changeOrderHtml(m_doc->project(), m_order, m_number->value(), m_description->text(), QDate::currentDate()));
}

bool ChangeOrderDialog::exportPdf(const QString &path, QString *error)
{
    if (!m_haveBefore) {
        if (error)
            *error = tr("There is nothing to compare with yet.");
        return false;
    }
    return htmlToPdf(changeOrderHtml(m_doc->project(), m_order, m_number->value(), m_description->text(), QDate::currentDate()), path, error);
}

void ChangeOrderDialog::record()
{
    if (!m_haveBefore)
        return;
    const ChangeOrderRecord r{m_number->value(), QDate::currentDate().toString(Qt::ISODate),
                              m_description->text().isEmpty() ? m_order.changes.join(QStringLiteral("; ")) : m_description->text(), m_order.total};
    editContract(m_doc, tr("Record change order %1").arg(r.number), [&](ContractData &c) {
        auto &list = c.baseline.changeOrders;
        list.erase(std::remove_if(list.begin(), list.end(), [&](const ChangeOrderRecord &x) { return x.number == r.number; }), list.end());
        list.push_back(r);
    });
    m_number->setValue(number());
}

// ------------------------------------------------------------------ job folder

JobFolderDialog::JobFolderDialog(Document *doc, QWidget *parent) : QDialog(parent), m_doc(doc)
{
    setWindowTitle(tr("Job folder"));
    resize(1000, 680);
    m_list = new QTreeWidget;
    m_list->setHeaderLabels({tr("Date"), tr("Kind"), tr("Title"), tr("Status")});
    m_list->setRootIsDecorated(false);
    m_list->header()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_attention = new QLabel;
    m_attention->setWordWrap(true);
    m_attention->setStyleSheet(QStringLiteral("color: #c62828;"));
    auto *adds = new QHBoxLayout;
    const std::pair<JobEntryKind, QString> kinds[] = {{JobEntryKind::Photo, tr("Add photos…")},
                                                      {JobEntryKind::Document, tr("Add document…")},
                                                      {JobEntryKind::Permit, tr("Add permit")},
                                                      {JobEntryKind::Inspection, tr("Add inspection")},
                                                      {JobEntryKind::Note, tr("Add note")}};
    for (const auto &[kind, label] : kinds) {
        auto *b = new QPushButton(label);
        const JobEntryKind k = kind;
        connect(b, &QPushButton::clicked, this, [this, k] { addInteractive(k); });
        adds->addWidget(b);
    }
    auto *leftCol = new QVBoxLayout;
    leftCol->addWidget(m_attention);
    leftCol->addWidget(m_list, 1);
    leftCol->addLayout(adds);
    auto *left = new QWidget;
    left->setLayout(leftCol);

    auto *form = new QFormLayout;
    form->addRow(tr("Title"), m_title = new QLineEdit);
    form->addRow(tr("Date"), m_date = new QLineEdit);
    m_date->setPlaceholderText(QStringLiteral("2026-12-13"));
    form->addRow(tr("Permit number"), m_number = new QLineEdit);
    form->addRow(tr("Issued by"), m_issuer = new QLineEdit);
    form->addRow(tr("Expires"), m_expires = new QLineEdit);
    m_expires->setPlaceholderText(QStringLiteral("2027-06-13"));
    form->addRow(tr("Inspector"), m_inspector = new QLineEdit);
    m_result = new QComboBox;
    m_result->addItems({QString(), tr("Scheduled"), tr("Passed"), tr("Partial"), tr("Failed")});
    form->addRow(tr("Result"), m_result);
    form->addRow(tr("Notes"), m_notes = new QPlainTextEdit);
    m_file = new QLabel;
    m_file->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(tr("File"), m_file);
    auto *fileButtons = new QHBoxLayout;
    auto *open = new QPushButton(tr("Open file"));
    auto *remove = new QPushButton(tr("Remove from job"));
    fileButtons->addWidget(open);
    fileButtons->addWidget(remove);
    form->addRow(QString(), fileButtons);
    auto *right = new QWidget;
    right->setLayout(form);

    auto *split = new QSplitter;
    split->addWidget(left);
    split->addWidget(right);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *folder = buttons->addButton(tr("Show folder"), QDialogButtonBox::ActionRole);
    auto *pdf = buttons->addButton(tr("Job log PDF…"), QDialogButtonBox::ActionRole);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(folder, &QPushButton::clicked, this, [this] {
        const QString dir = jobFilesDir(m_doc->filePath());
        if (dir.isEmpty())
            QMessageBox::information(this, windowTitle(), tr("Save the plan first; its job files go in a folder beside it."));
        else {
            QDir().mkpath(dir);
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
        }
    });
    connect(pdf, &QPushButton::clicked, this, [this] {
        exportInteractive(this, tr("Export job log"), defaultName(m_doc, tr("job log"), QStringLiteral("pdf")), tr("PDF (*.pdf)"),
                          [this](const QString &p, QString *e) { return exportPdf(p, e); });
    });
    connect(open, &QPushButton::clicked, this, [this] {
        for (const JobEntry &e : m_doc->project().contract.job)
            if (e.id == selectedId())
                if (const QString path = jobFilePath(m_doc->filePath(), e); !path.isEmpty())
                    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });
    connect(remove, &QPushButton::clicked, this, [this] { removeEntry(selectedId()); });
    connect(m_list, &QTreeWidget::currentItemChanged, this, &JobFolderDialog::showSelected);
    for (QLineEdit *e : {m_title, m_date, m_number, m_issuer, m_expires, m_inspector})
        connect(e, &QLineEdit::editingFinished, this, &JobFolderDialog::saveSelected);
    connect(m_result, &QComboBox::activated, this, &JobFolderDialog::saveSelected);
    connect(this, &QDialog::finished, this, &JobFolderDialog::saveSelected);
    connect(doc, &Document::changed, this, &JobFolderDialog::refresh);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(split, 1);
    layout->addWidget(buttons);
    refresh();
}

QString JobFolderDialog::selectedId() const
{
    const QTreeWidgetItem *item = m_list->currentItem();
    return item ? item->data(0, Qt::UserRole).toString() : QString();
}

void JobFolderDialog::refresh()
{
    const QString keep = selectedId();
    m_loading = true;
    m_list->clear();
    QTreeWidgetItem *select = nullptr;
    for (const JobEntry &e : jobEntriesByDate(m_doc->project())) {
        QString status = e.result;
        if (e.kind == JobEntryKind::Permit)
            status = e.number.isEmpty() ? QString() : tr("No. %1").arg(e.number);
        if (e.kind == JobEntryKind::Photo || e.kind == JobEntryKind::Document)
            status = e.file;
        auto *item = new QTreeWidgetItem(m_list, {e.date, jobEntryKindName(e.kind), e.title, status});
        item->setData(0, Qt::UserRole, e.id);
        if (e.id == keep)
            select = item;
    }
    m_loading = false;
    const QStringList todo = jobAttention(m_doc->project());
    m_attention->setText(todo.join(QLatin1Char('\n')));
    m_attention->setVisible(!todo.isEmpty());
    if (select)
        m_list->setCurrentItem(select);
    showSelected();
}

void JobFolderDialog::showSelected()
{
    if (m_loading)
        return;
    m_loading = true;
    const JobEntry *found = nullptr;
    for (const JobEntry &e : m_doc->project().contract.job)
        if (e.id == selectedId())
            found = &e;
    const JobEntry blank;
    const JobEntry &e = found ? *found : blank;
    for (QWidget *w : std::initializer_list<QWidget *>{m_title, m_date, m_number, m_issuer, m_expires, m_inspector, m_result, m_notes})
        w->setEnabled(found);
    m_title->setText(e.title);
    m_date->setText(e.date);
    m_number->setText(e.number);
    m_issuer->setText(e.issuer);
    m_expires->setText(e.expires);
    m_inspector->setText(e.inspector);
    m_result->setCurrentText(e.result);
    if (m_notes->toPlainText() != e.notes)
        m_notes->setPlainText(e.notes);
    m_file->setText(e.file.isEmpty() ? tr("None") : e.file);
    const bool permit = e.kind == JobEntryKind::Permit, inspection = e.kind == JobEntryKind::Inspection;
    m_number->setEnabled(found && permit);
    m_issuer->setEnabled(found && permit);
    m_expires->setEnabled(found && permit);
    m_inspector->setEnabled(found && inspection);
    m_result->setEnabled(found && inspection);
    m_loading = false;
}

void JobFolderDialog::saveSelected()
{
    if (m_loading)
        return;
    const QString id = selectedId();
    if (id.isEmpty())
        return;
    editContract(m_doc, tr("Edit job folder entry"), [&](ContractData &c) {
        for (JobEntry &e : c.job)
            if (e.id == id) {
                e.title = m_title->text().trimmed();
                const QDate d = QDate::fromString(m_date->text().trimmed(), Qt::ISODate);
                if (d.isValid())
                    e.date = d.toString(Qt::ISODate);
                e.number = m_number->text().trimmed();
                e.issuer = m_issuer->text().trimmed();
                e.expires = m_expires->text().trimmed();
                e.inspector = m_inspector->text().trimmed();
                e.result = m_result->currentText();
                e.notes = m_notes->toPlainText();
            }
    });
}

bool JobFolderDialog::addEntry(JobEntry entry, const QString &sourceFile, QString *error)
{
    if (!sourceFile.isEmpty()) {
        const QString name = addJobFile(m_doc->filePath(), sourceFile, error);
        if (name.isEmpty())
            return false;
        entry.file = name;
    }
    const QString id = entry.id;
    editContract(m_doc, tr("Add to job folder"), [&](ContractData &c) { c.job.push_back(entry); });
    for (int i = 0; i < m_list->topLevelItemCount(); ++i)
        if (m_list->topLevelItem(i)->data(0, Qt::UserRole).toString() == id)
            m_list->setCurrentItem(m_list->topLevelItem(i));
    return true;
}

bool JobFolderDialog::removeEntry(const QString &id)
{
    const auto &job = m_doc->project().contract.job;
    if (std::none_of(job.begin(), job.end(), [&](const JobEntry &e) { return e.id == id; }))
        return false;
    // The file stays in the folder, so undo brings the entry back whole.
    editContract(m_doc, tr("Remove from job folder"), [&](ContractData &c) {
        c.job.erase(std::remove_if(c.job.begin(), c.job.end(), [&](const JobEntry &e) { return e.id == id; }), c.job.end());
    });
    return true;
}

void JobFolderDialog::addInteractive(JobEntryKind kind)
{
    saveSelected();
    QString error;
    if (kind == JobEntryKind::Photo || kind == JobEntryKind::Document) {
        if (m_doc->filePath().isEmpty()) {
            QMessageBox::information(this, windowTitle(), tr("Save the plan first; its job files go in a folder beside it."));
            return;
        }
        const QStringList files = QFileDialog::getOpenFileNames(this, kind == JobEntryKind::Photo ? tr("Add photos") : tr("Add document"),
                                                                QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
                                                                kind == JobEntryKind::Photo ? tr("Pictures (*.jpg *.jpeg *.png *.heic)") : tr("All files (*)"));
        for (const QString &f : files)
            if (!addEntry(makeJobEntry(kind, QFileInfo(f).completeBaseName()), f, &error)) {
                QMessageBox::warning(this, windowTitle(), error);
                return;
            }
        return;
    }
    const QString title = kind == JobEntryKind::Permit ? tr("Building permit") : kind == JobEntryKind::Inspection ? tr("Footing") : tr("Note");
    addEntry(makeJobEntry(kind, title), {}, &error);
    m_title->setFocus();
    m_title->selectAll();
}

bool JobFolderDialog::exportPdf(const QString &path, QString *error)
{
    saveSelected();
    return htmlToPdf(jobLogHtml(m_doc->project(), m_doc->filePath()), path, error);
}

// ------------------------------------------------------------------ menu

void addJobMenu(QMainWindow *window, Document *doc)
{
    QMenu *menu = window->menuBar()->addMenu(QObject::tr("&Job"));
    menu->addAction(QObject::tr("Energy code check…"), window, [window, doc] {
        auto *d = new EnergyDialog(doc, window);
        d->setAttribute(Qt::WA_DeleteOnClose);
        d->show();
    });
    menu->addAction(QObject::tr("Heating and cooling loads…"), window, [window, doc] {
        auto *d = new LoadsDialog(doc, window);
        d->setAttribute(Qt::WA_DeleteOnClose);
        d->show();
    });
    menu->addAction(QObject::tr("Bid package…"), window, [window, doc] {
        auto *d = new BidDialog(doc, window);
        d->setAttribute(Qt::WA_DeleteOnClose);
        d->show();
    });
    menu->addSeparator();
    menu->addAction(QObject::tr("Save as contract plan…"), window, [window, doc] {
        bool ok = false;
        const QString label = QInputDialog::getText(window, QObject::tr("Save as contract plan"),
                                                    QObject::tr("Change orders will be priced against the plan as it is now. Name it:"),
                                                    QLineEdit::Normal, QObject::tr("Contract plan"), &ok);
        if (!ok)
            return;
        const double price = estimateCost(doc->project()).total;
        Project before = doc->project();
        setContractBaseline(doc->project(), label, QDate::currentDate(), price);
        doc->undoStack()->push(new SnapshotCommand(doc, QObject::tr("Save as contract plan"), std::move(before), doc->project()));
        doc->notifyChanged();
    });
    menu->addAction(QObject::tr("Change order…"), window, [window, doc] {
        auto *d = new ChangeOrderDialog(doc, window);
        d->setAttribute(Qt::WA_DeleteOnClose);
        d->show();
    });
    menu->addSeparator();
    menu->addAction(QObject::tr("Job folder…"), window, [window, doc] {
        auto *d = new JobFolderDialog(doc, window);
        d->setAttribute(Qt::WA_DeleteOnClose);
        d->show();
    });
}
