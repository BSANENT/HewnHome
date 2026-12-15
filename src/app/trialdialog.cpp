#include "trialdialog.h"

#include "trialcode.h"

#include <QDate>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

using namespace hewn;

namespace {
const char kStartedKey[] = "trial/started";
const char kSeenKey[] = "trial/lastSeen";
} // namespace

TrialDialog::TrialDialog(Mode mode, const QString &message, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("HewnHome trial"));
    setObjectName(QStringLiteral("trialDialog"));
    setMinimumWidth(480);
    auto *layout = new QVBoxLayout(this);
    const QString heading = mode == Mode::Ended ? tr("Your HewnHome trial has ended") : tr("Welcome to HewnHome");
    auto *title = new QLabel(QStringLiteral("<b>%1</b>").arg(heading), this);
    auto *text = new QLabel(message, this);
    text->setWordWrap(true);
    layout->addWidget(title);
    layout->addWidget(text);

    auto *buttons = new QDialogButtonBox(this);
    if (mode == Mode::AskForCode) {
        m_edit = new QLineEdit(this);
        m_edit->setObjectName(QStringLiteral("trialCodeEdit"));
        m_edit->setPlaceholderText(tr("Trial code"));
        m_error = new QLabel(tr("That code isn't right. Check it and try again."), this);
        m_error->setStyleSheet(QStringLiteral("color: #c0392b;"));
        m_error->hide();
        connect(m_edit, &QLineEdit::textChanged, m_error, &QWidget::hide);
        layout->addWidget(m_edit);
        layout->addWidget(m_error);
        auto *start = buttons->addButton(tr("Start trial"), QDialogButtonBox::AcceptRole);
        start->setDefault(true);
        connect(buttons, &QDialogButtonBox::accepted, this, &TrialDialog::tryCode);
    }
    buttons->addButton(tr("Quit"), QDialogButtonBox::RejectRole);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

void TrialDialog::tryCode()
{
    if (trial::codeAccepted(m_edit->text())) {
        accept();
        return;
    }
    m_error->show();
}

bool TrialDialog::ensureUnlocked(int *daysLeft)
{
    if (daysLeft)
        *daysLeft = 0;
#ifndef HEWN_TRIAL_BUILD
    return true;
#else
    QSettings settings;
    trial::Status s = trial::evaluate(settings.value(kStartedKey).toDate(), QDate::currentDate(),
                                      settings.value(kSeenKey).toDate());
    settings.setValue(kSeenKey, s.today);
    if (s.state == trial::State::NeedCode) {
        TrialDialog dialog(Mode::AskForCode, s.message);
        if (dialog.exec() != QDialog::Accepted)
            return false;
        settings.setValue(kStartedKey, s.today);
        s = trial::evaluate(s.today, QDate::currentDate(), s.today);
    }
    if (s.state == trial::State::Expired) {
        TrialDialog(Mode::Ended, s.message).exec();
        return false;
    }
    if (daysLeft)
        *daysLeft = s.daysLeft;
    return true;
#endif
}
