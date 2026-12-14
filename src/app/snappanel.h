#pragma once
// The Snap panel: what the mouse snaps to (grid, wall ends, midpoints, wall
// faces, doors and windows, along walls, angles) and the grid size. Opens from
// the arrow on the toolbar's Snap button.
#include "snapping.h"
#include "units.h"

#include <QWidget>

class QCheckBox;
class QComboBox;

class SnapPanel : public QWidget {
    Q_OBJECT
public:
    explicit SnapPanel(QWidget *parent = nullptr);
    void setOptions(const hewn::SnapSettings &options, double gridSpacing, hewn::units::System system);
    hewn::SnapSettings options() const { return m_options; }

signals:
    void optionsChanged(const hewn::SnapSettings &options);
    void gridSpacingChosen(double spacing);  // mm

private:
    hewn::SnapSettings m_options;
    QCheckBox *m_grid, *m_endpoints, *m_midpoints, *m_faces, *m_openings, *m_onWall, *m_angles, *m_straight, *m_guides;
    QComboBox *m_gridSize, *m_orthoStep;
    bool m_filling = false;
};

// Snap choices kept between runs (QSettings), not with the plan.
hewn::SnapSettings loadSnapOptions();
void saveSnapOptions(const hewn::SnapSettings &options);
