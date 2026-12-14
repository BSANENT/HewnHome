#include "dxfexport.h"

#include "dxf.h"
#include "model.h"
#include "planscene.h"
#include "theme.h"

#include <QFile>
#include <QGraphicsItem>
#include <QGraphicsPathItem>
#include <QGraphicsPolygonItem>
#include <QGraphicsPixmapItem>
#include <QSaveFile>

using namespace hewn;

namespace {

QString layerForId(const Project &p, Id id, bool isPolygon)
{
    if (const Wall *w = p.wall(id))
        return w->divider ? QStringLiteral("A-AREA-BNDY")
               : w->phase == Phase::Demolish ? QStringLiteral("A-WALL-DEMO")
               : w->phase == Phase::Existing ? QStringLiteral("A-WALL-EXST")
                                             : QStringLiteral("A-WALL");
    if (const Opening *o = p.opening(id))
        return o->kind == OpeningKind::Window ? QStringLiteral("A-GLAZ") : QStringLiteral("A-DOOR");
    if (p.room(id))
        return isPolygon ? QStringLiteral("A-AREA-IDEN") : QStringLiteral("A-FLOR-PATT");
    if (const Fixture *f = p.fixture(id))
        return dxfFixtureLayer(f->kind);
    if (p.stair(id))
        return QStringLiteral("A-FLOR-STRS");
    if (const Annotation *a = p.annotation(id))
        return a->kind == AnnotationKind::Dimension ? QStringLiteral("A-ANNO-DIMS") : QStringLiteral("A-ANNO-NOTE");
    if (p.deck(id))
        return QStringLiteral("A-DECK");
    return QStringLiteral("A-ANNO-SYMB");
}

QString layerForItem(const Project &p, QGraphicsItem *item, const QString &inherited)
{
    const QVariant id = item->data(kIdRole);
    if (!id.isNull())
        return layerForId(p, Id(id.toULongLong()), qgraphicsitem_cast<QGraphicsPolygonItem *>(item) != nullptr ||
                                                       dynamic_cast<QGraphicsPolygonItem *>(item) != nullptr);
    if (const QString tagged = item->data(kCadLayerRole).toString(); !tagged.isEmpty())
        return tagged;
    if (!inherited.isEmpty())
        return inherited;
    if (auto *shape = dynamic_cast<QAbstractGraphicsShapeItem *>(item)) {
        const QColor c = shape->pen().color();
        if (c == theme().roofLines)
            return QStringLiteral("A-ROOF-OTLN");
        if (c == theme().faintInk)
            return QStringLiteral("A-ANNO-REFR");
    }
    return QStringLiteral("A-ANNO-SYMB");
}

struct Exporter {
    const Project &p;
    DxfWriter &dxf;
    Vec2 offset;

    Vec2 model(QPointF scenePoint) const { return toModel(scenePoint) + offset; }

    void path(const QString &layer, const QPainterPath &scenePath)
    {
        for (const QPolygonF &poly : scenePath.toSubpathPolygons()) {
            if (poly.size() < 2)
                continue;
            Polygon pts;
            for (QPointF pt : poly)
                if (pts.empty() || distance(pts.back(), model(pt)) > 0.01)
                    pts.push_back(model(pt));
            const bool closed = pts.size() > 2 && distance(pts.front(), pts.back()) < 0.5;
            if (closed)
                pts.pop_back();
            dxf.polyline(layer, pts, closed);
        }
    }

    void item(QGraphicsItem *it, const QString &inherited)
    {
        if (!it->isVisible() || it->data(kKindRole).toString() == QLatin1String("preview") ||
            it->data(kKindRole).toString() == QLatin1String("issue"))
            return;
        if (dynamic_cast<QGraphicsPixmapItem *>(it))
            return;  // a traced sketch stays out of the drawing
        const QString layer = layerForItem(p, it, inherited);
        const QTransform t = it->sceneTransform();
        if (auto *label = dynamic_cast<LabelItem *>(it)) {
            // Screen-size labels become text 9" (230 mm) high, stacked about their centre.
            const QStringList lines = label->lines();
            const double h = units::inches(9), gap = h * 1.5;
            const Vec2 c = model(it->scenePos());
            for (int i = 0; i < lines.size(); ++i)
                dxf.text(layer.startsWith(QLatin1String("A-AREA")) || layer == QLatin1String("A-FLOR-PATT") ? QStringLiteral("A-AREA-IDEN") : layer,
                         c + Vec2{0, gap * ((lines.size() - 1) / 2.0 - i)}, h, lines[i]);
        } else if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
            path(layer, t.map(pi->path()));
        } else if (auto *poly = dynamic_cast<QGraphicsPolygonItem *>(it)) {
            QPainterPath pp;
            pp.addPolygon(poly->polygon());
            pp.closeSubpath();
            path(layer, t.map(pp));
        } else if (auto *e = dynamic_cast<QGraphicsEllipseItem *>(it)) {
            if (!(it->flags() & QGraphicsItem::ItemIgnoresTransformations)) {
                QPainterPath pp;
                pp.addEllipse(e->rect());
                path(layer, t.map(pp));
            }
        }
        for (QGraphicsItem *child : it->childItems())
            item(child, layer);
    }
};

} // namespace

bool exportPlanDxf(PlanScene *scene, Project &project, const QString &path, QString *error)
{
    DxfWriter dxf(project.unitSystem);
    for (const DxfLayerSpec &l : planDxfLayers())
        dxf.addLayer(QString::fromLatin1(l.name), l.colour, l.dashed);
    const Id active = project.activeLevel();
    const PlanMode mode = scene->mode();
    scene->setMode(PlanMode::Floor);
    scene->setPrintMode(true);
    double x = 0;
    for (const Level &l : std::vector<Level>(project.levels())) {
        project.setActiveLevel(l.id);
        scene->rebuild(project);
        QRectF bounds;
        for (QGraphicsItem *it : scene->items())
            if (!it->data(kIdRole).isNull())
                bounds |= it->sceneBoundingRect();
        if (bounds.isEmpty())
            continue;
        // Floors side by side, 20' apart, each with its name under it.
        const Vec2 offset{x - bounds.left(), 0};
        Exporter ex{project, dxf, offset};
        for (QGraphicsItem *it : scene->items())
            if (!it->parentItem())
                ex.item(it, {});
        const Vec2 under = toModel(QPointF(bounds.center().x(), bounds.bottom())) + offset - Vec2{0, units::feet(6)};
        dxf.text(QStringLiteral("A-ANNO-TTLB"), under, units::inches(18), l.name.toUpper());
        x += bounds.width() + units::feet(20);
    }
    project.setActiveLevel(active);
    scene->setPrintMode(false);
    scene->setMode(mode);
    scene->rebuild(project);
    if (dxf.entityCount() == 0) {
        if (error)
            *error = QObject::tr("There is nothing to export yet. Draw some walls or rooms first.");
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(dxf.finish()) < 0 || !file.commit()) {
        if (error)
            *error = QObject::tr("Could not write %1: %2").arg(path, file.errorString());
        return false;
    }
    return true;
}
