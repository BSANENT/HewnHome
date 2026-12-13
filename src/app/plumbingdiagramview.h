#pragma once
// Plumbing riser diagrams (plumbingdiagram.h) on paper: the DWV and water
// supply isometrics side by side on a plan set sheet, and a window to look
// at them and save them as a PDF.
#include "plumbingdiagram.h"

#include <QDialog>
#include <QRectF>

class QPainter;

// One diagram fitted into `area`, with its title above and notes below.
void paintIsoDiagram(QPainter &painter, const QRectF &area, const hewn::IsoDiagram &diagram);
// Both diagrams with the title block: the plan set's plumbing riser sheet.
void paintPlumbingDiagramSheet(QPainter &painter, const QRectF &printable, const hewn::Project &project, const QString &title,
                               const QString &sheet);
bool hasPlumbingDiagrams(const hewn::Project &project);

class PlumbingDiagramDialog : public QDialog {
    Q_OBJECT
public:
    PlumbingDiagramDialog(const hewn::Project &project, const QString &planName, QWidget *parent = nullptr);
};
