#include "materialsdialog.h"
#include "theme.h"

#include "commands.h"
#include "document.h"
#include "pdfexport.h"
#include "takeoffdialogs.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QScrollBar>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTextDocument>
#include <QVBoxLayout>

using namespace hewn;

namespace {
enum Column { ItemCol, QtyCol, UnitCol, PriceCol, CostCol, NoteCol, ColumnCount };
constexpr int kItemRole = Qt::UserRole + 1;
} // namespace

MaterialsDialog::MaterialsDialog(Document *doc, const QString &planName, QWidget *parent)
    : QDialog(parent), m_doc(doc), m_project(doc->project()), m_lines(materialsList(m_project)), m_planName(planName)
{
    setWindowTitle(tr("Materials and cost estimate"));
    resize(1080, 720);
    auto *layout = new QVBoxLayout(this);

    auto *intro = new QLabel(tr("Worked out from the plan with 16\" stud spacing, 4x8 sheets and about 10% extra for waste. "
                                "Prices are typical US home-centre prices scaled for your region; type your supplier's "
                                "price into any Unit price cell and it is kept with this plan."),
                             this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    // Region, labour and markups.
    auto *settings = new QHBoxLayout;
    m_region = new QComboBox(this);
    for (const CostRegion &r : costRegions())
        m_region->addItem(QStringLiteral("%1  (x%2)").arg(r.name).arg(r.factor, 0, 'f', 2), r.factor);
    const int regionIndex = std::max(0, int(std::find_if(costRegions().begin(), costRegions().end(),
                                                         [&](const CostRegion &r) { return r.name == m_project.costs.region; }) -
                                            costRegions().begin()));
    m_region->setCurrentIndex(std::min(regionIndex, m_region->count() - 1));
    m_region->setToolTip(tr("Scales the typical prices for building costs where the job is"));
    settings->addWidget(new QLabel(tr("Region"), this));
    settings->addWidget(m_region, 1);
    m_labor = new QCheckBox(tr("Include labour"), this);
    m_labor->setChecked(m_project.costs.includeLabor);
    m_labor->setToolTip(tr("Labour for each trade as a share of its materials. Turn off for an owner-builder materials budget."));
    settings->addWidget(m_labor);
    auto percent = [&](const QString &label, double value, const QString &tip) {
        auto *spin = new QDoubleSpinBox(this);
        spin->setRange(0, label == tr("Sales tax") ? 30 : 100);
        spin->setDecimals(label == tr("Sales tax") ? 2 : 0);
        spin->setSuffix(QStringLiteral("%"));
        spin->setValue(value);
        spin->setToolTip(tip);
        settings->addWidget(new QLabel(label, this));
        settings->addWidget(spin);
        return spin;
    };
    m_overhead = percent(tr("Overhead and profit"), m_project.costs.overheadProfit, tr("The builder's markup on materials, labour and allowances"));
    m_contingency = percent(tr("Contingency"), m_project.costs.contingency, tr("Set aside for surprises and changes"));
    m_tax = percent(tr("Sales tax"), m_project.costs.salesTax, tr("Sales tax on materials"));
    layout->addLayout(settings);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(ColumnCount);
    m_table->setHorizontalHeaderLabels({tr("Item"), tr("Quantity"), tr("Unit"), tr("Unit price"), tr("Cost"), tr("Notes")});
    m_table->verticalHeader()->hide();
    m_table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::SelectedClicked |
                             QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
    m_table->setSelectionBehavior(QAbstractItemView::SelectItems);
    m_table->setWordWrap(false);
    layout->addWidget(m_table, 1);

    m_totals = new QLabel(this);
    m_totals->setTextFormat(Qt::RichText);
    m_totals->setWordWrap(true);
    layout->addWidget(m_totals);

    if (m_lines.empty()) {
        auto *empty = new QLabel(tr("Draw some walls and rooms first, and the list fills in."), this);
        layout->addWidget(empty);
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton *reset = buttons->addButton(tr("Reset prices"), QDialogButtonBox::ResetRole);
    reset->setToolTip(tr("Go back to the typical prices for every item"));
    QPushButton *import = buttons->addButton(tr("Import price sheet…"), QDialogButtonBox::ActionRole);
    import->setToolTip(tr("Update the prices from a supplier's price sheet (Excel or CSV), with a preview before anything changes"));
    import->setEnabled(!m_lines.empty());
    QPushButton *csv = buttons->addButton(tr("Save as spreadsheet (CSV)…"), QDialogButtonBox::ActionRole);
    QPushButton *pdf = buttons->addButton(tr("Save as PDF…"), QDialogButtonBox::ActionRole);
    connect(import, &QPushButton::clicked, this, [this] {
        std::vector<MaterialLine> items;
        std::map<QString, double> current;
        for (const CostLine &c : m_estimate.lines) {
            items.push_back(c.line);
            current[c.line.item] = c.unitPrice;
        }
        std::map<QString, double> prices;
        QString source;
        if (!PriceSheetDialog::importInto(this, items, current, &prices, &source))
            return;
        for (const auto &[item, price] : prices)
            m_project.costs.prices[item] = price;
        m_project.costs.priceSource = source;
        rebuild();
    });
    csv->setEnabled(!m_lines.empty());
    pdf->setEnabled(!m_lines.empty());
    connect(reset, &QPushButton::clicked, this, [this] {
        m_project.costs.prices.clear();
        m_project.costs.priceSource.clear();
        rebuild();
    });
    connect(csv, &QPushButton::clicked, this, &MaterialsDialog::saveCsv);
    connect(pdf, &QPushButton::clicked, this, &MaterialsDialog::savePdf);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    connect(m_region, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (i < 0 || i >= int(costRegions().size()))
            return;
        m_project.costs.region = costRegions()[size_t(i)].name;
        m_project.costs.regionFactor = costRegions()[size_t(i)].factor;
        rebuild();
    });
    connect(m_labor, &QCheckBox::toggled, this, [this](bool on) {
        m_project.costs.includeLabor = on;
        rebuild();
    });
    connect(m_overhead, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        m_project.costs.overheadProfit = v;
        rebuild();
    });
    connect(m_contingency, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        m_project.costs.contingency = v;
        rebuild();
    });
    connect(m_tax, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        m_project.costs.salesTax = v;
        rebuild();
    });
    connect(m_table, &QTableWidget::cellChanged, this, &MaterialsDialog::priceEdited);
    rebuild();
    m_table->resizeColumnsToContents();
    m_table->setColumnWidth(ItemCol, std::min(m_table->columnWidth(ItemCol), 420));
    m_table->horizontalHeader()->setStretchLastSection(true);
}

void MaterialsDialog::rebuild()
{
    m_rebuilding = true;
    m_estimate = estimateCost(m_project, m_lines);
    const int scroll = m_table->verticalScrollBar() ? m_table->verticalScrollBar()->value() : 0;
    m_table->clearContents();
    m_table->setRowCount(0);
    auto readOnly = [](QTableWidgetItem *item) {
        item->setFlags(item->flags() & ~Qt::ItemIsEditable);
        return item;
    };
    QString category;
    for (const CostLine &c : m_estimate.lines) {
        const MaterialLine &l = c.line;
        if (l.category != category) {
            category = l.category;
            const int row = m_table->rowCount();
            m_table->insertRow(row);
            auto *heading = readOnly(new QTableWidgetItem(category));
            QFont bold = heading->font();
            bold.setBold(true);
            heading->setFont(bold);
            heading->setBackground(theme().raised);
            heading->setForeground(theme().accent);
            m_table->setItem(row, 0, heading);
            m_table->setSpan(row, 0, 1, ColumnCount);
        }
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        m_table->setItem(row, ItemCol, readOnly(new QTableWidgetItem(QStringLiteral("    ") + l.item)));
        auto *qty = readOnly(new QTableWidgetItem(formatQuantity(l.quantity)));
        qty->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_table->setItem(row, QtyCol, qty);
        m_table->setItem(row, UnitCol, readOnly(new QTableWidgetItem(l.unit)));
        auto *price = new QTableWidgetItem(c.unitPrice > 0 || c.custom ? formatMoney(c.unitPrice, true) : QString());
        price->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        price->setData(kItemRole, l.item);
        price->setToolTip(c.custom ? tr("Your price for this job. Clear the cell to go back to the typical price.")
                                   : tr("Typical price. Double-click to type your own."));
        if (c.custom) {
            QFont f = price->font();
            f.setBold(true);
            price->setFont(f);
            price->setForeground(theme().accent);
        }
        m_table->setItem(row, PriceCol, price);
        auto *cost = readOnly(new QTableWidgetItem(c.unitPrice > 0 ? formatMoney(c.material) : tr("add a price")));
        cost->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        if (c.unitPrice <= 0)
            cost->setForeground(theme().mutedText);
        m_table->setItem(row, CostCol, cost);
        m_table->setItem(row, NoteCol, readOnly(new QTableWidgetItem(l.note)));
    }
    if (m_table->verticalScrollBar())
        m_table->verticalScrollBar()->setValue(scroll);

    const CostEstimate &e = m_estimate;
    const double sqft = e.floorArea / (304.8 * 304.8);
    QString text = tr("Materials <b>%1</b> &nbsp; Labour <b>%2</b> &nbsp; Allowances <b>%3</b> &nbsp; Tax <b>%4</b> &nbsp; "
                      "Overhead and profit <b>%5</b> &nbsp; Contingency <b>%6</b>")
                       .arg(formatMoney(e.material), formatMoney(e.labor), formatMoney(e.allowances), formatMoney(e.tax),
                            formatMoney(e.overheadProfit), formatMoney(e.contingency));
    text += QStringLiteral("<br><span style='font-size:15pt'>%1 <b style='color:%2'>%3</b></span>")
                .arg(tr("Estimated total"), theme().accent.name(), formatMoney(e.total));
    if (sqft > 1)
        text += tr(" &nbsp; about %1 a sq ft over %2 sq ft").arg(formatMoney(e.perSquareFoot()), formatQuantity(std::round(sqft)));
    if (!m_project.costs.priceSource.isEmpty())
        text += tr("<br><span style='color:%1'>Supplier prices from %2.</span>").arg(theme().mutedText.name(), m_project.costs.priceSource.toHtmlEscaped());
    if (e.unpriced > 0)
        text += tr("<br><span style='color:%1'>%n item(s) have no price yet.</span>", nullptr, e.unpriced).arg(theme().mutedText.name());
    m_totals->setText(text);
    m_rebuilding = false;
}

void MaterialsDialog::priceEdited(int row, int column)
{
    if (m_rebuilding || column != PriceCol)
        return;
    QTableWidgetItem *cell = m_table->item(row, column);
    if (!cell)
        return;
    const QString item = cell->data(kItemRole).toString();
    if (item.isEmpty())
        return;
    QString typed = cell->text().trimmed();
    typed.remove(QLatin1Char('$')).remove(QLatin1Char(',')).remove(QLatin1Char(' '));
    bool ok = false;
    const double value = typed.toDouble(&ok);
    if (typed.isEmpty())
        m_project.costs.prices.erase(item);
    else if (ok && value >= 0)
        m_project.costs.prices[item] = value;
    // Anything else: put the old price back.
    QMetaObject::invokeMethod(this, &MaterialsDialog::rebuild, Qt::QueuedConnection);
}

void MaterialsDialog::done(int result)
{
    if (!(m_project.costs == m_doc->project().costs)) {
        Project before = m_doc->project();
        m_doc->project().costs = m_project.costs;
        m_doc->notifyChanged();
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Change prices"), std::move(before), m_doc->project()));
    }
    QDialog::done(result);
}

QString MaterialsDialog::suggestedPath(const QString &extension) const
{
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') + m_planName +
           tr(" materials") + extension;
}

void MaterialsDialog::saveCsv()
{
    const QString path = QFileDialog::getSaveFileName(this, tr("Save materials list"), suggestedPath(QStringLiteral(".csv")),
                                                      tr("Spreadsheet (*.csv)"));
    if (path.isEmpty())
        return;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text) || file.write(costCsv(m_estimate).toUtf8()) < 0 || !file.commit())
        QMessageBox::warning(this, tr("Save materials list"), tr("Could not save the file: %1").arg(file.errorString()));
}

void MaterialsDialog::savePdf()
{
    const QString path = QFileDialog::getSaveFileName(this, tr("Save materials list"), suggestedPath(QStringLiteral(".pdf")),
                                                      tr("PDF (*.pdf)"));
    if (path.isEmpty())
        return;
    QString error;
    if (!writePdf(html(m_lines, m_planName, &m_estimate, &m_project.costs), m_planName, path, &error))
        QMessageBox::warning(this, tr("Save materials list"), error);
}

QString MaterialsDialog::html(const std::vector<MaterialLine> &lines, const QString &planName, const CostEstimate *estimate,
                              const CostSettings *settings)
{
    const bool priced = estimate != nullptr;
    const int columns = priced ? 6 : 4;
    QString html = QStringLiteral(
        "<html><body style='font-family: Helvetica, Arial, sans-serif; font-size: 9pt;'>"
        "<h2 style='margin-bottom:2px'>%1</h2>"
        "<p style='color:#555; margin-top:0'>%3, %2. Estimated from the plan with 16\" stud spacing, "
        "4x8 sheets and about 10% extra for waste. Check before ordering.</p>"
        "<table width='100%' cellspacing='0' cellpadding='3' style='border-collapse: collapse;'>"
        "<tr style='background:#333; color:white;'><th align='left'>Item</th><th align='right'>Qty</th>"
        "<th align='left'>Unit</th>")
                       .arg(planName.toHtmlEscaped(), QLocale(QLocale::English).toString(QDate::currentDate(), QLocale::LongFormat),
                            priced ? QStringLiteral("Materials and cost estimate") : QStringLiteral("Materials list"));
    if (priced)
        html += QStringLiteral("<th align='right'>Unit price</th><th align='right'>Cost</th>");
    html += QStringLiteral("<th align='left'>Notes</th></tr>");

    std::vector<CostLine> rows;
    if (priced)
        rows = estimate->lines;
    else
        for (const MaterialLine &l : lines)
            rows.push_back({l});
    QString category;
    bool shade = false;
    for (const CostLine &c : rows) {
        const MaterialLine &l = c.line;
        if (l.category != category) {
            category = l.category;
            html += QStringLiteral("<tr style='background:#f1ede7;'><td colspan='%2'><b>%1</b></td></tr>")
                        .arg(category.toHtmlEscaped())
                        .arg(columns);
            shade = false;
        }
        html += QStringLiteral("<tr style='background:%1;'><td>%2</td><td align='right'>%3</td><td>%4</td>")
                    .arg(shade ? QStringLiteral("#faf7f3") : QStringLiteral("white"), l.item.toHtmlEscaped(),
                         formatQuantity(l.quantity), l.unit.toHtmlEscaped());
        if (priced)
            html += QStringLiteral("<td align='right'>%1</td><td align='right'>%2</td>")
                        .arg(c.unitPrice > 0 ? formatMoney(c.unitPrice, true) : QString(),
                             c.unitPrice > 0 ? formatMoney(c.material) : QString());
        html += QStringLiteral("<td style='color:#555'>%1</td></tr>").arg(l.note.toHtmlEscaped());
        shade = !shade;
    }
    html += QStringLiteral("</table>");
    if (priced) {
        const CostEstimate &e = *estimate;
        html += QStringLiteral("<h3 style='margin-bottom:2px'>Summary</h3><table cellspacing='0' cellpadding='3'>");
        for (const CostCategory &cat : e.categories)
            html += QStringLiteral("<tr><td>%1</td><td align='right'>%2</td><td style='color:#555'>%3</td></tr>")
                        .arg(cat.name.toHtmlEscaped(), formatMoney(cat.material + cat.labor),
                             cat.labor > 0 ? QStringLiteral("materials %1, labour %2").arg(formatMoney(cat.material), formatMoney(cat.labor))
                                           : QString());
        auto row = [&](const QString &name, double v, bool bold = false) {
            html += QStringLiteral("<tr%3><td>%1</td><td align='right'>%2</td><td></td></tr>")
                        .arg(name, formatMoney(v), bold ? QStringLiteral(" style='font-weight:bold; font-size:11pt'") : QString());
        };
        if (e.tax > 0)
            row(QStringLiteral("Sales tax (%1%)").arg(settings ? settings->salesTax : 0), e.tax);
        row(QStringLiteral("Overhead and profit (%1%)").arg(settings ? settings->overheadProfit : 0), e.overheadProfit);
        row(QStringLiteral("Contingency (%1%)").arg(settings ? settings->contingency : 0), e.contingency);
        row(QStringLiteral("Estimated total"), e.total, true);
        html += QStringLiteral("</table>");
        const double sqft = e.floorArea / (304.8 * 304.8);
        html += QStringLiteral("<p style='color:#555'>");
        if (sqft > 1)
            html += QStringLiteral("About %1 a sq ft over %2 sq ft of rooms. ").arg(formatMoney(e.perSquareFoot()), formatQuantity(std::round(sqft)));
        if (settings)
            html += QStringLiteral("Prices for %1%2. ").arg(settings->region.toHtmlEscaped(),
                                                             settings->includeLabor ? QStringLiteral(", with labour") : QStringLiteral(", materials only"));
        html += QStringLiteral("A budget estimate from typical prices, not a bid.</p>");
    }
    html += QStringLiteral("<p style='color:#888; font-size:7pt'>Made with HewnHome</p></body></html>");
    return html;
}

bool MaterialsDialog::writePdf(const QString &html, const QString &planName, const QString &path, QString *error)
{

    QPdfWriter writer(path);
    if (!QFile::exists(path) && !QFileInfo(path).dir().exists()) {
        if (error)
            *error = QObject::tr("The folder for %1 does not exist.").arg(path);
        return false;
    }
    writer.setPageLayout(QPageLayout(QPageSize(QPageSize::Letter), QPageLayout::Portrait, QMarginsF(15, 15, 15, 15),
                                     QPageLayout::Millimeter));
    writer.setResolution(300);
    writer.setTitle(QObject::tr("%1 materials list").arg(planName));
    writer.setCreator(QStringLiteral("HewnHome"));
    QTextDocument doc;
    doc.setHtml(html);
    doc.print(&writer);
    if (!QFile::exists(path)) {
        if (error)
            *error = QObject::tr("Could not write %1.").arg(path);
        return false;
    }
    return true;
}

void paintMaterialsPages(QPainter &painter, QPdfWriter &pdf, const QRectF &printable, const Project &project,
                         const QString &title, const QString &sheet)
{
    QTextDocument doc;
    doc.setDocumentMargin(0);
    doc.setDefaultStyleSheet(QStringLiteral("body, div, table, td, th, li, p, h2, h3, b { color: #000000; }"));
    doc.setHtml(MaterialsDialog::html(materialsList(project), title));
    // Two columns would be nicer on 11x17; one wide column keeps it simple to read.
    const QSizeF pageSize(printable.width(), printable.height() - kTitleBlockHeight - 18);
    doc.setPageSize(pageSize);
    const int pages = doc.pageCount();
    for (int i = 0; i < pages; ++i) {
        if (i > 0)
            pdf.newPage();
        painter.save();
        painter.translate(printable.left(), printable.top() - i * pageSize.height());
        doc.drawContents(&painter, QRectF(0, i * pageSize.height(), pageSize.width(), pageSize.height()));
        painter.restore();
        paintTitleBlock(painter, printable, {QObject::tr("Project"), QObject::tr("Sheet"), QObject::tr("Page"), QObject::tr("Date")},
                        {title, QStringLiteral("%1  %2").arg(sheet, QObject::tr("Materials list")),
                         QObject::tr("%1 of %2").arg(i + 1).arg(pages), QDate::currentDate().toString(Qt::ISODate)});
    }
}
