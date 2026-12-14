#include "planscene.h"
#include "sheetstyle.h"
#include "pdflayers.h"
#include <QtMath>
#include <functional>
#include "similar.h"
#include <QFontMetricsF>
#include <QGraphicsView>
#include "wallsections.h"

#include "builtins.h"
#include "curvedwalls.h"
#include "details.h"

#include "cabinets.h"
#include "porch.h"
#include "plandims.h"
#include "ceiling.h"
#include "schedule.h"
#include "trace.h"
#include <QGraphicsPixmapItem>

#include "annotations.h"
#include "beams.h"
#include "decks.h"
#include "theme.h"

#include "fixtures.h"
#include "roof.h"
#include "foundation.h"
#include "terrain.h"
#include "site.h"
#include "survey.h"
#include "grading.h"
#include "landscape.h"
#include "electrical.h"
#include "section.h"
#include "dxf.h"
#include "framing.h"
#include "mep.h"
#include "stairs.h"

#include <QFont>
#include <QHash>
#include <QFontMetricsF>
#include <QGraphicsView>
#include <QGraphicsPathItem>
#include <QGraphicsPolygonItem>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QStyleOptionGraphicsItem>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_set>

using namespace hewn;

namespace {

// The clear width and height of a polygon through a point: the stretch of a level
// line and of an upright line through `at` that stays inside it.
QSizeF clearSpanAt(const QPolygonF &poly, QPointF at)
{
    auto span = [&](bool across) {
        std::vector<double> hits;
        for (int i = 0; i < poly.size(); ++i) {
            const QPointF a = poly.at(i), b = poly.at((i + 1) % poly.size());
            const double a0 = across ? a.y() : a.x(), b0 = across ? b.y() : b.x();
            const double t0 = across ? at.y() : at.x();
            if ((a0 <= t0) == (b0 <= t0))
                continue;
            const double f = (t0 - a0) / (b0 - a0);
            hits.push_back(across ? a.x() + (b.x() - a.x()) * f : a.y() + (b.y() - a.y()) * f);
        }
        std::sort(hits.begin(), hits.end());
        const double c = across ? at.x() : at.y();
        for (size_t i = 0; i + 1 < hits.size(); i += 2)
            if (c >= hits[i] && c <= hits[i + 1])
                return hits[i + 1] - hits[i];
        return 0.0;
    };
    return {span(true) * 0.9, span(false) * 0.9};
}

QPolygonF toScene(const Polygon &poly)
{
    QPolygonF out;
    for (Vec2 p : poly)
        out << ::toScene(p);
    return out;
}

// Walls that share an end point are extended by half their thickness so the
// corners meet cleanly when the outlines are merged.
Polygon jointedOutline(const Wall &w, const Project &p)
{
    auto joined = [&](Vec2 pt) {
        return std::any_of(p.walls().begin(), p.walls().end(), [&](const Wall &o) {
            return o.id != w.id && o.level == w.level && (distance(o.start, pt) < 1.0 || distance(o.end, pt) < 1.0);
        });
    };
    const Vec2 dir = (w.end - w.start).normalized();
    Wall extended = w;
    if (joined(w.start))
        extended.start = w.start - dir * (w.thickness / 2.0);
    if (joined(w.end))
        extended.end = w.end + dir * (w.thickness / 2.0);
    return extended.outline();
}

// A room divider: a dashed line, picked by clicking near it.
class DividerLine : public QGraphicsPathItem {
public:
    DividerLine(const QPainterPath &path, QPen pen, QColor selected) : QGraphicsPathItem(path), m_selected(selected)
    {
        setFlag(ItemIsSelectable);
        setPen(pen);
        setBrush(Qt::NoBrush);
    }
    QPainterPath shape() const override
    {
        QPainterPathStroker stroker;
        stroker.setWidth(hewn::units::inches(8));  // easy to click: 4" either side
        return stroker.createStroke(path());
    }
    QRectF boundingRect() const override { return shape().boundingRect(); }
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override;
    static inline bool printMode = false;

private:
    QColor m_selected;
};

class SelectablePolygon : public QGraphicsPolygonItem {
public:
    SelectablePolygon(const QPolygonF &poly, QBrush fill, QBrush selectedFill)
        : QGraphicsPolygonItem(poly), m_fill(fill), m_selectedFill(selectedFill)
    {
        setFlag(ItemIsSelectable);
        setPen(Qt::NoPen);
    }
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *) override
    {
        painter->setPen(pen());
        painter->setBrush(isSelected() && !printMode ? m_selectedFill : m_fill);
        painter->drawPolygon(polygon());
        if (m_hatch > 0) {
            // Diagonal hatching a fixed distance apart on paper, whatever the scale.
            const QTransform &t = painter->worldTransform();
            const double k = std::sqrt(std::abs(t.m11() * t.m22() - t.m12() * t.m21()));
            if (k > 0) {
                const double step = m_hatch / k;
                const QRectF r = polygon().boundingRect();
                QPainterPath clip;
                clip.addPolygon(polygon());
                painter->save();
                painter->setClipPath(clip, Qt::IntersectClip);
                QPen hp(theme().ink, SheetStyle::kHatch);
                hp.setCosmetic(true);
                painter->setPen(hp);
                const double span = r.width() + r.height();
                for (double d = -r.height(); d < r.width() + step; d += step)
                    painter->drawLine(QPointF(r.left() + d, r.bottom()), QPointF(r.left() + d + span, r.bottom() - span));
                painter->restore();
            }
        }
        Q_UNUSED(option);
    }
    void setFill(const QBrush &b)
    {
        m_fill = b;
        update();
    }
    QBrush fill() const { return m_fill; }
    void setHatch(double paperPoints) { m_hatch = paperPoints; update(); }  // 0: none
    static inline bool printMode = false;

private:
    QBrush m_fill, m_selectedFill;
    double m_hatch = 0;
};

// A post, pier or girder on the foundation plan: picked, it draws in the
// selection colour.
class SupportItem : public QGraphicsPathItem {
public:
    using QGraphicsPathItem::QGraphicsPathItem;
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        QPen p = pen();
        QBrush b = brush();
        if (isSelected() && !SelectablePolygon::printMode) {
            p.setColor(theme().selection);
            p.setWidthF(p.widthF() * 1.6);
            if (b.style() != Qt::NoBrush)
                b.setColor(theme().selection);
        }
        painter->setPen(p);
        painter->setBrush(b);
        painter->drawPath(path());
    }
    QPainterPath shape() const override
    {
        // Easy to pick: the outline widened a little.
        QPainterPathStroker stroker;
        stroker.setWidth(units::inches(8));
        return stroker.createStroke(path()) + path();
    }
};

} // namespace

// ---------------------------------------------------------------- LabelItem

LabelItem::LabelItem(const QStringList &lines, QGraphicsItem *parent) : QGraphicsItem(parent), m_lines(lines)
{
    setFlag(ItemIgnoresTransformations);
}

void LabelItem::setLines(const QStringList &lines)
{
    prepareGeometryChange();
    m_lines = lines;
}

namespace {
// A label's fonts and line heights: on a sheet with fixed text heights, the drafting
// font at 1/8" for a room's name and 3/32" for the rest and for dimensions; else 11 points.
struct LabelFonts {
    QFont first, rest;
    double firstH, restH;
};
LabelFonts labelFonts(const QFont &base, bool bold, bool dimension, double shrink)
{
    const SheetStyle &st = sheetStyle();
    LabelFonts f;
    if (st.on && st.fixedText) {
        const double a = (dimension ? SheetStyle::kNotePt : SheetStyle::kLabelPt) * shrink, b = SheetStyle::kNotePt * shrink;
        f.first = st.draftingFont(a, bold);
        f.rest = st.draftingFont(b, false);
        f.firstH = a * 1.3, f.restH = b * 1.3;
        return f;
    }
    f.first = f.rest = base;
    f.first.setPointSizeF(11 * shrink);
    f.rest.setPointSizeF(11 * shrink);
    f.first.setBold(bold);
    f.rest.setBold(false);
    f.firstH = f.restH = 16.0 * shrink;
    return f;
}
} // namespace

QRectF LabelItem::paperRect() const
{
    const LabelFonts f = labelFonts(QFont(), m_bold, m_dimension, m_shrink);
    double w = 0, h = 0;
    for (int i = 0; i < m_lines.size(); ++i) {
        w = std::max(w, QFontMetricsF(i == 0 ? f.first : f.rest).horizontalAdvance(m_lines.at(i)));
        h += i == 0 ? f.firstH : f.restH;
    }
    if (m_above)
        return QRectF(-w / 2, -h - 0.5, w, h);  // the text's foot just clear of the line
    return QRectF(-w / 2, -h / 2, w, h);
}

QRectF LabelItem::boundingRect() const
{
    const double h = 16.0 * m_lines.size();
    return QRectF(-130, -h / 2 - 2, 260, h + 4).united(paperRect().adjusted(-2, -2, 2, 2));
}

bool LabelItem::fitsAtScale(double scale) const
{
    if (!tidy || m_span <= 0 || m_lines.isEmpty())
        return true;
    QFont f;
    f.setPointSizeF(11);
    const double text = QFontMetricsF(f).horizontalAdvance(m_lines.front());
    return m_span * scale >= text + 6;
}

void LabelItem::paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *widget)
{
    // On screen (a widget to paint on; prints and PDFs have none), leave off a
    // dimension's words when they would run past its ends.
    if (widget && m_span > 0)
        if (auto *view = qobject_cast<QGraphicsView *>(widget->parentWidget()))
            if (!fitsAtScale(std::hypot(view->transform().m11(), view->transform().m12())))
                return;
    double shrink = m_shrink;
    // A room's name shrinks when zooming out would spill it over the walls, down to a
    // size that can still be read.
    if (!m_fit.isEmpty() && widget) {
        if (const auto *view = qobject_cast<const QGraphicsView *>(widget->parentWidget())) {
            const double zoom = std::hypot(view->transform().m11(), view->transform().m12());
            const LabelFonts full = labelFonts(painter->font(), m_bold, m_dimension, m_shrink);
            double widest = 1, tall = 0;
            for (int i = 0; i < m_lines.size(); ++i) {
                widest = std::max(widest, QFontMetricsF(i == 0 ? full.first : full.rest).horizontalAdvance(m_lines.at(i)));
                tall += i == 0 ? full.firstH : full.restH;
            }
            const double room = std::min(m_fit.width() * zoom / widest, m_fit.height() * zoom / std::max(1.0, tall));
            shrink *= std::clamp(room, 0.68, 1.0);
        }
    }
    const LabelFonts f = labelFonts(painter->font(), m_bold, m_dimension, shrink);
    const QColor ink = m_dimension && DimensionColor::active() ? theme().dimension : theme().ink;
    // A thin halo in the paper colour keeps names readable where roof, ceiling or
    // dimension lines run behind them.
    QColor halo = theme().roomFill;
    halo.setAlpha(220);
    double total = 0;
    for (int i = 0; i < m_lines.size(); ++i)
        total += i == 0 ? f.firstH : f.restH;
    const QRectF box = paperRect();
    double y = m_above ? box.bottom() - total : box.center().y() - total / 2;
    for (int i = 0; i < m_lines.size(); ++i) {
        const double h = i == 0 ? f.firstH : f.restH;
        const QFont &font = i == 0 ? f.first : f.rest;
        const double half = std::max(130.0, box.width());
        const QRectF r(-half, y, 2 * half, h);
        y += h;
        if (m_bold) {
            const QFontMetricsF metrics(font);
            const QString &line = m_lines.at(i);
            const QPointF at(-metrics.horizontalAdvance(line) / 2, r.center().y() + (metrics.ascent() - metrics.descent()) / 2);
            QPainterPath text;
            text.addText(at, font, line);
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->strokePath(text, QPen(halo, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->fillPath(text, ink);
            painter->restore();
            continue;
        }
        painter->setPen(ink);
        painter->setFont(font);
        painter->drawText(r, Qt::AlignCenter, m_lines.at(i));
    }
}

// ---------------------------------------------------------------- PlanScene

PlanScene::PlanScene(QObject *parent) : QGraphicsScene(parent)
{
    setItemIndexMethod(QGraphicsScene::NoIndex);
}

void PlanScene::track(QGraphicsItem *item, Id id)
{
    if (id)
        item->setData(kIdRole, QVariant::fromValue<qulonglong>(id));
    if (!m_cadLayer.isEmpty() && item->data(kCadLayerRole).isNull())
        item->setData(kCadLayerRole, m_cadLayer);
    addItem(item);
    m_modelItems.push_back(item);
}

std::vector<Id> PlanScene::selectedIds() const
{
    std::vector<Id> ids;
    for (QGraphicsItem *item : selectedItems())
        if (const auto id = item->data(kIdRole).toULongLong())
            ids.push_back(id);
    return ids;
}

void PlanScene::addWiring(const Project &p)
{
    if (!p.isLayerVisible(p.electricalLayer()))
        return;
    QPen leg(theme().ink, 0.9, Qt::DashLine);
    leg.setCosmetic(true);
    QPen traveller(theme().ink, 0.9, Qt::DashDotLine);
    traveller.setCosmetic(true);
    for (const SwitchLeg &l : switchLegs(p, p.activeLevel())) {
        // A gentle arc, bowed to the left of the run, the way wiring is drawn.
        const QPointF a = ::toScene(l.a), b = ::toScene(l.b);
        const QPointF d = b - a;
        const QPointF bow(-d.y() * 0.18, d.x() * 0.18);
        QPainterPath path(a);
        path.quadTo((a + b) / 2 + bow, b);
        auto *item = new QGraphicsPathItem(path);
        item->setPen(l.traveller ? traveller : leg);
        item->setZValue(14);
        item->setAcceptedMouseButtons(Qt::NoButton);
        item->setData(kKindRole, QStringLiteral("wiring"));
        track(item);
    }
}

void PlanScene::setPrintMode(bool on)
{
    SelectablePolygon::printMode = on;
    DividerLine::printMode = on;
    if (m_traceItem)
        m_traceItem->setVisible(!on);  // a traced sketch is never printed
    for (QGraphicsItem *item : m_modelItems)
        if (item->data(kKindRole).toString() == QLatin1String("screen-only"))
            item->setVisible(!on);  // clearance zones are for drawing, not for the prints
    if (on && sheetStyle().on)
        applySheetStyle();
    else if (!on && (!m_styled.empty() || !m_styleItems.empty())) {
        // Back to the screen's look.
        for (auto &[item, look] : m_styled) {
            item->setPen(look.first);
            if (auto *poly = dynamic_cast<SelectablePolygon *>(item)) {
                poly->setFill(look.second);
                poly->setHatch(0);
            } else {
                item->setBrush(look.second);
            }
        }
        m_styled.clear();
        for (QGraphicsItem *item : m_styleItems) {
            m_modelItems.erase(std::remove(m_modelItems.begin(), m_modelItems.end(), item), m_modelItems.end());
            removeItem(item);
            delete item;
        }
        m_styleItems.clear();
        for (const RoomLabel &r : m_roomLabels) {
            r.label->setShrink(1.0);
            r.label->setLines(r.lines);
            r.label->setPos(r.home);
        }
    }
    // Problem badges and other on-screen helpers the plan view adds are never printed.
    for (QGraphicsItem *item : items())
        if (item->data(kKindRole).toString() == QLatin1String("issue"))
            item->setOpacity(on ? 0.0 : 1.0);
    update();
}

void PlanScene::rebuild(const Project &project)
{
    m_detailRefs.reset();
    const auto previous = selectedIds();
    for (QGraphicsItem *item : m_modelItems) {
        removeItem(item);
        delete item;
    }
    m_modelItems.clear();
    m_traceItem = nullptr;
    m_cadLayer.clear();
    m_roomLabels.clear();
    m_pdfHidden.clear();
    m_styled.clear();
    m_styleItems.clear();  // deleted with the model items

    if (m_mode == PlanMode::Foundation) {
        addFoundation(project);
        return;
    }
    if (m_mode == PlanMode::Site) {
        addSite(project);
        return;
    }
    if (m_mode == PlanMode::Framing) {
        addFraming(project);
        return;
    }
    if (m_mode == PlanMode::Plumbing || m_mode == PlanMode::Hvac) {
        addMep(project, m_mode == PlanMode::Plumbing);
        return;
    }
    if (m_mode == PlanMode::Ceiling) {
        addCeilingPlan(project);
        return;
    }
    auto layer = [this](const char *name) { m_cadLayer = QString::fromLatin1(name); };
    addTrace(project);
    layer("A-ANNO-REFR");
    addFloorBelow(project);
    layer("A-DECK");
    addDecks(project);
    layer("A-AREA-IDEN");
    addRooms(project);
    layer("A-WALL");
    addWalls(project);
    layer("A-AREA-BNDY");
    addDividers(project);
    layer("S-BEAM");
    addFloorBeams(project, false);
    layer("A-DOOR");
    addOpenings(project);
    addFixtures(project);
    if (m_showWiring)
        addWiring(project);
    addPlanOverlays(project);  // planscene_overlays.cpp
    layer("A-FLOR-STRS");
    addStairs(project);
    layer("A-ROOF-OTLN");
    addRoof(project);
    layer("A-ANNO-DIMS");
    addDimensions(project);
    addAnnotations(project);
    layer("A-ANNO-SYMB");
    addSectionMark(project);
    addWallSectionMarks(project);
    m_cadLayer.clear();

    // Things on a locked layer show but can't be picked.
    bool anyLocked = false;
    for (const Layer &l : project.layers())
        anyLocked = anyLocked || l.locked;
    if (anyLocked)
        for (QGraphicsItem *item : m_modelItems)
            if (const Id id = item->data(kIdRole).toULongLong(); id && itemLocked(project, id))
                item->setFlag(QGraphicsItem::ItemIsSelectable, false);

    const std::unordered_set<Id> keep(previous.begin(), previous.end());
    for (QGraphicsItem *item : m_modelItems)
        if (keep.count(item->data(kIdRole).toULongLong()))
            item->setSelected(true);
}

void PlanScene::addTrace(const Project &p)
{
    const TraceImage *t = traceFor(p, p.activeLevel());
    if (!t || !t->visible)
        return;
    if (t->image != m_traceBytes) {
        m_traceBytes = t->image;
        m_tracePixmap = QPixmap();
        m_tracePixmap.loadFromData(m_traceBytes);
    }
    if (m_tracePixmap.isNull())
        return;
    auto *item = new QGraphicsPixmapItem(m_tracePixmap);
    item->setTransformationMode(Qt::SmoothTransformation);
    item->setPos(toScene(t->origin));
    item->setScale(t->mmPerPixel);
    item->setOpacity(t->opacity);
    item->setZValue(-50);
    item->setAcceptedMouseButtons(Qt::NoButton);
    addItem(item);
    m_modelItems.push_back(item);
    m_traceItem = item;
}

namespace {
// Plan marks that are not model objects but can still be picked: Delete hides
// their layer, and a movable one reports where it was dragged (see PlanView).
void makeHideable(QGraphicsItem *item, const QString &key, const QString &tip)
{
    item->setFlag(QGraphicsItem::ItemIsSelectable);
    item->setAcceptedMouseButtons(Qt::LeftButton);
    item->setData(kAutoDimRole, key);
    item->setToolTip(tip);
}
} // namespace

void PlanScene::addSectionMark(const Project &p)
{
    // Where the building section (Sections sheet, drawing A) cuts, with arrows the way it looks.
    if (!p.isLayerVisible(p.sectionMarkLayer()))
        return;
    const SectionCut cut = defaultSectionCut(p);
    if (!cut.valid() || !roofLevel(p) ||
        std::none_of(p.walls().begin(), p.walls().end(), [&](const Wall &w) { return w.level == p.activeLevel(); }))
        return;
    const Vec2 dir = (cut.b - cut.a).normalized(), look = dir.perpendicular();
    // On a sheet the bubbles keep their size on paper, whatever the scale.
    const SheetStyle &st = sheetStyle();
    const double r = st.on && st.fixedText && st.ptPerMm > 0 ? 10.0 / st.ptPerMm : units::inches(15);
    const double tail = r * 3.2;
    QPainterPath line, bubbles, arrows;
    for (const auto &[end, out] : {std::pair{cut.a, dir * -1.0}, std::pair{cut.b, dir}}) {
        line.moveTo(::toScene(end));
        line.lineTo(::toScene(end - out * tail));
        const Vec2 c = end + out * r;
        bubbles.addEllipse(::toScene(c), r, r);
        QPolygonF tri;
        tri << ::toScene(c + look * (r * 2.1)) << ::toScene(c + out * (r * 0.7)) << ::toScene(c - out * (r * 0.7));
        arrows.addPolygon(tri);
        arrows.closeSubpath();
        arrows.addPath(modelText({QStringLiteral("A")}, ::toScene(c) - QPointF(r * 0.38, r * 0.62), r * 1.2, true));
    }
    QPen heavy(theme().ink, 2.0, Qt::DashDotLine);
    heavy.setCosmetic(true);
    QPen thin(theme().ink, 1.0);
    thin.setCosmetic(true);
    // One group, so it selects, drags (across the house) and deletes as one.
    auto *group = new QGraphicsItemGroup;
    for (auto [path, pen, brush] : {std::tuple{line, heavy, QBrush(Qt::NoBrush)}, std::tuple{arrows, thin, QBrush(theme().ink)},
                                    std::tuple{bubbles, thin, QBrush(Qt::NoBrush)}}) {
        auto *item = new QGraphicsPathItem(path);
        item->setPen(pen);
        item->setBrush(brush);
        item->setData(kKindRole, QStringLiteral("sectionmark"));
        group->addToGroup(item);
    }
    group->setZValue(40);
    group->setData(kKindRole, QStringLiteral("sectionmark"));
    bubbles.addPath(arrows);
    auto *link = new QGraphicsPathItem(bubbles);  // where a PDF link jumps to the section's sheet
    link->setPen(Qt::NoPen);
    link->setData(kSheetLinkRole, QStringLiteral("view:section"));
    group->addToGroup(link);
    makeHideable(group, QStringLiteral("section"),
                 QObject::tr("Section A cut: drag to move it across the house, Delete to hide section marks (Section marks layer)"));
    group->setFlag(QGraphicsItem::ItemIsMovable);
    track(group);
}

void PlanScene::addWallSectionMarks(const Project &p)
{
    // Where each wall section (Sections sheets, B, C, ...) is cut: a short heavy line across
    // one wall of that assembly, and a bubble outside with its letter over its sheet.
    if (!p.isLayerVisible(p.sectionMarkLayer()))
        return;
    const std::vector<WallSectionType> types = wallSectionTypes(p);
    if (types.empty() || std::none_of(types.begin(), types.end(), [&](const WallSectionType &t) { return t.markLevel == p.activeLevel(); }))
        return;
    const std::map<QString, QString> sheets = wallSectionSheets(p);
    const SheetStyle &st = sheetStyle();
    const double r = st.on && st.fixedText && st.ptPerMm > 0 ? 9.0 / st.ptPerMm : units::inches(12);
    QPen heavy(theme().ink, 2.0);
    heavy.setCosmetic(true);
    QPen thin(theme().ink, 1.0);
    thin.setCosmetic(true);
    for (size_t i = 0; i < types.size(); ++i) {
        const WallSectionType &t = types[i];
        if (t.markLevel != p.activeLevel() || t.look.length() < 0.5)
            continue;
        const Vec2 look = t.look.normalized(), along = look.perpendicular();
        const double half = t.markWallThickness / 2;
        const Vec2 outEnd = t.markAt - look * (half + r * 1.15), inEnd = t.markAt + look * (half + r * 0.5);
        QPainterPath line, bubble, fill;
        line.moveTo(::toScene(outEnd));
        line.lineTo(::toScene(inEnd));
        const Vec2 c = outEnd - look * r;
        bubble.addEllipse(::toScene(c), r, r);
        bubble.moveTo(::toScene(c - along * r));
        bubble.lineTo(::toScene(c + along * r));
        // The arrow on the bubble points the way the section looks: into the house.
        QPolygonF tri;
        tri << ::toScene(c + look * (r * 1.9)) << ::toScene(c + along * (r * 0.75)) << ::toScene(c - along * (r * 0.75));
        fill.addPolygon(tri);
        fill.closeSubpath();
        const QString letter = wallSectionLetter(int(i));
        const auto sheet = sheets.find(t.key);
        fill.addPath(modelText({letter}, ::toScene(c) - QPointF(r * 0.22 * letter.size(), r * 0.95), r * 0.8, true));
        if (sheet != sheets.end())
            fill.addPath(modelText({sheet->second}, ::toScene(c) - QPointF(r * 0.17 * sheet->second.size(), -r * 0.12), r * 0.6));
        auto *group = new QGraphicsItemGroup;
        for (auto [path, pen, brush] : {std::tuple{line, heavy, QBrush(Qt::NoBrush)}, std::tuple{bubble, thin, QBrush(theme().paper)},
                                        std::tuple{fill, QPen(Qt::NoPen), QBrush(theme().ink)}}) {
            auto *item = new QGraphicsPathItem(path);
            item->setPen(pen);
            item->setBrush(brush);
            item->setData(kKindRole, QStringLiteral("sectionmark"));
            group->addToGroup(item);
        }
        group->setZValue(40);
        group->setData(kKindRole, QStringLiteral("sectionmark"));
        if (sheet != sheets.end()) {
            auto *link = new QGraphicsPathItem(bubble);  // where a PDF link jumps to the section's sheet
            link->setPen(Qt::NoPen);
            link->setData(kSheetLinkRole, sheet->second);
            group->addToGroup(link);
        }
        group->setToolTip(QObject::tr("Wall section %1: %2").arg(letter, t.title));
        track(group);
    }
}

void PlanScene::addFloorBelow(const Project &p)
{
    // The floor below shows as faint outlines, so the upper floor can be lined up with it.
    const Level *below = p.levelBelow(p.activeLevel());
    if (!below)
        return;
    QPen pen(theme().faintInk, 1.0, Qt::DashLine);
    pen.setCosmetic(true);
    QPainterPath path;
    for (const Wall &w : p.walls())
        if (w.level == below->id) {
            QPolygonF poly = toScene(w.outline());
            poly << poly.first();
            path.addPolygon(poly);
        }
    if (path.isEmpty())
        return;
    auto *item = new QGraphicsPathItem(path);
    item->setPen(pen);
    item->setBrush(theme().shade);
    item->setZValue(-1);
    item->setAcceptedMouseButtons(Qt::NoButton);
    track(item);
}

void PlanScene::addDecks(const Project &p)
{
    QPen outline(theme().ink, 1.5);
    outline.setCosmetic(true);
    QPen boards(theme().darkPlan ? theme().gridMajor.lighter(135) : theme().gridMajor.darker(112), 0.8);
    boards.setCosmetic(true);
    QPen rail(theme().ink, 1.0);
    rail.setCosmetic(true);
    for (const Deck &d : p.decks()) {
        if (d.level != p.activeLevel() || !p.isLayerVisible(d.layer) || d.boundary.size() < 3)
            continue;
        const QPolygonF poly = toScene(d.boundary);
        const QColor concrete = theme().darkPlan ? QColor(0x5c, 0x56, 0x4f) : QColor(0xd9, 0xd4, 0xcc);
        const QColor paver = theme().darkPlan ? QColor(0x6a, 0x52, 0x45) : QColor(0xd8, 0xbf, 0xae);
        auto *fill = new SelectablePolygon(poly, d.kind == OutdoorKind::Outbuilding ? theme().wallFill
                                                 : d.flatwork() ? (d.kind == OutdoorKind::PaverPatio ? paver : concrete) : theme().deckFill,
                                           theme().selectionFill);
        fill->setPen(outline);
        fill->setZValue(-0.5);
        fill->setToolTip(QObject::tr("%1, %2").arg(d.name, units::formatArea(d.area(), p.unitSystem)));
        track(fill, d.id);

        // A covered porch: its roof dashed, its columns solid.
        if (const PorchCover pc = porchCover(p, d); pc.valid) {
            QPen dash(theme().ink, 1.0, Qt::DashLine);
            dash.setCosmetic(true);
            auto *roofLine = new QGraphicsPolygonItem(toScene(pc.roof));
            roofLine->setPen(dash);
            roofLine->setZValue(26);
            roofLine->setAcceptedMouseButtons(Qt::NoButton);
            track(roofLine);
            QPainterPath beam;
            beam.moveTo(::toScene(pc.beamA));
            beam.lineTo(::toScene(pc.beamB));
            auto *beamItem = new QGraphicsPathItem(beam);
            beamItem->setPen(dash);
            beamItem->setZValue(26);
            track(beamItem);
            for (Vec2 c : pc.columns) {
                QGraphicsItem *col;
                const QPointF sc = ::toScene(c);
                const double h = pc.size / 2;
                if (d.columns == ColumnStyle::Round)
                    col = new QGraphicsEllipseItem(sc.x() - h, sc.y() - h, 2 * h, 2 * h);
                else {
                    const Vec2 u = (pc.beamB - pc.beamA).normalized(), v = u.perpendicular();
                    col = new QGraphicsPolygonItem(toScene(Polygon{c - u * h - v * h, c + u * h - v * h, c + u * h + v * h, c - u * h + v * h}));
                }
                auto *shape = static_cast<QAbstractGraphicsShapeItem *>(col);
                QPen cp(theme().ink, 1.2);
                cp.setCosmetic(true);
                shape->setPen(cp);
                shape->setBrush(theme().wallFill);
                col->setZValue(27);
                col->setAcceptedMouseButtons(Qt::NoButton);
                col->setToolTip(QObject::tr("%1, %2").arg(columnStyleName(d.columns), units::formatLength(pc.size, p.unitSystem)));
                track(col);
            }
        }

        // Board lines, clipped to the deck.
        const Vec2 u = deckBoardDirection(p, d), v = u.perpendicular();
        double v0 = 1e18, v1 = -1e18, u0 = 1e18, u1 = -1e18;
        for (Vec2 pt : d.boundary) {
            v0 = std::min(v0, dot(pt, v));
            v1 = std::max(v1, dot(pt, v));
            u0 = std::min(u0, dot(pt, u));
            u1 = std::max(u1, dot(pt, u));
        }
        QPainterPath lines;
        if (!d.flatwork()) {
            for (double t = v0 + units::inches(5.75); t < v1 - 1; t += units::inches(5.75)) {
                lines.moveTo(::toScene(u * u0 + v * t));
                lines.lineTo(::toScene(u * u1 + v * t));
            }
        } else {
            // Control joints in concrete (across a walk every 5', a grid about 10' elsewhere); a 12" grid for pavers.
            const bool pavers = d.kind == OutdoorKind::PaverPatio, walk = d.kind == OutdoorKind::Walkway;
            const double along = d.kind == OutdoorKind::Outbuilding ? 1e18 : pavers ? units::inches(12) : walk ? units::feet(5) : units::feet(10);
            const double across = d.kind == OutdoorKind::Outbuilding ? 1e18 : pavers ? units::inches(12) : walk ? 1e18 : units::feet(10);
            for (double t = u0 + along; t < u1 - 1; t += along) {
                lines.moveTo(::toScene(u * t + v * v0));
                lines.lineTo(::toScene(u * t + v * v1));
            }
            for (double t = v0 + across; t < v1 - 1; t += across) {
                lines.moveTo(::toScene(u * u0 + v * t));
                lines.lineTo(::toScene(u * u1 + v * t));
            }
        }
        QPainterPath clip;
        clip.addPolygon(poly);
        clip.closeSubpath();
        auto *boardItem = new QGraphicsPathItem(lines);
        boardItem->setPen(boards);
        boardItem->setZValue(-0.4);
        boardItem->setAcceptedMouseButtons(Qt::NoButton);
        // Clip by parenting to a clipping item.
        auto *clipper = new QGraphicsPathItem(clip);
        clipper->setPen(Qt::NoPen);
        clipper->setFlag(QGraphicsItem::ItemClipsChildrenToShape);
        clipper->setZValue(-0.4);
        clipper->setAcceptedMouseButtons(Qt::NoButton);
        boardItem->setParentItem(clipper);
        track(clipper);

        // Railing: a double line just inside each edge away from the house.
        if (d.railing && !d.flatwork()) {
            const double sign = signedArea(d.boundary) > 0 ? 1.0 : -1.0;
            QPainterPath r;
            for (size_t i = 0; i < d.boundary.size(); ++i) {
                if (deckEdgeAgainstHouse(p, d, i))
                    continue;
                const Vec2 a = d.boundary[i], b = d.boundary[(i + 1) % d.boundary.size()];
                const Vec2 in = (b - a).normalized().perpendicular() * sign;
                for (double off : {units::inches(1), units::inches(4.5)}) {
                    r.moveTo(::toScene(a + in * off));
                    r.lineTo(::toScene(b + in * off));
                }
            }
            auto *railItem = new QGraphicsPathItem(r);
            railItem->setPen(rail);
            railItem->setZValue(-0.3);
            railItem->setAcceptedMouseButtons(Qt::NoButton);
            track(railItem);
        }

        QStringList text{d.name, units::formatArea(d.area(), p.unitSystem)};
        if (d.kind == OutdoorKind::PaverPatio)
            text << QObject::tr("Pavers on sand and gravel");
        else if (d.kind == OutdoorKind::Outbuilding)
            text << QObject::tr("%1 walls").arg(units::formatLength(d.thickness, p.unitSystem));
        else if (d.flatwork())
            text << QObject::tr("%1 concrete").arg(units::formatLength(d.thickness, p.unitSystem));
        else
            text << QObject::tr("%1 above ground").arg(units::formatLength(d.height, p.unitSystem));
        if (!d.railing && d.height >= kGuardHeight)
            text << QObject::tr("Needs a railing");
        auto *label = new LabelItem(text);
        label->setPos(::toScene(centroid(d.boundary)));
        label->setZValue(25);
        track(label);
    }
}

void PlanScene::addFloorPattern(const Room &r)
{
    const QString was = m_cadLayer;
    m_cadLayer = QStringLiteral("A-FLOR-PATT");
    struct Restore {
        QString &layer, was;
        ~Restore() { layer = was; }
    } restore{m_cadLayer, was};
    // A faint hint of the floor: a 12" grid for tile, board lines for wood and plank floors.
    double spacing = 0;
    bool grid = false;
    switch (r.floor) {
    case FloorFinish::Tile: spacing = units::inches(12); grid = true; break;
    case FloorFinish::Hardwood: spacing = units::inches(4); break;
    case FloorFinish::VinylPlank:
    case FloorFinish::Laminate: spacing = units::inches(7); break;
    default: return;
    }
    // Boards run along the room's longest side.
    Vec2 u{1, 0};
    double longest = 0;
    for (size_t i = 0; i < r.boundary.size(); ++i) {
        const Vec2 a = r.boundary[i], b = r.boundary[(i + 1) % r.boundary.size()];
        if (distance(a, b) > longest) {
            longest = distance(a, b);
            u = (b - a).normalized();
        }
    }
    const Vec2 v = u.perpendicular();
    double u0 = 1e18, u1 = -1e18, v0 = 1e18, v1 = -1e18;
    for (Vec2 pt : r.boundary) {
        u0 = std::min(u0, dot(pt, u));
        u1 = std::max(u1, dot(pt, u));
        v0 = std::min(v0, dot(pt, v));
        v1 = std::max(v1, dot(pt, v));
    }
    QPainterPath lines;
    for (double t = v0 + spacing; t < v1 - 1; t += spacing) {
        lines.moveTo(::toScene(u * u0 + v * t));
        lines.lineTo(::toScene(u * u1 + v * t));
    }
    if (grid)
        for (double t = u0 + spacing; t < u1 - 1; t += spacing) {
            lines.moveTo(::toScene(u * t + v * v0));
            lines.lineTo(::toScene(u * t + v * v1));
        }
    QPainterPath clip;
    clip.addPolygon(toScene(r.boundary));
    clip.closeSubpath();
    auto *clipper = new QGraphicsPathItem(clip);
    clipper->setPen(Qt::NoPen);
    clipper->setFlag(QGraphicsItem::ItemClipsChildrenToShape);
    clipper->setZValue(0.1);
    clipper->setAcceptedMouseButtons(Qt::NoButton);
    auto *item = new QGraphicsPathItem(lines, clipper);
    QPen pen(theme().gridMajor, 0.6);
    pen.setCosmetic(true);
    item->setPen(pen);
    item->setAcceptedMouseButtons(Qt::NoButton);
    track(clipper);
}

void PlanScene::addRooms(const Project &p)
{
    if (!p.isLayerVisible(p.roomLayer()))
        return;
    for (const Room &r : p.rooms()) {
        if (!p.onActiveLevel(r))
            continue;
        auto *poly = new SelectablePolygon(toScene(r.boundary), theme().roomFill, theme().selectionFill);
        poly->setZValue(0);
        track(poly, r.id);
        addFloorPattern(r);
        QStringList lines{r.name, units::formatArea(r.area(), p.unitSystem)};
        if (const double drop = roomStepDown(p, r); drop > 0)
            lines << QObject::tr("Slab, %1 down").arg(units::formatLength(drop, p.unitSystem));
        if (r.ceiling != CeilingKind::Flat || r.ceilingHeight > 0) {
            if (const QString note = ceilingNote(p, r); !note.isEmpty())
                lines << note;
            // The tray's step and the vault's ridge, dashed as on a reflected ceiling plan.
            const CeilingShape c = roomCeiling(p, r);
            QPainterPath path;
            if (c.trayOutline.size() >= 3) {
                Polygon ring = c.trayOutline;
                ring.push_back(ring.front());
                path.addPolygon(toScene(ring));
            }
            if (r.ceiling == CeilingKind::Vaulted && distance(c.ridgeA, c.ridgeB) > 1) {
                path.moveTo(::toScene(c.ridgeA));
                path.lineTo(::toScene(c.ridgeB));
            }
            if (!path.isEmpty()) {
                QPen pen(theme().ink, 1.0, Qt::DashDotLine);
                pen.setCosmetic(true);
                auto *item = new QGraphicsPathItem(path);
                item->setPen(pen);
                item->setZValue(4);
                track(item);
            }
        }
        if (!r.showLabel)
            continue;
        auto *label = new LabelItem(lines);
        label->setBold(true);
        label->setPos(::toScene(labelPoint(r.boundary)));
        label->setFitSize(clearSpanAt(toScene(r.boundary), label->pos()));
        label->setZValue(25);  // above walls so names stay readable
        label->setData(kKindRole, QStringLiteral("roomlabel"));
        track(label);
        m_roomLabels.push_back({label, toScene(r.boundary), label->pos(), lines});
    }
}

void PlanScene::addWalls(const Project &p)
{
    if (!p.isLayerVisible(p.wallLayer()))
        return;

    // Selectable fill per wall, plus one merged outline drawn on top so
    // joined walls read as one continuous wall.
    // Remodels: new walls are solid, existing walls a light grey, and walls
    // coming out are dashed outlines with no fill, as on a demolition plan.
    std::vector<QPainterPath> pieces[2];  // new, existing
    QPen dashed(theme().ink, 1.2, Qt::DashLine);
    dashed.setCosmetic(true);
    const bool remodel = std::any_of(p.walls().begin(), p.walls().end(),
                                     [&](const Wall &w) { return p.onActiveLevel(w) && w.phase != Phase::New; });
    for (const Wall &w : p.walls()) {
        if (!p.onActiveLevel(w))
            continue;
        const QPolygonF poly = toScene(jointedOutline(w, p));
        const QBrush fill = w.phase == Phase::Existing   ? QBrush(theme().existingWallFill)
                            : w.phase == Phase::Demolish ? QBrush(Qt::transparent)
                                                         : QBrush(theme().wallFill);
        auto *item = new SelectablePolygon(poly, fill, theme().selection);
        item->setZValue(w.phase == Phase::Demolish ? 9 : 10);
        // How a sheet fills it: by type, or on a remodel by what happens to it.
        item->setData(kWallFillRole, w.phase == Phase::Demolish ? QStringLiteral("demo")
                                     : w.phase == Phase::Existing ? QStringLiteral("exst")
                                     : remodel                    ? QStringLiteral("new")
                                     : w.kind == WallKind::Exterior ? QStringLiteral("ext")
                                                                    : QStringLiteral("int"));
        QString tip = QObject::tr("%1 wall, %2 long")
                          .arg(w.kind == WallKind::Exterior ? QObject::tr("Exterior") : QObject::tr("Interior"),
                               units::formatLength(w.length(), p.unitSystem));
        if (w.phase != Phase::New)
            tip += QStringLiteral(" (%1)").arg(w.phase == Phase::Existing ? QObject::tr("existing") : QObject::tr("to be removed"));
        item->setToolTip(tip);
        if (w.phase == Phase::Demolish) {
            item->setPen(dashed);
            m_cadLayer = QStringLiteral("A-WALL-DEMO");
        } else if (w.phase == Phase::Existing) {
            m_cadLayer = QStringLiteral("A-WALL-EXST");
        } else {
            m_cadLayer = QStringLiteral("A-WALL");
        }
        track(item, w.id);
        if (w.phase == Phase::Demolish)
            continue;
        QPainterPath path;
        path.addPolygon(poly);
        path.closeSubpath();
        pieces[w.phase == Phase::Existing ? 1 : 0].push_back(std::move(path));
    }
    // Union in pairs, like a tournament: adding walls one by one to a growing
    // outline is quadratic and took seconds on large plans.
    QPainterPath merged[2];
    for (int i = 0; i < 2; ++i) {
        std::vector<QPainterPath> &v = pieces[i];
        while (v.size() > 1) {
            std::vector<QPainterPath> next;
            next.reserve(v.size() / 2 + 1);
            for (size_t k = 0; k + 1 < v.size(); k += 2)
                next.push_back(v[k].united(v[k + 1]));
            if (v.size() % 2)
                next.push_back(std::move(v.back()));
            v = std::move(next);
        }
        if (!v.empty())
            merged[i] = std::move(v.front());
    }
    for (int i = 0; i < 2; ++i) {
        if (merged[i].isEmpty())
            continue;
        m_cadLayer = i ? QStringLiteral("A-WALL-EXST") : QStringLiteral("A-WALL");
        auto *outline = new QGraphicsPathItem(merged[i].simplified());
        QPen pen(theme().ink, i ? 1.0 : 1.5);
        pen.setCosmetic(true);
        outline->setPen(pen);
        outline->setBrush(Qt::NoBrush);
        outline->setZValue(11);
        outline->setAcceptedMouseButtons(Qt::NoButton);
        track(outline);
    }
    m_cadLayer = QStringLiteral("A-WALL");
}

void DividerLine::paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *)
{
    QPen p = pen();
    if (isSelected() && !printMode) {
        p.setColor(m_selected);
        p.setWidthF(p.widthF() * 1.6);
    }
    painter->setPen(p);
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(path());
}

void PlanScene::addDividers(const Project &p)
{
    // Room dividers split an open space into rooms; they are drawn as a long
    // dash, lighter than a wall, so nobody frames them. Hide the Room dividers
    // layer to leave them off the plan and prints.
    if (!p.isLayerVisible(p.dividerLayer()))
        return;
    QPen pen(theme().ink, 1.0, Qt::CustomDashLine);
    pen.setDashPattern({8, 5});
    pen.setCosmetic(true);
    for (const Wall &w : p.allWalls()) {
        if (!w.divider || !p.onActiveLevel(w) || w.length() < 1.0)
            continue;
        QPainterPath path;
        path.moveTo(::toScene(w.start));
        path.lineTo(::toScene(w.end));
        auto *item = new DividerLine(path, pen, theme().selection);
        item->setZValue(12);
        item->setToolTip(QObject::tr("Room divider, %1 long (an invisible wall: splits rooms, never built)")
                             .arg(units::formatLength(w.length(), p.unitSystem)));
        track(item, w.id);
    }
}

namespace {

void line(QPainterPath &path, Vec2 a, Vec2 b)
{
    path.moveTo(::toScene(a));
    path.lineTo(::toScene(b));
}

// Quarter-circle door swing: leaf from `hinge` along `out`, arc back to the wall.
void swing(QPainterPath &path, Vec2 hinge, Vec2 along, Vec2 out, double leaf)
{
    line(path, hinge, hinge + out * leaf);
    const int steps = 24;
    for (int i = 0; i <= steps; ++i) {
        const double ang = (std::numbers::pi / 2) * i / steps;
        const Vec2 pt = hinge + (out * std::cos(ang) + along * std::sin(ang)) * leaf;
        if (i == 0)
            path.moveTo(::toScene(pt));
        else
            path.lineTo(::toScene(pt));
    }
}

} // namespace

QPainterPath PlanScene::openingSymbol(const Wall &w, const Opening &o)
{
    const Vec2 dir = (w.end - w.start).normalized();
    const Vec2 n = dir.perpendicular();
    const Vec2 c = w.start + dir * o.offset;
    const Vec2 a = c - dir * (o.width / 2);
    const Vec2 b = c + dir * (o.width / 2);
    const double half = w.thickness / 2;
    QPainterPath path;

    if (o.kind == OpeningKind::Window) {
        // Jamb faces on both sides of the wall, then the glass by style.
        line(path, a + n * half, b + n * half);
        line(path, a - n * half, b - n * half);
        switch (o.windowStyle) {
        case WindowStyle::Fixed:
            line(path, a, b);
            break;
        case WindowStyle::Sliding: {
            const double off = half / 3;
            line(path, a + n * off, c + dir * (o.width * 0.1) + n * off);
            line(path, c - dir * (o.width * 0.1) - n * off, b - n * off);
            break;
        }
        case WindowStyle::Casement:
            line(path, a, b);
            // Sash drawn opened out, as plans usually show it.
            line(path, a - n * half, a - n * half + (dir * 0.7 - n * 0.7) * (o.width * 0.6));
            break;
        case WindowStyle::DoubleHung:
        case WindowStyle::SingleHung:
            line(path, a + n * (half / 4), b + n * (half / 4));
            line(path, a - n * (half / 4), b - n * (half / 4));
            break;
        case WindowStyle::Awning:
        case WindowStyle::Hopper: {
            // The glass, and the sash tipped open (out at the bottom for an awning,
            // in at the top for a hopper) dashed across the middle.
            line(path, a, b);
            const Vec2 tip = (o.windowStyle == WindowStyle::Awning ? n * -1.0 : n) * (half + units::inches(4));
            for (double s = 0; s < o.width; s += units::inches(4)) {
                const double e = std::min(s + units::inches(2), o.width);
                line(path, a + dir * s + tip, a + dir * e + tip);
            }
            line(path, a, a + tip);
            line(path, b, b + tip);
            break;
        }
        case WindowStyle::ArchTop:
            // The glass, with a second line for the arch's frame above the cut.
            line(path, a, b);
            line(path, a + n * (half / 2), b + n * (half / 2));
            break;
        case WindowStyle::Round:
            // A round window cut through its middle: glass, and the curve of its frame shown by short ticks.
            line(path, a, b);
            line(path, a + n * (half / 2), a - n * (half / 2));
            line(path, b + n * (half / 2), b - n * (half / 2));
            break;
        }
        return path;
    }

    const Vec2 out = o.swingFlipped ? n * -1.0 : n;
    switch (o.doorStyle) {
    case DoorStyle::Cased:
        // An open doorway: the head above shown dashed across it.
        for (const double side : {half, -half})
            for (double s = 0; s < o.width; s += units::inches(6)) {
                const double e = std::min(s + units::inches(3), o.width);
                line(path, a + dir * s + n * side, a + dir * e + n * side);
            }
        break;
    case DoorStyle::PassThrough:
        // The stool at counter height, below the cut: its edges past both faces.
        line(path, a + n * (half + units::inches(1.5)), b + n * (half + units::inches(1.5)));
        line(path, a - n * (half + units::inches(1.5)), b - n * (half + units::inches(1.5)));
        break;
    case DoorStyle::Niche: {
        // The back of the recess, and its open face dashed.
        const double depth = nicheDepth(w);
        line(path, a + out * (half - depth), b + out * (half - depth));
        for (double s = 0; s < o.width; s += units::inches(3)) {
            const double e = std::min(s + units::inches(1.5), o.width);
            line(path, a + dir * s + out * half, a + dir * e + out * half);
        }
        break;
    }
    case DoorStyle::Hinged:
        if (o.hingeAtEnd)
            swing(path, b, dir * -1.0, out, o.width);
        else
            swing(path, a, dir, out, o.width);
        break;
    case DoorStyle::Dutch: {
        // Swings like a hinged door; a short line across the leaf marks the split.
        const Vec2 hinge = o.hingeAtEnd ? b : a;
        const Vec2 along = o.hingeAtEnd ? dir * -1.0 : dir;
        swing(path, hinge, along, out, o.width);
        const Vec2 mid = hinge + out * (o.width * 0.5);
        line(path, mid - along * units::inches(3), mid + along * units::inches(3));
        break;
    }
    case DoorStyle::EntrySidelights: {
        // The door in the middle, and glass in each sidelight.
        const double sl = sidelightWidth(o), leaf = doorLeafWidth(o);
        const Vec2 l0 = a + dir * sl, l1 = b - dir * sl;
        if (o.hingeAtEnd)
            swing(path, l1, dir * -1.0, out, leaf);
        else
            swing(path, l0, dir, out, leaf);
        line(path, a, l0);
        line(path, l1, b);
        for (const Vec2 m : {l0, l1})
            line(path, m + n * half, m - n * half);
        break;
    }
    case DoorStyle::MultiSlide: {
        // Panels on stepped tracks across the wall's thickness.
        const int panels = std::clamp(int(std::lround(o.width / units::inches(40))), 3, 6);
        const double each = o.width / panels;
        for (int i = 0; i < panels; ++i) {
            const double off = -half * 0.7 + (panels > 1 ? 1.4 * half * i / (panels - 1) : 0.0);
            line(path, a + dir * (i * each - (i ? units::inches(1.5) : 0.0)) + n * off,
                 a + dir * ((i + 1) * each + (i + 1 < panels ? units::inches(1.5) : 0.0)) + n * off);
        }
        break;
    }
    case DoorStyle::FoldingPatio: {
        // Panels folding out in a zig-zag, stacked toward one jamb.
        const int panels = std::clamp(int(std::lround(o.width / units::inches(32))), 3, 8);
        const double each = o.width / panels;
        const Vec2 from = o.hingeAtEnd ? b : a, along = o.hingeAtEnd ? dir * -1.0 : dir;
        const double fold = each * 0.6;  // how far each panel stands out when half folded
        Vec2 p = from;
        for (int i = 0; i < panels; ++i) {
            const Vec2 q = from + along * (each * 0.8 * (i + 1)) + (i % 2 == 0 ? out * fold : Vec2{0, 0});
            line(path, p, q);
            p = q;
        }
        break;
    }
    case DoorStyle::DoublePocket: {
        // Two doors meeting in the middle, each with its pocket dashed.
        line(path, a + dir * (o.width * 0.1), c - dir * units::inches(0.5));
        line(path, c + dir * units::inches(0.5), b - dir * (o.width * 0.1));
        for (const auto &[end, away] : {std::pair{a, dir * -1.0}, std::pair{b, dir}})
            for (double s = 0; s < o.width / 2; s += units::inches(4)) {
                const double e = std::min(s + units::inches(2), o.width / 2);
                line(path, end + away * s, end + away * e);
            }
        break;
    }
    case DoorStyle::Barn:
    case DoorStyle::DoubleBarn: {
        // The leaf on the face of the wall over the opening, and where it rolls to dashed.
        const double face = half + units::inches(1.5), over = units::inches(2);
        const Vec2 f = out * face;
        line(path, a - dir * over + f, b + dir * over + f);
        line(path, a - dir * over + f + out * units::inches(1.5), b + dir * over + f + out * units::inches(1.5));
        auto parked = [&](Vec2 from, Vec2 to) {
            const double len = distance(from, to);
            const Vec2 d = (to - from).normalized();
            for (double s = 0; s < len; s += units::inches(4)) {
                const double e = std::min(s + units::inches(2), len);
                line(path, from + d * s + f, from + d * e + f);
            }
        };
        const double w = o.width + 2 * over;
        if (o.doorStyle == DoorStyle::DoubleBarn) {
            parked(a - dir * over, a - dir * (over + w / 2));
            parked(b + dir * over, b + dir * (over + w / 2));
        } else if (o.hingeAtEnd) {
            parked(b + dir * over, b + dir * (over + w));
        } else {
            parked(a - dir * over, a - dir * (over + w));
        }
        break;
    }
    case DoorStyle::Double:
        swing(path, a, dir, out, o.width / 2);
        swing(path, b, dir * -1.0, out, o.width / 2);
        break;
    case DoorStyle::Sliding: {
        // Two panels in the wall's thickness, overlapping in the middle.
        const double off = half / 3;
        const double panel = o.width * 0.55;
        line(path, a + n * off, a + dir * panel + n * off);
        line(path, b - n * off, b - dir * panel - n * off);
        break;
    }
    case DoorStyle::Pocket: {
        // The door slides into the wall past one jamb; the pocket is dashed.
        line(path, a, b - dir * (o.width * 0.15));
        for (double s = 0; s < o.width; s += units::inches(4)) {
            const double e = std::min(s + units::inches(2), o.width);
            line(path, a - dir * s, a - dir * e);
        }
        break;
    }
    case DoorStyle::Bifold: {
        // Two pairs of panels folding into a V on each side.
        const double fold = o.width / 4;
        const Vec2 tip = out * (fold * 0.7);
        line(path, a, a + dir * (fold * 0.7) + tip);
        line(path, a + dir * (fold * 0.7) + tip, a + dir * (fold * 1.4));
        line(path, b, b - dir * (fold * 0.7) + tip);
        line(path, b - dir * (fold * 0.7) + tip, b - dir * (fold * 1.4));
        break;
    }
    case DoorStyle::Garage: {
        // The door panel in the wall, and its overhead track dashed into the garage.
        line(path, a, b);
        const double depth = std::max(o.height, units::feet(7));
        for (const Vec2 side : {a, b})
            for (double s = 0; s < depth; s += units::inches(12)) {
                const double e = std::min(s + units::inches(6), depth);
                line(path, side + out * s, side + out * e);
            }
        break;
    }
    }
    return path;
}

QPainterPath PlanScene::stairSymbol(const Project &p, const Stair &s, bool arrow)
{
    const StairLayout layout = layoutStair(p, s);
    QPainterPath path;
    for (const StairStep &step : layout.steps) {
        QPolygonF poly = toScene(step.footprint);
        poly << poly.first();
        path.addPolygon(poly);
    }
    if (arrow && layout.walkLine.size() >= 2) {
        path.moveTo(::toScene(layout.walkLine.front()));
        for (size_t i = 1; i < layout.walkLine.size(); ++i)
            path.lineTo(::toScene(layout.walkLine[i]));
        // Arrowhead at the top.
        const Vec2 tip = layout.walkLine.back();
        const Vec2 back = (layout.walkLine[layout.walkLine.size() - 2] - tip).normalized() * units::inches(9);
        const Vec2 side = back.perpendicular() * 0.5;
        path.moveTo(::toScene(tip + back + side));
        path.lineTo(::toScene(tip));
        path.lineTo(::toScene(tip + back - side));
    }
    return path;
}

void PlanScene::addStairs(const Project &p)
{
    if (!p.isLayerVisible(p.stairLayer()))
        return;
    QPen pen(theme().ink, 1.0);
    pen.setCosmetic(true);
    QPen dashed(DimensionColor::usual(), 1.0, Qt::DashLine);
    dashed.setCosmetic(true);
    const Level *below = p.levelBelow(p.activeLevel());

    for (const Stair &s : p.stairs()) {
        const bool here = s.level == p.activeLevel();
        const bool fromBelow = below && s.level == below->id;  // the stair arriving through this floor
        if (!here && !fromBelow)
            continue;
        const StairLayout layout = layoutStair(p, s);
        if (here) {
            // One selectable shape covering the whole stair, then the symbol on top.
            QPainterPath outline;
            for (const StairStep &step : layout.steps) {
                QPainterPath part;
                part.addPolygon(toScene(step.footprint));
                part.closeSubpath();
                outline = outline.united(part);
            }
            auto *hit = new SelectablePolygon(outline.simplified().toFillPolygon(), theme().stairFill, theme().selectionFill);
            hit->setZValue(14);
            hit->setToolTip(QObject::tr("Stairs: %1 risers of %2, %3 treads")
                                .arg(layout.risers)
                                .arg(units::formatLength(layout.riser, p.unitSystem, 8))
                                .arg(layout.risers - 1));
            track(hit, s.id);
        }
        if (fromBelow) {
            // The hole cut in this floor, its edge, and the guard around its open sides.
            const StairOpening hole = stairOpening(p, s);
            QPainterPath fill;
            for (const Polygon &piece : hole.pieces) {
                QPainterPath part;
                part.addPolygon(toScene(piece));
                part.closeSubpath();
                fill = fill.united(part);
            }
            if (!fill.isEmpty()) {
                auto *holeItem = new QGraphicsPathItem(fill.simplified());
                holeItem->setBrush(theme().paper);
                holeItem->setPen(Qt::NoPen);
                holeItem->setZValue(13);
                holeItem->setAcceptedMouseButtons(Qt::NoButton);
                holeItem->setToolTip(QObject::tr("Floor opening for the stair below"));
                track(holeItem);
                QPainterPath edge, guard;
                for (const Segment &e : hole.edges) {
                    edge.moveTo(::toScene(e.a));
                    edge.lineTo(::toScene(e.b));
                }
                for (const Segment &g : hole.guards) {
                    const Vec2 out = (g.b - g.a).normalized().perpendicular() * -1.0;  // onto the floor side
                    for (double off : {units::inches(0.5), units::inches(4)}) {
                        guard.moveTo(::toScene(g.a + out * off));
                        guard.lineTo(::toScene(g.b + out * off));
                    }
                }
                auto *edgeItem = new QGraphicsPathItem(edge);
                edgeItem->setPen(pen);
                edgeItem->setZValue(15);
                edgeItem->setAcceptedMouseButtons(Qt::NoButton);
                track(edgeItem);
                auto *guardItem = new QGraphicsPathItem(guard);
                QPen guardPen(theme().ink, 1.0);
                guardPen.setCosmetic(true);
                guardItem->setPen(guardPen);
                guardItem->setZValue(15);
                guardItem->setAcceptedMouseButtons(Qt::NoButton);
                guardItem->setToolTip(QObject::tr("Guard rail, 36\" high"));
                track(guardItem);
            }
        }
        auto *sym = new QGraphicsPathItem(stairSymbol(p, s, here));
        sym->setPen(here ? pen : dashed);
        sym->setZValue(15);
        sym->setAcceptedMouseButtons(Qt::NoButton);
        track(sym);
        if (!layout.walkLine.empty()) {
            auto *label = new LabelItem({here ? QObject::tr("UP") : QObject::tr("DN")});
            label->setPos(::toScene(layout.walkLine.front() - s.direction * units::inches(10)));
            label->setZValue(25);
            track(label);
        }
    }
}

QPainterPath PlanScene::fixtureSymbol(const Fixture &f)
{
    // Draw in the fixture's own frame: x across the front from the left,
    // y from the back (0) to the front (depth). Then map into the plan.
    const double w = f.width, d = f.depth;
    const double in = units::inches(1);
    QPainterPath s;
    s.addRect(0, 0, w, d);
    const bool library = int(f.kind) >= int(FixtureKind::DrawerBase);  // drawn from its cabinet shape
    if (library && (isCabinet(f.kind) || f.kind == FixtureKind::RangeHood || f.kind == FixtureKind::Microwave)) {
        // The cabinet frame runs left to right as you face it; this one from the cabinet's own left.
        const CabinetShape shape = cabinetShape(f);
        auto at = [w](Vec2 p) { return QPointF(w - p.x, p.y); };
        s = QPainterPath();
        QPolygonF outline;
        for (Vec2 p : shape.outline)
            outline << at(p);
        s.addPolygon(outline);
        s.closeSubpath();
        if (f.elevation > units::inches(12)) {
            // Up on the wall: crossed, like other wall cabinets.
            const QRectF r = outline.boundingRect();
            s.moveTo(r.topLeft());
            s.lineTo(r.bottomRight());
            s.moveTo(r.topRight());
            s.lineTo(r.bottomLeft());
        } else {
            for (const CabinetFace &face : shape.faces) {  // the door line
                s.moveTo(at(face.a));
                s.lineTo(at(face.b));
            }
        }
    }
    if (takesSeatingOverhang(f.kind) && f.seatingOverhang > 0) {
        // The top past the back for seating, and stools tucked under it.
        // (The library cabinets' frame is mirrored: x from the right.)
        const double o = f.seatingOverhang;
        s.addRect(0, -o, w, o);
        const int stools = seatingStools(f);
        for (int i = 0; i < stools; ++i) {
            const double x = w * (i + 0.5) / stools;
            s.addEllipse(QPointF(x, -o + 2 * in), 7.5 * in, 7.5 * in);
        }
    }
    const bool cabinetLibrary = library && (isCabinet(f.kind) || f.kind == FixtureKind::RangeHood || f.kind == FixtureKind::Microwave);
    switch (cabinetLibrary ? FixtureKind::Refrigerator : f.kind) {  // (Refrigerator: nothing more to draw)
    case FixtureKind::BaseCabinet:
    case FixtureKind::Island:
        s.moveTo(0, d - 1.5 * in);  // cabinet face under the counter's front edge
        s.lineTo(w, d - 1.5 * in);
        break;
    case FixtureKind::SinkBase: {
        const double bowl = std::min(w / 2 - 2 * in, 15 * in);
        s.addRoundedRect(w / 2 - bowl - in, 3 * in, bowl, d - 7 * in, 2 * in, 2 * in);
        s.addRoundedRect(w / 2 + in, 3 * in, bowl, d - 7 * in, 2 * in, 2 * in);
        s.addEllipse(QPointF(w / 2, 2 * in), in, in);  // faucet
        break;
    }
    case FixtureKind::WallCabinet:
    case FixtureKind::TallCabinet:
        s.moveTo(0, 0);
        s.lineTo(w, d);
        s.moveTo(w, 0);
        s.lineTo(0, d);
        break;
    case FixtureKind::Range: {
        const double r = std::min(w, d) / 6;
        for (double x : {w / 4, 3 * w / 4})
            for (double y : {d * 0.32, d * 0.7})
                s.addEllipse(QPointF(x, y), r, r);
        break;
    }
    case FixtureKind::Toilet:
        s = QPainterPath();
        s.addRoundedRect(0, 0, w, 8 * in, in, in);
        s.addEllipse(QRectF(w / 2 - 7.5 * in, 8 * in, 15 * in, d - 8 * in));
        break;
    case FixtureKind::Vanity:
        s.addEllipse(QPointF(w / 2, d / 2 + in), std::min(8 * in, w / 2 - 2 * in), 6 * in);
        break;
    case FixtureKind::DoubleVanity:
        for (double x : {w / 4, 3 * w / 4})
            s.addEllipse(QPointF(x, d / 2 + in), std::min(8 * in, w / 4 - 2 * in), 6 * in);
        break;
    case FixtureKind::Bathtub:
        s.addRoundedRect(3 * in, 3 * in, w - 6 * in, d - 6 * in, 8 * in, 8 * in);
        s.addEllipse(QPointF(7 * in, d / 2), 1.2 * in, 1.2 * in);
        break;
    case FixtureKind::Shower:
        s.moveTo(0, 0);
        s.lineTo(w, d);
        s.moveTo(w, 0);
        s.lineTo(0, d);
        s.addEllipse(QPointF(w / 2, d / 2), 1.5 * in, 1.5 * in);
        break;
    case FixtureKind::TubShower:
        s.addRoundedRect(3 * in, 3 * in, w - 6 * in, d - 6 * in, 8 * in, 8 * in);
        s.addEllipse(QPointF(7 * in, d / 2), 1.2 * in, 1.2 * in);
        s.moveTo(0, d - 2.5 * in);  // curtain rod
        s.lineTo(w, d - 2.5 * in);
        break;
    case FixtureKind::FreestandingTub:
        s = QPainterPath();
        s.addRoundedRect(0, 0, w, d, d / 2, d / 2);
        s.addRoundedRect(3 * in, 3 * in, w - 6 * in, d - 6 * in, d / 2 - 3 * in, d / 2 - 3 * in);
        s.addEllipse(QPointF(w / 2, d / 2), 1.2 * in, 1.2 * in);
        break;
    case FixtureKind::WalkInShower:
        s.moveTo(0, 0);
        s.lineTo(w, d);
        s.moveTo(w, 0);
        s.lineTo(0, d);
        s.addEllipse(QPointF(w / 2, d / 2), 1.5 * in, 1.5 * in);
        s.addRect(QRectF(w - w * 0.6, d - 0.5 * in, w * 0.6, 0.5 * in));  // the glass panel
        break;
    case FixtureKind::NeoAngleShower: {
        // The plan frame runs from the fixture's own left as you face it, like cabinets.
        const double cut = std::min(w, d) * 0.42;
        auto at = [&](double x, double y) { return QPointF(f.mirrored ? w - x : x, y); };
        s = QPainterPath();
        QPolygonF pan{at(0, 0), at(w, 0), at(w, d - cut), at(w - cut, d), at(0, d)};
        pan << pan.first();
        s.addPolygon(pan);
        s.addEllipse(at(w / 2 - in * 2, d / 2 - in * 2), 1.5 * in, 1.5 * in);
        s.moveTo(at(w - cut * 0.5, d - cut * 0.5));  // door swing hint
        s.lineTo(at(w - cut * 0.5 + cut * 0.4, d - cut * 0.5 + cut * 0.4));
        break;
    }
    case FixtureKind::PedestalSink:
    case FixtureKind::WallSink:
        s = QPainterPath();
        s.addRoundedRect(0, 0, w, d, 4 * in, 4 * in);
        s.addEllipse(QPointF(w / 2, d / 2 + in), std::min(7 * in, w / 2 - 2 * in), std::min(5.5 * in, d / 2 - 2 * in));
        break;
    case FixtureKind::WallHungToilet:
    case FixtureKind::Bidet:
        s = QPainterPath();
        s.addRoundedRect(w / 2 - 6 * in, 0, 12 * in, 3 * in, in, in);
        s.addEllipse(QRectF(w / 2 - 7.5 * in, 1 * in, 15 * in, d - in));
        if (f.kind == FixtureKind::Bidet)
            s.addEllipse(QPointF(w / 2, 4 * in), in, in);
        break;
    case FixtureKind::MedicineCabinet:
    case FixtureKind::TowelBar:
    case FixtureKind::GrabBar:
    case FixtureKind::PaperHolder:
        s = QPainterPath();
        s.addRect(QRectF(0, 0, w, d));
        break;
    case FixtureKind::Washer:
    case FixtureKind::Dryer:
        s.addEllipse(QPointF(w / 2, d / 2 + in), std::min(w, d) * 0.35, std::min(w, d) * 0.35);
        break;
    case FixtureKind::WaterHeater:
        s = QPainterPath();
        s.addEllipse(QRectF(0, 0, w, d));
        break;
    case FixtureKind::Refrigerator:
    case FixtureKind::Dishwasher:
        break;
    // Electrical symbols, in the usual plan style. Wall devices have a short
    // lead from the wall face (y = 0) to the symbol.
    case FixtureKind::Outlet:
    case FixtureKind::GfciOutlet: {
        s = QPainterPath();
        const double r = 2.5 * in;
        const QPointF c(w / 2, d - r - 0.5 * in);
        s.moveTo(w / 2, 0);
        s.lineTo(w / 2, c.y() - r);
        s.addEllipse(c, r, r);
        for (double dy : {-0.9 * in, 0.9 * in}) {  // the two lines of a duplex, parallel to the wall
            const double half = std::sqrt(r * r - dy * dy);
            s.moveTo(c.x() - half - 1.5 * in, c.y() + dy);
            s.lineTo(c.x() + half + 1.5 * in, c.y() + dy);
        }
        break;
    }
    case FixtureKind::Switch:
    case FixtureKind::ThreeWaySwitch:
        s = QPainterPath();
        s.moveTo(w / 2, 0);
        s.lineTo(w / 2, 1.5 * in);
        break;
    case FixtureKind::WallLight: {
        s = QPainterPath();
        const double r = 2.5 * in;
        s.moveTo(0, 0);
        s.lineTo(w, 0);
        s.addEllipse(QPointF(w / 2, d - r - 0.5 * in), r, r);
        s.moveTo(w / 2, 0);
        s.lineTo(w / 2, d - 2 * r - 0.5 * in);
        break;
    }
    case FixtureKind::CeilingLight: {
        s = QPainterPath();
        const double r = std::min(w, d) / 2;
        const QPointF c(w / 2, d / 2);
        s.addEllipse(c, r, r);
        const double k = r * 0.7071;
        s.moveTo(c.x() - k, c.y() - k);
        s.lineTo(c.x() + k, c.y() + k);
        s.moveTo(c.x() + k, c.y() - k);
        s.lineTo(c.x() - k, c.y() + k);
        break;
    }
    case FixtureKind::RecessedLight: {
        s = QPainterPath();
        const double r = std::min(w, d) / 2;
        s.addEllipse(QPointF(w / 2, d / 2), r, r);
        s.addEllipse(QPointF(w / 2, d / 2), r * 0.55, r * 0.55);
        break;
    }
    case FixtureKind::CeilingFan: {
        s = QPainterPath();
        const QPointF c(w / 2, d / 2);
        const double r = std::min(w, d) / 2;
        s.addEllipse(c, 3 * in, 3 * in);
        for (int i = 0; i < 4; ++i) {  // four blades
            QPainterPath blade;
            blade.addRoundedRect(QRectF(3 * in, -2.5 * in, r - 3 * in, 5 * in), 2 * in, 2 * in);
            QTransform t;
            t.translate(c.x(), c.y());
            t.rotate(45 + 90 * i);
            s.addPath(t.map(blade));
        }
        break;
    }
    case FixtureKind::SmokeAlarm: {
        s = QPainterPath();
        s.addEllipse(QPointF(w / 2, d / 2), std::min(w, d) / 2, std::min(w, d) / 2);
        break;
    }
    case FixtureKind::ExhaustFan:
        s.addEllipse(QPointF(w / 2, d / 2), std::min(w, d) * 0.35, std::min(w, d) * 0.35);
        break;
    case FixtureKind::QueenBed:
    case FixtureKind::KingBed:
    case FixtureKind::TwinBed: {
        // Headboard at the back, pillows, and the turned-down sheet.
        s.moveTo(0, 3 * in);
        s.lineTo(w, 3 * in);
        const int pillows = f.kind == FixtureKind::TwinBed ? 1 : 2;
        const double pw = (w - 6 * in) / pillows;
        for (int i = 0; i < pillows; ++i)
            s.addRoundedRect(3 * in + i * pw + in, 5 * in, pw - 2 * in, 12 * in, 3 * in, 3 * in);
        s.moveTo(0, 24 * in);
        s.lineTo(w, 24 * in);
        s.moveTo(0, 24 * in);
        s.lineTo(w * 0.3, 30 * in);
        break;
    }
    case FixtureKind::Sofa:
    case FixtureKind::Loveseat:
    case FixtureKind::Armchair: {
        const double arm = 6 * in, back = 9 * in;
        s.addRect(arm, 0, w - 2 * arm, back);
        s.moveTo(arm, back);
        s.lineTo(arm, d);
        s.moveTo(w - arm, back);
        s.lineTo(w - arm, d);
        const int seats = f.kind == FixtureKind::Armchair ? 1 : f.kind == FixtureKind::Loveseat ? 2 : 3;
        for (int i = 1; i < seats; ++i) {
            const double x = arm + (w - 2 * arm) * i / seats;
            s.moveTo(x, back);
            s.lineTo(x, d - 2 * in);
        }
        break;
    }
    case FixtureKind::DiningTable: {
        // Chairs around the table, drawn just outside it.
        const double cw = 18 * in, cd = 16 * in;
        const int perSide = std::max(1, int((w - 6 * in) / (24 * in)));
        for (int i = 0; i < perSide; ++i) {
            const double x = (w / perSide) * (i + 0.5) - cw / 2;
            s.addRect(x, -cd + 4 * in, cw, cd - 4 * in);
            s.addRect(x, d, cw, cd - 4 * in);
        }
        s.addRect(-cd + 4 * in, d / 2 - cw / 2, cd - 4 * in, cw);
        s.addRect(w, d / 2 - cw / 2, cd - 4 * in, cw);
        break;
    }
    case FixtureKind::Desk: {
        const double cw = 20 * in;
        s.addEllipse(QPointF(w / 2, d + 10 * in), cw / 2, cw / 2);  // the chair
        break;
    }
    case FixtureKind::Dresser:
        s.moveTo(0, d - 2 * in);
        s.lineTo(w, d - 2 * in);
        break;
    case FixtureKind::Bookshelf:
        s.moveTo(0, 0);
        s.lineTo(w, d);
        break;
    case FixtureKind::TvConsole:
        s.addRect(w * 0.15, in, w * 0.7, 2 * in);  // the screen
        break;
    case FixtureKind::CoffeeTable:
        s.addRect(2 * in, 2 * in, w - 4 * in, d - 4 * in);
        break;
    case FixtureKind::Nightstand:
        s.addEllipse(QPointF(w / 2, d / 2), 4 * in, 4 * in);  // lamp
        break;
    case FixtureKind::ClosetShelfRod:
    case FixtureKind::ClosetDoubleRod: {
        // The shelf, solid, and each rod as a dashed line under it.
        s = QPainterPath();
        s.addRect(0, 0, w, closet::kShelfDepth);
        const int rods = f.kind == FixtureKind::ClosetDoubleRod ? 2 : 1;
        for (int r = 0; r < rods; ++r) {
            const double y = closet::kRodFromWall - (rods == 2 ? (r == 0 ? 1.5 : -1.5) * in : 0) - 1.5 * in;
            for (double x = 2 * in; x < w - 2 * in; x += 9 * in) {
                s.moveTo(x, y);
                s.lineTo(std::min(x + 6 * in, w - 2 * in), y);
            }
        }
        break;
    }
    case FixtureKind::ClosetShelves:
        for (double y = d / 3; y < d - 1; y += d / 3) {
            s.moveTo(0, y);
            s.lineTo(w, y);
        }
        break;
    case FixtureKind::BuiltInBookcase:
        s.moveTo(0, 0.75 * in);
        s.lineTo(w, 0.75 * in);
        s.moveTo(w / 2, 0.75 * in);
        s.lineTo(w / 2, d);
        break;
    case FixtureKind::BuiltInBench:
        s.addRect(2 * in, 2 * in, w - 4 * in, d - 5 * in);  // the cushion
        break;
    case FixtureKind::Fireplace:
    case FixtureKind::FireplaceChase: {
        // The firebox narrowing back from the opening (in the chase, behind the wall line).
        const FireplaceParts fp = fireplaceShape(f);
        const double x0 = (w - fp.openingWidth) / 2, x1 = x0 + fp.openingWidth, inset = fp.openingWidth * 0.2;
        const double backY = f.kind == FixtureKind::Fireplace ? 4 * in : -18 * in;
        QPolygonF box{QPointF(x0, d), QPointF(x0 + inset, backY), QPointF(x1 - inset, backY), QPointF(x1, d)};
        s.addPolygon(box);
        break;
    }
    }
    const Vec2 fw = f.facing.normalized();
    const Vec2 side{fw.y, -fw.x};
    const Vec2 origin = f.position - fw * (d / 2) - side * (w / 2);  // back-left corner
    // local (x, y) -> model origin + side*x + facing*y -> scene (x, -y)
    const QTransform t(side.x, -side.y, fw.x, -fw.y, origin.x, -origin.y);
    return t.map(s);
}

QPainterPath PlanScene::fixtureText(const Fixture &f)
{
    QString text;
    switch (f.kind) {
    case FixtureKind::Refrigerator: text = QStringLiteral("REF"); break;
    case FixtureKind::Dishwasher: text = QStringLiteral("DW"); break;
    case FixtureKind::Washer: text = QStringLiteral("W"); break;
    case FixtureKind::Dryer: text = QStringLiteral("D"); break;
    case FixtureKind::WaterHeater: text = QStringLiteral("WH"); break;
    case FixtureKind::GfciOutlet: text = QStringLiteral("GFI"); break;
    case FixtureKind::Switch: text = QStringLiteral("S"); break;
    case FixtureKind::ThreeWaySwitch: text = QStringLiteral("S3"); break;
    case FixtureKind::SmokeAlarm: text = QStringLiteral("SD"); break;
    case FixtureKind::ClosetShelfRod: text = QStringLiteral("S&R"); break;
    case FixtureKind::ClosetDoubleRod: text = QStringLiteral("DBL S&R"); break;
    case FixtureKind::ClosetShelves: text = QStringLiteral("SHELVES"); break;
    case FixtureKind::Fireplace:
    case FixtureKind::FireplaceChase: text = QStringLiteral("FP"); break;
    case FixtureKind::BuiltInBookcase: text = QStringLiteral("BOOKCASE"); break;
    case FixtureKind::BuiltInBench: text = QStringLiteral("BENCH"); break;
    default:
        text = cabinetCode(f);  // B24, W3030, ... as on the cabinet schedule
        if (text.isEmpty() || f.kind == FixtureKind::SinkBase || f.width < units::inches(8))
            return {};
        break;
    }
    static QHash<QString, QPainterPath> shaped;  // see modelText
    if (!shaped.contains(text)) {
        QFont font;
        font.setPixelSize(100);
        font.setBold(true);
        QPainterPath shape;
        shape.addText(0, 0, font, text);
        if (shaped.size() > 2000)
            shaped.clear();
        shaped.insert(text, shape);
    }
    const QPainterPath path = shaped.value(text);
    const QRectF r = path.boundingRect();
    double height = units::inches(5);
    Vec2 at = f.position;
    if (isCabinet(f.kind)) {
        // Base cabinets labelled near the front, wall cabinets near the wall, so they don't collide.
        height = units::inches(2.5);
        const Vec2 fw = f.facing.normalized();
        at = isWallHung(f.kind) ? f.position - fw * (f.depth / 2 - units::inches(3)) : f.position + fw * std::min(f.depth / 2 - units::inches(5), units::inches(7));
        if (f.kind == FixtureKind::LazySusanBase)
            at = cabinetToPlan(f, {f.mirrored ? f.width - units::inches(10) : units::inches(10), units::inches(10)});
    } else if (isClosetFitting(f.kind) && f.kind != FixtureKind::ClosetShelves) {
        at = f.position + f.facing.normalized() * (f.depth / 2 - units::inches(5));  // in the hanging space, clear of the rods
        height = units::inches(3.5);
    } else if (f.kind == FixtureKind::GfciOutlet) {
        at = f.position + f.facing.normalized() * (f.depth / 2 + units::inches(3));  // in front of the outlet
        height = units::inches(3.5);
    } else if (f.kind == FixtureKind::Switch || f.kind == FixtureKind::ThreeWaySwitch) {
        at = f.position + f.facing.normalized() * units::inches(1.5);  // clear of the lead from the wall
    }
    QTransform t;
    t.translate(::toScene(at).x(), ::toScene(at).y());
    t.scale(height / r.height(), height / r.height());
    t.translate(-r.center().x(), -r.center().y());
    return t.map(path);
}

QPainterPath PlanScene::modelText(const QStringList &lines, QPointF topLeft, double lineHeight, bool bold)
{
    // Shaping text into outlines is slow, and plans repeat the same few words
    // (door marks, sizes, room names), so the outlines are kept by text.
    static QHash<QString, std::pair<QPainterPath, double>> cache;
    const QString key = (bold ? QStringLiteral("b\x1f") : QStringLiteral("r\x1f")) + lines.join(QChar(0x1e));
    auto it = cache.constFind(key);
    if (it == cache.constEnd()) {
        QFont font;
        font.setPixelSize(100);
        font.setBold(bold);
        const QFontMetricsF fm(font);
        QPainterPath path;
        for (int i = 0; i < lines.size(); ++i)
            path.addText(0, fm.ascent() + i * fm.lineSpacing(), font, lines[i]);
        if (cache.size() > 4000)
            cache.clear();
        it = cache.insert(key, {path, fm.lineSpacing()});
    }
    const QPainterPath &path = it->first;
    const double scale = lineHeight / it->second;
    QTransform t;
    t.translate(topLeft.x(), topLeft.y());
    t.scale(scale, scale);
    return t.map(path);
}

void PlanScene::addFoundation(const Project &p)
{
    const FoundationPlan plan = foundationPlan(p);
    if (plan.empty())
        return;
    const FoundationSettings &f = p.foundation;
    const bool slab = f.kind == FoundationKind::Slab;
    auto poly = [](const Polygon &pts) {
        QPolygonF q = toScene(pts);
        q << q.first();
        return q;
    };
    auto pathItem = [&](const QPainterPath &path, const QPen &pen, const QBrush &brush, double z) {
        auto *item = new QGraphicsPathItem(path);
        item->setPen(pen);
        item->setBrush(brush);
        item->setZValue(z);
        item->setAcceptedMouseButtons(Qt::NoButton);
        track(item);
        return item;
    };
    QPen ink(theme().ink, 1.6);
    ink.setCosmetic(true);
    QPen thin(theme().ink, 0.8);
    thin.setCosmetic(true);
    QPen hidden(theme().ink, 0.9, Qt::DashLine);
    hidden.setCosmetic(true);
    const QColor concrete = theme().darkPlan ? QColor(0x5c, 0x56, 0x4f) : QColor(0xd9, 0xd4, 0xcc);

    // The walls above, faint, to line things up with.
    QPainterPath above;
    for (const Wall &w : p.walls())
        if (w.level == plan.level)
            above.addPolygon(poly(w.outline()));
    QPen faint(theme().faintInk, 0.8, Qt::DotLine);
    faint.setCosmetic(true);
    pathItem(above, faint, Qt::NoBrush, 1);

    QPainterPath outer, inner;
    outer.addPolygon(poly(plan.wallOuter));
    inner.addPolygon(poly(plan.wallInner));
    if (slab) {
        // Slab: concrete to the edge; the thickened edge and footing below it are hidden lines.
        pathItem(outer, ink, concrete, 2);
        pathItem(inner, hidden, Qt::NoBrush, 3);
    } else {
        // Crawlspace: the stem wall cut in plan, its footing dashed either side.
        QPainterPath band = outer.subtracted(inner);
        pathItem(band, ink, QBrush(concrete.darker(125), Qt::SolidPattern), 3);
        QPainterPath footing;
        footing.addPolygon(poly(plan.footingOuter));
        footing.addPolygon(poly(plan.footingInner));
        pathItem(footing, hidden, Qt::NoBrush, 2);
        if (floorSystem(p).slab)
            pathItem(inner, Qt::NoPen, QBrush(concrete, Qt::Dense5Pattern), 2);  // slab inside the walls
    }
    if (hasFramedFloor(f.kind)) {
        // Girders, the posts and piers under them, and the wall pockets.
        // Each is picked and moved on its own (see PlanView).
        QPen beamPen(theme().ink, 1.4, Qt::DashLine);
        beamPen.setCosmetic(true);
        QPen centre(theme().ink, 2.2, Qt::DashDotLine);
        centre.setCosmetic(true);
        auto support = [&](const QPainterPath &path, const QPen &pen, const QBrush &brush, double z, Id id, const QString &key,
                           const QString &tip) {
            auto *item = new SupportItem(path);
            item->setPen(pen);
            item->setBrush(brush);
            item->setZValue(z);
            item->setFlag(QGraphicsItem::ItemIsSelectable);
            item->setAcceptedMouseButtons(Qt::LeftButton);
            if (id)
                item->setData(kIdRole, QVariant::fromValue<qulonglong>(id));
            item->setData(kKindRole, key);
            item->setToolTip(tip);
            track(item);
            return item;
        };
        for (size_t i = 0; i < plan.beams.size(); ++i) {
            const FoundationBeam &b = plan.beams[i];
            const double len = distance(b.a, b.b);
            if (len < 1)
                continue;
            const BeamSize &size = beamSize(b.size);
            const Vec2 u = (b.b - b.a) * (1.0 / len), n = u.perpendicular() * (size.width / 2);
            QPainterPath body;
            body.addPolygon(poly({b.a + n, b.b + n, b.b - n, b.a - n}));
            QPainterPath line;
            line.moveTo(::toScene(b.a));
            line.lineTo(::toScene(b.b));
            const QString tip = QObject::tr("%1 %2: drag to move it, drag an end to stretch it; its size and supports are in Details")
                                    .arg(size.name, b.flush ? QObject::tr("flush beam") : QObject::tr("girder"));
            support(body, b.flush ? ink : beamPen, Qt::NoBrush, 4, b.id, QStringLiteral("fbeam:%1").arg(i), tip);
            pathItem(line, centre, Qt::NoBrush, 4);
            // Its size along it, reading left to right.
            const QString label = QStringLiteral("%1 %2").arg(b.size.toUpper(), b.flush ? QObject::tr("FLUSH BEAM") : QObject::tr("GIRDER"));
            const double h = units::inches(7);
            QPainterPath text = modelText({label}, QPointF(0, 0), h);
            Vec2 along = u;
            if (along.x < -1e-6 || (std::abs(along.x) < 1e-6 && along.y < 0))
                along = along * -1.0;
            const Vec2 mid = (b.a + b.b) * 0.5 + along.perpendicular() * (size.width / 2 + units::inches(4));
            QTransform t;
            t.translate(::toScene(mid).x(), ::toScene(mid).y());
            t.rotate(-std::atan2(along.y, along.x) * 180.0 / M_PI);
            t.translate(-text.boundingRect().width() / 2, -text.boundingRect().height());
            pathItem(t.map(text), Qt::NoPen, theme().ink, 6);
        }
        for (size_t i = 0; i < plan.posts.size(); ++i) {
            const FoundationPost &q = plan.posts[i];
            const QPointF c = ::toScene(q.at);
            const double w = supportWidth(q.kind), pad = q.padSize;
            QPainterPath padPath;
            padPath.addRect(QRectF(c.x() - pad / 2, c.y() - pad / 2, pad, pad));
            pathItem(padPath, hidden, Qt::NoBrush, 4);
            QPainterPath body;
            QBrush fill(concrete.darker(125));
            switch (q.kind) {
            case SupportKind::CmuPier: body.addRect(QRectF(c.x() - w / 2, c.y() - w / 2, w, w)); break;
            case SupportKind::ConcretePier: body.addEllipse(c, w / 2, w / 2); break;
            case SupportKind::WoodPost:
                body.addRect(QRectF(c.x() - w / 2, c.y() - w / 2, w, w));
                body.moveTo(c + QPointF(-w / 2, -w / 2));
                body.lineTo(c + QPointF(w / 2, w / 2));
                body.moveTo(c + QPointF(w / 2, -w / 2));
                body.lineTo(c + QPointF(-w / 2, w / 2));
                fill = QBrush(Qt::NoBrush);
                break;
            case SupportKind::SteelColumn: body.addEllipse(c, w / 2, w / 2); fill = QBrush(theme().ink); break;
            }
            support(body, ink, fill, 5, q.id, QStringLiteral("fpost:%1").arg(i),
                    QObject::tr("%1 on a %2 pad: drag to move it, Delete to remove it").arg(supportKindName(q.kind),
                                                                                         units::formatLength(q.padSize, p.unitSystem)));
        }
        QPainterPath pockets;
        for (const BeamPocket &k : plan.pockets) {
            const Vec2 side = k.into.perpendicular() * (k.width / 2 + units::inches(0.5));
            const Vec2 deep = k.into * units::inches(4);
            pockets.addPolygon(poly({k.at + side, k.at + side + deep, k.at - side + deep, k.at - side}));
        }
        pathItem(pockets, ink, theme().darkPlan ? QColor(0x2a, 0x27, 0x24) : Qt::white, 4.5);
        // Joist arrow in the middle of each bay.
        Vec2 lo{1e18, 1e18}, hi{-1e18, -1e18};
        for (Vec2 v : plan.wallInner) {
            lo = {std::min(lo.x, v.x), std::min(lo.y, v.y)};
            hi = {std::max(hi.x, v.x), std::max(hi.y, v.y)};
        }
        const Vec2 jd = plan.joistDirection;
        const Vec2 across = jd.perpendicular();
        const double j0 = dot(lo, jd) < dot(hi, jd) ? dot(lo, jd) : dot(hi, jd);
        const int bays = int(plan.girders.empty() ? 1 : std::lround((std::abs(dot(hi - lo, jd))) / plan.joistSpan));
        const double mid = (dot(lo, across) + dot(hi, across)) / 2 + units::feet(3);
        QPainterPath arrows;
        const double head = units::inches(10);
        for (int b = 0; b < std::max(1, bays); ++b) {
            const Vec2 a = across * mid + jd * (j0 + plan.joistSpan * b + units::inches(10));
            const Vec2 z = across * mid + jd * (j0 + plan.joistSpan * (b + 1) - units::inches(10));
            arrows.moveTo(::toScene(a));
            arrows.lineTo(::toScene(z));
            for (const auto &[tip, back] : {std::pair{a, jd}, std::pair{z, jd * -1.0}}) {
                arrows.moveTo(::toScene(tip + back * head + across * (head / 2)));
                arrows.lineTo(::toScene(tip));
                arrows.lineTo(::toScene(tip + back * head - across * (head / 2)));
            }
            const Vec2 c = (a + z) * 0.5 + across * units::inches(8);
            QPainterPath t = modelText({QStringLiteral("%1 joists @ %2 o.c.").arg(floorJoistName(f.joist), units::formatInches(f.joistSpacing))},
                                       ::toScene(c), units::inches(9));
            pathItem(t, Qt::NoPen, theme().ink, 6);
        }
        pathItem(arrows, thin, Qt::NoBrush, 6);
    }

    // Anchor bolts.
    QPainterPath bolts;
    const double r = units::inches(2);
    for (Vec2 b : plan.anchorBolts) {
        const QPointF s = ::toScene(b);
        bolts.addEllipse(s, r, r);
        bolts.moveTo(s.x() - r * 1.6, s.y());
        bolts.lineTo(s.x() + r * 1.6, s.y());
        bolts.moveTo(s.x(), s.y() - r * 1.6);
        bolts.lineTo(s.x(), s.y() + r * 1.6);
    }
    pathItem(bolts, thin, Qt::NoBrush, 7);

    // A walkout's stepped walls: a tick across the wall at each step and the top of
    // the concrete along each stretch; and split level wings with their own footing.
    auto alongText = [&](const QString &label, Vec2 a, Vec2 b, double h, double outward) {
        Vec2 along = (b - a).normalized();
        if (along.x < -1e-6 || (std::abs(along.x) < 1e-6 && along.y < 0))
            along = along * -1.0;
        const Vec2 out = (b - a).normalized().perpendicular() * -1.0;  // counter-clockwise outline: outside on the right
        const Vec2 mid = (a + b) * 0.5 + out * outward;
        QPainterPath text = modelText({label}, QPointF(0, 0), h);
        QTransform t;
        t.translate(::toScene(mid).x(), ::toScene(mid).y());
        t.rotate(-std::atan2(along.y, along.x) * 180.0 / M_PI);
        t.translate(-text.boundingRect().width() / 2, -text.boundingRect().height() / 2);
        pathItem(t.map(text), Qt::NoPen, theme().ink, 6);
    };
    if (const std::vector<FoundationRun> runs = foundationRuns(p, plan); !runs.empty()) {
        const FloorSystem fs = floorSystem(p);
        QPainterPath ticks;
        for (size_t i = 0; i < runs.size(); ++i) {
            const FoundationRun &r = runs[i], &next = runs[(i + 1) % runs.size()];
            const Vec2 dir = (r.b - r.a).normalized(), in = dir.perpendicular();
            if (distance(r.b, next.a) < 1 && (std::abs(r.wallTop - next.wallTop) > 1 || std::abs(r.footingBottom - next.footingBottom) > 1)) {
                ticks.moveTo(::toScene(r.b - in * units::inches(10)));
                ticks.lineTo(::toScene(r.b + in * (f.wallThickness + units::inches(10))));
            }
            if (distance(r.a, r.b) >= units::feet(3) && r.wallTop < fs.wallTop - 1)
                alongText(QObject::tr("T/W %1").arg(units::formatLength(r.wallTop, p.unitSystem)), r.a, r.b, units::inches(6),
                          units::inches(9));
        }
        pathItem(ticks, ink, Qt::NoBrush, 6);
        if (const auto facing = walkoutFacing(p)) {
            // The walkout side: the run furthest along the way it faces.
            const FoundationRun *best = nullptr;
            for (const FoundationRun &r : runs)
                if (!best || dot((r.a + r.b) * 0.5, *facing) > dot((best->a + best->b) * 0.5, *facing) + 1)
                    best = &r;
            if (best)
                alongText(QObject::tr("WALKOUT: FINISHED GRADE %1, SLAB %2")
                              .arg(units::formatLength(best->grade, p.unitSystem), units::formatLength(fs.slabTop, p.unitSystem)),
                          best->a, best->b, units::inches(9), units::feet(4.2));
        }
    }
    for (const FoundationWing &w : foundationWings(p)) {
        QPainterPath o;
        o.addPolygon(poly(w.wallOuter));
        QPainterPath in;
        in.addPolygon(poly(w.wallInner));
        if (w.slab) {
            pathItem(o, ink, concrete, 2);
            pathItem(in, hidden, Qt::NoBrush, 3);
        } else {
            pathItem(o.subtracted(in), ink, QBrush(concrete.darker(125), Qt::SolidPattern), 3);
        }
        const Level *l = p.level(w.level);
        const Vec2 c = labelPoint(w.outline);
        const QString what = w.slab ? QObject::tr("%1 SLAB AT %2").arg(units::formatLength(f.slabThickness, units::System::Imperial),
                                                                    units::formatLength(w.floor, p.unitSystem))
                                    : QObject::tr("STEM WALLS, FLOOR AT %1").arg(units::formatLength(w.floor, p.unitSystem));
        pathItem(modelText({(l ? l->name : QObject::tr("Split level")).toUpper(), what}, ::toScene(c) - QPointF(units::feet(4), 0),
                           units::inches(11), true),
                 Qt::NoPen, theme().ink, 8);
        for (size_t i = 0; i < w.outline.size(); ++i) {
            const Vec2 a = w.outline[i], b = w.outline[(i + 1) % w.outline.size()];
            if (distance(a, b) >= units::feet(1))
                track(makeDimension(a, b, -units::feet(2.5), units::formatLength(distance(a, b), p.unitSystem)));
        }
    }

    // Overall dimensions, outside the outline.
    for (size_t i = 0; i < plan.outline.size(); ++i) {
        const Vec2 a = plan.outline[i], b = plan.outline[(i + 1) % plan.outline.size()];
        if (distance(a, b) < units::feet(1))
            continue;
        // Counter-clockwise outline: outside is to the right of a->b, so a negative offset.
        track(makeDimension(a, b, -units::feet(2.5), units::formatLength(distance(a, b), p.unitSystem)));
    }

    // Title and notes under the drawing.
    double minX = 1e18, minY = 1e18;
    for (Vec2 v : plan.outline) {
        minX = std::min(minX, v.x);
        minY = std::min(minY, v.y);
    }
    const QPointF at = ::toScene({minX, minY - units::feet(6)});
    const double line = units::inches(12);
    pathItem(modelText({QObject::tr("FOUNDATION PLAN: %1").arg(foundationKindName(f.kind).toUpper())}, at, line * 1.4, true),
             Qt::NoPen, theme().ink, 8);
    QStringList notes;
    for (const QString &n : foundationNotes(p, plan))
        notes << QStringLiteral("•  ") + n;
    pathItem(modelText(notes, at + QPointF(0, line * 1.8), line), Qt::NoPen, theme().ink, 8);
    if (slab) {
        const Vec2 c = centroid(plan.outline);
        pathItem(modelText({QObject::tr("%1 CONCRETE SLAB").arg(units::formatLength(f.slabThickness, units::System::Imperial))},
                           ::toScene(c) - QPointF(units::feet(4), 0), units::inches(14), true),
                 Qt::NoPen, theme().ink, 8);
    }
}

void PlanScene::addSite(const Project &p)
{
    const SitePlan plan = sitePlan(p);
    if (plan.empty())
        return;
    const SiteSettings &s = plan.site;
    auto poly = [](const Polygon &pts) {
        QPolygonF q = toScene(pts);
        q << q.first();
        return q;
    };
    auto pathItem = [&](const QPainterPath &path, const QPen &pen, const QBrush &brush, double z) {
        auto *item = new QGraphicsPathItem(path);
        item->setPen(pen);
        item->setBrush(brush);
        item->setZValue(z);
        item->setAcceptedMouseButtons(Qt::NoButton);
        track(item);
        return item;
    };
    auto shape = [&](const Polygon &pts) {
        QPainterPath path;
        path.addPolygon(poly(pts));
        return path;
    };
    // Text centred on a model point, turned to run along a direction and kept readable.
    auto label = [&](const QStringList &lines, Vec2 at, Vec2 along, double height, bool bold, double z = 8) {
        QPainterPath t = modelText(lines, QPointF(0, 0), height, bold);
        const QRectF r = t.boundingRect();
        t.translate(-r.center());
        double angle = -std::atan2(along.y, along.x) * 180.0 / std::numbers::pi;  // scene y runs down
        if (angle > 90)
            angle -= 180;
        if (angle < -90)
            angle += 180;
        QTransform tr;
        tr.translate(::toScene(at).x(), ::toScene(at).y());
        tr.rotate(angle);
        pathItem(tr.map(t), Qt::NoPen, theme().ink, z);
    };
    QPen ink(theme().ink, 1.8);
    ink.setCosmetic(true);
    QPen thin(theme().ink, 0.8);
    thin.setCosmetic(true);
    QPen dashed(theme().ink, 0.9, Qt::DashLine);
    dashed.setCosmetic(true);
    // Property lines: long dash, two short dashes.
    QPen property(theme().ink, 2.2);
    property.setCosmetic(true);
    property.setDashPattern({14, 3, 3, 3, 3, 3});
    const QColor concrete = theme().darkPlan ? QColor(0x4e, 0x49, 0x43) : QColor(0xdd, 0xd8, 0xcf);
    const double text = units::inches(20);
    const bool metric = p.unitSystem == units::System::Metric;
    auto elevation = [&](double mm) {
        return metric ? QStringLiteral("%1 m").arg(mm / 1000.0, 0, 'f', 2) : QStringLiteral("%1'").arg(mm / units::feet(1), 0, 'f', 1);
    };
    Vec2 lo{1e18, 1e18}, hi{-1e18, -1e18};
    for (Vec2 v : plan.lot) {
        lo = {std::min(lo.x, v.x), std::min(lo.y, v.y)};
        hi = {std::max(hi.x, v.x), std::max(hi.y, v.y)};
    }
    Vec2 middle;
    for (Vec2 v : plan.lot)
        middle = middle + v;
    middle = middle * (1.0 / double(plan.lot.size()));
    auto outward = [&](const SitePlan::Edge &e) {
        Vec2 n = (e.b - e.a).normalized().perpendicular();
        if (dot(middle - (e.a + e.b) * 0.5, n) > 0)
            n = n * -1.0;
        return n;
    };

    // Street along the front line, and its name.
    if (!plan.edges.empty()) {
        const SitePlan::Edge &f = plan.edges[0];
        const Vec2 out = outward(f), dir = (f.b - f.a).normalized();
        QPainterPath street;
        street.moveTo(::toScene(f.a - dir * units::feet(10) + out * units::feet(12)));
        street.lineTo(::toScene(f.b + dir * units::feet(10) + out * units::feet(12)));
        pathItem(street, thin, Qt::NoBrush, 1);
        const QString streetName = s.street.trimmed().isEmpty() ? QObject::tr("STREET") : s.street.trimmed().toUpper();
        label({streetName}, (f.a + f.b) * 0.5 + out * units::feet(17), dir, text * 1.3, true);
    }

    pathItem(shape(plan.lot), property, theme().siteFill, 0);
    // Easements: hatched strips with their names.
    for (const SitePlan::Strip &e : plan.easements) {
        QPen edge(theme().faintInk, 0.8, Qt::DashLine);
        edge.setCosmetic(true);
        QColor hatch = theme().faintInk;
        pathItem(shape(e.outline), edge, QBrush(hatch, Qt::BDiagPattern), 0.5);
        const Vec2 m = (e.outline[0] + e.outline[1] + e.outline[2] + e.outline[3]) * 0.25;
        label({e.label.toUpper()}, m, e.outline[1] - e.outline[0], text * 0.9, false, 2);
    }
    // Contours: thin lines, every fifth heavier and labelled.
    for (const SitePlan::Contour &c : plan.contours) {
        QPen pen(theme().faintInk, c.major ? 1.3 : 0.7, c.major ? Qt::SolidLine : Qt::DashLine);
        pen.setCosmetic(true);
        QPainterPath path;
        for (const auto &[a, b2] : c.segments) {
            path.moveTo(::toScene(a));
            path.lineTo(::toScene(b2));
        }
        pathItem(path, pen, Qt::NoBrush, 0.6);
        const auto &[a, b2] = c.segments[c.segments.size() / 2];
        label({elevation(c.elevation)}, (a + b2) * 0.5, b2 - a, text * 0.85, false, 2);
    }
    if (s.cornerElevations.size() == plan.lot.size())
        for (size_t i = 0; i < plan.lot.size(); ++i) {
            const Vec2 at = plan.lot[i] + (middle - plan.lot[i]).normalized() * units::feet(4);
            label({QStringLiteral("× ") + elevation(s.cornerElevations[i])}, at, {1, 0}, text * 0.9, false);
        }
    // Survey shots: a small cross with the elevation (thinned when there are many).
    if (!s.surveyPoints.empty()) {
        QPen shot(theme().faintInk, 0.8);
        shot.setCosmetic(true);
        const size_t step = std::max<size_t>(1, s.surveyPoints.size() / 250);
        for (size_t i = 0; i < s.surveyPoints.size(); i += step) {
            const SurveyPoint &sp = s.surveyPoints[i];
            const double r = units::inches(9);
            QPainterPath cross;
            cross.moveTo(::toScene(sp.at + Vec2{-r, 0}));
            cross.lineTo(::toScene(sp.at + Vec2{r, 0}));
            cross.moveTo(::toScene(sp.at + Vec2{0, -r}));
            cross.lineTo(::toScene(sp.at + Vec2{0, r}));
            pathItem(cross, shot, Qt::NoBrush, 0.7);
            if (step == 1 || i % (step * 3) == 0)
                label({elevation(sp.z)}, sp.at + Vec2{units::feet(1.5), units::feet(1)}, {1, 0}, text * 0.7, false, 2);
        }
        if (s.benchmarkSet)
            label({QObject::tr("BM %1").arg(elevation(s.benchmarkElevation))}, s.benchmarkAt + Vec2{0, units::feet(2)}, {1, 0}, text * 0.85, true);
        const HouseGrades g = houseGrades(p);
        Vec2 middleOfHouse;
        for (const auto &c : g.corners)
            middleOfHouse = middleOfHouse + c.first;
        if (!g.corners.empty())
            middleOfHouse = middleOfHouse * (1.0 / double(g.corners.size()));
        if (g.valid)
            for (const auto &[at, z] : g.corners) {
                const Vec2 out = (at - middleOfHouse).normalized();
                label({QObject::tr("EG %1").arg(elevation(z))}, at + out * units::feet(3), {1, 0}, text * 0.8, false, 2);
            }
    }
    if (!plan.buildable.empty()) {
        pathItem(shape(plan.buildable), dashed, Qt::NoBrush, 1);
        const Vec2 b = plan.buildable.front();
        pathItem(modelText({QObject::tr("SETBACK LINE")}, ::toScene(b + (middle - b).normalized() * units::feet(3)), text * 0.9),
                 Qt::NoPen, theme().faintInk, 2);
    }
    if (plan.driveway.size() >= 3) {
        pathItem(shape(plan.driveway), thin, QBrush(concrete), 2);
        const Vec2 m = centroid(plan.driveway);
        pathItem(modelText({QObject::tr("CONCRETE"), QObject::tr("DRIVEWAY")}, ::toScene(m) - QPointF(units::feet(4), text), text * 0.8),
                 Qt::NoPen, theme().ink, 8);
    }
    for (const Polygon &d : plan.decks)
        pathItem(shape(d), thin, QBrush(theme().deckFill), 3);
    for (const SitePlan::Flat &fl : plan.flatwork) {
        pathItem(shape(fl.outline), thin, fl.pavers ? QBrush(concrete.darker(115), Qt::CrossPattern) : QBrush(concrete), 2);
        const Vec2 m = centroid(fl.outline);
        pathItem(modelText({fl.name.toUpper()}, ::toScene(m) - QPointF(units::feet(3), text / 2), text * 0.7), Qt::NoPen, theme().ink, 8);
    }
    for (const Deck &d : p.decks())
        if (d.kind == OutdoorKind::Outbuilding && d.boundary.size() >= 3) {
            pathItem(shape(d.boundary), ink, QBrush(theme().footprintFill), 4);
            label({d.name.toUpper(), units::formatArea(std::abs(area(d.boundary)), p.unitSystem)}, centroid(d.boundary), {1, 0},
                  text * 0.9, true);
            // How far it is from the nearest lot line.
            double best = 1e18;
            Vec2 from, to;
            for (const SitePlan::Edge &e : plan.edges) {
                const Vec2 in = outward(e) * -1.0;
                for (Vec2 v : d.boundary) {
                    const double dist = dot(v - e.a, in);
                    if (dist < best) {
                        best = dist;
                        from = v;
                        to = v - in * dist;
                    }
                }
            }
            if (best < 1e17 && best > units::inches(6))
                track(makeDimension(to, from, 0, units::formatLength(best, p.unitSystem)));
        }
    if (plan.eaves.size() >= 3)
        pathItem(shape(plan.eaves), dashed, Qt::NoBrush, 5);
    for (const Polygon &u : plan.upper)
        pathItem(shape(u), dashed, Qt::NoBrush, 5);
    pathItem(shape(plan.footprint), ink, QBrush(theme().footprintFill), 4);
    {
        const Vec2 m = centroid(plan.footprint);
        QStringList lines{QObject::tr("PROPOSED HOUSE"), units::formatArea(plan.houseArea, p.unitSystem)};
        if (s.floorElevation != 0)
            lines << QObject::tr("FF EL. %1").arg(elevation(s.floorElevation));
        pathItem(modelText(lines, ::toScene(m) - QPointF(units::feet(9), text * 1.5), text * 1.5, true), Qt::NoPen, theme().ink, 8);
    }
    // Service lines in from the street.
    for (const SitePlan::Service &sv : plan.services) {
        QPen pen(theme().ink, 1.0);
        pen.setCosmetic(true);
        pen.setDashPattern({8, 3});
        QPainterPath path;
        path.moveTo(::toScene(sv.from));
        path.lineTo(::toScene(sv.to));
        pathItem(path, pen, Qt::NoBrush, 6);
        const Vec2 d = (sv.to - sv.from).normalized();
        label({sv.name.toUpper()}, sv.from + d * units::feet(6) + d.perpendicular() * units::feet(1), d, text * 0.85, true);
    }

    // Grading: arrows falling away from the house, the driveway's slope, and swales.
    {
        const QColor warn = theme().darkPlan ? QColor(0xff, 0x8a, 0x70) : QColor(0xc0, 0x39, 0x2b);
        auto arrowHead = [&](Vec2 tip, Vec2 dir, double size) {
            const Vec2 side = dir.perpendicular();
            QPainterPath head;
            head.moveTo(::toScene(tip));
            head.lineTo(::toScene(tip - dir * size + side * (size * 0.45)));
            head.lineTo(::toScene(tip - dir * size - side * (size * 0.45)));
            head.closeSubpath();
            return head;
        };
        const bool showDrainage = s.showDrainage;
        const GradingPlan g = (showDrainage || !s.swales.empty()) ? gradingPlan(p, plan) : GradingPlan{};
        if (showDrainage) {
            for (const DrainageArrow &ar : g.arrows) {
                const QColor c = ar.known && !ar.ok ? warn : theme().ink;
                QPen pen(c, 1.2);
                pen.setCosmetic(true);
                const Vec2 d = (ar.to - ar.from).normalized();
                QPainterPath shaft;
                shaft.moveTo(::toScene(ar.from));
                shaft.lineTo(::toScene(ar.to - d * units::feet(1)));
                pathItem(shaft, pen, Qt::NoBrush, 7);
                pathItem(arrowHead(ar.to, d, units::feet(1.4)), Qt::NoPen, c, 7);
                QString t = QObject::tr("5% MIN");
                if (ar.known)
                    t += QStringLiteral(" (EG %1%)").arg(ar.existingFall / units::feet(10) * 100.0, 0, 'f', 1);
                label({t}, (ar.from + ar.to) * 0.5 + d.perpendicular() * units::feet(1.2), d, text * 0.7, false, 7);
            }
            for (const DrivewaySlope &ds : g.driveways) {
                if (!ds.known)
                    continue;
                const QColor c = ds.problem.isEmpty() ? theme().ink : warn;
                QPen pen(c, 1.2);
                pen.setCosmetic(true);
                // Arrow downhill along the drive's middle.
                const bool down = ds.percent >= 0;
                const Vec2 from = down ? ds.top : ds.bottom, to = down ? ds.bottom : ds.top;
                const Vec2 d = (to - from).normalized();
                const Vec2 a = from + d * units::feet(3), b = to - d * units::feet(3);
                QPainterPath shaft;
                shaft.moveTo(::toScene(a));
                shaft.lineTo(::toScene(b - d * units::feet(1)));
                pathItem(shaft, pen, Qt::NoBrush, 9);
                pathItem(arrowHead(b, d, units::feet(1.6)), Qt::NoPen, c, 9);
                label({QObject::tr("%1% SLOPE").arg(std::abs(ds.percent), 0, 'f', 1)}, (a + b) * 0.5 + d.perpendicular() * units::feet(2),
                      d, text * 0.85, true, 9);
            }
        }
        // Spot grades at the house corners on a walkout or split level.
        if (showDrainage)
            for (const GradeSpot &sp : g.spots) {
                QPainterPath x;
                const QPointF c = ::toScene(sp.at);
                const double r = units::inches(6);
                x.moveTo(c + QPointF(-r, -r));
                x.lineTo(c + QPointF(r, r));
                x.moveTo(c + QPointF(-r, r));
                x.lineTo(c + QPointF(r, -r));
                QPen pen(theme().ink, 1.0);
                pen.setCosmetic(true);
                pathItem(x, pen, Qt::NoBrush, 7);
                const QString t = sp.hasElevation ? QObject::tr("FG %1").arg(units::formatLength(sp.elevation, p.unitSystem))
                                                  : QObject::tr("FG %1").arg(units::formatLength(sp.z, p.unitSystem));
                const Vec2 out = (sp.at - centroid(plan.footprint)).normalized();
                label({t}, sp.at + out * units::feet(2.2), {1, 0}, text * 0.6, true, 7);
            }
        // Downspouts: a small circle where the water lands and an arrow the way it runs.
        if (showDrainage)
            for (const DownspoutFlow &ds : g.downspouts) {
                const QColor c = ds.known && !ds.ok ? warn : QColor(0x2e, 0x7d, 0xb8);
                QPen pen(c, 1.1);
                pen.setCosmetic(true);
                QPainterPath ring;
                ring.addEllipse(::toScene(ds.at), units::inches(7), units::inches(7));
                pathItem(ring, pen, Qt::NoBrush, 7);
                QPainterPath shaft;
                shaft.moveTo(::toScene(ds.at + ds.out * units::inches(9)));
                shaft.lineTo(::toScene(ds.at + ds.out * units::feet(4)));
                pathItem(shaft, pen, Qt::NoBrush, 7);
                pathItem(arrowHead(ds.at + ds.out * units::feet(5), ds.out, units::feet(1)), Qt::NoPen, c, 7);
                label({QObject::tr("DS")}, ds.at - ds.out * units::feet(1.3), {1, 0}, text * 0.55, true, 7);
            }
        // Swales: a dash-dot centre line with flow arrows.
        for (const Polygon &sw : s.swales) {
            if (sw.size() < 2)
                continue;
            QPen pen(QColor(0x2e, 0x7d, 0xb8), 1.6);
            pen.setCosmetic(true);
            pen.setDashPattern({10, 3, 2, 3});
            QPainterPath path;
            path.moveTo(::toScene(sw[0]));
            for (size_t i = 1; i < sw.size(); ++i)
                path.lineTo(::toScene(sw[i]));
            pathItem(path, pen, Qt::NoBrush, 6);
            double longest = 0;
            size_t li = 0;
            for (size_t i = 0; i + 1 < sw.size(); ++i) {
                const Vec2 a = sw[i], b = sw[i + 1];
                const Vec2 d = (b - a).normalized();
                pathItem(arrowHead((a + b) * 0.5 + d * units::feet(0.7), d, units::feet(1.3)), Qt::NoPen, QColor(0x2e, 0x7d, 0xb8), 6);
                if (distance(a, b) > longest)
                    longest = distance(a, b), li = i;
            }
            const Vec2 a = sw[li], b = sw[li + 1];
            label({QObject::tr("SWALE")}, (a + b) * 0.5 + (b - a).normalized().perpendicular() * units::feet(1.5), b - a, text * 0.75, true, 7);
        }
    }

    // Planting and landscape lights: selectable, with their key tags.
    for (const LandscapeItem &it : s.landscape) {
        const double r = landscapeSpread(it) / 2;
        const QPointF c = ::toScene(it.at);
        QPainterPath sym;
        QColor fill = theme().darkPlan ? QColor(0x5f, 0x8a, 0x55, 90) : QColor(0x8a, 0xb8, 0x7a, 110);
        if (isLandscapeLight(it.kind)) {
            // A small circle with rays.
            sym.addEllipse(c, r * 0.45, r * 0.45);
            for (int k = 0; k < 8; ++k) {
                const double a = k * std::numbers::pi / 4;
                sym.moveTo(c + QPointF(std::cos(a), std::sin(a)) * r * 0.6);
                sym.lineTo(c + QPointF(std::cos(a), std::sin(a)) * r);
            }
            if (it.kind == LandscapeKind::PostLight)
                sym.addRect(QRectF(c - QPointF(r * 0.2, r * 0.2), QSizeF(r * 0.4, r * 0.4)));
            fill = QColor(0xf2, 0xc1, 0x4e);
        } else if (it.kind == LandscapeKind::Evergreen) {
            // A star of needles.
            const int points = 14;
            for (int k = 0; k <= points * 2; ++k) {
                const double a = k * std::numbers::pi / points;
                const double rr = k % 2 ? r * 0.72 : r;
                const QPointF q = c + QPointF(std::cos(a), std::sin(a)) * rr;
                k ? sym.lineTo(q) : sym.moveTo(q);
            }
            sym.moveTo(c + QPointF(r * 0.08, 0));
            sym.addEllipse(c, r * 0.08, r * 0.08);
            fill = theme().darkPlan ? QColor(0x3f, 0x6e, 0x4a, 110) : QColor(0x5e, 0x91, 0x6a, 120);
        } else if (isTree(it.kind)) {
            // A scalloped canopy with a trunk dot and branches.
            const int lobes = it.kind == LandscapeKind::ShadeTree ? 14 : 10;
            for (int k = 0; k <= lobes; ++k) {
                const double a = k * 2 * std::numbers::pi / lobes;
                const QPointF q = c + QPointF(std::cos(a), std::sin(a)) * (r * 0.9);
                if (k == 0) {
                    sym.moveTo(q);
                    continue;
                }
                const double m = a - std::numbers::pi / lobes;
                sym.quadTo(c + QPointF(std::cos(m), std::sin(m)) * (r * 1.12), q);
            }
            sym.closeSubpath();
            for (int k = 0; k < 5; ++k) {
                const double a = k * 2 * std::numbers::pi / 5 + 0.3;
                sym.moveTo(c);
                sym.lineTo(c + QPointF(std::cos(a), std::sin(a)) * r * 0.55);
            }
            sym.addEllipse(c, r * 0.06, r * 0.06);
        } else {
            // Shrubs and perennials: a circle (dotted for perennials and groundcover).
            sym.addEllipse(c, r, r);
            if (it.kind == LandscapeKind::Shrub)
                sym.addEllipse(c, r * 0.15, r * 0.15);
        }
        auto *item = new SupportItem(sym);
        QPen pen(theme().darkPlan ? QColor(0xb9, 0xd8, 0xa8) : QColor(0x2f, 0x5d, 0x2a), 1.0,
                 it.kind == LandscapeKind::Perennial || it.kind == LandscapeKind::Groundcover ? Qt::DotLine : Qt::SolidLine);
        if (isLandscapeLight(it.kind))
            pen.setColor(theme().ink);
        pen.setCosmetic(true);
        item->setPen(pen);
        item->setBrush(fill);
        item->setZValue(isTree(it.kind) ? 9.5 : 9.6);
        item->setFlag(QGraphicsItem::ItemIsSelectable);
        item->setAcceptedMouseButtons(Qt::LeftButton);
        item->setData(kKindRole, QStringLiteral("landscape"));
        item->setToolTip(landscapeName(it));
        track(item, it.id);
        if (!isLandscapeLight(it.kind) || it.kind == LandscapeKind::PostLight)
            label({landscapeKey(it)}, it.at + Vec2{r * 0.7 + units::inches(10), r * 0.7 + units::inches(6)}, {1, 0},
                  text * (isTree(it.kind) ? 0.8 : 0.6), true, 9.7);
    }

    // Every lot line: its bearing (for surveyed lots) and length, outside the lot.
    for (const SitePlan::Edge &e : plan.edges) {
        const Vec2 out = outward(e);
        QStringList lines;
        if (s.courses.size() >= 3)
            lines << formatBearing(e.bearing) + QStringLiteral("   ") +
                         (metric ? QStringLiteral("%1 m").arg(e.length / 1000.0, 0, 'f', 2)
                                 : QStringLiteral("%1'").arg(e.length / units::feet(1), 0, 'f', 2));
        else
            lines << units::formatLength(e.length, p.unitSystem);
        label(lines, (e.a + e.b) * 0.5 + out * units::feet(e.role == SitePlan::Edge::Front ? 3 : 3), e.b - e.a, text * 1.1, true);
    }
    // How far the house sits from each lot line.
    for (const SitePlan::Edge &e : plan.edges)
        if (e.distance > units::inches(6) && e.distance < 1e17)
            track(makeDimension(e.linePoint, e.housePoint, 0, units::formatLength(e.distance, p.unitSystem)));

    // North arrow beyond the lot's rear-right corner.
    {
        const QPointF o = ::toScene(Vec2{hi.x + units::feet(12), hi.y - units::feet(6)});
        const double r = units::feet(4);
        QPainterPath ring;
        ring.addEllipse(o, r, r);
        pathItem(ring, thin, Qt::NoBrush, 8);
        QPainterPath arrow;
        arrow.moveTo(0, -r * 1.25);
        arrow.lineTo(r * 0.45, r * 0.7);
        arrow.lineTo(0, r * 0.35);
        arrow.lineTo(-r * 0.45, r * 0.7);
        arrow.closeSubpath();
        QPainterPath n = modelText({QStringLiteral("N")}, QPointF(-text * 0.4, -r * 1.35 - text * 1.4), text * 1.2, true);
        QTransform t;
        t.translate(o.x(), o.y());
        t.rotate(s.northAngle);
        pathItem(t.map(arrow), thin, theme().ink, 8);
        pathItem(t.map(n), Qt::NoPen, theme().ink, 8);
    }

    // Title, scale bar and notes beside the lot.
    const QPointF at = ::toScene({hi.x + units::feet(8), lo.y + (hi.y - lo.y) * 0.7});
    const double line = units::inches(24);
    pathItem(modelText({QObject::tr("PLOT PLAN")}, at, line * 1.4, true), Qt::NoPen, theme().ink, 8);
    {
        // A graphic scale: it stays true however the sheet is printed.
        const double unit = metric ? 5000.0 : units::feet(10);
        const QPointF o = at + QPointF(0, line * 2.0);
        QPainterPath bar, fill;
        for (int i = 0; i < 4; ++i) {
            const QRectF r(o.x() + i * unit, o.y(), unit, line * 0.35);
            bar.addRect(r);
            if (i % 2 == 0)
                fill.addRect(r);
        }
        pathItem(bar, thin, Qt::NoBrush, 8);
        pathItem(fill, Qt::NoPen, theme().ink, 8);
        for (int i = 0; i <= 4; i += 2) {
            const QString t = metric ? QStringLiteral("%1 m").arg(5 * i) : QStringLiteral("%1'").arg(10 * i);
            pathItem(modelText({t}, o + QPointF(i * unit - line * 0.2, line * 0.45), line * 0.8), Qt::NoPen, theme().ink, 8);
        }
    }
    auto wrap = [](const QString &note, QStringList &out) {
        QString lineText = QStringLiteral("•  ");
        for (const QString &word : note.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
            if (lineText.size() + word.size() > 46 && lineText.trimmed().size() > 1) {
                out << lineText;
                lineText = QStringLiteral("   ");
            }
            lineText += word + QLatin1Char(' ');
        }
        out << lineText;
    };
    QStringList notes, problems;
    for (const QString &n : siteNotes(p, plan))
        wrap(n, plan.problems.contains(n) ? problems : notes);
    if (!s.placed)
        wrap(QObject::tr("Lot size and setbacks are placeholders until set in Floors > Site and lot…"), notes);
    pathItem(modelText(notes, at + QPointF(0, line * 3.6), line), Qt::NoPen, theme().ink, 8);
    if (!problems.isEmpty())
        pathItem(modelText(problems, at + QPointF(0, line * (4.1 + notes.size())), line), Qt::NoPen,
                 (theme().darkPlan ? QColor(0xf0, 0x7a, 0x6a) : QColor(0xa3, 0x2a, 0x1e)), 8);
}

void PlanScene::addFloorBeams(const Project &p, bool framing)
{
    const Id level = p.activeLevel();
    if (!p.isLayerVisible(p.wallLayer()))
        return;
    QPen edge(theme().ink, framing ? 1.6 : 1.1, framing ? Qt::SolidLine : Qt::DashLine);
    edge.setCosmetic(true);
    QPen postPen(theme().ink, 1.2);
    postPen.setCosmetic(true);
    for (const FloorBeam &b : p.floorBeams) {
        if (b.level != level || distance(b.a, b.b) < 1)
            continue;
        const BeamDesign d = designBeam(p, b);
        const Vec2 u = d.direction, n = u.perpendicular();
        const double hw = d.width / 2;
        const QPolygonF poly{::toScene(b.a + n * hw), ::toScene(b.b + n * hw), ::toScene(b.b - n * hw), ::toScene(b.a - n * hw)};
        auto *item = new SelectablePolygon(poly, framing ? QBrush(theme().wallFill) : QBrush(Qt::transparent), theme().selectionFill);
        item->setPen(edge);
        item->setZValue(framing ? 5 : 22);  // overhead: over the rooms and fixtures
        item->setToolTip(QObject::tr("Beam %1: %2, %3").arg(d.mark, d.sizeName, b.flush ? QObject::tr("flush") : QObject::tr("dropped")));
        track(item, b.id);
        // Posts: a square with a cross, solid (they stand on this floor).
        QPainterPath posts;
        for (const BeamSupport &s : d.supports) {
            if (s.wall)
                continue;
            const double h = b.postKind == BeamPostKind::SteelColumn ? units::inches(2) : units::inches(2.75);
            const Vec2 c = s.at;
            const QPolygonF sq{::toScene(c + (u + n) * h), ::toScene(c + (u - n) * h), ::toScene(c - (u + n) * h), ::toScene(c - (u - n) * h)};
            if (b.postKind == BeamPostKind::SteelColumn) {
                posts.addEllipse(::toScene(c), h, h);
            } else {
                posts.addPolygon(sq);
                posts.closeSubpath();
            }
            posts.moveTo(sq[0]);
            posts.lineTo(sq[2]);
            posts.moveTo(sq[1]);
            posts.lineTo(sq[3]);
        }
        if (!posts.isEmpty()) {
            auto *pi = new QGraphicsPathItem(posts);
            pi->setPen(postPen);
            pi->setBrush(theme().wallFill);
            pi->setZValue(23);
            pi->setAcceptedMouseButtons(Qt::NoButton);
            track(pi);
        }
        // The mark and size along it, on one side, reading left to right.
        Vec2 along = u;
        if (along.x < -1e-6 || (std::abs(along.x) < 1e-6 && along.y < 0))
            along = along * -1.0;
        QPainterPath text = modelText({QStringLiteral("%1  %2%3").arg(d.mark, d.sizeName, b.flush ? QObject::tr(" FLUSH") : QObject::tr(" DROPPED"))},
                                      QPointF(0, 0), units::inches(7));
        const QRectF r = text.boundingRect();
        text.translate(-r.center().x(), -r.bottom() - units::inches(3));
        QTransform tr;
        const Vec2 mid = (b.a + b.b) * 0.5;
        tr.translate(::toScene(mid).x(), ::toScene(mid).y());
        const QPointF dirScene = ::toScene(mid + along) - ::toScene(mid);
        tr.rotateRadians(std::atan2(dirScene.y(), dirScene.x()));
        tr.translate(0, -hw);
        auto *ti = new QGraphicsPathItem(tr.map(text));
        ti->setPen(Qt::NoPen);
        ti->setBrush(theme().ink);
        ti->setZValue(23);
        ti->setAcceptedMouseButtons(Qt::NoButton);
        track(ti);
    }
}

void PlanScene::addFraming(const Project &p)
{
    const Id level = p.activeLevel();
    auto pathItem = [&](const QPainterPath &path, const QPen &pen, const QBrush &brush, double z) {
        auto *item = new QGraphicsPathItem(path);
        item->setPen(pen);
        item->setBrush(brush);
        item->setZValue(z);
        item->setAcceptedMouseButtons(Qt::NoButton);
        track(item);
        return item;
    };
    QPen faint(theme().faintInk, 0.8);
    faint.setCosmetic(true);
    QPen thin(theme().ink, 0.8);
    thin.setCosmetic(true);
    QPen header(theme().ink, 2.2, Qt::DashLine);
    header.setCosmetic(true);

    QPainterPath faces, studs, trimmers, headers, labels;
    const double t = kStudThickness;
    double minX = 1e18, minY = 1e18, maxX = -1e18, maxY = -1e18;
    for (const Wall &w : p.walls()) {
        if (w.level != level || w.length() < 1.0)
            continue;
        QPolygonF outline = toScene(w.outline());
        outline << outline.first();
        faces.addPolygon(outline);
        for (Vec2 v : w.outline()) {
            minX = std::min(minX, v.x);
            maxX = std::max(maxX, v.x);
            minY = std::min(minY, v.y);
            maxY = std::max(maxY, v.y);
        }
        const WallFraming f = wallFraming(p, w);
        const Vec2 dir = (w.end - w.start).normalized(), n = dir.perpendicular();
        // Studs sit against the outside face; any space left is sheathing and drywall.
        const double inset = (w.thickness - f.studDepth) / 2;
        auto stud = [&](QPainterPath &path, double c) {
            const Vec2 a = w.start + dir * (c - t / 2), b = w.start + dir * (c + t / 2);
            const double h0 = -w.thickness / 2 + inset, h1 = h0 + f.studDepth;
            QPolygonF q{::toScene(a + n * h0), ::toScene(b + n * h0), ::toScene(b + n * h1), ::toScene(a + n * h1)};
            q << q.first();
            path.addPolygon(q);
        };
        for (double c : f.studs)
            stud(studs, c);
        for (double c : f.kings)
            stud(studs, c);
        for (double c : f.jacks)
            stud(trimmers, c);
        for (const HeaderSpec &hd : f.headers) {
            headers.moveTo(::toScene(w.start + dir * hd.from));
            headers.lineTo(::toScene(w.start + dir * hd.to));
            const Vec2 mid = w.start + dir * ((hd.from + hd.to) / 2);
            // Label on the inside of exterior walls (the plus side for counter-clockwise loops is unknown, so use the room side).
            Vec2 side = n;
            bool roomPlus = false;
            for (const Room &r : p.rooms())
                if (r.level == level && containsPoint(r.boundary, mid + n * (w.thickness / 2 + units::inches(12))))
                    roomPlus = true;
            if (!roomPlus)
                side = n * -1.0;
            QPainterPath text = modelText({hd.size}, QPointF(0, 0), units::inches(9));
            const QRectF b = text.boundingRect();
            // Clear of the wall whichever way it runs: half the label's extent across the wall, plus a gap.
            const double clearance = std::abs(side.x) * b.width() / 2 + std::abs(side.y) * b.height() / 2 + units::inches(4);
            const QPointF at = ::toScene(mid + side * (w.thickness / 2 + clearance));
            text.translate(at - b.center());
            labels.addPath(text);
        }
    }
    if (faces.isEmpty())
        return;
    pathItem(faces, faint, theme().shade, 1);
    pathItem(studs, Qt::NoPen, theme().ink, 3);
    pathItem(trimmers, Qt::NoPen, theme().roofLines, 3);
    pathItem(headers, header, Qt::NoBrush, 4);
    pathItem(labels, Qt::NoPen, theme().ink, 5);

    // Roof members over the top floor: rafters or trusses down each face, with the
    // ridges, hips and valleys they frame into and the gable ends doubled up.
    bool roofShown = false;
    if (level == roofLevel(p)) {
        const RoofModel roof = buildRoof(p);
        if (roof.valid()) {
            roofShown = true;
            QPainterPath members, creases, eaves, gables;
            for (const RoofMember &m : roofMembers(roof, p.roof.framing)) {
                members.moveTo(::toScene(m.a));
                members.lineTo(::toScene(m.b));
            }
            for (const auto &[a, b] : roof.lines) {
                creases.moveTo(::toScene(a));
                creases.lineTo(::toScene(b));
            }
            QPolygonF e = toScene(roof.eaves);
            if (!e.isEmpty()) {
                e << e.first();
                eaves.addPolygon(e);
            }
            for (const RoofModel::GableWall &g : roof.gableWalls)
                if (const Wall *w = p.wall(g.wall)) {
                    const Vec2 n = (w->end - w->start).normalized().perpendicular();
                    for (double side : {-1.0, 1.0}) {
                        gables.moveTo(::toScene(w->start + n * (side * w->thickness / 2)));
                        gables.lineTo(::toScene(w->end + n * (side * w->thickness / 2)));
                    }
                }
            QPen memberPen(theme().roofLines, 0.8);
            memberPen.setCosmetic(true);
            QPen creasePen(theme().roofLines, 2.0);
            creasePen.setCosmetic(true);
            QPen eavePen(theme().roofLines, 1.0, Qt::DashLine);
            eavePen.setCosmetic(true);
            QPen gablePen(theme().roofLines, 2.4);
            gablePen.setCosmetic(true);
            pathItem(members, memberPen, Qt::NoBrush, 2);
            pathItem(creases, creasePen, Qt::NoBrush, 2);
            pathItem(eaves, eavePen, Qt::NoBrush, 2);
            pathItem(gables, gablePen, Qt::NoBrush, 4);
        }
    }

    // What spans over this floor.
    const OverheadFraming over = overheadFraming(p, level);
    if (over.valid && !roofShown) {
        const Vec2 c{(minX + maxX) / 2, (minY + maxY) / 2};
        const Vec2 d = over.direction, across = d.perpendicular();
        const double half = over.span / 2 - units::feet(1.5);
        const Vec2 a = c - d * half + across * units::feet(2), z = c + d * half + across * units::feet(2);
        const double head = units::inches(14);
        QPainterPath arrow;
        arrow.moveTo(::toScene(a));
        arrow.lineTo(::toScene(z));
        for (const auto &[tip, back] : {std::pair{a, d}, std::pair{z, d * -1.0}}) {
            arrow.moveTo(::toScene(tip + back * head + across * (head / 2)));
            arrow.lineTo(::toScene(tip));
            arrow.lineTo(::toScene(tip + back * head - across * (head / 2)));
        }
        QPen arrowPen(theme().roofLines, 1.4);
        arrowPen.setCosmetic(true);
        pathItem(arrow, arrowPen, Qt::NoBrush, 6);
    }
    addFloorBeams(p, true);
    // Stair openings in this floor: doubled headers and trimmers around them.
    QPainterPath wells, wellText;
    for (const StairOpening &o : floorOpenings(p, level))
        for (const Segment &e : o.edges) {
            const Vec2 in = (e.b - e.a).normalized().perpendicular();
            for (double off : {0.0, 2 * t}) {
                wells.moveTo(::toScene(e.a + in * off));
                wells.lineTo(::toScene(e.b + in * off));
            }
        }
    if (!wells.isEmpty()) {
        QPen wellPen(theme().ink, 1.4);
        wellPen.setCosmetic(true);
        pathItem(wells, wellPen, Qt::NoBrush, 4);
    }

    const Level *lvl = p.level(level);
    const QPointF at = ::toScene({minX, minY - units::feet(5)});
    const double line = units::inches(12);
    pathItem(modelText({QObject::tr("FRAMING PLAN: %1").arg(lvl ? lvl->name.toUpper() : QString())}, at, line * 1.4, true),
             Qt::NoPen, theme().ink, 8);
    QStringList notes;
    if (over.valid)
        notes << (roofShown ? QObject::tr("•  Overhead: %1") : QObject::tr("•  Overhead (arrow): %1")).arg(over.text);
    if (!floorOpenings(p, level).empty())
        notes << QObject::tr("•  Stair opening framed with doubled headers and trimmers");
    for (const QString &n : beamNotes(p, level))
        notes << QStringLiteral("•  ") + n;
    for (const QString &n : framingNotes(p, level))
        notes << QStringLiteral("•  ") + n;
    notes << QObject::tr("•  Black: studs and king studs.  Brown: jack studs under headers.  Dashed: headers");
    if (roofShown)
        notes << (p.roof.framing == RoofFraming::Rafters
                      ? QObject::tr("•  Roof: thin lines are rafters, heavy lines ridge, hip and valley boards, doubled walls framed gable walls, dashed the eaves")
                      : QObject::tr("•  Roof: thin lines are trusses, heavy lines ridges, hips and valleys, doubled walls gable-end trusses, dashed the eaves"));
    pathItem(modelText(notes, at + QPointF(0, line * 1.8), line), Qt::NoPen, theme().ink, 8);
}

void PlanScene::addMep(const Project &p, bool plumbing)
{
    const Id level = p.activeLevel();
    auto pathItem = [&](const QPainterPath &path, const QPen &pen, const QBrush &brush, double z) {
        auto *item = new QGraphicsPathItem(path);
        item->setPen(pen);
        item->setBrush(brush);
        item->setZValue(z);
        item->setAcceptedMouseButtons(Qt::NoButton);
        track(item);
        return item;
    };
    auto cosmetic = [](QColor c, double w, Qt::PenStyle s = Qt::SolidLine) {
        QPen pen(c, w, s);
        pen.setCosmetic(true);
        return pen;
    };
    // The floor plan underneath, faint: walls, fixtures and room names.
    QPainterPath walls, fixtures;
    double minX = 1e18, minY = 1e18;
    for (const Wall &w : p.walls())
        if (w.level == level) {
            QPolygonF q = toScene(w.outline());
            q << q.first();
            walls.addPolygon(q);
            for (Vec2 v : w.outline()) {
                minX = std::min(minX, v.x);
                minY = std::min(minY, v.y);
            }
        }
    if (walls.isEmpty())
        return;
    for (const Fixture &f : p.fixtures())
        if (f.level == level && !isElectrical(f.kind))
            fixtures.addPath(fixtureSymbol(f));
    pathItem(walls, cosmetic(theme().faintInk, 0.8), theme().shade, 1);
    pathItem(fixtures, cosmetic(theme().faintInk, 0.7), Qt::NoBrush, 1);
    QPainterPath names;
    for (const Room &r : p.rooms())
        if (r.level == level) {
            QPainterPath t = modelText({r.name}, QPointF(0, 0), units::inches(10));
            t.translate(::toScene(labelPoint(r.boundary)) - t.boundingRect().center() + QPointF(0, -units::inches(24)));
            names.addPath(t);
        }
    pathItem(names, Qt::NoPen, theme().faintInk, 2);

    const MepPlan plan = plumbing ? plumbingPlan(p, level) : hvacPlan(p, level);
    const bool dark = theme().darkPlan;
    const QColor drain = dark ? QColor(0xc9, 0xb2, 0x96) : QColor(0x5a, 0x4a, 0x3a);
    const QColor cold = dark ? QColor(0x6c, 0xa8, 0xe8) : QColor(0x2f, 0x6f, 0xb5);
    const QColor hot = dark ? QColor(0xe8, 0x6a, 0x5a) : QColor(0xc0, 0x39, 0x2b);
    const QColor duct = dark ? QColor(0xa4, 0xa9, 0xb0) : QColor(0x6b, 0x6f, 0x76);
    const QColor accent = theme().roofLines;
    QPainterPath labels;
    auto label = [&](const QString &text, Vec2 at, double size = units::inches(9)) {
        QPainterPath t = modelText({text}, QPointF(0, 0), size);
        t.translate(::toScene(at) - QPointF(t.boundingRect().left(), t.boundingRect().center().y()));
        labels.addPath(t);
    };
    for (const Run &r : plan.runs) {
        QPainterPath path;
        path.moveTo(::toScene(r.points.front()));
        for (size_t i = 1; i < r.points.size(); ++i)
            path.lineTo(::toScene(r.points[i]));
        switch (r.kind) {
        case RunKind::Drain: pathItem(path, cosmetic(drain, r.size.startsWith(QLatin1Char('3')) || r.size.startsWith(QLatin1Char('4')) ? 3.0 : 2.0), Qt::NoBrush, 5); break;
        case RunKind::Vent: pathItem(path, cosmetic(drain, 1.2, Qt::DashLine), Qt::NoBrush, 5); break;
        case RunKind::Cold: pathItem(path, cosmetic(cold, 1.3, Qt::DashLine), Qt::NoBrush, 4); break;
        case RunKind::Hot: pathItem(path, cosmetic(hot, 1.3, Qt::DashDotLine), Qt::NoBrush, 4); break;
        case RunKind::Trunk: {
            QPainterPathStroker stroker;
            stroker.setWidth(units::inches(16));
            stroker.setCapStyle(Qt::FlatCap);
            pathItem(stroker.createStroke(path), cosmetic(duct, 1.4), QColor(0x6b, 0x6f, 0x76, 60), 4);
            break;
        }
        case RunKind::Branch: pathItem(path, cosmetic(duct, 1.6), Qt::NoBrush, 4); break;
        }
        // Size labels on the long runs.
        if ((r.kind == RunKind::Drain || r.kind == RunKind::Trunk) && r.length() > units::feet(8)) {
            const Vec2 mid = (r.points.front() + r.points.back()) * 0.5;
            label(r.kind == RunKind::Trunk ? QObject::tr("%1 trunk").arg(r.size) : QObject::tr("%1 drain").arg(r.size),
                  mid + Vec2{units::inches(6), units::inches(14)});
        }
    }
    QPainterPath symbols, filled;
    for (const Mark &m : plan.marks) {
        const QPointF s = ::toScene(m.at);
        switch (m.kind) {
        case MarkKind::Stack:
            symbols.addEllipse(s, units::inches(5), units::inches(5));
            filled.addEllipse(s, units::inches(2.5), units::inches(2.5));
            label(m.text, m.at + Vec2{units::inches(8), 0});
            break;
        case MarkKind::Cleanout:
            symbols.addRect(QRectF(s.x() - units::inches(4), s.y() - units::inches(4), units::inches(8), units::inches(8)));
            label(m.text, m.at + Vec2{units::inches(8), -units::inches(10)});
            break;
        case MarkKind::WaterHeater:
            symbols.addEllipse(s, units::inches(13), units::inches(13));
            break;
        case MarkKind::Equipment: {
            const double w = units::inches(30);
            symbols.addRect(QRectF(s.x() - w / 2, s.y() - w / 2, w, w));
            symbols.moveTo(s.x() - w / 2, s.y() - w / 2);
            symbols.lineTo(s.x() + w / 2, s.y() + w / 2);
            label(QObject::tr("AH"), m.at + Vec2{-units::inches(8), units::inches(20)}, units::inches(10));
            break;
        }
        case MarkKind::Supply: {
            const double w = units::inches(m.text.endsWith(QLatin1String("12")) ? 12 : 10), d = units::inches(4);
            filled.addRect(QRectF(s.x() - w / 2, s.y() - d / 2, w, d));
            label(m.text, m.at + Vec2{w / 2 + units::inches(3), 0}, units::inches(7));
            break;
        }
        case MarkKind::Return: {
            const double w = m.text.startsWith(QLatin1String("Jump")) ? units::inches(10) : units::inches(25);
            const QRectF r(s.x() - w / 2, s.y() - w * 0.4, w, w * 0.8);
            symbols.addRect(r);
            symbols.moveTo(r.topLeft());
            symbols.lineTo(r.bottomRight());
            symbols.moveTo(r.topRight());
            symbols.lineTo(r.bottomLeft());
            label(m.text, m.at + Vec2{w / 2 + units::inches(4), 0}, units::inches(7));
            break;
        }
        case MarkKind::Exhaust:
            symbols.addEllipse(s, units::inches(6), units::inches(6));
            label(QObject::tr("EF"), m.at + Vec2{units::inches(8), 0}, units::inches(7));
            break;
        case MarkKind::RoomLoad:
            label(m.text, m.at, units::inches(8));
            break;
        case MarkKind::Riser:
            symbols.addEllipse(s, units::inches(6), units::inches(6));
            symbols.addEllipse(s, units::inches(3), units::inches(3));
            label(m.text, m.at + Vec2{units::inches(9), 0});
            break;
        }
    }
    const QColor ink = plumbing ? drain : duct;
    pathItem(symbols, cosmetic(ink, 1.3), theme().paper, 6);
    pathItem(filled, Qt::NoPen, ink, 7);
    pathItem(labels, Qt::NoPen, theme().ink, 8);

    const Level *lvl = p.level(level);
    const QPointF at = ::toScene({minX, minY - units::feet(5)});
    const double line = units::inches(12);
    pathItem(modelText({(plumbing ? QObject::tr("PLUMBING PLAN: %1") : QObject::tr("HEATING AND COOLING PLAN: %1"))
                            .arg(lvl ? lvl->name.toUpper() : QString())},
                       at, line * 1.4, true),
             Qt::NoPen, theme().ink, 8);
    QStringList notes;
    if (plan.empty())
        notes << (plumbing ? QObject::tr("•  No plumbing fixtures on this floor yet: add them with the Cabinets tool")
                           : QObject::tr("•  Draw rooms on this floor and the ducts lay out from them"));
    for (const Mark &m : plan.marks)
        if (m.kind == MarkKind::Equipment)
            notes << QStringLiteral("•  AH: ") + m.text;
    for (const QString &n : plan.notes)
        notes << QStringLiteral("•  ") + n;
    notes << (plumbing ? QObject::tr("•  Brown: drains and waste.  Blue dashed: cold water.  Red dash-dot: hot water.  Circles: stacks and vents")
                       : QObject::tr("•  Grey band: trunk duct.  Lines: branch ducts to supplies (filled).  Crossed boxes: returns"));
    pathItem(modelText(notes, at + QPointF(0, line * 1.8), line), Qt::NoPen, theme().ink, 8);
    Q_UNUSED(accent);
}

QPainterPath PlanScene::noteText(const Annotation &note)
{
    // Text as outlines in model units, so it scales and prints like the drawing.
    QFont font;
    if (sheetStyle().on && sheetStyle().fixedText)
        font.setFamily(sheetStyle().font);
    font.setPixelSize(100);
    const QFontMetricsF fm(font);
    const QStringList lines = note.text.split(QLatin1Char('\n'));
    QPainterPath path;
    for (int i = 0; i < lines.size(); ++i) {
        const double w = fm.horizontalAdvance(lines[i]);
        path.addText(-w / 2, fm.ascent() + i * fm.lineSpacing(), font, lines[i]);
    }
    // On a sheet with fixed text heights, notes print 3/32" high at any scale.
    const SheetStyle &st = sheetStyle();
    const double height = st.on && st.fixedText && st.ptPerMm > 0 ? SheetStyle::kNotePt * 1.3 / st.ptPerMm : kNoteTextHeight;
    const double scale = height / fm.lineSpacing();
    const QPointF at = ::toScene(note.start);
    QTransform t;
    t.translate(at.x(), at.y());
    t.scale(scale, scale);
    t.translate(0, -lines.size() * fm.lineSpacing() / 2);
    return t.map(path);
}

void PlanScene::addAnnotations(const Project &p)
{
    for (const Annotation &a : p.annotations()) {
        if (a.level != p.activeLevel() || !p.isLayerVisible(a.layer))
            continue;
        m_cadLayer = a.kind == AnnotationKind::Note ? QStringLiteral("A-ANNO-NOTE") : QStringLiteral("A-ANNO-DIMS");
        QPolygonF area;
        if (a.kind == AnnotationKind::Point) {
            // A reference point: a circled cross and its name, solid when it rides on a wall or fixture.
            const double r = kNoteTextHeight * 0.45;
            QPainterPath mark;
            const QPointF c = ::toScene(a.start);
            mark.addEllipse(c, r, r);
            mark.moveTo(c + QPointF(-r * 1.6, 0));
            mark.lineTo(c + QPointF(r * 1.6, 0));
            mark.moveTo(c + QPointF(0, -r * 1.6));
            mark.lineTo(c + QPointF(0, r * 1.6));
            auto *item = new QGraphicsPathItem(mark);
            QPen pen(theme().dimension, 1.4);
            pen.setCosmetic(true);
            item->setPen(pen);
            item->setBrush(a.host ? QBrush(QColor(theme().dimension.red(), theme().dimension.green(), theme().dimension.blue(), 70)) : QBrush());
            item->setZValue(31);
            item->setAcceptedMouseButtons(Qt::NoButton);
            QString tip = a.text.isEmpty() ? QObject::tr("Reference point") : QObject::tr("Point %1").arg(a.text);
            if (a.height >= 0)
                tip += QObject::tr(", %1 up").arg(units::formatLength(a.height, p.unitSystem));
            item->setToolTip(tip);
            track(item);
            Annotation label;
            label.start = a.start + Vec2{r * 2.6, r * 2.2};
            label.text = a.height >= 0 ? QStringLiteral("%1 @ %2").arg(a.text, units::formatLength(a.height, p.unitSystem)) : a.text;
            if (!label.text.isEmpty()) {
                auto *text = new QGraphicsPathItem(noteText(label));
                text->setPen(Qt::NoPen);
                text->setBrush(theme().dimension);
                text->setZValue(31);
                text->setAcceptedMouseButtons(Qt::NoButton);
                track(text);
            }
            area = toScene(Polygon{a.start + Vec2{-r * 2, -r * 2}, a.start + Vec2{r * 2, -r * 2}, a.start + Vec2{r * 2, r * 2},
                                   a.start + Vec2{-r * 2, r * 2}});
        } else if (a.kind == AnnotationKind::Note) {
            const auto [lo, hi] = noteBox(a);
            area = toScene(Polygon{lo, {hi.x, lo.y}, hi, {lo.x, hi.y}});
            if (a.leader && distance(a.end, a.start) > 1.0) {
                // The leader: a line to what the note is about, with an arrowhead.
                const auto [from, tip] = leaderLine(a);
                const Vec2 d = (tip - from).normalized(), n = d.perpendicular();
                const double head = kNoteTextHeight * 0.7;
                QPainterPath line;
                line.moveTo(::toScene(from));
                line.lineTo(::toScene(tip - d * head * 0.8));
                auto *li = new QGraphicsPathItem(line);
                li->setPen(QPen(theme().ink, 0));
                li->setZValue(31);
                li->setAcceptedMouseButtons(Qt::NoButton);
                track(li);
                QPainterPath arrow;
                arrow.moveTo(::toScene(tip));
                arrow.lineTo(::toScene(tip - d * head + n * head * 0.3));
                arrow.lineTo(::toScene(tip - d * head - n * head * 0.3));
                arrow.closeSubpath();
                auto *ar = new QGraphicsPathItem(arrow);
                ar->setPen(Qt::NoPen);
                ar->setBrush(theme().ink);
                ar->setZValue(31);
                ar->setAcceptedMouseButtons(Qt::NoButton);
                track(ar);
                // Grab the tip or the line too.
                const double r = kNoteTextHeight * 0.4;
                auto *grab = new SelectablePolygon(toScene(Polygon{from - n * r, tip - n * r + d * r, tip + n * r + d * r, from + n * r}),
                                                   QColor(0, 0, 0, 0), theme().selectionFill);
                grab->setZValue(30);
                track(grab, a.id);
            }
            if (!a.detail.isEmpty()) {
                // Detail bubble: the detail's number over the sheet it is on.
                if (!m_detailRefs)
                    m_detailRefs = detailRefs(p);
                const auto it = m_detailRefs->find(a.detail);
                const DetailRef ref = it == m_detailRefs->end() ? DetailRef{} : it->second;
                const double r = kDetailBubbleRadius;
                QPainterPath ring;
                ring.addEllipse(::toScene(a.start), r, r);
                ring.moveTo(::toScene(a.start - Vec2{r, 0}));
                ring.lineTo(::toScene(a.start + Vec2{r, 0}));
                auto *ri = new QGraphicsPathItem(ring);
                QPen pen(theme().ink, 1.2);
                pen.setCosmetic(true);
                ri->setPen(pen);
                ri->setBrush(Qt::NoBrush);
                ri->setZValue(31);
                ri->setAcceptedMouseButtons(Qt::NoButton);
                track(ri);
                Annotation top = a, bottom = a;
                top.text = ref.number ? QString::number(ref.number) : QStringLiteral("?");
                top.start = a.start + Vec2{0, r * 0.42};
                bottom.text = ref.sheet.isEmpty() ? a.detail : ref.sheet;
                bottom.start = a.start - Vec2{0, r * 0.45};
                QPainterPath words = noteText(top);
                QTransform shrink;
                const QPointF c = ::toScene(bottom.start);
                shrink.translate(c.x(), c.y());
                shrink.scale(0.75, 0.75);
                shrink.translate(-c.x(), -c.y());
                words.addPath(shrink.map(noteText(bottom)));
                auto *wi = new QGraphicsPathItem(words);
                wi->setPen(Qt::NoPen);
                wi->setBrush(theme().ink);
                wi->setZValue(31);
                wi->setAcceptedMouseButtons(Qt::NoButton);
                track(wi);
            } else {
                auto *text = new QGraphicsPathItem(noteText(a));
                text->setPen(Qt::NoPen);
                text->setBrush(theme().ink);
                text->setZValue(31);
                text->setAcceptedMouseButtons(Qt::NoButton);
                track(text);
            }
        } else if (a.kind == AnnotationKind::Revision) {
            // A cloud of scallops around the change, and a delta with its revision number.
            double r = 0;
            const auto scallops = revisionScallops(a, &r);
            const Vec2 lo{std::min(a.start.x, a.end.x), std::min(a.start.y, a.end.y)};
            const Vec2 hi{std::max(a.start.x, a.end.x), std::max(a.start.y, a.end.y)};
            const Vec2 mid = (lo + hi) * 0.5;
            QPainterPath cloud;
            for (Vec2 c : scallops) {
                // Each scallop: the half circle facing away from the middle of the cloud.
                const bool horizontal = std::abs(c.y - lo.y) < 1 || std::abs(c.y - hi.y) < 1;
                const QPointF sc = ::toScene(c);
                const QRectF box(sc.x() - r, sc.y() - r, 2 * r, 2 * r);
                double startDeg = 0;
                if (horizontal)
                    startDeg = c.y > mid.y ? 0 : 180;  // scene y is down: the top edge bulges up
                else
                    startDeg = c.x > mid.x ? 270 : 90;
                cloud.arcMoveTo(box, startDeg);
                cloud.arcTo(box, startDeg, 180);
            }
            auto *ci = new QGraphicsPathItem(cloud);
            QPen pen(theme().ink, 1.3);
            pen.setCosmetic(true);
            ci->setPen(pen);
            ci->setZValue(31);
            ci->setAcceptedMouseButtons(Qt::NoButton);
            track(ci);
            const Vec2 d = revisionDelta(a);
            const double side = kRevisionDelta;
            QPolygonF tri = toScene(Polygon{d + Vec2{-side / 2, -side * 0.29}, d + Vec2{side / 2, -side * 0.29}, d + Vec2{0, side * 0.58}});
            QPainterPath delta;
            delta.addPolygon(tri);
            delta.closeSubpath();
            auto *di = new QGraphicsPathItem(delta);
            di->setPen(pen);
            di->setBrush(theme().paper);
            di->setZValue(32);
            di->setAcceptedMouseButtons(Qt::NoButton);
            track(di);
            Annotation label = a;
            label.start = d - Vec2{0, side * 0.04};
            auto *ti = new QGraphicsPathItem(noteText(label));
            ti->setPen(Qt::NoPen);
            ti->setBrush(theme().ink);
            ti->setZValue(33);
            ti->setAcceptedMouseButtons(Qt::NoButton);
            track(ti);
            area = tri;
        } else {
            if (distance(a.start, a.end) < 1.0)
                continue;
            track(makeDimension(a.start, a.end, a.offset, dimensionText(a, p.unitSystem)));
            const auto [s, e] = dimensionLine(a);
            const Vec2 n = (e - s).normalized().perpendicular() * (kNoteTextHeight * 0.6);
            area = toScene(Polygon{s - n, e - n, e + n, s + n});
        }
        auto *hit = new SelectablePolygon(area, QColor(0, 0, 0, 0), theme().selectionFill);
        hit->setZValue(30);
        track(hit, a.id);
    }
}

void PlanScene::addFixtures(const Project &p)
{
    QPen pen(DimensionColor::usual(), 1.0);
    pen.setCosmetic(true);
    QPen dashed(DimensionColor::usual(), 1.0, Qt::DashLine);
    dashed.setCosmetic(true);
    // Floor items first, then wall cabinets over them, as in a drawn plan.
    std::vector<const Fixture *> order;
    for (const Fixture &f : p.fixtures())
        if (f.level == p.activeLevel() && p.isLayerVisible(f.layer))
            order.push_back(&f);
    std::stable_sort(order.begin(), order.end(), [](const Fixture *a, const Fixture *b) {
        auto rank = [](const Fixture *f) { return isElectrical(f->kind) ? 2 : f->elevation > units::inches(40) ? 1 : 0; };
        return rank(a) < rank(b);
    });
    double z = 5;
    for (const Fixture *f : order) {
        m_cadLayer = dxfFixtureLayer(f->kind);
        // Up on the wall over other things: dashed and see-through.
        const bool wall = isWallHung(f->kind);
        const bool removing = f->phase == Phase::Demolish;
        auto *hit = new SelectablePolygon(toScene(f->outline()),
                                          wall || removing || isElectrical(f->kind) ? QColor(0, 0, 0, 0) : theme().fixtureFill,
                                          theme().selectionFill);
        hit->setZValue(z);
        hit->setToolTip(QStringLiteral("%1, %2 wide").arg(fixtureSpec(f->kind).name,
                                                          units::formatLength(f->width, p.unitSystem)) +
                        (removing ? QObject::tr(" (to be removed)") : f->phase == Phase::Existing ? QObject::tr(" (existing)") : QString()));
        track(hit, f->id);
        QPainterPath symbol = fixtureSymbol(*f);
        if (isFireplace(f->kind)) {
            // The hearth in front, and a chase fireplace's chase outside the wall, crossed like a framed box.
            const FireplaceParts fp = fireplaceParts(p, *f, false);
            for (const Polygon *poly : {&fp.hearth, &fp.chase})
                if (poly->size() >= 3) {
                    QPolygonF q = toScene(*poly);
                    q << q.first();
                    symbol.addPolygon(q);
                }
            if (fp.chase.size() == 4) {
                symbol.moveTo(toScene(fp.chase[0]));
                symbol.lineTo(toScene(fp.chase[2]));
            }
        }
        auto *sym = new QGraphicsPathItem(symbol);
        sym->setPen(wall || removing ? dashed : pen);
        sym->setZValue(z + 0.1);
        sym->setAcceptedMouseButtons(Qt::NoButton);
        track(sym);
        const QPainterPath text = fixtureText(*f);
        if (!text.isEmpty()) {
            auto *label = new QGraphicsPathItem(text);
            label->setPen(Qt::NoPen);
            label->setBrush(DimensionColor::usual());
            label->setZValue(z + 0.2);
            label->setAcceptedMouseButtons(Qt::NoButton);
            track(label);
        }
        z += 0.01;
    }
}

void PlanScene::addRoof(const Project &p)
{
    // The roof shows over the top floor's plan: dashed eaves, ridges, hips and valleys.
    if ((!p.roof.enabled && p.roofPlanes.empty()) || !p.isLayerVisible(p.roofLayer()) || roofLevel(p) != p.activeLevel())
        return;
    const RoofModel roof = buildRoof(p);
    if (!roof.valid())
        return;
    const QColor colour = theme().roofLines;
    QPen eaves(colour, 1.0, Qt::DashLine);
    eaves.setCosmetic(true);
    QPen lines(colour, 1.0);
    lines.setCosmetic(true);

    QPainterPath outline;
    if (!roof.eaves.empty()) {
        outline.addPolygon(toScene(roof.eaves));
        outline.closeSubpath();
    }
    // Hand-drawn planes: their outline, and an arrow pointing down the slope.
    QPainterPath arrows;
    for (const CustomRoofPlane &c : p.roofPlanes) {
        if (c.outline.size() < 3)
            continue;
        outline.addPolygon(toScene(c.outline));
        outline.closeSubpath();
        const size_t e = size_t(std::clamp(c.baseEdge, 0, int(c.outline.size()) - 1));
        const Vec2 a = c.outline[e], b = c.outline[(e + 1) % c.outline.size()];
        Vec2 in = (b - a).normalized().perpendicular();
        Vec2 centre{0, 0};
        for (Vec2 v : c.outline)
            centre = centre + v;
        centre = centre * (1.0 / double(c.outline.size()));
        if (dot(centre - a, in) < 0)
            in = in * -1.0;
        const double len = units::feet(3), head = units::inches(8);
        const Vec2 tip = centre - in * (len / 2), tail = centre + in * (len / 2);
        const Vec2 side = in.perpendicular();
        arrows.moveTo(::toScene(tail));
        arrows.lineTo(::toScene(tip));
        arrows.moveTo(::toScene(tip + in * head + side * (head / 2)));
        arrows.lineTo(::toScene(tip));
        arrows.lineTo(::toScene(tip + in * head - side * (head / 2)));
        if (p.isLayerVisible(p.roofNoteLayer())) {
            auto *pitch = new LabelItem({QObject::tr("%1 in 12").arg(c.pitch)});
            pitch->setPos(::toScene(centre + side * units::inches(24)));
            pitch->setZValue(25);
            makeHideable(pitch, QStringLiteral("roofnote"), QObject::tr("Roof note: select and press Delete to hide roof notes"));
            track(pitch);
        }
    }
    if (!arrows.isEmpty()) {
        auto *arrowItem = new QGraphicsPathItem(arrows);
        arrowItem->setPen(lines);
        arrowItem->setZValue(18);
        arrowItem->setAcceptedMouseButtons(Qt::NoButton);
        track(arrowItem);
    }
    // Dormers: their eaves dashed, their front and cheek walls solid.
    QPainterPath dormerWalls;
    for (const RoofModel::DormerModel &d : roof.dormers) {
        const double half = d.width / 2, o = roof.overhang;
        auto P = [&](double t, double s) { return ::toScene(d.front + d.up * t + d.across * s); };
        const double sideEnd = std::max(0.0, (d.zPlate + d.heel - d.slope * o - d.zBase) / std::max(1e-3, d.mainSlope - (d.kind == DormerKind::Shed ? d.slope : 0.0)));
        outline.moveTo(P(sideEnd, -half - o));
        outline.lineTo(P(-o, -half - o));
        outline.lineTo(P(-o, half + o));
        outline.lineTo(P(sideEnd, half + o));
        dormerWalls.moveTo(P(d.cheek, -half));
        dormerWalls.lineTo(P(0, -half));
        dormerWalls.lineTo(P(0, half));
        dormerWalls.lineTo(P(d.cheek, half));
    }
    // Gutters: a second line outside the eave; downspouts as small boxes.
    for (const RoofModel::GutterRun &g : roof.gutters) {
        outline.moveTo(::toScene(g.a + g.out * g.width));
        outline.lineTo(::toScene(g.b + g.out * g.width));
    }
    for (const RoofModel::Downspout &d : roof.downspouts) {
        const Vec2 side = d.out.perpendicular() * (d.width / 2), o = d.out * (d.depth / 2);
        dormerWalls.moveTo(::toScene(d.at - side - o));
        dormerWalls.lineTo(::toScene(d.at + side - o));
        dormerWalls.lineTo(::toScene(d.at + side + o));
        dormerWalls.lineTo(::toScene(d.at - side + o));
        dormerWalls.closeSubpath();
        dormerWalls.moveTo(::toScene(d.outlet));
        dormerWalls.lineTo(::toScene(d.at));
    }
    // Chimneys: their plan outline, solid with an X through the flue box.
    for (const RoofModel::ChimneyModel &c : roof.chimneys) {
        if (c.outline.size() < 4)
            continue;
        dormerWalls.moveTo(::toScene(c.outline[0]));
        for (size_t i = 1; i < c.outline.size(); ++i)
            dormerWalls.lineTo(::toScene(c.outline[i]));
        dormerWalls.closeSubpath();
        dormerWalls.moveTo(::toScene(c.outline[0]));
        dormerWalls.lineTo(::toScene(c.outline[2]));
        dormerWalls.moveTo(::toScene(c.outline[1]));
        dormerWalls.lineTo(::toScene(c.outline[3]));
    }
    if (!dormerWalls.isEmpty()) {
        auto *walls = new QGraphicsPathItem(dormerWalls);
        walls->setPen(lines);
        walls->setZValue(18);
        walls->setAcceptedMouseButtons(Qt::NoButton);
        track(walls);
    }
    auto *edge = new QGraphicsPathItem(outline);
    edge->setPen(eaves);
    edge->setZValue(18);
    edge->setAcceptedMouseButtons(Qt::NoButton);
    track(edge);

    QPainterPath ridges;
    for (const auto &[a, b] : roof.lines) {
        ridges.moveTo(::toScene(a));
        ridges.lineTo(::toScene(b));
    }
    auto *ridgeItem = new QGraphicsPathItem(ridges);
    ridgeItem->setPen(lines);
    ridgeItem->setZValue(18);
    ridgeItem->setAcceptedMouseButtons(Qt::NoButton);
    track(ridgeItem);

    // Slope note at the eave line's lowest edge, outside the walls, like a roof plan.
    // A quarter of the way across, so the centred label stays inside the drawing (and clear of the middle dimension).
    if (roof.eaves.empty() || !p.roof.enabled || !p.isLayerVisible(p.roofNoteLayer()))
        return;
    double minX = roof.eaves.front().x, maxX = minX, minY = roof.eaves.front().y;
    for (Vec2 v : roof.eaves) {
        minX = std::min(minX, v.x);
        maxX = std::max(maxX, v.x);
        minY = std::min(minY, v.y);
    }
    Vec2 at{minX + 0.25 * (maxX - minX), minY - units::inches(30)};
    // With dimension strings round the house, the note would land among them
    // (and push the printed plan down a scale below them): it goes out past the
    // strings on the left, halfway up, where the sheet has room across.
    double left = minX, maxY = minY;
    for (Vec2 v : roof.eaves)
        maxY = std::max(maxY, v.y);
    bool strings = false;
    for (const ExteriorDimension &d : exteriorDimensions(p, p.activeLevel())) {
        const Vec2 dir = (d.end - d.start).normalized();
        if (std::abs(dir.x) > 0.01)
            continue;
        strings = true;
        left = std::min(left, d.start.x + dir.perpendicular().x * d.offset);
    }
    if (strings)
        at = {left - units::feet(8), (minY + maxY) / 2};
    auto *label = new LabelItem({QObject::tr("%1 roof, %2 in 12").arg(roofStyleName(p.roof.style)).arg(p.roof.pitch)});
    label->setPos(::toScene(at));
    label->setZValue(25);
    makeHideable(label, QStringLiteral("roofnote"),
                 QObject::tr("Roof note: select and press Delete to hide roof notes (Roof notes layer)"));
    track(label);
}

void PlanScene::addOpenings(const Project &p)
{
    if (!p.isLayerVisible(p.openingLayer()))
        return;
    QPen pen(theme().ink, 1.0);
    pen.setCosmetic(true);
    // Schedule marks (D1, W1) beside each door and window on the floor plan.
    std::map<Id, QString> marks;
    if (m_mode == PlanMode::Floor)
        for (const auto &list : {doorSchedule(p), windowSchedule(p)})
            for (const ScheduleEntry &e : list)
                for (Id id : e.openings)
                    marks[id] = e.mark;

    for (const Opening &o : p.openings()) {
        const Wall *w = p.wall(o.wallId);
        if (!w || !p.onActiveLevel(*w))
            continue;
        m_cadLayer = o.kind == OpeningKind::Window ? QStringLiteral("A-GLAZ") : QStringLiteral("A-DOOR");
        if (auto it = marks.find(o.id); it != marks.end()) {
            const Vec2 d = (w->end - w->start).normalized();
            // Exterior walls: tag on the outside (right of the wall direction for counter-clockwise loops); inside: either side.
            const Vec2 side = d.perpendicular() * (w->kind == WallKind::Exterior ? -1.0 : 1.0);
            const Vec2 at = w->start + d * o.offset + side * (w->thickness / 2 + units::inches(o.kind == OpeningKind::Window || w->kind == WallKind::Exterior ? 14 : 36));
            const double r = units::inches(7);
            QPainterPath tag;
            if (o.kind == OpeningKind::Door)
                tag.addEllipse(::toScene(at), r, r);
            else
                tag.addRect(QRectF(::toScene(at) - QPointF(r, r * 0.8), QSizeF(2 * r, 1.6 * r)));
            auto *frame = new QGraphicsPathItem(tag);
            QPen tagPen(theme().ink, 0.8);
            tagPen.setCosmetic(true);
            frame->setPen(tagPen);
            frame->setBrush(theme().paper);
            frame->setZValue(14);
            frame->setAcceptedMouseButtons(Qt::NoButton);
            track(frame);
            const QString mark = it->second;
            const double h = units::inches(6.5);
            auto *text = new QGraphicsPathItem(modelText({mark}, ::toScene(at) - QPointF(h * 0.3 * mark.size(), h * 0.62), h, true));
            text->setPen(Qt::NoPen);
            text->setBrush(theme().ink);
            text->setZValue(15);
            text->setAcceptedMouseButtons(Qt::NoButton);
            track(text);
        }
        const Vec2 dir = (w->end - w->start).normalized();
        const Vec2 n = dir.perpendicular();
        const Vec2 c = w->start + dir * o.offset;
        const Vec2 a = c - dir * (o.width / 2);
        const Vec2 b = c + dir * (o.width / 2);
        const double t = w->thickness / 2 + 2.0;

        // Clear the wall where the opening is; a niche only as deep as its recess.
        Polygon gap{a + n * t, b + n * t, b - n * t, a - n * t};
        const bool niche = o.kind == OpeningKind::Door && o.doorStyle == DoorStyle::Niche;
        const Vec2 open = o.swingFlipped ? n * -1.0 : n;
        if (niche) {
            const double back = w->thickness / 2 - nicheDepth(*w);
            gap = {a + open * t, b + open * t, b + open * back, a + open * back};
        }
        auto *gapItem = new SelectablePolygon(toScene(gap), theme().paper, theme().selectionFill);
        gapItem->setPen(pen);
        gapItem->setZValue(12);
        gapItem->setToolTip(o.kind == OpeningKind::Door && isDoorless(o.doorStyle)
                                ? QObject::tr("%1, %2 wide").arg(doorStyleName(o.doorStyle), units::formatLength(o.width, p.unitSystem))
                                : QObject::tr("%1 %2, %3 wide")
                                      .arg(o.kind == OpeningKind::Door ? doorStyleName(o.doorStyle) : windowStyleName(o.windowStyle),
                                           o.kind == OpeningKind::Door ? QObject::tr("door") : QObject::tr("window"),
                                           units::formatLength(o.width, p.unitSystem)));
        track(gapItem, o.id);

        const bool removing = o.phase == Phase::Demolish || w->phase == Phase::Demolish;
        if (removing) {
            QPen dash(theme().ink, 1.0, Qt::DashLine);
            dash.setCosmetic(true);
            gapItem->setPen(dash);
            if (w->phase == Phase::Demolish)
                gapItem->setFill(Qt::transparent);
            gapItem->setToolTip(gapItem->toolTip() + QObject::tr(" (to be removed)"));
        } else if (o.phase == Phase::Existing) {
            gapItem->setToolTip(gapItem->toolTip() + QObject::tr(" (existing)"));
        }
        const QColor ink = o.kind == OpeningKind::Window ? theme().windowInk : theme().doorInk;
        const QPainterPath symbol = openingSymbol(*w, o);
        if (!removing) {
            // Make the opening read at a glance: glass tinted, jambs and door leaves heavy.
            const double half = w->thickness / 2;
            QPainterPath strong;
            for (const Vec2 end : {a, b}) {
                strong.moveTo(::toScene(end + (niche ? open : n) * half));
                strong.lineTo(::toScene(end - (niche ? open * (nicheDepth(*w) - half) : n * half)));
            }
            if (o.kind == OpeningKind::Window) {
                const double g = std::max(half * 0.35, units::inches(0.75));
                Polygon glass{a + n * g, b + n * g, b - n * g, a - n * g};
                auto *gl = new QGraphicsPolygonItem(toScene(glass));
                gl->setPen(Qt::NoPen);
                gl->setBrush(theme().glassFill);
                gl->setZValue(13);
                gl->setAcceptedMouseButtons(Qt::NoButton);
                track(gl);
            } else {
                const Vec2 out = o.swingFlipped ? n * -1.0 : n;
                auto leaf = [&](Vec2 hinge, double len) {
                    strong.moveTo(::toScene(hinge));
                    strong.lineTo(::toScene(hinge + out * len));
                };
                if (o.doorStyle == DoorStyle::Hinged || o.doorStyle == DoorStyle::Dutch)
                    leaf(o.hingeAtEnd ? b : a, o.width);
                else if (o.doorStyle == DoorStyle::EntrySidelights)
                    leaf(o.hingeAtEnd ? b - dir * sidelightWidth(o) : a + dir * sidelightWidth(o), doorLeafWidth(o));
                else if (o.doorStyle == DoorStyle::Double) {
                    leaf(a, o.width / 2);
                    leaf(b, o.width / 2);
                }
            }
            auto *st = new QGraphicsPathItem(strong);
            QPen heavy(ink, 2.6, Qt::SolidLine, Qt::SquareCap);
            heavy.setCosmetic(true);
            st->setPen(heavy);
            st->setZValue(13.5);
            st->setAcceptedMouseButtons(Qt::NoButton);
            track(st);
        }
        auto *sym = new QGraphicsPathItem(symbol);
        if (removing) {
            QPen dash(theme().ink, 1.0, Qt::DashLine);
            dash.setCosmetic(true);
            sym->setPen(dash);
        } else {
            QPen symPen(ink, 1.6);
            symPen.setCosmetic(true);
            sym->setPen(symPen);
        }
        sym->setZValue(13);
        sym->setAcceptedMouseButtons(Qt::NoButton);
        track(sym);
    }
}

namespace {
// An automatic dimension made selectable: a band along its line to click, shaded when selected.
class DimensionHit : public QGraphicsPathItem {
public:
    using QGraphicsPathItem::QGraphicsPathItem;
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        if (parentItem() && parentItem()->isSelected())
            painter->fillPath(path(), theme().selectionFill);
    }
};
} // namespace

void makeDimensionSelectable(QGraphicsItemGroup *g, Vec2 a, Vec2 b, double offset, const QString &key)
{
    const Vec2 dir = (b - a).normalized(), n = dir.perpendicular();
    const Vec2 a2 = a + n * offset, b2 = b + n * offset;
    const double w = 220.0;
    QPainterPath band;
    band.addPolygon(QPolygonF{::toScene(a2 - n * w * 0.5), ::toScene(b2 - n * w * 0.5), ::toScene(b2 + n * w * 1.5),
                              ::toScene(a2 + n * w * 1.5)});
    if (offset < 0) {
        band = QPainterPath();
        band.addPolygon(QPolygonF{::toScene(a2 + n * w * 0.5), ::toScene(b2 + n * w * 0.5), ::toScene(b2 - n * w * 1.5),
                                  ::toScene(a2 - n * w * 1.5)});
    }
    band.closeSubpath();
    auto *hit = new DimensionHit(band);
    hit->setPen(Qt::NoPen);
    g->addToGroup(hit);
    g->setFlag(QGraphicsItem::ItemIsSelectable);
    g->setAcceptedMouseButtons(Qt::LeftButton);
    g->setData(kAutoDimRole, key);
    g->setToolTip(QObject::tr("Automatic dimension: select and press Delete to remove it"));
}

QGraphicsItemGroup *PlanScene::makeDimension(Vec2 a, Vec2 b, double offset, const QString &text)
{
    auto *group = new QGraphicsItemGroup;
    group->setData(kCadLayerRole, QStringLiteral("A-ANNO-DIMS"));
    const Vec2 dir = (b - a).normalized();
    const Vec2 n = dir.perpendicular();
    const Vec2 a2 = a + n * offset;
    const Vec2 b2 = b + n * offset;
    // On a sheet whose scale is known, the marks keep their size on paper.
    const SheetStyle &st = sheetStyle();
    const bool paper = st.on && st.ptPerMm > 0;
    auto mm = [&](double points, double usual) { return paper ? points / st.ptPerMm : usual; };

    QPen pen(theme().dimension, 1.0);
    pen.setCosmetic(true);

    QPainterPath path;
    // Extension lines from the wall to the dimension line: a small gap at the wall, a little past the line.
    const double side = offset > 0 ? 1.0 : -1.0;
    const double gap = side * mm(2.0, 50.0);
    const double over = side * mm(3.0, 75.0);
    path.moveTo(::toScene(a + n * gap));
    path.lineTo(::toScene(a + n * (offset + over)));
    path.moveTo(::toScene(b + n * gap));
    path.lineTo(::toScene(b + n * (offset + over)));
    path.moveTo(::toScene(a2));
    path.lineTo(::toScene(b2));
    QPainterPath solid;  // arrowheads and dots
    const int mark = st.on ? st.mark : 0;
    if (mark == 1) {
        // Arrows pointing out to the extension lines.
        const double len = mm(5.0, 120.0), half = len * 0.28;
        for (auto [e, in] : {std::pair{a2, dir}, std::pair{b2, dir * -1.0}}) {
            QPolygonF head;
            head << ::toScene(e) << ::toScene(e + in * len + n * half) << ::toScene(e + in * len - n * half);
            solid.addPolygon(head);
            solid.closeSubpath();
        }
    } else if (mark == 2) {
        const double r = mm(1.3, 35.0);
        for (Vec2 e : {a2, b2})
            solid.addEllipse(::toScene(e), r, r);
    } else {
        // 45-degree ticks, the usual architectural style.
        const Vec2 tick = (dir + n).normalized() * mm(3.0, 60.0);
        for (Vec2 e : {a2, b2}) {
            path.moveTo(::toScene(e - tick));
            path.lineTo(::toScene(e + tick));
        }
    }
    auto *line = new QGraphicsPathItem(path);
    line->setPen(pen);
    group->addToGroup(line);
    if (!solid.isEmpty()) {
        auto *heads = new QGraphicsPathItem(solid);
        heads->setPen(Qt::NoPen);
        heads->setBrush(theme().dimension);
        heads->setData(kKindRole, QStringLiteral("dimmark"));
        group->addToGroup(heads);
    }

    auto *label = new LabelItem({text});
    label->setDimension(true);
    label->setData(kKindRole, QStringLiteral("dimtext"));
    label->setSpan(distance(a, b));
    label->setData(kDimLengthRole, distance(a, b));  // its length, to fit the number between the marks
    if (st.on && st.textAbove) {
        label->setAbove(true);
        label->setPos(::toScene((a2 + b2) * 0.5));
    } else {
        label->setPos(::toScene((a2 + b2) * 0.5 + n * (offset > 0 ? 120.0 : -120.0)));
    }
    // Written along the line, readable from the bottom or the right, as on drawings.
    double angle = std::atan2(-dir.y, dir.x) * 180.0 / M_PI;
    if (angle > 90.5)
        angle -= 180;
    else if (angle <= -89.5)
        angle += 180;
    if (std::abs(angle - 90) < 0.6)
        angle = -90;
    label->setRotation(angle);
    group->addToGroup(label);
    group->setZValue(20);
    group->setAcceptedMouseButtons(Qt::NoButton);
    return group;
}

void PlanScene::addDimensions(const Project &p)
{
    if (!p.isLayerVisible(p.dimensionLayer()) || !p.isLayerVisible(p.wallLayer()))
        return;
    // Put each wall's dimension on the side away from the middle of the house.
    Vec2 middle;
    int count = 0;
    for (const Wall &w : p.walls())
        if (p.onActiveLevel(w)) {
            middle = middle + (w.start + w.end) * 0.5;
            ++count;
        }
    if (count)
        middle = middle * (1.0 / count);

    // Dimension strings around the outside: openings, walls, overall. When the
    // floor's outside dimensions were placed as dimension lines, those show instead.
    const Level *here = p.level(p.activeLevel());
    const bool placed = here && here->placedExteriorDims;
    const auto strings = placed ? std::vector<DimensionString>{} : planDimensionStrings(p, p.activeLevel());
    if (!strings.empty())
        for (const ExteriorDimension &d : exteriorDimensions(p, p.activeLevel())) {
            // Selectable, so it can be deleted: that places this floor's outside
            // dimensions as dimension lines and removes this one.
            QGraphicsItemGroup *g = makeDimension(d.start, d.end, d.offset, units::formatLength(distance(d.start, d.end), p.unitSystem));
            makeDimensionSelectable(g, d.start, d.end, d.offset,
                                    QStringLiteral("ext:%1,%2,%3,%4").arg(d.start.x).arg(d.start.y).arg(d.end.x).arg(d.end.y));
            track(g);
        }

    for (const Wall &w : p.walls()) {
        if (w.length() < 1.0 || !p.onActiveLevel(w) || w.phase == Phase::Demolish || w.hideDimension)
            continue;
        if (w.curve)
            continue;  // a curved wall is dimensioned as one (addCurveDimensions)
        if ((placed || !strings.empty()) && w.kind == WallKind::Exterior)
            continue;  // the strings, or the placed dimensions, cover them
        const Vec2 mid = (w.start + w.end) * 0.5;
        const Vec2 n = (w.end - w.start).normalized().perpendicular();
        // Dimensions go outside the rooms. Walls with a room on both sides are
        // interior walls; the outside dimensions already cover them, so skip them.
        const Vec2 probe = mid + n * (w.thickness / 2 + units::inches(12));
        const Vec2 probe2 = mid - n * (w.thickness / 2 + units::inches(12));
        auto inRoom = [&p](Vec2 pt) {
            return std::any_of(p.rooms().begin(), p.rooms().end(),
                               [&](const Room &r) { return p.onActiveLevel(r) && containsPoint(r.boundary, pt); });
        };
        const bool roomOnPlus = inRoom(probe), roomOnMinus = inRoom(probe2);
        if (roomOnPlus && roomOnMinus)
            continue;
        double side = dot(mid - middle, n) >= 0 ? 1.0 : -1.0;  // no rooms: away from the middle of the house
        if (roomOnPlus != roomOnMinus)
            side = roomOnPlus ? -1.0 : 1.0;
        // Clear any deck built against this side of the wall.
        double clear = w.thickness / 2;
        const Vec2 dir = (w.end - w.start).normalized();
        for (const Deck &d : p.decks()) {
            if (d.level != p.activeLevel() || !p.isLayerVisible(d.layer))
                continue;
            double nearest = 1e18, farthest = -1e18, lo = 1e18, hi = -1e18;
            for (Vec2 v : d.boundary) {
                const double across = dot(v - w.start, n) * side;
                nearest = std::min(nearest, across);
                farthest = std::max(farthest, across);
                lo = std::min(lo, dot(v - w.start, dir));
                hi = std::max(hi, dot(v - w.start, dir));
            }
            if (nearest <= w.thickness / 2 + units::inches(2) && farthest > 0 && hi > 1 && lo < w.length() - 1)
                clear = std::max(clear, farthest);
        }
        // Measured along the wall's face on that side, to the faces of the walls at
        // its ends: stud face to stud face, or finish to finish (never the centre line).
        const FaceSpan f = wallFaceSpan(p, w, side);
        if (f.length < 1.0)
            continue;
        const double offset = side * (clear - dimensionFaceOffset(p, w) + units::inches(18));
        QGraphicsItemGroup *g = makeDimension(f.a, f.b, offset, units::formatLength(f.length, p.unitSystem));
        makeDimensionSelectable(g, f.a, f.b, offset, QStringLiteral("wall:%1").arg(w.id));
        track(g);
    }
    addCurveDimensions(p, placed || !strings.empty());
}

// Each curved wall: its length along the curve on a dimension arc outside it,
// with ticks at its ends, and its radius on a leader from the centre.
// An exterior curve inside the outside dimension strings (a curved bay) gets
// only the radius leader, with its length along the curve, to stay clear of them.
void PlanScene::addCurveDimensions(const Project &p, bool outsideStrings)
{
    for (Id curve : curvesOn(p, p.activeLevel())) {
        const auto facets = curveFacets(p, curve);
        const auto arc = curveArc(p, curve);
        if (!arc || facets.empty() || facets.front()->phase == Phase::Demolish)
            continue;
        const double t = facets.front()->thickness;
        const double r = arc->radius + t / 2 + units::inches(18);
        auto onRing = [&](double rr, double frac) {
            const double a = arc->startAngle + arc->sweep * frac;
            return arc->centre + Vec2{std::cos(a), std::sin(a)} * rr;
        };
        QPen pen(theme().dimension, 1.0);
        pen.setCosmetic(true);
        auto *group = new QGraphicsItemGroup;
        const bool leaderOnly = outsideStrings && facets.front()->kind == WallKind::Exterior;
        QPainterPath path;
        // The dimension arc, its extension lines and 45-degree ticks.
        const int n = std::max(8, int(std::ceil(std::abs(arc->sweep) / (M_PI / 90))));
        for (int i = 0; i <= n; ++i) {
            const QPointF q = ::toScene(onRing(r, double(i) / n));
            if (i == 0)
                path.moveTo(q);
            else
                path.lineTo(q);
        }
        for (double frac : {0.0, 1.0}) {
            path.moveTo(::toScene(onRing(arc->radius + t / 2 + 50, frac)));
            path.lineTo(::toScene(onRing(r + 75, frac)));
            const Vec2 e = onRing(r, frac);
            const Vec2 radial = (e - arc->centre).normalized();
            const Vec2 tick = (radial + radial.perpendicular()).normalized() * 60.0;
            path.moveTo(::toScene(e - tick));
            path.lineTo(::toScene(e + tick));
        }
        if (!leaderOnly) {
            auto *line = new QGraphicsPathItem(path);
            line->setPen(pen);
            group->addToGroup(line);
            // Its length along the centre line, written at the middle, square to the radius.
            const Vec2 midOut = onRing(r + 120, 0.5);
            auto *label = new LabelItem({units::formatLength(arc->length(), p.unitSystem)});
            label->setDimension(true);
            label->setPos(::toScene(midOut));
            double angle = std::atan2(-(midOut - arc->centre).perpendicular().y, (midOut - arc->centre).perpendicular().x) * 180.0 / M_PI;
            if (angle > 90.5)
                angle -= 180;
            else if (angle <= -89.5)
                angle += 180;
            label->setRotation(angle);
            group->addToGroup(label);
        }
        // The radius: a leader from the centre (marked with a cross) to the curve.
        QPainterPath leader;
        const double cross = units::inches(6);
        leader.moveTo(::toScene(arc->centre + Vec2{-cross, 0}));
        leader.lineTo(::toScene(arc->centre + Vec2{cross, 0}));
        leader.moveTo(::toScene(arc->centre + Vec2{0, -cross}));
        leader.lineTo(::toScene(arc->centre + Vec2{0, cross}));
        const Vec2 tip = onRing(arc->radius - t / 2, 0.5);
        leader.moveTo(::toScene(arc->centre));
        leader.lineTo(::toScene(tip));
        const Vec2 back = (arc->centre - tip).normalized();
        for (double turn : {0.35, -0.35}) {
            const Vec2 head{back.x * std::cos(turn) - back.y * std::sin(turn), back.x * std::sin(turn) + back.y * std::cos(turn)};
            leader.moveTo(::toScene(tip));
            leader.lineTo(::toScene(tip + head * units::inches(6)));
        }
        QPen dashed = pen;
        dashed.setStyle(Qt::DashLine);
        auto *lead = new QGraphicsPathItem(leader);
        lead->setPen(dashed);
        group->addToGroup(lead);
        QStringList rText{QStringLiteral("R %1").arg(units::formatLength(arc->radius, p.unitSystem))};
        if (leaderOnly)
            rText << tr("%1 along").arg(units::formatLength(arc->length(), p.unitSystem));
        auto *rLabel = new LabelItem(rText);
        rLabel->setDimension(true);
        const Vec2 at = arc->centre + (tip - arc->centre) * 0.55;
        rLabel->setPos(::toScene(at));
        double ra = std::atan2(-(tip - arc->centre).y, (tip - arc->centre).x) * 180.0 / M_PI;
        if (ra > 90.5)
            ra -= 180;
        else if (ra <= -89.5)
            ra += 180;
        rLabel->setRotation(ra);
        group->addToGroup(rLabel);
        group->setZValue(20);
        group->setAcceptedMouseButtons(Qt::NoButton);
        track(group);
    }
}

// ---------------------------------------------------------------- sheets

namespace {

// Every item under `item`, itself included, with the CAD layer it falls on.
void eachStyled(QGraphicsItem *item, const QString &inherited, const std::function<void(QGraphicsItem *, const QString &)> &fn)
{
    const QString own = item->data(kCadLayerRole).toString();
    const QString layer = own.isEmpty() ? inherited : own;
    fn(item, layer);
    for (QGraphicsItem *child : item->childItems())
        eachStyled(child, layer, fn);
}

// A drafter's pen weight for what is on a CAD layer.
double weightFor(const QString &layer)
{
    if (layer == QLatin1String("A-WALL"))
        return SheetStyle::kHeavy;
    if (layer == QLatin1String("A-WALL-EXST") || layer == QLatin1String("A-DOOR") || layer == QLatin1String("A-GLAZ") ||
        layer == QLatin1String("A-FLOR-STRS"))
        return SheetStyle::kMedium;
    if (layer == QLatin1String("A-ANNO-DIMS") || layer == QLatin1String("I-FURN") || layer == QLatin1String("A-ANNO-REFR") ||
        layer == QLatin1String("A-AREA-BNDY"))
        return SheetStyle::kFine;
    if (layer == QLatin1String("A-FLOR-PATT"))
        return SheetStyle::kHatch;
    return SheetStyle::kLight;
}

// A soft colour for a room on a client sheet, by what the room is.
QColor clientRoomColour(const QString &name)
{
    const QString n = name.toLower();
    auto has = [&](std::initializer_list<const char *> words) {
        return std::any_of(words.begin(), words.end(), [&](const char *w) { return n.contains(QLatin1String(w)); });
    };
    if (has({"kitchen", "pantry", "dining", "breakfast", "nook"}))
        return QColor(0xf6, 0xe7, 0xc8);  // warm sand
    if (has({"bath", "powder", "laundry", "mud", "utility", "wc"}))
        return QColor(0xd6, 0xea, 0xf0);  // pale blue
    if (has({"bed", "suite", "nursery", "guest"}))
        return QColor(0xe3, 0xe8, 0xd5);  // sage
    if (has({"living", "family", "great", "den", "office", "study", "bonus", "rec"}))
        return QColor(0xf3, 0xde, 0xcf);  // blush
    if (has({"garage", "shop", "storage", "mech"}))
        return QColor(0xe6, 0xe4, 0xe0);  // warm grey
    if (has({"porch", "deck", "patio"}))
        return QColor(0xea, 0xe2, 0xd2);
    return QColor(0xf1, 0xec, 0xe3);  // halls, closets, stairs: cream
}

} // namespace

void PlanScene::applySheetStyle()
{
    const SheetStyle &st = sheetStyle();
    const double ptPerMm = st.ptPerMm;
    auto remember = [&](QAbstractGraphicsShapeItem *item) {
        const QBrush brush = dynamic_cast<SelectablePolygon *>(item) ? static_cast<SelectablePolygon *>(item)->fill() : item->brush();
        m_styled.push_back({item, {item->pen(), brush}});
    };
    const bool remodel = std::any_of(m_modelItems.begin(), m_modelItems.end(), [](QGraphicsItem *i) {
        const QString f = i->data(kWallFillRole).toString();
        return f == QLatin1String("exst") || f == QLatin1String("demo");
    });
    QPainterPath walls;  // what room names keep clear of
    walls.setFillRule(Qt::WindingFill);
    QPainterPath wallShadow;
    wallShadow.setFillRule(Qt::WindingFill);
    std::vector<QRectF> stairs, fittings, marks;
    const std::vector<QGraphicsItem *> items = m_modelItems;
    for (QGraphicsItem *top : items) {
        eachStyled(top, QString(), [&](QGraphicsItem *item, const QString &layer) {
            auto *shape = dynamic_cast<QAbstractGraphicsShapeItem *>(item);
            if (!shape)
                return;
            const QString fill = item->data(kWallFillRole).toString();
            if (!fill.isEmpty()) {
                auto *poly = dynamic_cast<SelectablePolygon *>(item);
                walls.addPolygon(poly ? poly->polygon() : QPolygonF());
                if (st.clientColour && fill != QLatin1String("demo") && poly)
                    wallShadow.addPolygon(poly->polygon());
                if (poly && (st.poche || st.clientColour)) {
                    remember(shape);
                    // Solid exterior walls, lighter interior ones; on a remodel new work is
                    // hatched and existing walls are outlined only.
                    if (st.clientColour)
                        poly->setFill(fill == QLatin1String("int") ? QColor(0x6b, 0x66, 0x60) : QColor(0x45, 0x40, 0x3b));
                    else if (fill == QLatin1String("ext"))
                        poly->setFill(QColor(0x40, 0x40, 0x40));
                    else if (fill == QLatin1String("int"))
                        poly->setFill(QColor(0x9a, 0x9a, 0x9a));
                    else if (fill == QLatin1String("new")) {
                        poly->setFill(Qt::white);
                        poly->setHatch(3.0);
                    } else if (fill == QLatin1String("exst")) {
                        poly->setFill(Qt::white);
                    }
                    Q_UNUSED(remodel);
                }
                return;
            }
            if (st.clientColour && item->data(kKindRole).isNull() && layer == QLatin1String("A-AREA-IDEN")) {
                if (auto *poly = dynamic_cast<SelectablePolygon *>(item)) {
                    // Rooms in soft colours by what they are; the name is on the room's label.
                    QString name;
                    for (const RoomLabel &r : m_roomLabels)
                        if (r.room == poly->polygon())
                            name = r.lines.value(0);
                    remember(shape);
                    poly->setFill(clientRoomColour(name));
                }
            }
            if (top->data(kKindRole).toString() == QLatin1String("sectionmark") || layer == QLatin1String("A-ANNO-SYMB"))
                marks.push_back(item->sceneBoundingRect());
            if (layer == QLatin1String("A-FLOR-STRS"))
                stairs.push_back(item->sceneBoundingRect());
            else if (layer == QLatin1String("A-FLOR-CASE") || layer.startsWith(QLatin1String("P-")))
                fittings.push_back(item->sceneBoundingRect());
            if (!st.weights)
                return;
            QPen pen = shape->pen();
            if (pen.style() == Qt::NoPen || !pen.isCosmetic())
                return;
            remember(shape);
            pen.setWidthF(weightFor(layer));
            if (layer == QLatin1String("A-FLOR-PATT"))
                pen.setColor(QColor(150, 150, 150));  // floor patterns stay in the background
            shape->setPen(pen);
        });
    }
    // Client sheets: a soft shadow down and to the right of the walls.
    if (st.clientColour && !wallShadow.isEmpty() && ptPerMm > 0) {
        const double off = 2.2 / ptPerMm;
        auto *shadow = new QGraphicsPathItem(wallShadow.translated(off, off));
        shadow->setPen(Qt::NoPen);
        shadow->setBrush(QColor(60, 50, 40, 55));
        shadow->setZValue(9.5);
        shadow->setData(kCadLayerRole, QStringLiteral("A-WALL-PATT"));
        addItem(shadow);
        m_modelItems.push_back(shadow);
        m_styleItems.push_back(shadow);
    }
    if (!(st.fixedText && ptPerMm > 0))
        return;

    // Room names: moved, shrunk or cut to the name alone so they clear the walls,
    // the stairs, the cabinets and each other.
    std::vector<QRectF> placed;
    auto sceneRect = [&](LabelItem *label, QPointF at) {
        const QRectF r = label->paperRect();
        return QRectF(at + r.topLeft() / ptPerMm, r.size() / ptPerMm);
    };
    auto clear = [&](const QRectF &r, const QPolygonF &room, bool strict) {
        for (QPointF c : {r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()})
            if (!room.containsPoint(c, Qt::OddEvenFill))
                return false;
        if (walls.intersects(r))
            return false;
        for (const QRectF &o : placed)
            if (o.intersects(r))
                return false;
        for (const QRectF &o : stairs)
            if (o.intersects(r))
                return false;
        if (strict)
            for (const QRectF &o : fittings)
                if (o.intersects(r))
                    return false;
        return true;
    };
    // Smaller rooms first: they have the fewest places to go.
    std::vector<RoomLabel *> order;
    for (RoomLabel &r : m_roomLabels)
        order.push_back(&r);
    std::sort(order.begin(), order.end(), [](const RoomLabel *a, const RoomLabel *b) {
        const QRectF ra = a->room.boundingRect(), rb = b->room.boundingRect();
        return ra.width() * ra.height() < rb.width() * rb.height();
    });
    for (RoomLabel *r : order) {
        LabelItem *label = r->label;
        if (!label->isVisible())
            continue;
        bool done = false;
        for (int attempt = 0; attempt < 6 && !done; ++attempt) {
            // Full size, then smaller, then the name alone.
            const bool nameOnly = attempt >= 4;
            label->setLines(nameOnly ? QStringList{r->lines.value(0)} : r->lines);
            label->setShrink(attempt % 2 == 0 ? 1.0 : 0.8);
            const bool strict = attempt < 2;
            const QRectF home = sceneRect(label, r->home);
            const double step = std::max(home.height() / 3, 1.0);
            const QRectF box = r->room.boundingRect();
            std::vector<QPointF> tries;
            for (double dx = -box.width(); dx <= box.width(); dx += step)
                for (double dy = -box.height(); dy <= box.height(); dy += step)
                    tries.push_back(r->home + QPointF(dx, dy));
            std::sort(tries.begin(), tries.end(), [&](QPointF a, QPointF b) {
                const QPointF da = a - r->home, db = b - r->home;
                return da.x() * da.x() + 2 * da.y() * da.y() < db.x() * db.x() + 2 * db.y() * db.y();
            });
            for (QPointF at : tries) {
                const QRectF rect = sceneRect(label, at);
                if (clear(rect, r->room, strict)) {
                    label->setPos(at);
                    placed.push_back(rect);
                    done = true;
                    break;
                }
            }
        }
        if (!done) {
            // Nowhere clear: the name alone, small, where the plan put it.
            label->setLines({r->lines.value(0)});
            label->setShrink(0.7);
            label->setPos(r->home);
            placed.push_back(sceneRect(label, r->home));
        }
    }
    // Dimension numbers: smaller where the space between the marks is short, and
    // lifted clear where they would run into a neighbour.
    std::vector<QPolygonF> numbers;
    for (QGraphicsItem *top : items)
        eachStyled(top, QString(), [&](QGraphicsItem *item, const QString &) {
            auto *label = dynamic_cast<LabelItem *>(item);
            if (!label || !label->isDimension() || !label->isVisible())
                return;
            const double room = label->data(kDimLengthRole).toDouble() * ptPerMm - 4;
            const double w = label->paperRect().width();
            if (room > 0 && w > room)
                label->setShrink(std::max(0.75, room / w));
            auto outline = [&] {
                const QRectF r = label->paperRect();
                QTransform t;
                t.translate(label->scenePos().x(), label->scenePos().y());
                t.rotate(label->rotation());
                t.scale(1 / ptPerMm, 1 / ptPerMm);
                return t.map(QPolygonF(r));
            };
            // Along the line first, then up a line, until it is clear of the other numbers,
            // the room names and the section and detail marks.
            const QPointF home = label->pos();
            const double a = qDegreesToRadians(label->rotation());
            const QPointF along(std::cos(a), std::sin(a)), up(std::sin(a), -std::cos(a));
            const double sw = label->paperRect().width() / ptPerMm, sh = label->paperRect().height() / ptPerMm;
            auto hit = [&](const QPolygonF &mine) {
                const QRectF box = mine.boundingRect();
                return std::any_of(numbers.begin(), numbers.end(), [&](const QPolygonF &o) { return o.intersects(mine); }) ||
                       std::any_of(placed.begin(), placed.end(), [&](const QRectF &o) { return o.intersects(box); }) ||
                       std::any_of(marks.begin(), marks.end(), [&](const QRectF &o) { return o.intersects(box); });
            };
            QPolygonF mine = outline();
            bool ok = !hit(mine);
            for (int lift = 0; lift < 2 && !ok; ++lift)
                for (double slide : {0.0, 0.7, -0.7, 1.3, -1.3}) {
                    if (lift == 0 && slide == 0.0)
                        continue;
                    label->setPos(home + along * (sw * slide) + up * (sh * lift));
                    mine = outline();
                    if ((ok = !hit(mine)))
                        break;
                }
            if (!ok) {
                label->setPos(home);
                mine = outline();
            }
            numbers.push_back(mine);
        });
}

void PlanScene::showPdfLayer(int layer)
{
    for (QGraphicsItem *item : m_pdfHidden)
        item->setVisible(true);
    m_pdfHidden.clear();
    if (layer < 0)
        return;
    for (QGraphicsItem *item : m_modelItems) {
        if (!item->isVisible())
            continue;
        QString cad = item->data(kCadLayerRole).toString();
        if (cad.isEmpty())
            for (QGraphicsItem *child : item->childItems())
                if (!(cad = child->data(kCadLayerRole).toString()).isEmpty())
                    break;
        const bool text = dynamic_cast<LabelItem *>(item) != nullptr;
        PdfLayer on = pdfLayerForCadLayer(cad, text);
        if (item->data(kKindRole).toString() == QLatin1String("wiring"))
            on = PdfLayer::Electrical;
        else if (item->data(kKindRole).toString() == QLatin1String("sectionmark"))
            on = PdfLayer::Notes;
        if (int(on) != layer) {
            item->setVisible(false);
            m_pdfHidden.push_back(item);
        }
    }
}
