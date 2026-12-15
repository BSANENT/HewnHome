#include "trialdialog.h"

#include "trialcode.h"

#include <QDate>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

using namespace hewn;

namespace {
const char kCodeKey[] = "trial/code";
const char kSeenKey[] = "trial/lastSeen";
} // namespace

TrialDialog::TrialDialog(const QString &reason, const QByteArray &publicKey, const QString &heading, QWidget *parent)
    : QDialog(parent), m_key(publicKey)
{
    setWindowTitle(tr("HewnHome trial"));
    setObjectName(QStringLiteral("trialDialog"));
    setMinimumWidth(520);
    auto *layout = new QVBoxLayout(this);
    auto *title = new QLabel(QStringLiteral("<b>%1</b>").arg(heading.isEmpty() ? tr("Welcome to HewnHome") : heading), this);
    auto *text = new QLabel(reason, this);
    text->setWordWrap(true);
    m_edit = new QLineEdit(this);
    m_edit->setObjectName(QStringLiteral("trialCodeEdit"));
    m_edit->setPlaceholderText(tr("HH-XXXXXX-XXXXXX-…"));
    m_edit->setClearButtonEnabled(true);
    m_error = new QLabel(this);
    m_error->setWordWrap(true);
    m_error->setStyleSheet(QStringLiteral("color: #c0392b;"));
    m_error->hide();
    auto *buttons = new QDialogButtonBox(this);
    auto *start = buttons->addButton(tr("Start"), QDialogButtonBox::AcceptRole);
    buttons->addButton(tr("Quit"), QDialogButtonBox::RejectRole);
    start->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &TrialDialog::tryCode);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_edit, &QLineEdit::textChanged, m_error, &QWidget::hide);
    layout->addWidget(title);
    layout->addWidget(text);
    layout->addWidget(m_edit);
    layout->addWidget(m_error);
    layout->addWidget(buttons);
}

QString TrialDialog::code() const { return m_code; }

void TrialDialog::tryCode()
{
    QSettings settings;
    const QString text = m_edit->text();
    const trial::Status s = trial::evaluate(text, QDate::currentDate(), settings.value(kSeenKey).toDate(), m_key);
    if (s.state == trial::State::Unlocked) {
        m_code = text.trimmed();
        accept();
        return;
    }
    m_error->setText(s.message);
    m_error->show();
}

bool TrialDialog::ensureUnlocked(int *daysLeft)
{
    if (daysLeft)
        *daysLeft = 0;
    const QByteArray key = trial::builtInPublicKey();
    if (key.isEmpty())
        return true;

    QSettings settings;
    trial::Status s = trial::evaluate(settings.value(kCodeKey).toString(), QDate::currentDate(),
                                      settings.value(kSeenKey).toDate(), key);
    settings.setValue(kSeenKey, s.lastSeen);
    while (s.state != trial::State::Unlocked) {
        TrialDialog dialog(s.message, key,
                           s.state == trial::State::Expired ? tr("Your HewnHome trial has ended") : QString());
        if (dialog.exec() != QDialog::Accepted)
            return false;
        settings.setValue(kCodeKey, dialog.code());
        s = trial::evaluate(dialog.code(), QDate::currentDate(), settings.value(kSeenKey).toDate(), key);
    }
    if (daysLeft)
        *daysLeft = s.daysLeft;
    return true;
}
