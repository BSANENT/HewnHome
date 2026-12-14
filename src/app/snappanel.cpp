#include "snappanel.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

using namespace hewn;

SnapPanel::SnapPanel(QWidget *parent) : QWidget(parent)
{
    auto *col = new QVBoxLayout(this);
    col->setContentsMargins(10, 8, 10, 8);
    col->setSpacing(4);
    auto *head = new QLabel(tr("<b>Snap to</b>"), this);
    col->addWidget(head);
    auto box = [&](const QString &text, const QString &tip) {
        auto *c = new QCheckBox(text, this);
        c->setToolTip(tip);
        col->addWidget(c);
        return c;
    };
    m_grid = box(tr("Grid"), tr("Points and lengths round to the grid"));
    m_endpoints = box(tr("Wall ends"), tr("The ends of walls, on this floor and the one below"));
    m_midpoints = box(tr("Wall midpoints"), tr("The middle of each wall"));
    m_faces = box(tr("Wall faces"), tr("Anywhere along the inside or outside face of a wall, and the face corners"));
    m_openings = box(tr("Doors and windows"), tr("The edges and centre of each door and window"));
    m_onWall = box(tr("Along walls"), tr("The nearest point on a wall's centre line"));
    m_angles = box(tr("15° angles"), tr("Lines from the last point lock to 15° steps (polar tracking)"));
    m_straight = box(tr("Keep walls straight"),
                     tr("Walls hold square, or in line with walls already drawn, until the mouse is clearly off at an angle"));
    m_guides = box(tr("Guides from corners"),
                   tr("A dotted guide shows when the mouse lines up across or down the plan with any wall end or corner, and the point lines up exactly"));

    auto *form = new QFormLayout;
    form->setContentsMargins(0, 6, 0, 0);
    m_gridSize = new QComboBox(this);
    m_gridSize->setToolTip(tr("How far apart the grid's snap points are (saved with the plan)"));
    form->addRow(tr("Grid size"), m_gridSize);
    m_orthoStep = new QComboBox(this);
    m_orthoStep->addItem(tr("90° (square)"), 90.0);
    m_orthoStep->addItem(tr("45°"), 45.0);
    m_orthoStep->addItem(tr("15°"), 15.0);
    m_orthoStep->setToolTip(tr("The angles the ortho lock (Shift+O) holds lines to"));
    form->addRow(tr("Ortho step"), m_orthoStep);
    col->addLayout(form);

    auto *row = new QHBoxLayout;
    auto *all = new QPushButton(tr("All on"), this);
    auto *usual = new QPushButton(tr("Usual"), this);
    usual->setToolTip(tr("Back to the usual snaps"));
    row->addWidget(all);
    row->addWidget(usual);
    col->addLayout(row);

    auto changed = [this] {
        if (m_filling)
            return;
        m_options.grid = m_grid->isChecked();
        m_options.endpoints = m_endpoints->isChecked();
        m_options.midpoints = m_midpoints->isChecked();
        m_options.wallFaces = m_faces->isChecked();
        m_options.openings = m_openings->isChecked();
        m_options.onWall = m_onWall->isChecked();
        m_options.angles = m_angles->isChecked();
        m_options.keepStraight = m_straight->isChecked();
        m_options.cornerGuides = m_guides->isChecked();
        m_options.orthoStepDegrees = m_orthoStep->currentData().toDouble();
        emit optionsChanged(m_options);
    };
    for (QCheckBox *c : {m_grid, m_endpoints, m_midpoints, m_faces, m_openings, m_onWall, m_angles, m_straight, m_guides})
        connect(c, &QCheckBox::toggled, this, changed);
    connect(m_orthoStep, &QComboBox::activated, this, changed);
    connect(m_gridSize, &QComboBox::activated, this, [this] {
        if (!m_filling)
            emit gridSpacingChosen(m_gridSize->currentData().toDouble());
    });
    connect(all, &QPushButton::clicked, this, [this, changed] {
        m_filling = true;
        for (QCheckBox *c : {m_grid, m_endpoints, m_midpoints, m_faces, m_openings, m_onWall, m_angles, m_straight, m_guides})
            c->setChecked(true);
        m_filling = false;
        changed();
    });
    connect(usual, &QPushButton::clicked, this, [this] {
        SnapSettings fresh;
        fresh.ortho = m_options.ortho;
        fresh.orthoStepDegrees = m_options.orthoStepDegrees;
        setOptions(fresh, m_gridSize->currentData().toDouble(), m_gridSize->property("metric").toBool() ? units::System::Metric : units::System::Imperial);
        emit optionsChanged(m_options);
    });
}

void SnapPanel::setOptions(const SnapSettings &options, double gridSpacing, units::System system)
{
    m_filling = true;
    m_options = options;
    m_grid->setChecked(options.grid);
    m_endpoints->setChecked(options.endpoints);
    m_midpoints->setChecked(options.midpoints);
    m_faces->setChecked(options.wallFaces);
    m_openings->setChecked(options.openings);
    m_onWall->setChecked(options.onWall);
    m_angles->setChecked(options.angles);
    m_straight->setChecked(options.keepStraight);
    m_guides->setChecked(options.cornerGuides);
    m_orthoStep->setCurrentIndex(std::max(0, m_orthoStep->findData(options.orthoStepDegrees)));
    m_gridSize->clear();
    const bool metric = system == units::System::Metric;
    m_gridSize->setProperty("metric", metric);
    const std::vector<double> sizes = metric ? std::vector<double>{10, 25, 50, 100, 150, 300, 600}
                                             : std::vector<double>{units::inches(1), units::inches(2), units::inches(3), units::inches(6),
                                                                   units::inches(12), units::inches(24)};
    for (double s : sizes)
        m_gridSize->addItem(units::formatLength(s, system), s);
    int at = -1;
    for (int i = 0; i < m_gridSize->count(); ++i)
        if (std::abs(m_gridSize->itemData(i).toDouble() - gridSpacing) < 0.5)
            at = i;
    if (at < 0) {
        m_gridSize->addItem(units::formatLength(gridSpacing, system), gridSpacing);
        at = m_gridSize->count() - 1;
    }
    m_gridSize->setCurrentIndex(at);
    m_filling = false;
}

SnapSettings loadSnapOptions()
{
    QSettings q;
    SnapSettings s;
    q.beginGroup(QStringLiteral("snap"));
    s.grid = q.value(QStringLiteral("grid"), s.grid).toBool();
    s.endpoints = q.value(QStringLiteral("endpoints"), s.endpoints).toBool();
    s.midpoints = q.value(QStringLiteral("midpoints"), s.midpoints).toBool();
    s.wallFaces = q.value(QStringLiteral("wallFaces"), s.wallFaces).toBool();
    s.openings = q.value(QStringLiteral("openings"), s.openings).toBool();
    s.onWall = q.value(QStringLiteral("onWall"), s.onWall).toBool();
    s.angles = q.value(QStringLiteral("angles"), s.angles).toBool();
    s.keepStraight = q.value(QStringLiteral("keepStraight"), s.keepStraight).toBool();
    s.cornerGuides = q.value(QStringLiteral("cornerGuides"), s.cornerGuides).toBool();
    s.ortho = q.value(QStringLiteral("ortho"), s.ortho).toBool();
    const double step = q.value(QStringLiteral("orthoStep"), s.orthoStepDegrees).toDouble();
    s.orthoStepDegrees = (step == 15.0 || step == 45.0 || step == 90.0) ? step : 90.0;
    q.endGroup();
    return s;
}

void saveSnapOptions(const SnapSettings &s)
{
    QSettings q;
    q.beginGroup(QStringLiteral("snap"));
    q.setValue(QStringLiteral("grid"), s.grid);
    q.setValue(QStringLiteral("endpoints"), s.endpoints);
    q.setValue(QStringLiteral("midpoints"), s.midpoints);
    q.setValue(QStringLiteral("wallFaces"), s.wallFaces);
    q.setValue(QStringLiteral("openings"), s.openings);
    q.setValue(QStringLiteral("onWall"), s.onWall);
    q.setValue(QStringLiteral("angles"), s.angles);
    q.setValue(QStringLiteral("keepStraight"), s.keepStraight);
    q.setValue(QStringLiteral("cornerGuides"), s.cornerGuides);
    q.setValue(QStringLiteral("ortho"), s.ortho);
    q.setValue(QStringLiteral("orthoStep"), s.orthoStepDegrees);
    q.endGroup();
}
