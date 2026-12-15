#include "icons.h"
#include "theme.h"
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QtMath>
#include <cmath>
#include <vector>

namespace {

// Each icon is drawn on a 24 x 24 grid. Sub-tool icons (wall types, door and
// window styles, stair shapes, ...) are named "<kind>-<version>".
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
    } else if (n == QLatin1String("eyedropper")) {
        // A dropper: bulb up and to the right, glass tube down to a tip.
        QPainterPath bulb;
        bulb.addRoundedRect(QRectF(15, 2.5, 6.5, 6.5), 3.2, 3.2);
        filled(bulb);
        p.drawLine(QPointF(13, 8.5), QPointF(15.5, 11));    // collar
        p.drawLine(QPointF(14.5, 9.5), QPointF(5.5, 18.5));
        p.drawLine(QPointF(16, 11), QPointF(7, 20));
        p.drawLine(QPointF(5.5, 18.5), QPointF(3, 21));
        p.drawLine(QPointF(7, 20), QPointF(3, 21));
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
    } else if (n.startsWith(QLatin1String("wall-"))) {
        // Wall types, drawn as a short run of wall in plan.
        const QString k = n.mid(5);
        if (k == QLatin1String("divider")) {
            // A room divider: a dashed line between two room corners.
            QPen dash = pen;
            dash.setStyle(Qt::CustomDashLine);
            dash.setDashPattern({2.2, 1.6});
            p.setPen(dash);
            p.drawLine(QPointF(12, 3), QPointF(12, 21));
            p.setPen(pen);
            p.drawLine(QPointF(3, 3), QPointF(21, 3));
            p.drawLine(QPointF(3, 21), QPointF(21, 21));
        } else if (k == QLatin1String("half")) {
            // In elevation: a low wall with a cap, a person-height line dashed above.
            QPainterPath w;
            w.addRect(QRectF(4, 13, 16, 8));
            filled(w);
            p.drawLine(QPointF(3, 13), QPointF(21, 13));
            QPen dash = pen;
            dash.setStyle(Qt::DashLine);
            dash.setWidthF(1.1);
            p.setPen(dash);
            p.drawLine(QPointF(4, 5), QPointF(20, 5));
            p.setPen(pen);
        } else {
            const double t = k == QLatin1String("ext") ? 10 : k == QLatin1String("ext4") ? 7 : k == QLatin1String("plumb") ? 10 : 5;
            const double y = 13 - t / 2;
            QPainterPath w;
            w.addRect(QRectF(2.5, y, 19, t));
            if (k.startsWith(QLatin1String("ext"))) {
                filled(w);
                // Siding on the outside face.
                for (double x = 3.5; x < 21; x += 4.5)
                    p.drawLine(QPointF(x, y - 3), QPointF(x + 2.5, y - 3));
            } else {
                p.drawPath(w);
            }
            if (k == QLatin1String("plumb")) {
                p.setBrush(c);
                p.drawEllipse(QPointF(8, 13), 2.2, 2.2);
                p.drawEllipse(QPointF(16, 13), 2.2, 2.2);
                p.setBrush(Qt::NoBrush);
            }
        }
    } else if (n == QLatin1String("room-rect")) {
        p.drawRect(QRectF(3.5, 5, 17, 14));
        p.setBrush(c);
        for (QPointF q : {QPointF(3.5, 5), QPointF(20.5, 19)})
            p.drawEllipse(q, 2, 2);
    } else if (n == QLatin1String("room-any")) {
        QPainterPath r;
        r.moveTo(3.5, 4); r.lineTo(13, 4); r.lineTo(13, 11); r.lineTo(20.5, 11); r.lineTo(20.5, 20); r.lineTo(3.5, 20); r.closeSubpath();
        filled(r);
        p.setBrush(c);
        for (QPointF q : {QPointF(3.5, 4), QPointF(13, 4), QPointF(13, 11), QPointF(20.5, 11), QPointF(20.5, 20), QPointF(3.5, 20)})
            p.drawEllipse(q, 1.5, 1.5);
    } else if (n == QLatin1String("room-preset")) {
        // A room with a bed in it.
        p.drawRect(QRectF(3, 3, 18, 18));
        QPainterPath bed;
        bed.addRoundedRect(QRectF(7, 7, 10, 12), 1.5, 1.5);
        filled(bed);
        p.drawLine(QPointF(7, 10.5), QPointF(17, 10.5));
    } else if (n == QLatin1String("room-closet")) {
        // A small room with a shelf and hanging rod.
        p.drawRect(QRectF(3, 4, 18, 16));
        QPainterPath shelf;
        shelf.addRect(QRectF(3, 4, 18, 4));
        filled(shelf);
        p.drawLine(QPointF(3, 10.5), QPointF(21, 10.5));
        for (double x : {7.0, 11.0, 15.0})
            p.drawLine(QPointF(x, 10.5), QPointF(x + 1.5, 15));
    } else if (n == QLatin1String("room-walls")) {
        // A room ringed by thick walls.
        QPainterPath w;
        w.addRect(QRectF(3, 4, 18, 16));
        w.addRect(QRectF(6, 7, 12, 10));
        w.setFillRule(Qt::OddEvenFill);
        filled(w);
    } else if (n.startsWith(QLatin1String("door-"))) {
        const QString k = n.mid(5);
        auto stubs = [&](double a, double b) {
            QPainterPath s;
            s.addRect(QRectF(1.5, 17, a - 1.5, 4));
            s.addRect(QRectF(b, 17, 22.5 - b, 4));
            filled(s);
        };
        if (k == QLatin1String("hinged")) {
            stubs(5, 20);
            p.drawLine(QPointF(5, 19), QPointF(5, 4));
            p.drawArc(QRectF(-10, 4, 30, 30), 0 * 16, 90 * 16);
        } else if (k == QLatin1String("double")) {
            stubs(3.5, 20.5);
            p.drawLine(QPointF(3.5, 19), QPointF(3.5, 11));
            p.drawLine(QPointF(20.5, 19), QPointF(20.5, 11));
            p.drawArc(QRectF(-4.5, 11, 16, 16), 0 * 16, 90 * 16);
            p.drawArc(QRectF(12.5, 11, 16, 16), 90 * 16, 90 * 16);
        } else if (k == QLatin1String("sliding")) {
            stubs(3.5, 20.5);
            p.drawRect(QRectF(3.5, 16, 10, 2));
            p.drawRect(QRectF(10.5, 19, 10, 2));
            p.drawLine(QPointF(8, 9), QPointF(17, 9));
            p.drawLine(QPointF(17, 9), QPointF(14.5, 7));
            p.drawLine(QPointF(17, 9), QPointF(14.5, 11));
        } else if (k == QLatin1String("pocket")) {
            stubs(12, 20.5);
            QPen dash = pen;
            dash.setStyle(Qt::DotLine);
            p.setPen(dash);
            p.drawLine(QPointF(2, 19), QPointF(11, 19));
            p.setPen(pen);
            p.drawRect(QRectF(9, 18, 7, 2));
            p.drawLine(QPointF(16, 10), QPointF(8, 10));
            p.drawLine(QPointF(8, 10), QPointF(10.5, 8));
            p.drawLine(QPointF(8, 10), QPointF(10.5, 12));
        } else if (k == QLatin1String("bifold")) {
            stubs(3.5, 20.5);
            QPainterPath z;
            z.moveTo(3.5, 19); z.lineTo(7.75, 12); z.lineTo(12, 19); z.lineTo(16.25, 12); z.lineTo(20.5, 19);
            p.drawPath(z);
        } else if (k == QLatin1String("garage")) {
            // In elevation: a sectional door under a header.
            p.drawLine(QPointF(2, 5), QPointF(22, 5));
            p.drawRect(QRectF(4, 7, 16, 14));
            for (double y : {10.5, 14.0, 17.5})
                p.drawLine(QPointF(4, y), QPointF(20, y));
        } else if (k == QLatin1String("cased")) {
            // In elevation: a trimmed opening with no door.
            p.drawRect(QRectF(5, 4, 14, 17));
            p.drawRect(QRectF(7.5, 6.5, 9, 14.5));
        } else if (k == QLatin1String("passthrough")) {
            // In elevation: an opening at counter height with a stool.
            p.drawLine(QPointF(2, 21), QPointF(22, 21));
            QPainterPath o;
            o.addRect(QRectF(6, 4, 12, 8));
            filled(o);
            p.drawLine(QPointF(4.5, 12.5), QPointF(19.5, 12.5));
        } else if (k == QLatin1String("niche")) {
            // In elevation: a shallow recess with a shelf.
            QPainterPath o;
            o.addRect(QRectF(7, 6, 10, 12));
            filled(o);
            p.drawLine(QPointF(7, 12), QPointF(17, 12));
        } else if (k == QLatin1String("barn") || k == QLatin1String("doublebarn")) {
            // In elevation: a track over the opening and plank leaves with a brace.
            p.drawLine(QPointF(1.5, 4), QPointF(22.5, 4));
            const bool pair = k == QLatin1String("doublebarn");
            const std::vector<std::pair<double, double>> leaves =
                pair ? std::vector<std::pair<double, double>>{{4, 11.75}, {12.25, 20}} : std::vector<std::pair<double, double>>{{6, 18}};
            for (const auto &[x0, x1] : leaves) {
                p.drawRect(QRectF(x0, 6, x1 - x0, 15));
                p.drawLine(QPointF(x0, 20), QPointF(x1, 7));
            }
        } else if (k == QLatin1String("dutch")) {
            // In plan: a swing like a hinged door; the leaf split across the middle.
            stubs(5, 20);
            p.drawLine(QPointF(5, 19), QPointF(5, 4));
            p.drawArc(QRectF(-10, 4, 30, 30), 0 * 16, 90 * 16);
            p.drawLine(QPointF(3, 11.5), QPointF(7, 11.5));
        } else if (k == QLatin1String("entry")) {
            // In plan: a door between two sidelights.
            stubs(3, 21);
            p.drawLine(QPointF(3, 19), QPointF(7.5, 19));
            p.drawLine(QPointF(16.5, 19), QPointF(21, 19));
            p.drawLine(QPointF(7.5, 19), QPointF(7.5, 10));
            p.drawArc(QRectF(-1.5, 10, 18, 18), 0 * 16, 90 * 16);
        } else if (k == QLatin1String("multislide")) {
            // In plan: panels on stepped tracks.
            stubs(2.5, 21.5);
            for (int i = 0; i < 4; ++i)
                p.drawLine(QPointF(2.5 + i * 4.75, 15.5 + i * 1.5), QPointF(2.5 + (i + 1) * 4.75 + 1, 15.5 + i * 1.5));
            p.drawLine(QPointF(8, 9), QPointF(17, 9));
            p.drawLine(QPointF(17, 9), QPointF(14.5, 7));
            p.drawLine(QPointF(17, 9), QPointF(14.5, 11));
        } else if (k == QLatin1String("folding")) {
            // In plan: glass panels folding up in a zig-zag.
            stubs(2.5, 21.5);
            QPainterPath z;
            z.moveTo(2.5, 19); z.lineTo(5, 12); z.lineTo(7.5, 19); z.lineTo(10, 12); z.lineTo(12.5, 19);
            p.drawPath(z);
            p.drawLine(QPointF(12.5, 19), QPointF(21.5, 19));
        } else if (k == QLatin1String("doublepocket")) {
            // In plan: two doors meeting in the middle, their pockets dotted.
            stubs(8, 16);
            QPen dash = pen;
            dash.setStyle(Qt::DotLine);
            p.setPen(dash);
            p.drawLine(QPointF(1, 19), QPointF(7.5, 19));
            p.drawLine(QPointF(16.5, 19), QPointF(23, 19));
            p.setPen(pen);
            p.drawRect(QRectF(5, 18, 6.75, 2));
            p.drawRect(QRectF(12.25, 18, 6.75, 2));
        }
    } else if (n.startsWith(QLatin1String("window-"))) {
        // Windows in elevation.
        const QString k = n.mid(7);
        if (k == QLatin1String("round")) {
            p.drawEllipse(QPointF(12, 12), 9, 9);
            p.drawEllipse(QPointF(12, 12), 6.5, 6.5);
            p.drawLine(QPointF(12, 5.5), QPointF(12, 18.5));
            p.drawLine(QPointF(5.5, 12), QPointF(18.5, 12));
        } else if (k == QLatin1String("archtop")) {
            QPainterPath arch;
            arch.moveTo(4, 21); arch.lineTo(4, 11); arch.arcTo(QRectF(4, 3, 16, 16), 180, -180); arch.lineTo(20, 21); arch.closeSubpath();
            p.drawPath(arch);
            p.drawLine(QPointF(4, 11), QPointF(20, 11));
            for (double a : {45.0, 90.0, 135.0}) {
                const double r = qDegreesToRadians(a);
                p.drawLine(QPointF(12, 11), QPointF(12 + 8 * std::cos(r), 11 - 8 * std::sin(r)));
            }
        } else {
            p.drawRect(QRectF(4, 3, 16, 18));
        }
        if (k == QLatin1String("fixed")) {
            QPainterPath g;
            g.addRect(QRectF(6.5, 5.5, 11, 13));
            filled(g);
        } else if (k == QLatin1String("sliding")) {
            p.drawLine(QPointF(12, 3), QPointF(12, 21));
            p.drawLine(QPointF(14, 12), QPointF(18.5, 12));
            p.drawLine(QPointF(18.5, 12), QPointF(16.5, 10));
            p.drawLine(QPointF(18.5, 12), QPointF(16.5, 14));
        } else if (k == QLatin1String("casement")) {
            // The hinge-side triangle, as on elevations.
            QPen dash = pen;
            dash.setStyle(Qt::DashLine);
            dash.setWidthF(1.1);
            p.setPen(dash);
            p.drawLine(QPointF(20, 3), QPointF(4, 12));
            p.drawLine(QPointF(4, 12), QPointF(20, 21));
            p.setPen(pen);
        } else if (k == QLatin1String("awning") || k == QLatin1String("hopper")) {
            // The hinge-side triangle: pointing up to the top hinge (awning) or down to the bottom one (hopper).
            QPen dash = pen;
            dash.setStyle(Qt::DashLine);
            dash.setWidthF(1.1);
            p.setPen(dash);
            const bool awning = k == QLatin1String("awning");
            const double hinge = awning ? 3 : 21, free = awning ? 21 : 3;
            p.drawLine(QPointF(4, free), QPointF(12, hinge));
            p.drawLine(QPointF(12, hinge), QPointF(20, free));
            p.setPen(pen);
        } else if (k == QLatin1String("singlehung")) {
            p.drawLine(QPointF(4, 12), QPointF(20, 12));
            p.drawLine(QPointF(12, 19.5), QPointF(12, 14.5));
            p.drawLine(QPointF(12, 14.5), QPointF(10, 16.5));
            p.drawLine(QPointF(12, 14.5), QPointF(14, 16.5));
            QPainterPath g;
            g.addRect(QRectF(6.5, 5.5, 11, 4));
            filled(g);
        } else if (k == QLatin1String("doublehung")) {
            p.drawLine(QPointF(4, 12), QPointF(20, 12));
            p.drawLine(QPointF(12, 19), QPointF(12, 14.5));
            p.drawLine(QPointF(12, 14.5), QPointF(10, 16.5));
            p.drawLine(QPointF(12, 14.5), QPointF(14, 16.5));
        }
    } else if (n.startsWith(QLatin1String("stair-"))) {
        // Stair shapes in plan, with the up arrow; "-r" versions turn right.
        QString k = n.mid(6);
        const bool right = k.endsWith(QLatin1String("-r"));
        if (right) {
            k.chop(2);
            p.translate(24, 0);
            p.scale(-1, 1);
        }
        auto treads = [&](QRectF r, bool vertical, int count) {
            p.drawRect(r);
            for (int i = 1; i < count; ++i) {
                if (vertical) {
                    const double y = r.bottom() - r.height() * i / count;
                    p.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
                } else {
                    const double x = r.left() + r.width() * i / count;
                    p.drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
                }
            }
        };
        auto arrowHead = [&](QPointF tip, QPointF dir) {
            const QPointF side(-dir.y(), dir.x());
            p.drawLine(tip, tip - dir * 2.5 + side * 2);
            p.drawLine(tip, tip - dir * 2.5 - side * 2);
        };
        if (k == QLatin1String("straight")) {
            treads(QRectF(6.5, 2.5, 11, 19), true, 6);
        } else if (k == QLatin1String("landing")) {
            treads(QRectF(6.5, 14, 11, 7.5), true, 3);
            p.drawRect(QRectF(6.5, 9.5, 11, 4.5));
            treads(QRectF(6.5, 2.5, 11, 7), true, 2);
        } else if (k == QLatin1String("l")) {
            treads(QRectF(14, 9, 7, 12.5), true, 4);
            p.drawRect(QRectF(14, 2.5, 7, 6.5));
            treads(QRectF(3, 2.5, 11, 6.5), false, 3);
            arrowHead(QPointF(4, 5.75), QPointF(-1, 0));
        } else if (k == QLatin1String("winder")) {
            treads(QRectF(14, 9, 7, 12.5), true, 4);
            p.drawRect(QRectF(14, 2.5, 7, 6.5));
            p.drawLine(QPointF(14, 9), QPointF(21, 2.5));
            p.drawLine(QPointF(14, 9), QPointF(17.5, 2.5));
            treads(QRectF(3, 2.5, 11, 6.5), false, 3);
            arrowHead(QPointF(4, 5.75), QPointF(-1, 0));
        } else if (k == QLatin1String("u")) {
            treads(QRectF(13, 8, 8, 13.5), true, 4);
            p.drawRect(QRectF(3, 2.5, 18, 5.5));
            treads(QRectF(3, 8, 8, 13.5), false, 1);
            for (int i = 1; i < 4; ++i)
                p.drawLine(QPointF(3, 8 + 13.5 * i / 4), QPointF(11, 8 + 13.5 * i / 4));
            arrowHead(QPointF(7, 20), QPointF(0, 1));
        }
        if (k == QLatin1String("straight") || k == QLatin1String("landing"))
            arrowHead(QPointF(12, 3.5), QPointF(0, -1));
    } else if (n.startsWith(QLatin1String("outdoor-"))) {
        const QString k = n.mid(8);
        if (k == QLatin1String("deck")) {
            // Deck boards with a railing on three sides.
            QPainterPath d;
            d.addRect(QRectF(3, 6, 18, 15));
            filled(d);
            for (double y = 9; y < 21; y += 3)
                p.drawLine(QPointF(3, y), QPointF(21, y));
            p.drawLine(QPointF(2, 3), QPointF(22, 3));  // house wall
        } else if (k == QLatin1String("patio")) {
            QPainterPath d;
            d.addRect(QRectF(3, 4, 18, 16));
            filled(d);
            p.drawLine(QPointF(12, 4), QPointF(12, 20));
            p.drawLine(QPointF(3, 12), QPointF(21, 12));
        } else if (k == QLatin1String("pavers")) {
            p.drawRect(QRectF(3, 4, 18, 16));
            for (double y : {8.0, 12.0, 16.0})
                p.drawLine(QPointF(3, y), QPointF(21, y));
            for (int row = 0; row < 4; ++row)
                for (double x = (row % 2 ? 6.0 : 9.0); x < 21; x += 6)
                    p.drawLine(QPointF(x, 4 + row * 4), QPointF(x, 8 + row * 4));
        } else if (k == QLatin1String("walk")) {
            QPainterPath w;
            w.moveTo(4, 22); w.lineTo(4, 12); w.cubicTo(4, 6, 8, 4, 14, 4); w.lineTo(21, 4);
            w.lineTo(21, 10); w.lineTo(14, 10); w.cubicTo(11, 10, 10, 11, 10, 14); w.lineTo(10, 22);
            filled(w);
            p.drawLine(QPointF(4, 16), QPointF(10, 16));
            p.drawLine(QPointF(16, 4), QPointF(16, 10));
        } else if (k == QLatin1String("driveway")) {
            QPainterPath d;
            d.addRect(QRectF(5, 2.5, 14, 19));
            filled(d);
            // A car seen from above.
            p.drawRoundedRect(QRectF(8.5, 7, 7, 11), 2, 2);
            p.drawLine(QPointF(8.5, 10), QPointF(15.5, 10));
        } else if (k == QLatin1String("shed")) {
            QPainterPath r;
            r.moveTo(3, 11); r.lineTo(12, 4); r.lineTo(21, 11);
            p.drawPath(r);
            p.drawRect(QRectF(5, 10, 14, 11));
            p.drawRect(QRectF(9, 14, 6, 7));
        }
    } else if (n == QLatin1String("shape-rect")) {
        QPen dash = pen;
        dash.setStyle(Qt::DashLine);
        p.setPen(dash);
        p.drawRect(QRectF(4, 6, 16, 12));
        p.setPen(pen);
        p.setBrush(c);
        p.drawEllipse(QPointF(4, 6), 2, 2);
        p.drawEllipse(QPointF(20, 18), 2, 2);
    } else if (n == QLatin1String("shape-any")) {
        QPainterPath s;
        s.moveTo(4, 18); s.lineTo(6, 6); s.lineTo(14, 4); s.cubicTo(22, 6, 22, 14, 19, 19); s.closeSubpath();
        p.drawPath(s);
        p.setBrush(c);
        for (QPointF q : {QPointF(4, 18), QPointF(6, 6), QPointF(14, 4), QPointF(19, 19)})
            p.drawEllipse(q, 1.5, 1.5);
    } else if (n.startsWith(QLatin1String("pitch-"))) {
        // A roof slope drawn to its rise over a 12 run, with a small run and rise mark.
        const double rise = n.mid(6).toDouble();
        const double run = 18, h = std::max(1.5, run * rise / 12.0 * 0.85);
        const double base = 20, top = base - std::min(h, 16.0);
        QPainterPath t;
        t.moveTo(3, base); t.lineTo(21, base); t.lineTo(21, top); t.closeSubpath();
        filled(t);
    } else if (n == QLatin1String("dimension")) {
        p.drawLine(QPointF(3, 12), QPointF(21, 12));
        p.drawLine(QPointF(3, 7), QPointF(3, 17));
        p.drawLine(QPointF(21, 7), QPointF(21, 17));
        p.drawLine(QPointF(1.5, 13.5), QPointF(4.5, 10.5));
        p.drawLine(QPointF(19.5, 13.5), QPointF(22.5, 10.5));
    } else if (n == QLatin1String("note")) {
        QFont f = p.font();
        f.setPixelSize(15);
        f.setBold(true);
        p.setFont(f);
        p.drawText(QRectF(2, 1, 11, 14), Qt::AlignCenter, QStringLiteral("T"));
        p.drawLine(QPointF(14, 7), QPointF(21, 7));
        p.drawLine(QPointF(14, 11), QPointF(21, 11));
        p.drawLine(QPointF(4, 16), QPointF(21, 16));
        p.drawLine(QPointF(4, 20), QPointF(16, 20));
    } else if (n == QLatin1String("leader")) {
        p.drawLine(QPointF(12, 5), QPointF(21, 5));
        p.drawLine(QPointF(12, 9), QPointF(18, 9));
        p.drawLine(QPointF(11, 7), QPointF(4, 19));
        QPainterPath head;
        head.moveTo(3, 21); head.lineTo(3.6, 16.4); head.lineTo(6.8, 18.3); head.closeSubpath();
        p.fillPath(head, c);
    } else if (n == QLatin1String("lock")) {
        // A padlock.
        p.drawRoundedRect(QRectF(5, 11, 14, 10), 2, 2);
        QPainterPath shackle;
        shackle.moveTo(8, 11);
        shackle.lineTo(8, 8);
        shackle.arcTo(QRectF(8, 3, 8, 9), 180, -180);
        shackle.lineTo(16, 11);
        p.drawPath(shackle);
    } else if (n == QLatin1String("measure")) {
        // A tape measure: the case and its blade pulled out.
        p.drawRoundedRect(QRectF(2, 7, 11, 11), 2.5, 2.5);
        p.drawEllipse(QPointF(7.5, 12.5), 2, 2);
        p.drawLine(QPointF(13, 15), QPointF(22, 15));
        p.drawLine(QPointF(22, 13), QPointF(22, 17));
        for (double x : {15.5, 18.5})
            p.drawLine(QPointF(x, 15), QPointF(x, 13.5));
    } else if (n == QLatin1String("refpoint")) {
        p.drawEllipse(QPointF(12, 12), 5, 5);
        p.drawLine(QPointF(12, 2), QPointF(12, 22));
        p.drawLine(QPointF(2, 12), QPointF(22, 12));
    } else if (n == QLatin1String("autodims")) {
        // A house outline with dimension strings on two sides.
        QPainterPath h;
        h.moveTo(8, 8); h.lineTo(21, 8); h.lineTo(21, 21); h.lineTo(8, 21); h.closeSubpath();
        filled(h);
        p.drawLine(QPointF(8, 3.5), QPointF(21, 3.5));
        p.drawLine(QPointF(8, 2), QPointF(8, 5));
        p.drawLine(QPointF(21, 2), QPointF(21, 5));
        p.drawLine(QPointF(3.5, 8), QPointF(3.5, 21));
        p.drawLine(QPointF(2, 8), QPointF(5, 8));
        p.drawLine(QPointF(2, 21), QPointF(5, 21));
    } else if (n == QLatin1String("callout")) {
        // A detail bubble: number over sheet, with its leader.
        p.drawEllipse(QPointF(14, 10), 7, 7);
        p.drawLine(QPointF(7, 10), QPointF(21, 10));
        p.drawLine(QPointF(9, 15), QPointF(3, 21));
    } else if (n == QLatin1String("snap")) {
        // A magnet.
        QPainterPath m;
        m.moveTo(5, 4); m.lineTo(5, 13); m.cubicTo(5, 22, 19, 22, 19, 13); m.lineTo(19, 4);
        m.lineTo(15, 4); m.lineTo(15, 13); m.cubicTo(15, 17, 9, 17, 9, 13); m.lineTo(9, 4); m.closeSubpath();
        p.drawPath(m);
        p.fillRect(QRectF(5, 4, 4, 4), c);
        p.fillRect(QRectF(15, 4, 4, 4), c);
    } else if (n == QLatin1String("metric")) {
        // A ruler.
        QPainterPath r;
        r.addRect(QRectF(2.5, 8, 19, 8));
        filled(r);
        for (int i = 1; i < 6; ++i)
            p.drawLine(QPointF(2.5 + i * 19 / 6.0, 8), QPointF(2.5 + i * 19 / 6.0, i % 2 ? 11 : 13));
    } else if (n == QLatin1String("darkplan")) {
        // A crescent moon.
        QPainterPath moon;
        moon.addEllipse(QPointF(12, 12), 8, 8);
        QPainterPath bite;
        bite.addEllipse(QPointF(16.5, 8.5), 7, 7);
        filled(moon.subtracted(bite));
    } else if (n == QLatin1String("bumpout")) {
        // A wall with a stretch pulled out, and the arrow it moved by.
        QPainterPath w;
        w.moveTo(2, 18); w.lineTo(7, 18); w.lineTo(7, 9); w.lineTo(17, 9); w.lineTo(17, 18); w.lineTo(22, 18);
        p.drawPath(w);
        QPen dash = pen;
        dash.setStyle(Qt::DotLine);
        p.setPen(dash);
        p.drawLine(QPointF(7, 18), QPointF(17, 18));
        p.setPen(pen);
        p.drawLine(QPointF(12, 16.5), QPointF(12, 11.5));
        p.drawLine(QPointF(12, 11.5), QPointF(10, 13.5));
        p.drawLine(QPointF(12, 11.5), QPointF(14, 13.5));
    } else if (n.startsWith(QLatin1String("wallshape-"))) {
        // How a wall is drawn: click to click, three points on a curve, or from a centre.
        const QString k = n.mid(10);
        QPointF dots[3];
        int count = 0;
        if (k == QLatin1String("straight")) {
            p.drawLine(QPointF(4, 19), QPointF(20, 5));
            dots[count++] = QPointF(4, 19);
            dots[count++] = QPointF(20, 5);
        } else if (k == QLatin1String("arc")) {
            QPainterPath a;
            a.moveTo(3, 19); a.quadTo(12, 1, 21, 19);
            p.drawPath(a);
            dots[count++] = QPointF(3, 19);
            dots[count++] = QPointF(12, 10);
            dots[count++] = QPointF(21, 19);
        } else {
            p.drawArc(QRectF(4, 4, 32, 32), 90 * 16, 90 * 16);
            QPen dash = pen;
            dash.setStyle(Qt::DotLine);
            p.setPen(dash);
            p.drawLine(QPointF(20, 20), QPointF(20, 4));
            p.drawLine(QPointF(20, 20), QPointF(4, 20));
            p.setPen(pen);
            dots[count++] = QPointF(20, 20);
        }
        p.setBrush(c);
        for (int i = 0; i < count; ++i)
            p.drawEllipse(dots[i], 1.6, 1.6);
        p.setBrush(Qt::NoBrush);
    } else if (n == QLatin1String("beam") || n == QLatin1String("beam-auto")) {
        // In plan: a beam (dashed double line) between two posts.
        QPen dash = pen;
        dash.setStyle(Qt::DashLine);
        dash.setWidthF(1.2);
        p.setPen(dash);
        p.drawLine(QPointF(5, 10.5), QPointF(19, 10.5));
        p.drawLine(QPointF(5, 14.5), QPointF(19, 14.5));
        p.setPen(pen);
        QPainterPath posts;
        posts.addRect(QRectF(2, 9.5, 4, 6));
        posts.addRect(QRectF(18, 9.5, 4, 6));
        filled(posts);
        if (n == QLatin1String("beam-auto")) {
            p.drawLine(QPointF(19, 1.5), QPointF(19, 6.5));
            p.drawLine(QPointF(16.5, 4), QPointF(21.5, 4));
        }
    } else if (n == QLatin1String("beam-dropped")) {
        // In section: joists sitting on top of the beam.
        QPainterPath b;
        b.addRect(QRectF(8, 11, 8, 10));
        filled(b);
        p.drawLine(QPointF(2, 7), QPointF(22, 7));
        p.drawLine(QPointF(2, 11), QPointF(22, 11));
    } else if (n == QLatin1String("beam-flush")) {
        // In section: the beam's top level with the joists hung beside it.
        QPainterPath b;
        b.addRect(QRectF(8.5, 5, 7, 15));
        filled(b);
        p.drawLine(QPointF(2, 5), QPointF(8.5, 5));
        p.drawLine(QPointF(2, 11), QPointF(8.5, 11));
        p.drawLine(QPointF(15.5, 5), QPointF(22, 5));
        p.drawLine(QPointF(15.5, 11), QPointF(22, 11));
    } else if (n == QLatin1String("curvedbay")) {
        // A wall with a stretch bowed out in a curve.
        QPainterPath w;
        w.moveTo(2, 18); w.lineTo(6, 18); w.cubicTo(6, 6, 18, 6, 18, 18); w.lineTo(22, 18);
        p.drawPath(w);
        QPen dash = pen;
        dash.setStyle(Qt::DotLine);
        p.setPen(dash);
        p.drawLine(QPointF(6, 18), QPointF(18, 18));
        p.setPen(pen);
    } else if (n == QLatin1String("room-split")) {
        p.drawRect(QRectF(3, 4, 18, 16));
        QPainterPath w;
        w.addRect(QRectF(11, 4, 2.5, 16));
        filled(w);
    } else if (n == QLatin1String("room-connect")) {
        // Two rooms with a door between them.
        p.drawRect(QRectF(2, 5, 10, 14));
        p.drawRect(QRectF(12, 5, 10, 14));
        p.setCompositionMode(QPainter::CompositionMode_Clear);
        p.fillRect(QRectF(10.8, 9, 2.4, 6), Qt::transparent);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.drawArc(QRectF(6, 9, 12, 12), 90 * 16, 90 * 16);
        p.drawLine(QPointF(12, 9), QPointF(12, 15));
    } else if (n == QLatin1String("layout-kitchen")) {
        // An L of base cabinets with a sink and range, and an island.
        QPainterPath l;
        l.moveTo(3, 3); l.lineTo(21, 3); l.lineTo(21, 8); l.lineTo(8, 8); l.lineTo(8, 21); l.lineTo(3, 21); l.closeSubpath();
        filled(l);
        p.drawRoundedRect(QRectF(12, 4.3, 5, 2.4), 1, 1);
        p.drawRect(QRectF(12, 13, 9, 5));
    } else if (n == QLatin1String("layout-bath")) {
        // Tub along one wall, toilet and vanity.
        p.drawRect(QRectF(3, 3, 18, 18));
        p.drawRoundedRect(QRectF(4.5, 4.5, 6, 15), 2.5, 2.5);
        p.drawEllipse(QRectF(14, 13, 5, 6));
        p.drawRect(QRectF(14.5, 19, 4, 2));
        p.drawRect(QRectF(13, 4.5, 7, 4));
    } else if (n == QLatin1String("annotate-plan")) {
        // A room tag and a dimension, with a spark for "all at once".
        p.drawRect(QRectF(3, 8, 14, 9));
        p.drawLine(QPointF(6, 11), QPointF(14, 11));
        p.drawLine(QPointF(7, 14), QPointF(13, 14));
        p.drawLine(QPointF(3, 20.5), QPointF(17, 20.5));
        p.drawLine(QPointF(3, 19), QPointF(3, 22));
        p.drawLine(QPointF(17, 19), QPointF(17, 22));
        p.drawLine(QPointF(19.5, 2), QPointF(19.5, 7));
        p.drawLine(QPointF(17, 4.5), QPointF(22, 4.5));
    } else if (n == QLatin1String("view3d")) {
        QPainterPath c;
        c.moveTo(12, 2.5); c.lineTo(20.5, 7); c.lineTo(20.5, 17); c.lineTo(12, 21.5); c.lineTo(3.5, 17); c.lineTo(3.5, 7); c.closeSubpath();
        p.drawPath(c);
        p.drawLine(QPointF(3.5, 7), QPointF(12, 11.5));
        p.drawLine(QPointF(20.5, 7), QPointF(12, 11.5));
        p.drawLine(QPointF(12, 11.5), QPointF(12, 21.5));
    } else if (n == QLatin1String("details")) {
        // A card of labelled rows: the Details panel.
        p.drawRoundedRect(QRectF(3.5, 3, 17, 18), 2, 2);
        for (double y : {8.0, 12.0, 16.0}) {
            p.drawLine(QPointF(6.5, y), QPointF(9.5, y));
            p.drawLine(QPointF(11.5, y), QPointF(17.5, y));
        }
    } else if (n == QLatin1String("layers")) {
        // Three sheets stacked.
        QPainterPath top;
        top.moveTo(12, 3); top.lineTo(21, 8); top.lineTo(12, 13); top.lineTo(3, 8); top.closeSubpath();
        filled(top);
        p.drawPath(top);
        QPainterPath mid;
        mid.moveTo(5.5, 11.5); mid.lineTo(3, 13); mid.lineTo(12, 18); mid.lineTo(21, 13); mid.lineTo(18.5, 11.5);
        p.drawPath(mid);
        QPainterPath low;
        low.moveTo(5.5, 16.5); low.lineTo(3, 18); low.lineTo(12, 23); low.lineTo(21, 18); low.lineTo(18.5, 16.5);
        p.drawPath(low);
    } else if (n == QLatin1String("history")) {
        // A clock with an arrow going back round it.
        QPainterPath ring;
        ring.arcMoveTo(QRectF(3.5, 3.5, 17, 17), 150);
        ring.arcTo(QRectF(3.5, 3.5, 17, 17), 150, -300);
        p.drawPath(ring);
        p.drawLine(QPointF(4.2, 7.2), QPointF(4.6, 11.4));
        p.drawLine(QPointF(4.6, 11.4), QPointF(8.6, 10.2));
        p.drawLine(QPointF(12, 7.5), QPointF(12, 12));
        p.drawLine(QPointF(12, 12), QPointF(15, 14));
    } else if (n == QLatin1String("checker")) {
        // A clipboard with a tick.
        p.drawRoundedRect(QRectF(4.5, 4, 15, 18), 2, 2);
        p.drawRect(QRectF(9, 2.5, 6, 3));
        p.drawLine(QPointF(8, 13.5), QPointF(11, 16.5));
        p.drawLine(QPointF(11, 16.5), QPointF(16.5, 10));
    } else if (n == QLatin1String("spot")) {
        // A map pin: a saved spot.
        QPainterPath pin;
        pin.moveTo(12, 21.5);
        pin.cubicTo(7, 15, 5, 12, 5, 9);
        pin.arcTo(QRectF(5, 2, 14, 14), 180, -180);
        pin.cubicTo(19, 12, 17, 15, 12, 21.5);
        filled(pin);
        p.drawPath(pin);
        p.drawEllipse(QPointF(12, 9), 2.5, 2.5);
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
        icon.addPixmap(render(name, theme().accent, 24, dpr), QIcon::Normal, QIcon::On);
        icon.addPixmap(render(name, theme().mutedText, 24, dpr), QIcon::Disabled, QIcon::Off);
    }
    return icon;
}
