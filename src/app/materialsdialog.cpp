#include "materialsdialog.h"
#include "theme.h"

#include "pdfexport.h"

#include <QDate>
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

MaterialsDialog::MaterialsDialog(const Project &project, const QString &planName, QWidget *parent)
    : QDialog(parent), m_lines(materialsList(project)), m_planName(planName)
{
    setWindowTitle(tr("Materials list"));
    resize(900, 620);
    auto *layout = new QVBoxLayout(this);

    auto *intro = new QLabel(tr("Worked out from the plan with 16\" stud spacing, 4x8 sheets and about 10% extra for waste. "
                                "Use it to price the job and check it before you order."),
                             this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(4);
    m_table->setHorizontalHeaderLabels({tr("Item"), tr("Quantity"), tr("Unit"), tr("Notes")});
    m_table->verticalHeader()->hide();
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setWordWrap(false);

    QString category;
    for (const MaterialLine &l : m_lines) {
        if (l.category != category) {
            category = l.category;
            const int row = m_table->rowCount();
            m_table->insertRow(row);
            auto *heading = new QTableWidgetItem(category);
            QFont bold = heading->font();
            bold.setBold(true);
            heading->setFont(bold);
            heading->setBackground(theme().raised);
            heading->setForeground(theme().accent);
            m_table->setItem(row, 0, heading);
            m_table->setSpan(row, 0, 1, 4);
        }
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        m_table->setItem(row, 0, new QTableWidgetItem(QStringLiteral("    ") + l.item));
        auto *qty = new QTableWidgetItem(formatQuantity(l.quantity));
        qty->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_table->setItem(row, 1, qty);
        m_table->setItem(row, 2, new QTableWidgetItem(l.unit));
        m_table->setItem(row, 3, new QTableWidgetItem(l.note));
    }
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(m_table, 1);

    if (m_lines.empty()) {
        auto *empty = new QLabel(tr("Draw some walls and rooms first, and the list fills in."), this);
        layout->addWidget(empty);
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton *csv = buttons->addButton(tr("Save as spreadsheet (CSV)…"), QDialogButtonBox::ActionRole);
    QPushButton *pdf = buttons->addButton(tr("Save as PDF…"), QDialogButtonBox::ActionRole);
    csv->setEnabled(!m_lines.empty());
    pdf->setEnabled(!m_lines.empty());
    connect(csv, &QPushButton::clicked, this, &MaterialsDialog::saveCsv);
    connect(pdf, &QPushButton::clicked, this, &MaterialsDialog::savePdf);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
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
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text) || file.write(materialsCsv(m_lines).toUtf8()) < 0 || !file.commit())
        QMessageBox::warning(this, tr("Save materials list"), tr("Could not save the file: %1").arg(file.errorString()));
}

void MaterialsDialog::savePdf()
{
    const QString path = QFileDialog::getSaveFileName(this, tr("Save materials list"), suggestedPath(QStringLiteral(".pdf")),
                                                      tr("PDF (*.pdf)"));
    if (path.isEmpty())
        return;
    QString error;
    if (!writePdf(m_lines, m_planName, path, &error))
        QMessageBox::warning(this, tr("Save materials list"), error);
}

QString MaterialsDialog::html(const std::vector<MaterialLine> &lines, const QString &planName)
{
    QString html = QStringLiteral(
        "<html><body style='font-family: Helvetica, Arial, sans-serif; font-size: 9pt;'>"
        "<h2 style='margin-bottom:2px'>%1</h2>"
        "<p style='color:#555; margin-top:0'>Materials list, %2. Estimated from the plan with 16\" stud spacing, "
        "4x8 sheets and about 10% extra for waste. Check before ordering.</p>"
        "<table width='100%' cellspacing='0' cellpadding='3' style='border-collapse: collapse;'>"
        "<tr style='background:#333; color:white;'><th align='left'>Item</th><th align='right'>Qty</th>"
        "<th align='left'>Unit</th><th align='left'>Notes</th></tr>")
                       .arg(planName.toHtmlEscaped(), QLocale(QLocale::English).toString(QDate::currentDate(), QLocale::LongFormat));
    QString category;
    bool shade = false;
    for (const MaterialLine &l : lines) {
        if (l.category != category) {
            category = l.category;
            html += QStringLiteral("<tr style='background:#f1ede7;'><td colspan='4'><b>%1</b></td></tr>").arg(category.toHtmlEscaped());
            shade = false;
        }
        html += QStringLiteral("<tr style='background:%5;'><td>%1</td><td align='right'>%2</td><td>%3</td><td style='color:#555'>%4</td></tr>")
                    .arg(l.item.toHtmlEscaped(), formatQuantity(l.quantity), l.unit.toHtmlEscaped(), l.note.toHtmlEscaped(),
                         shade ? QStringLiteral("#faf7f3") : QStringLiteral("white"));
        shade = !shade;
    }
    html += QStringLiteral("</table><p style='color:#888; font-size:7pt'>Made with HewnHome</p></body></html>");
    return html;
}

bool MaterialsDialog::writePdf(const std::vector<MaterialLine> &lines, const QString &planName, const QString &path,
                               QString *error)
{
    const QString html = MaterialsDialog::html(lines, planName);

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
