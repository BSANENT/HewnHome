#include "hovertips.h"

#include "theme.h"

#include <QAction>
#include <QDateTime>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QScreen>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>

// ----------------------------------------------------------------- the animation

ToolDemo::ToolDemo(QWidget *parent) : QWidget(parent)
{
    setFixedSize(240, 120);
    m_timer.setInterval(33);
    connect(&m_timer, &QTimer::timeout, this, qOverload<>(&QWidget::update));
}

void ToolDemo::setDemo(const QString &demo)
{
    m_demo = demo;
    m_start = QDateTime::currentMSecsSinceEpoch();
    if (demo.isEmpty())
        m_timer.stop();
    else
        m_timer.start();
    update();
}

namespace {
double ease(double t) { return t < 0 ? 0 : t > 1 ? 1 : t * t * (3 - 2 * t); }
// Progress 0..1 of a step running from `a` to `b` within the loop's 0..1.
double step(double t, double a, double b) { return ease((t - a) / (b - a)); }
QPointF lerp(QPointF a, QPointF b, double t) { return a + (b - a) * t; }

void drawCursor(QPainter &p, QPointF at, bool down)
{
    QPainterPath arrow;
    arrow.moveTo(at);
    arrow.lineTo(at + QPointF(0, 14));
    arrow.lineTo(at + QPointF(4, 10));
    arrow.lineTo(at + QPointF(8, 16));
    arrow.lineTo(at + QPointF(10, 15));
    arrow.lineTo(at + QPointF(6, 9));
    arrow.lineTo(at + QPointF(11, 9));
    arrow.closeSubpath();
    p.setPen(QPen(Qt::black, 1));
    p.setBrush(down ? QColor(0xf2, 0x8c, 0x28) : Qt::white);
    p.drawPath(arrow);
}

void drawLabel(QPainter &p, QPointF at, const QString &text, QColor color)
{
    QFont f = p.font();
    f.setPointSizeF(8.5);
    p.setFont(f);
    const QRectF r = QRectF(p.fontMetrics().boundingRect(text)).adjusted(-4, -2, 4, 2).translated(at);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 230));
    p.drawRoundedRect(r, 3, 3);
    p.setPen(color);
    p.drawText(r, Qt::AlignCenter, text);
}
} // namespace

void ToolDemo::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme &th = theme();
    p.fillRect(rect(), th.paper);
    // A faint grid, like the plan.
    p.setPen(QPen(th.gridMinor, 1));
    for (int x = 0; x < width(); x += 12)
        p.drawLine(x, 0, x, height());
    for (int y = 0; y < height(); y += 12)
        p.drawLine(0, y, width(), y);
    if (m_demo.isEmpty())
        return;
    const double loop = 3600.0;
    const double t = std::fmod(double(QDateTime::currentMSecsSinceEpoch() - m_start), loop) / loop;
    const QColor ink = th.ink, sel = th.selection, wall = th.wallFill;
    QPen wallPen(ink, 1.2);
    QPen dashed(sel, 1.5, Qt::DashLine);

    auto drawWall = [&](QPointF a, QPointF b, double thick = 7) {
        const QLineF l(a, b);
        if (l.length() < 0.5)
            return;
        const QPointF n = QPointF(-(b - a).y(), (b - a).x()) / l.length() * (thick / 2);
        QPolygonF poly{a + n, b + n, b - n, a - n};
        p.setPen(wallPen);
        p.setBrush(wall);
        p.drawPolygon(poly);
    };

    if (m_demo == QLatin1String("wall")) {
        // Click, click, click: walls chain with a live length.
        const QPointF c[] = {{40, 95}, {200, 95}, {200, 25}, {40, 25}};
        QPointF cursor = c[0];
        for (int k = 0; k < 3; ++k) {
            const double s = step(t, 0.08 + k * 0.27, 0.3 + k * 0.27);
            if (s <= 0)
                break;
            const QPointF e = lerp(c[k], c[k + 1], s);
            drawWall(c[k], e);
            cursor = e;
            if (s < 1)
                drawLabel(p, (c[k] + e) / 2 + QPointF(-14, k == 1 ? 0 : -18), k == 1 ? QStringLiteral("12' 0\"") : QStringLiteral("24' 0\""), sel);
        }
        drawCursor(p, cursor, false);
    } else if (m_demo == QLatin1String("room")) {
        // Two corners, or a typed size: walls go up around it.
        const QPointF a{40, 20};
        const double s = step(t, 0.1, 0.55);
        const QPointF b = lerp(a, QPointF(200, 100), s);
        if (t < 0.65) {
            p.setPen(dashed);
            p.setBrush(QColor(sel.red(), sel.green(), sel.blue(), 30));
            p.drawRect(QRectF(a, b));
            drawLabel(p, b + QPointF(6, -10), QStringLiteral("14 x 8"), sel);
            drawCursor(p, b, false);
        } else {
            drawWall(a, {200, 20});
            drawWall({200, 20}, {200, 100});
            drawWall({200, 100}, {40, 100});
            drawWall({40, 100}, a);
            p.setPen(ink);
            drawLabel(p, {98, 52}, QStringLiteral("Bedroom 112 sq ft"), ink);
        }
    } else if (m_demo == QLatin1String("door") || m_demo == QLatin1String("window")) {
        drawWall({20, 70}, {220, 70});
        const double x = 50 + 110 * step(t, 0.05, 0.55);
        const double w = 40;
        p.setPen(Qt::NoPen);
        p.setBrush(th.paper);
        p.drawRect(QRectF(x - w / 2, 66, w, 8));
        if (m_demo == QLatin1String("door")) {
            p.setPen(QPen(th.doorInk, 1.5));
            p.drawLine(QPointF(x - w / 2, 70), QPointF(x - w / 2, 70 - w));
            p.setPen(QPen(th.doorInk, 1, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawArc(QRectF(x - w / 2 - w, 70 - w, 2 * w, 2 * w), 0, 90 * 16);
        } else {
            p.setPen(QPen(th.windowInk, 1.2));
            p.setBrush(th.glassFill);
            p.drawRect(QRectF(x - w / 2, 68, w, 4));
        }
        drawLabel(p, {x - 40, 84}, QStringLiteral("%1\" · %2\"").arg(int(x - 40)).arg(int(200 - x)), sel);
        drawCursor(p, {x, 70}, t > 0.55 && t < 0.62);
    } else if (m_demo == QLatin1String("stairs")) {
        const int risers = 12;
        const int shown = int(std::min(1.0, t / 0.7) * risers);
        p.setPen(QPen(ink, 1));
        p.setBrush(th.stairFill);
        for (int k = 0; k < shown; ++k)
            p.drawRect(QRectF(30 + k * 14, 40, 14, 40));
        if (shown > 2) {
            p.setPen(QPen(sel, 1.5));
            p.drawLine(QPointF(37, 60), QPointF(30 + shown * 14 - 6, 60));
            drawLabel(p, {60, 90}, QStringLiteral("%1 risers of 7 1/2\"").arg(shown), sel);
        }
        drawCursor(p, {30.0 + shown * 14, 60}, false);
    } else if (m_demo == QLatin1String("cabinets")) {
        drawWall({20, 22}, {220, 22});
        const double s = step(t, 0.05, 0.4);
        const QPointF from{170, 95}, to{110, 44};
        const QPointF at = lerp(from, to, s);
        p.setPen(QPen(ink, 1));
        p.setBrush(th.fixtureFill);
        p.drawRect(QRectF(50, 26, 36, 36));
        p.drawRect(QRectF(at.x() - 18, at.y() - 18, 36, 36));
        if (s >= 1) {
            p.drawRect(QRectF(at.x() + 18, at.y() - 18, 36, 36));
        }
        drawCursor(p, at, false);
    } else if (m_demo == QLatin1String("select")) {
        // Drag a wall: the rooms on both sides follow.
        const double dx = 40 * std::sin(t * 2 * M_PI);
        drawWall({30, 20}, {210, 20});
        drawWall({30, 100}, {210, 100});
        drawWall({30, 20}, {30, 100});
        drawWall({210, 20}, {210, 100});
        drawWall({120 + dx, 20}, {120 + dx, 100}, 5);
        drawLabel(p, {60 + dx / 2, 52}, QStringLiteral("%1'").arg(int(9 + dx / 10)), sel);
        drawLabel(p, {150 + dx / 2, 52}, QStringLiteral("%1'").arg(int(9 - dx / 10)), sel);
        drawCursor(p, {120 + dx, 60}, true);
    } else if (m_demo == QLatin1String("outdoor")) {
        drawWall({20, 22}, {220, 22});
        const double s = step(t, 0.1, 0.6);
        const QRectF r(QPointF(50, 26), lerp({52, 28}, {190, 100}, s));
        p.setPen(QPen(ink, 1));
        p.setBrush(th.deckFill);
        p.drawRect(r);
        p.setPen(QPen(th.faintInk, 1));
        for (double y = r.top() + 6; y < r.bottom(); y += 6)
            p.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
        drawCursor(p, r.bottomRight(), false);
    } else if (m_demo == QLatin1String("roof")) {
        p.setPen(QPen(ink, 1.2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(40, 25, 160, 70));
        const double s = step(t, 0.1, 0.7);
        p.setPen(QPen(th.roofLines, 1.5, Qt::DashLine));
        p.drawLine(lerp({40, 25}, {75, 60}, s), QPointF(40, 25));
        p.drawLine(lerp({40, 95}, {75, 60}, s), QPointF(40, 95));
        p.drawLine(lerp({200, 25}, {165, 60}, s), QPointF(200, 25));
        p.drawLine(lerp({200, 95}, {165, 60}, s), QPointF(200, 95));
        if (s >= 1)
            p.drawLine(QPointF(75, 60), QPointF(165, 60));
        drawLabel(p, {96, 64}, QStringLiteral("6/12 hip"), sel);
    } else if (m_demo == QLatin1String("annotate")) {
        drawWall({30, 80}, {210, 80});
        const double s = step(t, 0.05, 0.5);
        const QPointF a{30, 50}, b = lerp({30, 50}, {210, 50}, s);
        p.setPen(QPen(th.dimension, 1));
        p.drawLine(a, b);
        p.drawLine(QPointF(30, 45), QPointF(30, 76));
        p.drawLine(QPointF(b.x(), 45), QPointF(b.x(), 76));
        drawLabel(p, (a + b) / 2 + QPointF(-16, -20), QStringLiteral("%1' 0\"").arg(int(s * 15)), th.dimension);
        drawCursor(p, b, false);
    } else {
        drawCursor(p, {120 + 30 * std::sin(t * 2 * M_PI), 60}, false);
    }
}

// ----------------------------------------------------------------- the card

HoverTipCard::HoverTipCard(QWidget *parent) : QFrame(parent, Qt::ToolTip | Qt::FramelessWindowHint)
{
    setAttribute(Qt::WA_ShowWithoutActivating);
    setObjectName(QStringLiteral("hoverTipCard"));
    setStyleSheet(QStringLiteral("#hoverTipCard { background: %1; border: 1px solid %2; border-radius: 8px; }")
                      .arg(theme().panel.name(), theme().borderStrong.name()));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 8, 10, 10);
    layout->setSpacing(4);
    auto *top = new QHBoxLayout;
    m_title = new QLabel(this);
    QFont f = m_title->font();
    f.setBold(true);
    m_title->setFont(f);
    m_key = new QLabel(this);
    m_key->setStyleSheet(QStringLiteral("QLabel { border: 1px solid %1; border-radius: 4px; padding: 0 5px; color: %2; }")
                             .arg(theme().border.name(), theme().text.name()));
    top->addWidget(m_title, 1);
    top->addWidget(m_key);
    layout->addLayout(top);
    m_text = new QLabel(this);
    m_text->setWordWrap(true);
    m_text->setFixedWidth(240);
    m_text->setStyleSheet(QStringLiteral("color: %1;").arg(theme().mutedText.name()));
    layout->addWidget(m_text);
    m_demo = new ToolDemo(this);
    layout->addWidget(m_demo);
}

void HoverTipCard::showFor(QWidget *anchor, const QString &title, const QString &key, const QString &text, const QString &demo)
{
    m_title->setText(title);
    m_key->setText(key);
    m_key->setVisible(!key.isEmpty());
    m_text->setText(text);
    m_demo->setDemo(demo);
    m_demo->setVisible(!demo.isEmpty());
    adjustSize();
    QPoint at = anchor->mapToGlobal(QPoint(0, anchor->height() + 4));
    if (const QScreen *s = anchor->screen()) {
        const QRect area = s->availableGeometry();
        at.setX(std::min(at.x(), area.right() - width()));
        if (at.y() + height() > area.bottom())
            at.setY(anchor->mapToGlobal(QPoint(0, 0)).y() - height() - 4);
    }
    move(at);
    show();
    raise();
}

// ----------------------------------------------------------------- hooking up

HoverTips::HoverTips(QToolBar *bar) : QObject(bar), m_bar(bar) {}

void HoverTips::install(QToolBar *bar)
{
    auto *tips = new HoverTips(bar);
    tips->hook();
    // Bars that are rebuilt (the options bar, at every tool change) get their new buttons hooked too.
    bar->installEventFilter(tips);
    connect(bar, &QToolBar::actionTriggered, tips, [tips] {
        if (tips->m_card)
            tips->m_card->hide();
    });
}

void HoverTips::hook()
{
    for (QAction *a : m_bar->actions())
        if (QWidget *w = m_bar->widgetForAction(a)) {
            w->removeEventFilter(this);
            w->installEventFilter(this);
        }
}

QString HoverTips::demoFor(const QString &actionText)
{
    const QString t = actionText.toLower().remove(QLatin1Char('&'));
    if (t.startsWith(QLatin1String("select")))
        return QStringLiteral("select");
    if (t.contains(QLatin1String("wall")))
        return QStringLiteral("wall");
    if (t.contains(QLatin1String("room")) && !t.contains(QLatin1String("roof")))
        return QStringLiteral("room");
    if (t.contains(QLatin1String("door")))
        return QStringLiteral("door");
    if (t.contains(QLatin1String("window")))
        return QStringLiteral("window");
    if (t.contains(QLatin1String("stair")))
        return QStringLiteral("stairs");
    if (t.contains(QLatin1String("cabinet")) || t.contains(QLatin1String("fixture")))
        return QStringLiteral("cabinets");
    if (t.contains(QLatin1String("outdoor")) || t.contains(QLatin1String("deck")))
        return QStringLiteral("outdoor");
    if (t.contains(QLatin1String("roof")))
        return QStringLiteral("roof");
    if (t.contains(QLatin1String("annotate")) || t.contains(QLatin1String("dimension")))
        return QStringLiteral("annotate");
    return {};
}

bool HoverTips::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_bar) {
        if (event->type() == QEvent::ActionAdded && !m_hookQueued) {
            m_hookQueued = true;
            QTimer::singleShot(0, this, [this] {
                m_hookQueued = false;
                if (m_bar)
                    hook();
            });
        } else if (event->type() == QEvent::ActionRemoved && m_card) {
            m_card->hide();
        }
        return false;
    }
    auto *button = qobject_cast<QToolButton *>(watched);
    if (!button)
        return false;
    switch (event->type()) {
    case QEvent::ToolTip: {
        QAction *a = button->defaultAction();
        if (!a)
            return false;
        if (!m_card)
            m_card = new HoverTipCard(button->window());
        // The hotkey: the action's own, one set for it ("hotkey"), or the one written in its tip "(W, ...)".
        QString key = a->shortcut().toString(QKeySequence::NativeText);
        if (key.isEmpty())
            key = a->property("hotkey").toString();
        QString text = a->toolTip();
        if (key.isEmpty()) {
            static const QRegularExpression paren(QStringLiteral("\\(([A-Z])(?:[,) ]| or)"));
            if (const auto m = paren.match(text); m.hasMatch())
                key = m.captured(1);
        }
        QString title = a->text().remove(QLatin1Char('&'));
        if (title.endsWith(QStringLiteral("…")))
            title.chop(1);
        const QString demo = a->property("hoverDemo").isValid() ? a->property("hoverDemo").toString() : demoFor(a->text());
        m_card->showFor(button, title, key, text, demo);
        return true;
    }
    case QEvent::Leave:
    case QEvent::MouseButtonPress:
    case QEvent::Hide:
        if (m_card)
            m_card->hide();
        break;
    default:
        break;
    }
    return false;
}
