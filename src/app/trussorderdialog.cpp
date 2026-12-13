#include "trussorderdialog.h"

#include "trussorder.h"

#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QMessageBox>
#include <QPageLayout>
#include <QPdfWriter>
#include <QPushButton>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTextStream>
#include <QVBoxLayout>

using namespace hewn;

TrussOrderDialog::TrussOrderDialog(const Project &project, const QString &planName, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Truss order"));
    resize(1000, 640);
    auto *layout = new QVBoxLayout(this);
    const TrussOrder order = trussOrder(project);
    const QString html = trussOrderHtml(order, planName, project.unitSystem);
    auto *browser = new QTextBrowser(this);
    browser->setHtml(html);
    layout->addWidget(browser, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton *csv = buttons->addButton(tr("Save spreadsheet…"), QDialogButtonBox::ActionRole);
    csv->setToolTip(tr("A CSV file the truss maker can open in Excel or their layout software"));
    QPushButton *pdf = buttons->addButton(tr("Save as PDF…"), QDialogButtonBox::ActionRole);
    csv->setEnabled(order.valid);
    pdf->setEnabled(order.valid);
    const QString base = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') + planName + tr(" truss order");
    const QString text = trussOrderCsv(order, project.unitSystem);
    connect(csv, &QPushButton::clicked, this, [this, base, text] {
        const QString path = QFileDialog::getSaveFileName(this, tr("Save truss order"), base + QStringLiteral(".csv"), tr("Spreadsheet (*.csv)"));
        if (path.isEmpty())
            return;
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::warning(this, tr("Save truss order"), tr("Could not write %1.").arg(path));
            return;
        }
        QTextStream(&f) << text;
    });
    connect(pdf, &QPushButton::clicked, this, [this, base, html] {
        const QString path = QFileDialog::getSaveFileName(this, tr("Save truss order"), base + QStringLiteral(".pdf"), tr("PDF (*.pdf)"));
        if (path.isEmpty())
            return;
        QPdfWriter writer(path);
        writer.setPageLayout(QPageLayout(QPageSize(QPageSize::Letter), QPageLayout::Landscape, QMarginsF(36, 36, 36, 36), QPageLayout::Point));
        writer.setCreator(QStringLiteral("HewnHome"));
        QTextDocument doc;
        doc.setHtml(html);
        doc.print(&writer);
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}
