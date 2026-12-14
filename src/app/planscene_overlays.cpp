// Plan helpers drawn over the floor plan: bearing walls hatched, header sizes
// at each opening, clearance zones in front of fixtures, and more of the floor
// below (its doors, windows and plumbing) while drawing the floor above.
#include "planscene.h"
#include "fixtures.h"
#include "planassist.h"
#include "spans.h"
#include "theme.h"

#include <QBrush>
#include <QGraphicsPathItem>
#include <QPen>

using namespace hewn;

namespace {
QPolygonF scenePoly(const Polygon &pts)
{
    QPolygonF q;
    for (Vec2 v : pts)
        q << toScene(v);
    return q;
}

constexpr double kInchMm = 25.4;

QGraphicsPathItem *pathItem(const QPainterPath &path, const QPen &pen, const QBrush &brush, double z)
{
    auto *item = new QGraphicsPathItem(path);
    item->setPen(pen);
    item->setBrush(brush);
    item->setZValue(z);
    item->setAcceptedMouseButtons(Qt::NoButton);
    return item;
}

// Text in model units centred on `at` (scene coordinates), so it prints at its size.
QPainterPath centredText(const QString &text, QPointF at, double height)
{
    QPainterPath p = PlanScene::modelText({text}, {0, 0}, height, true);
    const QRectF r = p.boundingRect();
    return p.translated(at - r.center());
}
} // namespace

void PlanScene::addPlanOverlays(const Project &p)
{
    const Id level = p.activeLevel();

    // More of the floor below: doors, windows and plumbing, so stairs, stacks and drains line up.
    if (const Level *below = p.levelBelow(level)) {
        QPen faint(theme().faintInk, 1.0, Qt::DotLine);
        faint.setCosmetic(true);
        QPainterPath path;
        for (const Opening &o : p.openings())
            if (const Wall *w = p.wall(o.wallId); w && w->level == below->id)
                path.addPath(openingSymbol(*w, o));
        for (const Fixture &f : p.fixtures())
            if (f.level == below->id && (isPlumbingFixture(f.kind) || plumbingRole(f.kind) == FixtureKind::Vanity ||
                                         f.kind == FixtureKind::SinkBase || f.kind == FixtureKind::DoubleVanity)) {
                QPolygonF poly = scenePoly(f.outline());
                poly << poly.first();
                path.addPolygon(poly);
            }
        if (!path.isEmpty()) {
            auto *item = pathItem(path, faint, Qt::NoBrush, -0.9);
            item->setToolTip(QObject::tr("The floor below: doors, windows and plumbing"));
            track(item);
        }
    }

    if (m_overlays & BearingWalls) {
        QColor hatch = theme().darkPlan ? QColor(0xf0, 0x9a, 0x5a) : QColor(0xb4, 0x53, 0x09);
        QPen pen(hatch, 1.2);
        pen.setCosmetic(true);
        for (Id id : bearingWalls(p, level)) {
            const Wall *w = p.wall(id);
            if (!w || !p.isLayerVisible(w->layer))
                continue;
            QPainterPath path;
            QPolygonF poly = scenePoly(w->outline());
            poly << poly.first();
            path.addPolygon(poly);
            auto *item = pathItem(path, pen, QBrush(hatch, Qt::BDiagPattern), 10.5);  // under the doors and windows
            item->setToolTip(QObject::tr("Bearing wall: it carries the floor or roof above. Don't remove it without a beam."));
            track(item);
        }
    }

    if (m_overlays & HeaderTags) {
        const QColor ok = theme().darkPlan ? QColor(0x9c, 0xc3, 0xf5) : QColor(0x1d, 0x4e, 0x89);
        const QColor warn(0xc2, 0x41, 0x0c);
        for (const HeaderTag &t : headerTags(p, level)) {
            const QColor c = t.bracing ? warn : ok;
            const QString text = t.text;
            auto *item = pathItem(centredText(text, toScene(t.at), 4.5 * kInchMm), Qt::NoPen, QBrush(c), 24);
            item->setToolTip(t.bracing ? QObject::tr("Header %1. This stretch of wall has no 48\" braced panel: frame this opening "
                                                     "as a portal frame (PF), or move it to leave a panel.").arg(t.text)
                                       : QObject::tr("Header %1%2").arg(t.text, t.bearing ? QObject::tr(", bearing wall") : QString()));
            track(item);
        }
    }

    if (m_overlays & SpanChecks) {
        // Each span the checks measured: joists, rafters and girders as a line
        // with arrowheads and what it is good for; headers only when too small.
        const QColor good = theme().darkPlan ? QColor(0x4a, 0xde, 0x80) : QColor(0x15, 0x80, 0x3d);
        const QColor bad(0xdc, 0x26, 0x26);
        const QColor maker = theme().darkPlan ? QColor(0x9c, 0xc3, 0xf5) : QColor(0x1d, 0x4e, 0x89);
        for (const SpanCheck &c : spanChecks(p, level)) {
            if ((c.kind == SpanKind::Header || c.kind == SpanKind::Girder) && c.ok())
                continue;
            const QColor col = !c.checked ? maker : c.ok() ? good : bad;
            const QString tip = c.summary(p.unitSystem) + (c.note.isEmpty() ? QString() : QStringLiteral(". ") + c.note);
            if (c.kind == SpanKind::Header) {
                QPen pen(bad, 2.0);
                pen.setCosmetic(true);
                QPainterPath ring;
                const QPointF mid = toScene((c.a + c.b) * 0.5);
                const double r = std::max(distance(c.a, c.b) / 2 + 6 * kInchMm, 18 * kInchMm);
                ring.addEllipse(mid, r, r);
                auto *item = pathItem(ring, pen, QBrush(QColor(0xdc, 0x26, 0x26, 30)), 24.5);
                item->setData(kKindRole, QStringLiteral("screen-only"));
                item->setToolTip(tip);
                track(item);
                const QString text = c.needs.isEmpty() ? QObject::tr("%1 too small").arg(c.member) : QObject::tr("Header: use %1").arg(c.needs);
                auto *label = pathItem(centredText(text, mid + QPointF(0, r + 6 * kInchMm), 4.5 * kInchMm), Qt::NoPen, QBrush(bad), 24.6);
                label->setData(kKindRole, QStringLiteral("screen-only"));
                label->setToolTip(tip);
                track(label);
                continue;
            }
            QPen pen(col, 1.6, c.kind == SpanKind::Girder ? Qt::DashLine : Qt::SolidLine);
            pen.setCosmetic(true);
            QPainterPath path;
            const QPointF a = toScene(c.a), b = toScene(c.b);
            path.moveTo(a);
            path.lineTo(b);
            const QPointF u = (b - a) / std::max(1.0, std::hypot((b - a).x(), (b - a).y()));
            const QPointF n(-u.y(), u.x());
            const double head = 8 * kInchMm;
            for (const auto &[tip0, dir] : {std::pair{a, u}, std::pair{b, -u}}) {
                path.moveTo(tip0 + dir * head + n * head * 0.45);
                path.lineTo(tip0);
                path.lineTo(tip0 + dir * head - n * head * 0.45);
            }
            auto *item = pathItem(path, pen, Qt::NoBrush, 24.5);
            item->setData(kKindRole, QStringLiteral("screen-only"));
            item->setToolTip(tip);
            track(item);
            // The label along the line, kept upright.
            QPainterPath text = PlanScene::modelText({spanKindName(c.kind) + QStringLiteral(" ") + c.label(p.unitSystem)}, {0, 0}, 4.5 * kInchMm, true);
            const QRectF tr = text.boundingRect();
            QTransform t;
            double ang = std::atan2(u.y(), u.x()) * 180 / M_PI;
            if (ang > 90 || ang < -90)
                ang += 180;
            const QPointF mid = (a + b) / 2 + n * (6 * kInchMm);
            t.translate(mid.x(), mid.y());
            t.rotate(ang);
            t.translate(-tr.center().x(), -tr.center().y());
            auto *label = pathItem(t.map(text), Qt::NoPen, QBrush(col), 24.6);
            label->setData(kKindRole, QStringLiteral("screen-only"));
            label->setToolTip(tip);
            track(label);
        }
    }

    if (m_overlays & Clearances) {
        for (const ClearanceZone &z : clearanceZones(p, level)) {
            if (z.zone.size() < 3)
                continue;
            const QColor c = z.blocked ? QColor(0xdc, 0x26, 0x26) : QColor(0x16, 0xa3, 0x4a);
            QPen pen(c, 1.0, Qt::DashLine);
            pen.setCosmetic(true);
            QColor fill = c;
            fill.setAlpha(z.blocked ? 46 : 26);
            QPainterPath path;
            QPolygonF poly = scenePoly(z.zone);
            poly << poly.first();
            path.addPolygon(poly);
            auto *item = pathItem(path, pen, QBrush(fill), 16);
            item->setData(kKindRole, QStringLiteral("screen-only"));
            item->setToolTip(z.blocked ? QObject::tr("Not enough clear floor: %1").arg(z.label) : QObject::tr("Clear floor: %1").arg(z.label));
            track(item);
            const QRectF r = poly.boundingRect();
            if (std::min(r.width(), r.height()) > 10 * kInchMm) {
                auto *label = pathItem(centredText(z.label, r.center(), 3 * kInchMm), Qt::NoPen, QBrush(c.darker(120)), 16.1);
                label->setData(kKindRole, QStringLiteral("screen-only"));
                track(label);
            }
        }
    }
}
