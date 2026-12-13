#pragma once
// A view tab that shows a drawing worked out from the plan (an elevation, the
// building section, ...), redrawn to fit whenever the plan changes or the tab
// is resized. It renders only while it is on screen.
#include <QPixmap>
#include <QWidget>
#include <functional>

class Document;
class QTimer;

class DrawingTab : public QWidget {
    Q_OBJECT
public:
    // `render` draws the drawing to fit `size` (logical pixels) at `dpr`, on white.
    using Renderer = std::function<QPixmap(QSize size, qreal dpr)>;
    DrawingTab(Document *doc, Renderer render, QWidget *parent = nullptr);

    void markDirty();

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void showEvent(QShowEvent *) override;

private:
    Renderer m_render;
    QPixmap m_pixmap;
    bool m_dirty = true;
    QTimer *m_timer = nullptr;
};
