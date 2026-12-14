#include "drawingtab.h"

#include "document.h"

#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QToolTip>

DrawingTab::DrawingTab(Document *doc, Renderer render, QWidget *parent) : QWidget(parent), m_render(std::move(render))
{
    setAutoFillBackground(false);
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(120);  // a burst of edits redraws once
    connect(m_timer, &QTimer::timeout, this, [this] {
        if (!isVisible())
            return;
        m_pixmap = m_render(size(), devicePixelRatioF());
        m_dirty = false;
        update();
    });
    connect(doc, &Document::changed, this, &DrawingTab::markDirty);
}

void DrawingTab::markDirty()
{
    m_dirty = true;
    if (isVisible())
        m_timer->start();
}

void DrawingTab::resizeEvent(QResizeEvent *)
{
    markDirty();
}

void DrawingTab::showEvent(QShowEvent *)
{
    if (m_dirty || m_pixmap.isNull())
        m_timer->start(0);
}

void DrawingTab::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Qt::white);
    if (!m_pixmap.isNull())
        p.drawPixmap(QPointF(0, 0), m_pixmap);
    if (m_pixmap.isNull() || m_dirty) {
        p.setPen(QColor(0x8a, 0x84, 0x7c));
        if (m_pixmap.isNull())
            p.drawText(rect(), Qt::AlignCenter, tr("Drawing…"));
    }
}

void DrawingTab::setMouseHandlers(ClickHandler click, HoverHandler hover)
{
    m_click = std::move(click);
    m_hover = std::move(hover);
    setMouseTracking(bool(m_hover));
    setFocusPolicy(m_click ? Qt::ClickFocus : Qt::NoFocus);
}

void DrawingTab::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_click && !m_dirty)
        m_click(event->position(), event->globalPosition().toPoint(), event->button());
    else
        QWidget::mouseReleaseEvent(event);
}

void DrawingTab::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_hover || m_dirty) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    const QString tip = m_hover(event->position());
    setCursor(tip.isEmpty() ? Qt::ArrowCursor : Qt::PointingHandCursor);
    if (tip.isEmpty())
        QToolTip::hideText();
    else
        QToolTip::showText(event->globalPosition().toPoint() + QPoint(14, 18), tip, this);
}
