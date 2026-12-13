#include "icons.h"
#include "theme.h"
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <cmath>

namespace {

// Each icon is drawn on a 24 x 24 grid.
void draw(QPainter &p, const QString &n, const QColor &c)
{
    QPen pen(c, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    QColor fill = c;
    fill.setAlphaF(0.22);
    auto filled = [&](const QPainterPath &path) {
        p.fillPath(path, fill);
        p.drawPath(path);
    };

    if (n == QLatin1String("polebarn")) {
        // A post-frame barn: gable roof on posts, with a big door.
        QPainterPath roof;
        roof.moveTo(2, 11); roof.lineTo(12, 3); roof.lineTo(22, 11);
        p.drawPath(roof);
        p.drawLine(QPointF(4.5, 9.5), QPointF(4.5, 21));
        p.drawLine(QPointF(19.5, 9.5), QPointF(19.5, 21));
        p.drawLine(QPointF(2, 21), QPointF(22, 21));
        QPainterPath door;
        door.addRect(QRectF(8, 13, 8, 8));
        filled(door);
        p.drawLine(QPointF(8, 13), QPointF(16, 21));
        p.drawLine(QPointF(16, 13), QPointF(8, 21));
    } else if (n == QLatin1String("select")) {
        QPainterPath a;
        a.moveTo(6, 3); a.lineTo(6, 19); a.lineTo(10, 15); a.lineTo(13, 21); a.lineTo(15.5, 20);
        a.lineTo(12.5, 14); a.lineTo(18, 14); a.closeSubpath();
        filled(a);
    } else if (n == QLatin1String("wall")) {
        // An L of thick wall with its two faces.
        QPainterPath w;
        w.moveTo(3, 4); w.lineTo(21, 4); w.lineTo(21, 9); w.lineTo(8, 9); w.lineTo(8, 21); w.lineTo(3, 21); w.closeSubpath();
        filled(w);
        p.drawLine(QPointF(5.5, 6.5), QPointF(5.5, 21));  // studs hint
    } else if (n == QLatin1String("room")) {
        p.drawRect(QRectF(3, 4, 18, 16));
        p.drawRect(QRectF(5, 6, 14, 12));
        p.drawLine(QPointF(9, 12), QPointF(15, 12));
        p.drawLine(QPointF(12, 9), QPointF(12, 15));
    } else if (n == QLatin1String("door")) {
        // Plan symbol: wall stubs, the slab and its swing.
        p.drawLine(QPointF(2, 20), QPointF(6, 20));
        p.drawLine(QPointF(19, 20), QPointF(22, 20));
        p.drawLine(QPointF(6, 20), QPointF(6, 6));
        p.drawArc(QRectF(-7, 7, 26, 26), 0 * 16, 90 * 16);
    } else if (n == QLatin1String("window")) {
        p.drawRect(QRectF(4, 3, 16, 18));
        p.drawLine(QPointF(4, 12), QPointF(20, 12));
        p.drawLine(QPointF(12, 3), QPointF(12, 21));
    } else if (n == QLatin1String("stairs")) {
        QPainterPath s;
        s.moveTo(3, 21); s.lineTo(3, 17); s.lineTo(8, 17); s.lineTo(8, 13); s.lineTo(13, 13); s.lineTo(13, 9);
        s.lineTo(18, 9); s.lineTo(18, 5); s.lineTo(21, 5); s.lineTo(21, 21); s.closeSubpath();
        filled(s);
    } else if (n == QLatin1String("cabinets")) {
        p.drawRect(QRectF(3, 8, 18, 13));
        p.drawLine(QPointF(2, 8), QPointF(22, 8));   // counter
        p.drawLine(QPointF(12, 8), QPointF(12, 21));
        p.drawLine(QPointF(9.5, 12), QPointF(9.5, 15));
        p.drawLine(QPointF(14.5, 12), QPointF(14.5, 15));
        p.drawRect(QRectF(5, 2, 14, 3.5));  // faucet/ wall cab hint
    } else if (n == QLatin1String("roof")) {
        QPainterPath r;
        r.moveTo(2, 13); r.lineTo(12, 4); r.lineTo(22, 13);
        p.drawPath(r);
        p.drawRect(QRectF(5, 12, 14, 9));
        p.drawRect(QRectF(10, 15, 4, 6));
    } else if (n == QLatin1String("roofplane")) {
        QPainterPath r;
        r.moveTo(3, 19); r.lineTo(21, 19); r.lineTo(17, 6); r.lineTo(7, 6); r.closeSubpath();
        filled(r);
        p.drawLine(QPointF(12, 17), QPointF(12, 9));  // slope arrow
        p.drawLine(QPointF(12, 9), QPointF(10, 11.5));
        p.drawLine(QPointF(12, 9), QPointF(14, 11.5));
    } else if (n == QLatin1String("foundation")) {
        p.drawLine(QPointF(2, 9), QPointF(22, 9));  // grade
        QPainterPath f;
        f.moveTo(8, 4); f.lineTo(12, 4); f.lineTo(12, 16); f.lineTo(15, 16); f.lineTo(15, 20); f.lineTo(5, 20); f.lineTo(5, 16); f.lineTo(8, 16); f.closeSubpath();
        filled(f);
    } else if (n == QLatin1String("outdoor")) {
        // A tree beside a deck.
        p.drawEllipse(QRectF(3, 3, 9, 9));
        p.drawLine(QPointF(7.5, 12), QPointF(7.5, 20));
        p.drawRect(QRectF(13, 14, 9, 6));
        p.drawLine(QPointF(16, 14), QPointF(16, 20));
        p.drawLine(QPointF(19, 14), QPointF(19, 20));
    } else if (n == QLatin1String("annotate")) {
        p.drawLine(QPointF(3, 8), QPointF(21, 8));
        p.drawLine(QPointF(3, 5), QPointF(3, 11));
        p.drawLine(QPointF(21, 5), QPointF(21, 11));
        p.drawLine(QPointF(3, 8), QPointF(6, 6)); p.drawLine(QPointF(3, 8), QPointF(6, 10));
        p.drawLine(QPointF(21, 8), QPointF(18, 6)); p.drawLine(QPointF(21, 8), QPointF(18, 10));
        p.drawLine(QPointF(5, 15), QPointF(19, 15));
        p.drawLine(QPointF(5, 19), QPointF(14, 19));
    } else if (n == QLatin1String("finishes")) {
        // A paint roller.
        p.drawRoundedRect(QRectF(3, 3, 15, 6), 1.5, 1.5);
        QPainterPath h;
        h.moveTo(18, 6); h.lineTo(21, 6); h.lineTo(21, 12); h.lineTo(12, 12); h.lineTo(12, 15);
        p.drawPath(h);
        p.drawRoundedRect(QRectF(10.5, 15, 3, 7), 1, 1);
    } else if (n == QLatin1String("costs")) {
        p.drawRect(QRectF(4, 2, 16, 20));
        QFont f = p.font();
        f.setPixelSize(13);
        f.setBold(true);
        p.setFont(f);
        p.drawText(QRectF(4, 3, 16, 19), Qt::AlignCenter, QStringLiteral("$"));
    } else if (n == QLatin1String("camera")) {
        // An elevation camera: an eye looking at a house front.
        p.drawEllipse(QRectF(2, 9, 7, 7));
        p.drawLine(QPointF(9, 12.5), QPointF(13, 12.5));
        p.drawLine(QPointF(11, 10.5), QPointF(13, 12.5));
        p.drawLine(QPointF(11, 14.5), QPointF(13, 12.5));
        QPainterPath h;
        h.moveTo(15, 21); h.lineTo(15, 10); h.lineTo(18.5, 6); h.lineTo(22, 10); h.lineTo(22, 21);
        p.drawPath(h);
    } else if (n == QLatin1String("terrain")) {
        // Rolling ground with contour lines and a survey stake.
        QPainterPath g;
        g.moveTo(2, 18); g.cubicTo(6, 10, 10, 10, 13, 14); g.cubicTo(16, 18, 19, 12, 22, 11);
        p.drawPath(g);
        QPainterPath c;
        c.moveTo(4, 21); c.cubicTo(8, 16, 11, 16, 14, 19); c.cubicTo(17, 21, 19, 17, 22, 16);
        p.drawPath(c);
        p.drawLine(QPointF(17, 3), QPointF(17, 12));
        p.drawLine(QPointF(17, 3), QPointF(21, 5));
        p.drawLine(QPointF(21, 5), QPointF(17, 7));
    } else if (n == QLatin1String("floors")) {
        // Stacked floor plates.
        for (double y : {6.0, 12.0, 18.0}) {
            QPainterPath f;
            f.moveTo(3, y + 2); f.lineTo(12, y - 2); f.lineTo(21, y + 2); f.lineTo(12, y + 6); f.closeSubpath();
            p.drawPath(f);
        }
    } else if (n == QLatin1String("modify")) {
        // Align: a guide line and two bars of different lengths, with an arrow.
        p.drawLine(QPointF(4, 3), QPointF(4, 21));
        p.drawRect(QRectF(6, 6, 13, 4));
        p.drawRect(QRectF(6, 14, 8, 4));
        p.drawLine(QPointF(17, 16), QPointF(21, 16));
        p.drawLine(QPointF(19, 14), QPointF(21, 16));
        p.drawLine(QPointF(19, 18), QPointF(21, 16));
    } else if (n == QLatin1String("drawings")) {
        // A sheet with a house elevation and a section bubble.
        p.drawRect(QRectF(3, 3, 18, 18));
        QPainterPath h;
        h.moveTo(6, 16); h.lineTo(6, 10); h.lineTo(10.5, 6.5); h.lineTo(15, 10); h.lineTo(15, 16); h.closeSubpath();
        p.drawPath(h);
        p.drawEllipse(QRectF(15.5, 14.5, 4, 4));
    } else if (n == QLatin1String("planset")) {
        // A stack of sheets with a title block.
        p.drawRect(QRectF(7, 3, 14, 17));
        p.drawLine(QPointF(4, 6), QPointF(4, 21.5));
        p.drawLine(QPointF(4, 21.5), QPointF(17, 21.5));
        p.drawLine(QPointF(16, 15), QPointF(16, 20));
        p.drawLine(QPointF(16, 15), QPointF(21, 15));
    } else if (n == QLatin1String("sketch")) {
        // A pencil over a wavy line.
        p.drawLine(QPointF(6, 18), QPointF(18, 6));
        p.drawLine(QPointF(9, 21), QPointF(21, 9));
        p.drawLine(QPointF(18, 6), QPointF(21, 9));
        p.drawLine(QPointF(6, 18), QPointF(5, 22));
        p.drawLine(QPointF(5, 22), QPointF(9, 21));
    } else if (n == QLatin1String("view3d")) {
        QPainterPath c;
        c.moveTo(12, 2.5); c.lineTo(20.5, 7); c.lineTo(20.5, 17); c.lineTo(12, 21.5); c.lineTo(3.5, 17); c.lineTo(3.5, 7); c.closeSubpath();
        p.drawPath(c);
        p.drawLine(QPointF(3.5, 7), QPointF(12, 11.5));
        p.drawLine(QPointF(20.5, 7), QPointF(12, 11.5));
        p.drawLine(QPointF(12, 11.5), QPointF(12, 21.5));
    }
}

QPixmap render(const QString &name, const QColor &c, int size, qreal dpr)
{
    QPixmap pm(int(size * dpr), int(size * dpr));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size / 24.0, size / 24.0);
    draw(p, name, c);
    return pm;
}

} // namespace

QIcon toolIcon(const QString &name)
{
    QIcon icon;
    for (qreal dpr : {1.0, 2.0}) {
        icon.addPixmap(render(name, theme().text, 24, dpr), QIcon::Normal, QIcon::Off);
        icon.addPixmap(render(name, theme().accentText, 24, dpr), QIcon::Normal, QIcon::On);
        icon.addPixmap(render(name, theme().mutedText, 24, dpr), QIcon::Disabled, QIcon::Off);
    }
    return icon;
}
