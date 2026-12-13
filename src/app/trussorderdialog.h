#pragma once
// The truss order (trussorder.h) on screen, saved as a spreadsheet for the
// truss maker or as a PDF.
#include "model.h"

#include <QDialog>

class TrussOrderDialog : public QDialog {
    Q_OBJECT
public:
    TrussOrderDialog(const hewn::Project &project, const QString &planName, QWidget *parent = nullptr);
};
