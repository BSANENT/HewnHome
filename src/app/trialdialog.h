#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;

// The trial build's startup check. Asks for the trial code the first time; once the trial
// has run out, says so and only offers Quit.
class TrialDialog : public QDialog {
    Q_OBJECT
public:
    enum class Mode { AskForCode, Ended };
    TrialDialog(Mode mode, const QString &message, QWidget *parent = nullptr);

    // Returns false if HewnHome should quit. On success, *daysLeft is how many days the
    // trial has left (0 in a full build, which never asks).
    static bool ensureUnlocked(int *daysLeft = nullptr);

private:
    void tryCode();
    QLineEdit *m_edit = nullptr;
    QLabel *m_error = nullptr;
};
