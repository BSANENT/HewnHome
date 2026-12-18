#pragma once
// Building a plan from a floor plan picture (see planreader.h): the picture
// is straightened and read, and a dialog shows what was found and takes the
// house's real width to set the scale.
#include "planreader.h"

#include <QDialog>
#include <QImage>

class QCheckBox;
class QLabel;
class QLineEdit;

hewn::GrayImage toGrayImage(const QImage &image);

// Turns a photo that was taken a little crooked square to the page; white fills the corners.
QImage straightenPlanImage(const QImage &image, double *turnedDegrees = nullptr);

// The picture, faded, with what was found drawn over it: outside walls dark
// red, inside walls blue, windows cyan and doors orange.
QImage drawPlanReading(const QImage &image, const hewn::PlanReading &reading);

class PlanImportDialog : public QDialog {
    Q_OBJECT
public:
    PlanImportDialog(const QImage &image, const hewn::PlanReading &reading, const hewn::Project &project,
                     bool floorHasWalls, QWidget *parent = nullptr);

    double mmPerPixel() const;   // 0 if the width can't be read
    bool openings() const;
    bool rooms() const;
    bool keepPicture() const;
    bool replaceFloor() const;

private:
    void updateDepth();

    const hewn::PlanReading &m_reading;
    hewn::units::System m_system;
    bool m_floorHasWalls = false;
    QLineEdit *m_width = nullptr;
    QLabel *m_depth = nullptr;
    QCheckBox *m_openings = nullptr, *m_rooms = nullptr, *m_keep = nullptr, *m_replace = nullptr;
};
