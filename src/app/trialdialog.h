#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;

// Asks for a trial code when HewnHome opens without a working one. Accepting stores the
// code in the settings; rejecting means quit.
class TrialDialog : public QDialog {
    Q_OBJECT
public:
    TrialDialog(const QString &reason, const QByteArray &publicKey, const QString &heading = {},
                QWidget *parent = nullptr);
    QString code() const;

    // The whole startup check: returns false if the user quit instead of entering a code.
    // On success, *daysLeft is how many days the trial has left (0 if no key is built in).
    static bool ensureUnlocked(int *daysLeft = nullptr);

private:
    void tryCode();
    QByteArray m_key;
    QLineEdit *m_edit = nullptr;
    QLabel *m_error = nullptr;
    QString m_code;
};
