#include "theme.h"

#include <QApplication>
#include <QPalette>
#include <QStyleFactory>

namespace {

Theme makeTheme()
{
    Theme t;
    // Hewn's dark, warm base (hewnpay.com's theme colour is #14110e).
    t.window = QColor(0x14, 0x11, 0x0e);
    t.panel = QColor(0x1c, 0x18, 0x14);
    t.field = QColor(0x24, 0x1f, 0x1a);
    t.raised = QColor(0x2e, 0x28, 0x22);
    t.border = QColor(0x3d, 0x35, 0x2d);
    t.text = QColor(0xf2, 0xec, 0xe4);
    t.mutedText = QColor(0xa8, 0x9e, 0x92);
    // Accent: replace with Hewnpay's brand colour once confirmed.
    t.accent = QColor(0x28, 0x6e, 0xdc);
    t.accentText = QColor(0xff, 0xff, 0xff);

    t.paper = QColor(252, 252, 250);
    t.gridMinor = QColor(234, 234, 230);
    t.gridMajor = QColor(214, 214, 208);
    t.ink = QColor(30, 30, 30);
    t.faintInk = QColor(150, 150, 150);
    t.wallFill = QColor(70, 74, 82);
    t.roomFill = QColor(240, 236, 226);
    t.fixtureFill = QColor(252, 251, 248);
    t.stairFill = QColor(250, 248, 243);
    t.selection = t.accent;
    t.selectionFill = QColor(t.accent.red(), t.accent.green(), t.accent.blue(), 60);
    t.dimension = QColor(60, 60, 60);
    t.roofLines = QColor(120, 90, 60);
    t.sky = QColor(219, 232, 245);
    return t;
}

} // namespace

const Theme &theme()
{
    static const Theme t = makeTheme();
    return t;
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
    p.setColor(QPalette::ToolTipText, t.text);
    p.setColor(QPalette::Link, t.accent.lighter(130));
    p.setColor(QPalette::Light, t.border.lighter(130));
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
        QToolButton:hover { background: %4; }
        QToolButton:checked { background: %5; color: %6; }
        QDockWidget { color: %3; }
        QDockWidget::title { background: %2; padding: 6px 8px; border-bottom: 1px solid %1; }
        QMenuBar { background: %2; }
        QMenuBar::item:selected, QMenu::item:selected { background: %5; color: %6; }
        QMenu { background: %2; border: 1px solid %1; }
        QStatusBar { background: %2; color: %7; border-top: 1px solid %1; }
        QPushButton { background: %4; border: 1px solid %1; border-radius: 6px; padding: 5px 12px; }
        QPushButton:hover { border-color: %5; }
        QPushButton:default { background: %5; color: %6; border-color: %5; }
        QLineEdit, QComboBox { border: 1px solid %1; border-radius: 5px; padding: 3px 6px; background: %8; }
        QLineEdit:focus, QComboBox:focus { border-color: %5; }
        QListWidget, QTableWidget { border: 1px solid %1; background: %8; }
        QHeaderView::section { background: %4; color: %3; border: none; border-right: 1px solid %1; padding: 4px; }
        QTabBar::tab { background: %2; color: %7; padding: 6px 14px; border: 1px solid %1; border-bottom: none; }
        QTabBar::tab:selected { background: %4; color: %3; }
        QToolTip { background: %4; color: %3; border: 1px solid %1; }
    )")
                          .arg(t.border.name(), t.panel.name(), t.text.name(), t.raised.name(), t.accent.name(),
                               t.accentText.name(), t.mutedText.name(), t.field.name()));
}
