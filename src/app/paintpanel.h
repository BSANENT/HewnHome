#pragma once
// The Colours panel: a colour picker for the paint tool. Swatches from the
// house's own finishes, the siding and roofing product ranges, trim and a deck
// of paint colours, plus recent colours, a hex box and "More colours…". Picking a
// colour turns the paint tool on; then a click on siding, trim, the roof, a wall
// or a floor (in 3D or on an elevation) paints it.
#include "model.h"

#include <QWidget>
#include <optional>
#include <vector>

class QCheckBox;
class QGridLayout;
class QLabel;
class QLineEdit;
class QToolButton;
class QVBoxLayout;

class PaintPanel : public QWidget {
    Q_OBJECT
public:
    explicit PaintPanel(QWidget *parent = nullptr);

    // The colour the paint tool puts on, shown at the top with its name.
    void setColour(std::optional<unsigned> rgb);
    std::optional<unsigned> colour() const { return m_colour; }
    // Refreshes "In this house" and the product colour ranges.
    void setFinish(const hewn::ExteriorFinish &finish);
    // Shows whether the paint tool is on, without signalling.
    void setPainting(bool on);
    // Inside walls: paint the whole room (true) or one wall at a time.
    bool wholeRoom() const;
    // Elevations only show the outside, so the room choice is hidden there.
    void setShowRoomChoice(bool show);
    // Remembers a colour that was just used, at the front of Recent (kept between runs).
    void addRecent(unsigned rgb);

    // A colour's name: from the house's products, the built-in lists, or "Custom #rrggbb".
    static QString colourName(unsigned rgb, const hewn::ExteriorFinish *finish = nullptr);

signals:
    // A swatch, a typed hex or "More colours…": the paint tool should turn on with it.
    void colourPicked(unsigned rgb);
    void paintToggled(bool on);
    void eyedropperRequested();

private:
    void rebuild();
    void applyFilter();
    void addSection(const QString &title, const std::vector<std::pair<QString, unsigned>> &colours);
    void updateHeader();

    std::optional<unsigned> m_colour;
    hewn::ExteriorFinish m_finish;
    std::vector<unsigned> m_recent;

    QWidget *m_chip = nullptr;
    QLabel *m_name = nullptr;
    QLineEdit *m_hex = nullptr;
    QToolButton *m_paint = nullptr;
    QToolButton *m_dropper = nullptr;
    QCheckBox *m_wholeRoom = nullptr;
    QLineEdit *m_filter = nullptr;
    QWidget *m_sections = nullptr;
    QVBoxLayout *m_sectionsLayout = nullptr;
    struct Section {
        QLabel *title;
        QWidget *grid;
        std::vector<QWidget *> swatches;
    };
    std::vector<Section> m_built;
};
