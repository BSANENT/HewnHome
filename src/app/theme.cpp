#include "theme.h"

#include <QApplication>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QTemporaryDir>

#include <functional>
#include <utility>
#include <QPalette>
#include <QStyleFactory>

namespace {

Theme makeTheme()
{
    Theme t;
    // The dark Hewn app, in layers: the window behind everything, the panels and
    // bars on it, raised buttons, and a darker inset for fields and lists.
    t.window = QColor("#12100d");
    t.panel = QColor("#1b1814");
    t.field = QColor("#15120f");
    t.inset = QColor("#15120f");
    t.raised = QColor("#25211c");
    t.hover = QColor("#2d2822");
    t.border = QColor("#2f2923");
    t.borderStrong = QColor("#463d34");
    t.text = QColor("#efe8de");
    t.mutedText = QColor("#9d9285");
    // Hewn gold, with its dark text. Gold is kept for what matters: the tool in
    // use, a toggle that is on, focus and the main button of a dialog. A tool that
    // is on gets a quiet gold tint and gold text rather than a solid gold block.
    t.accent = QColor("#e6c08f");
    t.accentHover = QColor("#f1d4ac");
    t.accentText = QColor("#1d1610");
    const auto blend = [](const QColor &a, const QColor &b, double f) {
        return QColor::fromRgbF(float(a.redF() * f + b.redF() * (1 - f)), float(a.greenF() * f + b.greenF() * (1 - f)),
                                float(a.blueF() * f + b.blueF() * (1 - f)));
    };
    t.accentSoft = blend(t.accent, t.panel, 0.17);

    t.sky = QColor(214, 228, 242);
    return t;
}

void setPlanColours(Theme &t, bool dark)
{
    t.darkPlan = dark;
    if (dark) {
        // Warm charcoal paper with light walls, in the Hewn dark family.
        t.paper = QColor("#211d19");
        t.gridMinor = QColor("#2a2520");
        t.gridMajor = QColor("#352e28");
        t.ink = QColor("#ece4d8");
        t.faintInk = QColor("#7a7066");
        t.wallFill = QColor("#d8cdbf");
        t.existingWallFill = QColor("#7d7368");
        t.roomFill = QColor("#26221d");
        t.fixtureFill = QColor("#2e2823");
        t.stairFill = QColor("#29241f");
        t.deckFill = QColor("#302922");
        t.selection = QColor("#f2a54a");  // a stronger gold, so a selected light wall stands out
        t.selectionFill = QColor(0xf2, 0xa5, 0x4a, 70);
        t.dimension = QColor("#b9ad9e");
        t.roofLines = QColor("#d39a62");
        t.doorInk = QColor("#ffffff");
        t.windowInk = QColor("#7cc4ee");
        t.glassFill = QColor(0x7c, 0xc4, 0xee, 90);
        t.shade = QColor(255, 255, 255, 14);
        t.siteFill = QColor("#262a22");
        t.footprintFill = QColor("#5b544c");
        return;
    }
    // The plan as a light "paper" page, like Hewn's printed look.
    t.paper = QColor("#ffffff");
    t.gridMinor = QColor("#f1ede7");
    t.gridMajor = QColor("#e7e2db");
    t.ink = QColor("#1c1917");
    t.faintInk = QColor("#a8a29e");
    t.wallFill = QColor("#44403c");
    t.existingWallFill = QColor("#b9b3ab");
    t.roomFill = QColor("#faf7f3");
    t.fixtureFill = QColor("#ffffff");
    t.stairFill = QColor("#fafaf9");
    t.deckFill = QColor("#f1ede7");
    // Gold is too pale on white paper; Hewn uses brown as the accent on light pages.
    t.selection = QColor("#8a5a2b");
    t.selectionFill = QColor(0x8a, 0x5a, 0x2b, 50);
    t.dimension = QColor("#57534e");
    t.roofLines = QColor("#8a5a2b");
    t.doorInk = QColor("#0c0a09");
    t.windowInk = QColor("#1f6fa8");
    t.glassFill = QColor(0x1f, 0x6f, 0xa8, 45);
    t.shade = QColor(0, 0, 0, 12);
    t.siteFill = QColor(0xee, 0xf0, 0xe4);
    t.footprintFill = QColor(0xcf, 0xc9, 0xbf);
}

Theme &mutableTheme()
{
    static Theme t = [] {
        Theme m = makeTheme();
        setPlanColours(m, false);
        return m;
    }();
    return t;
}

} // namespace

const Theme &theme()
{
    return mutableTheme();
}

void setDarkPlan(bool dark)
{
    setPlanColours(mutableTheme(), dark);
}

PrintColors::PrintColors() : m_wasDark(theme().darkPlan)
{
    if (m_wasDark)
        setDarkPlan(false);
}

PrintColors::~PrintColors()
{
    if (m_wasDark)
        setDarkPlan(true);
}

namespace {
int g_dimensionOverrides = 0;
QColor g_usualDimension;
}

DimensionColor::DimensionColor(const QColor &color) : m_was(theme().dimension), m_set(color.isValid())
{
    if (m_set) {
        if (g_dimensionOverrides == 0)
            g_usualDimension = m_was;
        mutableTheme().dimension = color;
        ++g_dimensionOverrides;
    }
}

DimensionColor::~DimensionColor()
{
    if (m_set) {
        mutableTheme().dimension = m_was;
        --g_dimensionOverrides;
    }
}

bool DimensionColor::active()
{
    return g_dimensionOverrides > 0;
}

QColor DimensionColor::usual()
{
    return g_dimensionOverrides > 0 ? g_usualDimension : theme().dimension;
}

namespace {

// Small pictures the style sheet needs (tab close buttons, check boxes, the combo
// box arrow), drawn in the theme's colours at 1x and 2x into a folder that lasts
// as long as the app. Returns that folder, with a trailing slash.
QString themeAssets()
{
    static QTemporaryDir dir;
    static bool drawn = false;
    if (drawn || !dir.isValid())
        return dir.path() + QLatin1Char('/');
    drawn = true;
    const Theme &t = theme();
    auto save = [&](const QString &name, int size, const std::function<void(QPainter &)> &paint) {
        for (int scale : {1, 2}) {
            QImage img(size * scale, size * scale, QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::transparent);
            QPainter p(&img);
            p.setRenderHint(QPainter::Antialiasing);
            p.scale(scale, scale);
            paint(p);
            p.end();
            img.save(dir.filePath(scale == 1 ? name + QStringLiteral(".png") : name + QStringLiteral("@2x.png")));
        }
    };
    auto cross = [](const QColor &c) {
        return [c](QPainter &p) {
            p.setPen(QPen(c, 1.4, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(4, 4), QPointF(10, 10));
            p.drawLine(QPointF(10, 4), QPointF(4, 10));
        };
    };
    save(QStringLiteral("close"), 14, cross(t.mutedText));
    save(QStringLiteral("close-hover"), 14, cross(t.text));
    // Check boxes: an outlined box, or a gold one with a dark tick.
    auto box = [&](bool on, bool enabled) {
        return [&t, on, enabled](QPainter &p) {
            const QRectF r(1.5, 1.5, 13, 13);
            QColor edge = on ? t.accent : t.borderStrong.lighter(130);
            QColor fill = on ? t.accent : t.inset;
            if (!enabled) {
                edge = t.borderStrong;
                fill = on ? t.borderStrong : t.inset;
            }
            p.setPen(QPen(edge, 1.0));
            p.setBrush(fill);
            p.drawRoundedRect(r, 3, 3);
            if (on) {
                p.setPen(QPen(enabled ? t.accentText : t.mutedText, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                QPainterPath tick;
                tick.moveTo(4.6, 8.3);
                tick.lineTo(7.0, 10.6);
                tick.lineTo(11.6, 5.6);
                p.setBrush(Qt::NoBrush);
                p.drawPath(tick);
            }
        };
    };
    save(QStringLiteral("check-off"), 16, box(false, true));
    save(QStringLiteral("check-on"), 16, box(true, true));
    save(QStringLiteral("check-off-disabled"), 16, box(false, false));
    save(QStringLiteral("check-on-disabled"), 16, box(true, false));
    // A plain tick for checked menu items.
    save(QStringLiteral("tick"), 16, [&t](QPainter &p) {
        p.setPen(QPen(t.text, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPainterPath tick;
        tick.moveTo(3.5, 8.5);
        tick.lineTo(6.5, 11.5);
        tick.lineTo(12.5, 4.5);
        p.drawPath(tick);
    });
    // A small chevron for drop-downs.
    auto chevron = [](const QColor &c) {
        return [c](QPainter &p) {
            p.setPen(QPen(c, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            QPainterPath v;
            v.moveTo(3, 4.5);
            v.lineTo(6, 7.5);
            v.lineTo(9, 4.5);
            p.drawPath(v);
        };
    };
    save(QStringLiteral("chevron"), 12, chevron(t.mutedText));
    save(QStringLiteral("chevron-right"), 12, [&t](QPainter &p) {
        p.setPen(QPen(t.mutedText, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPainterPath v;
        v.moveTo(4.5, 3);
        v.lineTo(7.5, 6);
        v.lineTo(4.5, 9);
        p.drawPath(v);
    });
    save(QStringLiteral("chevron-hover"), 12, chevron(t.text));
    return dir.path() + QLatin1Char('/');
}

} // namespace

void applyTheme(QApplication &app)
{
    const Theme &t = theme();
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QPalette p;
    p.setColor(QPalette::Window, t.window);
    p.setColor(QPalette::WindowText, t.text);
    p.setColor(QPalette::Base, t.inset);
    p.setColor(QPalette::AlternateBase, t.panel);
    p.setColor(QPalette::Text, t.text);
    p.setColor(QPalette::PlaceholderText, t.mutedText);
    p.setColor(QPalette::Button, t.raised);
    p.setColor(QPalette::ButtonText, t.text);
    p.setColor(QPalette::BrightText, t.accentText);
    p.setColor(QPalette::Highlight, t.accent);
    p.setColor(QPalette::HighlightedText, t.accentText);
    p.setColor(QPalette::ToolTipBase, t.raised);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    p.setColor(QPalette::Accent, t.accent);
#endif
    p.setColor(QPalette::ToolTipText, t.text);
    p.setColor(QPalette::Link, t.accent);
    p.setColor(QPalette::Light, t.borderStrong);
    p.setColor(QPalette::Midlight, t.border);
    p.setColor(QPalette::Mid, t.mutedText);
    p.setColor(QPalette::Dark, t.window.darker(150));
    p.setColor(QPalette::Shadow, Qt::black);
    for (QPalette::ColorRole r : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, r, t.mutedText.darker(140));
    app.setPalette(p);

    // One place for the look of every bar, panel, field and button. Names in
    // {braces} are theme colours or picture files, filled in below.
    QString css = QStringLiteral(R"(
        QMainWindow::separator { background: {border}; width: 1px; height: 1px; }
        QSplitter::handle { background: {border}; }
        QSplitter::handle:hover { background: {borderStrong}; }

        /* Bars */
        QToolBar { background: {panel}; border: none; border-bottom: 1px solid {border}; spacing: 2px; padding: 3px 6px; }
        QToolBar::separator { background: {border}; width: 1px; margin: 9px 5px; }
        QToolButton { color: {text}; padding: 4px 8px; border-radius: 5px; border: 1px solid transparent; }
        QToolButton:hover { background: {hover}; }
        QToolButton:pressed { background: {raised}; }
        QToolButton:checked { background: {accentSoft}; color: {accent}; border-color: {accentEdge}; }
        QToolButton:checked:hover { background: {accentSoftHover}; }
        QToolButton:disabled { color: {disabledText}; }
        QToolButton[popupMode="1"] { padding-right: 16px; }
        QToolButton::menu-button { border: none; width: 14px; }
        QToolButton::menu-arrow, QToolButton::menu-indicator { image: url({assets}chevron.png); width: 10px; height: 10px; }
        QToolButton::menu-indicator { subcontrol-position: bottom right; subcontrol-origin: padding; left: 2px; top: -1px; }
        QToolBar#toolsBar { padding: 4px 6px 3px 6px; spacing: 1px; }
        QToolBar#toolsBar QToolButton { padding: 3px 4px 2px 4px; font-size: 11px; color: {softText}; }
        QToolBar#toolsBar QToolButton:hover { color: {text}; }
        QToolBar#toolsBar QToolButton:checked { color: {accent}; }
        QToolBar#optionsBar { background: {window}; padding: 2px 6px; }
        QToolBar#optionsBar QToolButton { padding: 3px 8px; }
        QToolBar#view3dBar { background: {window}; padding: 3px 6px; }
        QToolBar#view3dBar QToolButton { padding: 3px 9px; }
        QLabel#optionsCaption { color: {mutedText}; }

        /* Menus */
        QMenuBar { background: {window}; color: {text}; padding: 1px 4px; }
        QMenuBar::item { padding: 4px 9px; border-radius: 4px; background: transparent; }
        QMenuBar::item:selected { background: {hover}; color: {text}; }
        QMenuBar::item:pressed { background: {raised}; color: {text}; }
        QMenu { background: {raised}; border: 1px solid {borderStrong}; padding: 5px 0; }
        QMenu::item { padding: 5px 28px 5px 28px; margin: 0 5px; border-radius: 4px; color: {text}; }
        QMenu::item:selected { background: {accent}; color: {accentText}; }
        QMenu::item:disabled { color: {disabledText}; }
        QMenu::item:disabled:selected { background: transparent; }
        QMenu::separator { height: 1px; background: {border}; margin: 5px 10px; }
        QMenu::indicator { width: 16px; height: 16px; left: 7px; }
        QMenu::indicator:checked { image: url({assets}tick.png); }
        QMenu::right-arrow { image: url({assets}chevron-right.png); width: 10px; height: 10px; }
        QMenu::icon { padding-left: 8px; }

        /* Panels down the side */
        QDockWidget { color: {mutedText}; font-weight: 600; titlebar-close-icon: none; }
        QDockWidget::title { background: {panel}; padding: 7px 10px; border-bottom: 1px solid {border}; border-top: 1px solid {border}; text-align: left; }
        QDockWidget > QWidget { background: {panel}; }

        QStatusBar { background: {window}; color: {mutedText}; border-top: 1px solid {border}; }
        QStatusBar::item { border: none; }
        QStatusBar QLabel { color: {mutedText}; padding: 0 4px; }
        QStatusBar QToolButton { padding: 2px 8px; }

        /* Buttons */
        QPushButton { background: {raised}; color: {text}; border: 1px solid {borderStrong}; border-radius: 5px; padding: 5px 14px; min-height: 16px; }
        QPushButton:hover { background: {hover}; border-color: {softBorder}; }
        QPushButton:pressed { background: {panel}; }
        QPushButton:checked { background: {accentSoft}; color: {accent}; border-color: {accentEdge}; }
        QPushButton:disabled { color: {disabledText}; background: {panel}; border-color: {border}; }
        QPushButton:default { background: {accent}; color: {accentText}; border-color: {accent}; font-weight: 600; }
        QPushButton:default:hover { background: {accentHover}; border-color: {accentHover}; }
        QPushButton:flat { background: transparent; border-color: transparent; }

        /* Fields */
        QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QDateEdit, QTimeEdit {
            color: {text}; background: {inset}; border: 1px solid {borderStrong}; border-radius: 5px;
            padding: 3px 6px; min-height: 18px; selection-background-color: {accent}; selection-color: {accentText}; }
        QLineEdit:hover, QComboBox:hover, QSpinBox:hover, QDoubleSpinBox:hover { border-color: {softBorder}; }
        QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus { border-color: {accent}; }
        QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled { color: {disabledText}; border-color: {border}; }
        QComboBox { combobox-popup: 0; padding-right: 22px; }
        QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: center right; width: 20px; border: none; }
        QComboBox::down-arrow { image: url({assets}chevron.png); width: 12px; height: 12px; }
        QComboBox::down-arrow:hover, QComboBox::down-arrow:on { image: url({assets}chevron-hover.png); }
        QComboBox QAbstractItemView { background: {raised}; color: {text}; border: 1px solid {borderStrong}; outline: none; padding: 3px;
                                      selection-background-color: {accent}; selection-color: {accentText}; }
        QComboBox QAbstractItemView::item { color: {text}; background: transparent; padding: 4px 8px; min-height: 20px; border-radius: 3px; }
        QComboBox QAbstractItemView::item:hover, QComboBox QAbstractItemView::item:selected { background: {accent}; color: {accentText}; }

        QCheckBox, QRadioButton { color: {text}; spacing: 7px; }
        QCheckBox::indicator, QListView::indicator, QTreeView::indicator, QGroupBox::indicator { width: 16px; height: 16px; }
        QCheckBox::indicator:unchecked, QListView::indicator:unchecked, QTreeView::indicator:unchecked, QGroupBox::indicator:unchecked { image: url({assets}check-off.png); }
        QCheckBox::indicator:checked, QListView::indicator:checked, QTreeView::indicator:checked, QGroupBox::indicator:checked { image: url({assets}check-on.png); }
        QCheckBox::indicator:unchecked:disabled { image: url({assets}check-off-disabled.png); }
        QCheckBox::indicator:checked:disabled { image: url({assets}check-on-disabled.png); }

        /* Lists and tables */
        QListWidget, QListView, QTreeWidget, QTreeView, QTableWidget, QTableView {
            background: {inset}; color: {text}; border: 1px solid {border}; border-radius: 5px; outline: none;
            selection-background-color: {accentSoft}; selection-color: {text}; alternate-background-color: {panel}; }
        QListView::item, QTreeView::item { padding: 3px 4px; border-radius: 3px; }
        QListView::item:hover, QTreeView::item:hover { background: {hover}; }
        QListView::item:selected, QTreeView::item:selected { background: {accentSoft}; color: {text}; }
        QTableView { gridline-color: {border}; }
        QHeaderView { background: {panel}; border: none; }
        QHeaderView::section { background: {panel}; color: {mutedText}; font-weight: 600; border: none;
                               border-right: 1px solid {border}; border-bottom: 1px solid {border}; padding: 5px 6px; }
        QTableCornerButton::section { background: {panel}; border: none; }

        QGroupBox { border: 1px solid {border}; border-radius: 6px; margin-top: 14px; padding-top: 6px; }
        QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; color: {mutedText}; font-weight: 600; }

        /* Tabs: the view tabs over the drawing area and tabs in dialogs */
        QTabBar { qproperty-drawBase: 0; }
        QTabBar::tab { background: transparent; color: {mutedText}; padding: 7px 14px; border: none; border-bottom: 2px solid transparent; margin-right: 1px; }
        QTabBar::tab:hover { color: {text}; background: {hover}; }
        QTabBar::tab:selected { color: {text}; background: {panel}; border-bottom: 2px solid {accent}; }
        QTabBar::close-button { image: url({assets}close.png); subcontrol-position: right; margin: 0 0 0 4px; border-radius: 3px; }
        QTabBar::close-button:hover { image: url({assets}close-hover.png); background: {borderStrong}; }
        QTabWidget::pane { border: 1px solid {border}; border-radius: 6px; top: -1px; background: {panel}; }
        QTabWidget::tab-bar { left: 6px; }

        /* Scroll bars: thin, with no arrow buttons */
        QScrollBar:vertical { background: transparent; width: 11px; margin: 0; }
        QScrollBar:horizontal { background: transparent; height: 11px; margin: 0; }
        QScrollBar::handle:vertical { background: {borderStrong}; border-radius: 4px; min-height: 28px; margin: 2px; }
        QScrollBar::handle:horizontal { background: {borderStrong}; border-radius: 4px; min-width: 28px; margin: 2px; }
        QScrollBar::handle:hover { background: {softBorder}; }
        QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; border: none; background: none; }
        QScrollBar::add-page, QScrollBar::sub-page { background: none; }

        QSlider::groove:horizontal { height: 4px; background: {borderStrong}; border-radius: 2px; }
        QSlider::sub-page:horizontal { background: {accent}; border-radius: 2px; }
        QSlider::handle:horizontal { background: {text}; width: 14px; height: 14px; margin: -5px 0; border-radius: 7px; }

        QProgressBar { background: {inset}; border: 1px solid {border}; border-radius: 4px; text-align: center; color: {text}; }
        QProgressBar::chunk { background: {accent}; border-radius: 3px; }

        /* The big choices in the New project dialog read as cards */
        QToolButton#houseChoice, QToolButton#barnChoice { background: {panel}; border: 1px solid {borderStrong}; border-radius: 8px; }
        QToolButton#houseChoice:hover, QToolButton#barnChoice:hover { background: {hover}; }
        QToolButton#houseChoice:checked, QToolButton#barnChoice:checked { background: {accentSoft}; border-color: {accent}; }

        QToolTip { background: {raised}; color: {text}; border: 1px solid {borderStrong}; padding: 4px 6px; }
        QDialog { background: {window}; }
    )");
    const auto mix = [](const QColor &a, const QColor &b, double f) {
        return QColor::fromRgbF(float(a.redF() * f + b.redF() * (1 - f)), float(a.greenF() * f + b.greenF() * (1 - f)),
                                float(a.blueF() * f + b.blueF() * (1 - f)));
    };
    const std::pair<const char *, QString> values[] = {
        {"assets", themeAssets()},
        {"window", t.window.name()},
        {"panel", t.panel.name()},
        {"inset", t.inset.name()},
        {"raised", t.raised.name()},
        {"hover", t.hover.name()},
        {"border", t.border.name()},
        {"borderStrong", t.borderStrong.name()},
        {"softBorder", mix(t.borderStrong, t.mutedText, 0.6).name()},
        {"text", t.text.name()},
        {"softText", mix(t.text, t.mutedText, 0.6).name()},
        {"mutedText", t.mutedText.name()},
        {"disabledText", t.mutedText.darker(150).name()},
        {"accent", t.accent.name()},
        {"accentHover", t.accentHover.name()},
        {"accentText", t.accentText.name()},
        {"accentSoft", t.accentSoft.name()},
        {"accentSoftHover", mix(t.accent, t.panel, 0.24).name()},
        {"accentEdge", mix(t.accent, t.panel, 0.42).name()},
    };
    for (const auto &[key, value] : values)
        css.replace(QLatin1Char('{') + QLatin1String(key) + QLatin1Char('}'), value);
    app.setStyleSheet(css);
}
