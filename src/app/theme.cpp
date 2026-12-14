#include "theme.h"

#include <QApplication>
#include <QPalette>
#include <QStyleFactory>

namespace {

Theme makeTheme()
{
    Theme t;
    // The dark Hewn app: page, card, raised and hover layers.
    t.window = QColor("#14110e");
    t.panel = QColor("#1e1a16");
    t.field = QColor("#1e1a16");
    t.raised = QColor("#26211c");
    t.hover = QColor("#2c2620");
    t.border = QColor("#383028");
    t.borderStrong = QColor("#4a4037");
    t.text = QColor("#f4ede3");
    t.mutedText = QColor("#a69a8c");
    // Hewn gold, with its dark text.
    t.accent = QColor("#e6c08f");
    t.accentHover = QColor("#f1d4ac");
    t.accentText = QColor("#1d1610");

    t.sky = QColor(219, 232, 245);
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

void applyTheme(QApplication &app)
{
    const Theme &t = theme();
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QPalette p;
    p.setColor(QPalette::Window, t.window);
    p.setColor(QPalette::WindowText, t.text);
    p.setColor(QPalette::Base, t.field);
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

    app.setStyleSheet(QStringLiteral(R"(
        QMainWindow::separator { background: %1; width: 1px; height: 1px; }
        QToolBar { background: %2; border: none; border-bottom: 1px solid %1; spacing: 2px; padding: 3px; }
        QToolButton { color: %3; padding: 4px 8px; border-radius: 6px; border: 1px solid transparent; }
        QToolBar#toolsBar QToolButton { padding: 3px 3px; font-size: 11px; }
        QToolBar#toolsBar { spacing: 0px; }
        QToolBar#optionsBar QToolButton { padding: 3px 7px; }
        QToolBar::separator { background: %1; width: 1px; margin: 8px 3px; }
        QToolButton:hover { background: %9; }
        QToolButton:checked { background: %5; color: %6; }
        QToolButton:checked:hover { background: %10; }
        QDockWidget { color: %3; }
        QDockWidget::title { background: %2; padding: 6px 8px; border-bottom: 1px solid %1; }
        QMenuBar { background: %2; }
        QMenuBar::item:selected, QMenu::item:selected { background: %5; color: %6; }
        QMenu { background: %2; border: 1px solid %1; }
        QStatusBar { background: %2; color: %7; border-top: 1px solid %1; }
        QPushButton { background: %4; border: 1px solid %1; border-radius: 6px; padding: 5px 12px; }
        QPushButton:hover { background: %9; border-color: %11; }
        QPushButton:default { background: %5; color: %6; border-color: %5; }
        QPushButton:default:hover { background: %10; border-color: %10; }
        QLineEdit, QComboBox { border: 1px solid %1; border-radius: 5px; padding: 3px 6px; background: %8; }
        QLineEdit:focus, QComboBox:focus { border-color: %5; }
        QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox { color: %3; }
        QComboBox { combobox-popup: 0; }
        QComboBox QAbstractItemView { background: %8; color: %3; border: 1px solid %1; outline: none;
                                      selection-background-color: %5; selection-color: %6; }
        QComboBox QAbstractItemView::item { color: %3; background: %8; padding: 3px 6px; min-height: 18px; }
        QComboBox QAbstractItemView::item:hover, QComboBox QAbstractItemView::item:selected { background: %5; color: %6; }
        QListWidget, QTableWidget { border: 1px solid %1; background: %8; }
        QHeaderView::section { background: %4; color: %3; border: none; border-right: 1px solid %1; padding: 4px; }
        QTabBar::tab { background: %2; color: %7; padding: 6px 14px; border: 1px solid %1; border-bottom: none; }
        QTabBar::tab:selected { background: %4; color: %3; border-bottom: 2px solid %5; }
        QToolTip { background: %4; color: %3; border: 1px solid %1; }
    )")
                          .arg(t.border.name(), t.panel.name(), t.text.name(), t.raised.name(), t.accent.name(),
                               t.accentText.name(), t.mutedText.name(), t.field.name())
                          .arg(t.hover.name(), t.accentHover.name(), t.borderStrong.name()));
}
