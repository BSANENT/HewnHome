#pragma once
// Hover tips for the toolbar: instead of a plain tooltip, a card with the
// tool's name, its hotkey, what it does, and a short looping animation of the
// tool being used (drawn live, so it matches the plan's colours).
#include <QFrame>
#include <QObject>
#include <QPointer>
#include <QTimer>

class QToolBar;
class QLabel;

class ToolDemo : public QWidget {
    Q_OBJECT
public:
    explicit ToolDemo(QWidget *parent = nullptr);
    void setDemo(const QString &demo);
    QSize sizeHint() const override { return {240, 120}; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QString m_demo;
    QTimer m_timer;
    qint64 m_start = 0;
};

class HoverTipCard : public QFrame {
    Q_OBJECT
public:
    explicit HoverTipCard(QWidget *parent = nullptr);
    void showFor(QWidget *anchor, const QString &title, const QString &key, const QString &text, const QString &demo);

private:
    QLabel *m_title, *m_key, *m_text;
    ToolDemo *m_demo;
};

class HoverTips : public QObject {
    Q_OBJECT
public:
    // Shows cards for every button on `bar` (and buttons added to it later). An
    // action can name its card's animation with the "hoverDemo" property and a
    // hotkey that isn't its own shortcut with "hotkey".
    static void install(QToolBar *bar);
    // Which animation suits an action, from its name ("wall", "room", ...); empty for none.
    static QString demoFor(const QString &actionText);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    explicit HoverTips(QToolBar *bar);
    void hook();
    QPointer<QToolBar> m_bar;
    HoverTipCard *m_card = nullptr;
    bool m_hookQueued = false;
};
