// The reflected ceiling plan: each room's ceiling as seen looking up, drawn over
// the walls. Ceiling heights, tray steps, vault ridges with arrows down the
// slopes, coffers and exposed beams, and the lights, fans and alarms on the
// ceiling. See ceiling.h.
#include "planscene.h"

#include "ceiling.h"
#include "theme.h"
#include "units.h"

#include <QBrush>
#include <QGraphicsPathItem>
#include <QGraphicsPolygonItem>
#include <QPen>

using namespace hewn;

namespace {
QPolygonF ring(const Polygon &pts)
{
    QPolygonF q;
    for (Vec2 v : pts)
        q << toScene(v);
    if (!q.isEmpty())
        q << q.first();
    return q;
}

bool onCeiling(FixtureKind k)
{
    return k == FixtureKind::CeilingLight || k == FixtureKind::RecessedLight || k == FixtureKind::CeilingFan ||
           k == FixtureKind::SmokeAlarm || k == FixtureKind::ExhaustFan;
}
} // namespace

void PlanScene::addCeilingPlan(const Project &p)
{
    const Id level = p.activeLevel();
    auto pathItem = [&](const QPainterPath &path, const QPen &pen, const QBrush &brush, double z, Id id = 0) {
        auto *item = new QGraphicsPathItem(path);
        item->setPen(pen);
        item->setBrush(brush);
        item->setZValue(z);
        item->setAcceptedMouseButtons(Qt::NoButton);
        track(item, id);
        return item;
    };
    auto cosmetic = [](QColor c, double w, Qt::PenStyle s = Qt::SolidLine) {
        QPen pen(c, w, s);
        pen.setCosmetic(true);
        return pen;
    };
    // The walls, cut and filled, with the openings left solid: a ceiling plan looks up at the heads.
    QPainterPath walls;
    for (const Wall &w : p.walls())
        if (w.level == level)
            walls.addPolygon(ring(w.outline()));
    if (walls.isEmpty())
        return;
    pathItem(walls, cosmetic(theme().ink, 1.0), theme().wallFill, 3);

    const QColor beamInk = theme().roofLines;
    QPainterPath steps, ridges, arrows, beams, labels;
    for (const Room &r : p.rooms()) {
        if (r.level != level || r.boundary.size() < 3)
            continue;
        const CeilingShape c = roomCeiling(p, r);
        // The tray's step, the vault's ridge with arrows down to each side.
        if (c.trayOutline.size() >= 3)
            steps.addPolygon(ring(c.trayOutline));
        if (r.ceiling == CeilingKind::Vaulted && distance(c.ridgeA, c.ridgeB) > 1) {
            ridges.moveTo(toScene(c.ridgeA));
            ridges.lineTo(toScene(c.ridgeB));
            const Vec2 mid = (c.ridgeA + c.ridgeB) * 0.5, across = (c.ridgeB - c.ridgeA).normalized().perpendicular();
            for (double side : {-1.0, 1.0}) {
                const Vec2 from = mid + across * (side * units::inches(10)), to = mid + across * (side * units::feet(3));
                if (!containsPoint(r.boundary, to))
                    continue;
                arrows.moveTo(toScene(from));
                arrows.lineTo(toScene(to));
                const Vec2 d = (to - from).normalized(), n = d.perpendicular();
                arrows.moveTo(toScene(to - d * units::inches(6) + n * units::inches(3)));
                arrows.lineTo(toScene(to));
                arrows.lineTo(toScene(to - d * units::inches(6) - n * units::inches(3)));
            }
        }
        // Coffers and beams: both edges of each, seen from below.
        for (const CeilingBeam &b : c.beams) {
            const Vec2 a{b.a.x, b.a.y}, e{b.b.x, b.b.y};
            if (distance(a, e) < 1)
                continue;
            const Vec2 n = (e - a).normalized().perpendicular() * (b.width / 2);
            beams.addPolygon(ring({a + n, e + n, e - n, a - n}));
        }
        // The room's name and its ceiling.
        QString what;
        const QString base = units::formatLength(c.low, p.unitSystem);
        switch (r.ceiling) {
        case CeilingKind::Flat: what = QObject::tr("%1 CLG").arg(base); break;
        case CeilingKind::Vaulted:
            what = QObject::tr("VAULT %1 TO %2").arg(base, units::formatLength(c.high, p.unitSystem));
            break;
        case CeilingKind::Tray:
            what = QObject::tr("TRAY %1 TO %2").arg(base, units::formatLength(c.high, p.unitSystem));
            break;
        case CeilingKind::Coffered:
            what = QObject::tr("COFFERED %1, %2 BEAMS").arg(base, units::formatLength(r.beamDepth, p.unitSystem));
            break;
        }
        QStringList lines{r.name.toUpper(), what};
        if (r.beams != CeilingBeams::None && r.ceiling != CeilingKind::Coffered)
            lines << QObject::tr("%1 x %2 BEAMS %3 O.C.")
                         .arg(units::formatLength(r.beamWidth, p.unitSystem), units::formatLength(r.beamDepth, p.unitSystem),
                              units::formatLength(r.beamSpacing, p.unitSystem));
        QPainterPath t = modelText(lines, QPointF(0, 0), units::inches(8));
        t.translate(toScene(labelPoint(r.boundary)) - t.boundingRect().center());
        // A paper backing so the words read over the beams.
        const QRectF back = t.boundingRect().adjusted(-units::inches(3), -units::inches(2), units::inches(3), units::inches(2));
        QPainterPath plate;
        plate.addRect(back);
        pathItem(plate, Qt::NoPen, theme().paper, 7);
        labels.addPath(t);
        // The room outline, selectable like on the floor plan, so Details opens its ceiling.
        QPolygonF outline;
        for (Vec2 v : r.boundary)
            outline << toScene(v);
        auto *poly = new QGraphicsPolygonItem(outline);
        poly->setFlag(QGraphicsItem::ItemIsSelectable);
        poly->setPen(Qt::NoPen);
        poly->setBrush(Qt::NoBrush);
        poly->setZValue(0);
        track(poly, r.id);
    }
    pathItem(steps, cosmetic(theme().ink, 1.0, Qt::DashLine), Qt::NoBrush, 4);
    pathItem(ridges, cosmetic(theme().ink, 1.2, Qt::DashDotLine), Qt::NoBrush, 4);
    pathItem(arrows, cosmetic(theme().ink, 1.0), Qt::NoBrush, 4);
    pathItem(beams, cosmetic(beamInk, 1.0), QColor(beamInk.red(), beamInk.green(), beamInk.blue(), 50), 5);
    pathItem(labels, Qt::NoPen, theme().ink, 8);

    // Lights, fans and alarms on the ceiling.
    QPainterPath devices, codes;
    for (const Fixture &f : p.fixtures())
        if (f.level == level && onCeiling(f.kind) && p.isLayerVisible(f.layer)) {
            devices.addPath(fixtureSymbol(f));
            codes.addPath(fixtureText(f));
        }
    pathItem(devices, cosmetic(theme().ink, 1.0), Qt::NoBrush, 6);
    pathItem(codes, Qt::NoPen, theme().ink, 6);
}
