#include "drawingtab.h"

#include "document.h"

#include <QPainter>
#include <QTimer>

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
