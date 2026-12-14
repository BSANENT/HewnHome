// PlanView's curved walls: the Wall tool's Curve (two ends, then a point on the
// curve or a typed radius) and Curve from centre (centre, start or a typed
// radius, then the end or a typed turn). The model work is in core/curvedwalls.
#include "planview.h"

#include "document.h"
#include "planscene.h"
#include "theme.h"

#include <QGraphicsPathItem>
#include <cmath>

using namespace hewn;

namespace {
QPen arcPen()
{
    QPen pen(theme().selection, 2.0, Qt::DashLine);
    pen.setCosmetic(true);
    return pen;
}

// A curve's band, inside face to outside face, as a closed path.
QPainterPath arcBand(const Arc &arc, double thickness)
{
    QPainterPath path;
    const int n = std::max(8, int(std::ceil(std::abs(arc.sweep) / (M_PI / 90))));
    auto ring = [&](double r, bool forward) {
        for (int i = 0; i <= n; ++i) {
            const double t = forward ? double(i) / n : 1.0 - double(i) / n;
            const double a = arc.startAngle + arc.sweep * t;
            const QPointF q = toScene(arc.centre + Vec2{std::cos(a), std::sin(a)} * r);
            if (i == 0 && forward)
                path.moveTo(q);
            else
                path.lineTo(q);
        }
    };
    ring(arc.radius + thickness / 2, true);
    ring(std::max(0.0, arc.radius - thickness / 2), false);
    path.closeSubpath();
    return path;
}

double wrapPi(double a)
{
    while (a > M_PI)
        a -= 2 * M_PI;
    while (a <= -M_PI)
        a += 2 * M_PI;
    return a;
}
} // namespace

void PlanView::setWallShape(WallShape shape)
{
    if (shape != WallShape::Straight && wallTypes().at(size_t(m_wallType)).divider)
        m_wallType = 2;  // room dividers are straight: a curve is an interior wall
    m_wallShape = shape;
    m_arcSecond.reset();
    if (!isWallTool())
        setWallType(m_wallType);  // to the Wall tool
    if (m_wallShape == WallShape::ArcFromCentre)
        cancelTool();  // the next click is a centre, not the next wall's start
    emit hintChanged(hintForTool());
}

QString PlanView::arcHint() const
{
    if (m_wallShape == WallShape::Arc) {
        if (!m_anchor)
            return tr("Curve: click where the curved wall starts.");
        if (!m_arcSecond)
            return tr("Curve: click where it ends.");
        return tr("Curve: move to bend it and click, or type a radius like 10' and press Return. Esc stops.");
    }
    if (!m_anchor)
        return tr("Curve from centre: click the centre of the curve.");
    if (!m_arcSecond)
        return tr("Curve from centre: click where the wall starts, or type the radius (and an angle: 10' < 90) and press Return.");
    return tr("Curve from centre: go round to where it ends and click, or type the turn in degrees like 90 (or -90 the other way) and press Return.");
}

Wall PlanView::newWallLike() const
{
    Project &proj = m_doc->project();
    Wall w = proj.makeWall({}, {}, wallKind());
    if (m_tool == Tool::Wall) {
        const WallType &type = wallTypes().at(size_t(m_wallType));
        if (type.thickness > 0)
            w.thickness = type.thickness;
        if (type.height > 0)
            w.height = type.height;
    }
    return w;
}

std::optional<Arc> PlanView::pendingArc(Vec2 p) const
{
    if (!m_anchor || !m_arcSecond)
        return std::nullopt;
    const auto system = m_doc->project().unitSystem;
    const QString typed = m_typed.trimmed();
    if (m_wallShape == WallShape::Arc) {
        const Vec2 a = *m_anchor, b = *m_arcSecond;
        // The side the mouse is on is the side it bows to.
        const Vec2 left = (b - a).normalized().perpendicular();
        const double side = dot(p - (a + b) * 0.5, left) >= 0 ? 1.0 : -1.0;
        if (!typed.isEmpty()) {
            const auto r = units::parseLength(typed, system);
            const double half = distance(a, b) / 2;
            if (!r || *r < half)
                return std::nullopt;
            const double sag = *r - std::sqrt(*r * *r - half * half);
            return arcWithBulge(a, b, side * std::max(sag, 1.0));
        }
        return arcThrough(a, p, b);
    }
    // From its centre: the turn typed, or followed round with the mouse.
    if (!typed.isEmpty()) {
        bool ok = false;
        const double deg = QString(typed).remove(QChar(0xB0)).toDouble(&ok);
        return ok ? arcAround(*m_anchor, *m_arcSecond, deg) : std::nullopt;
    }
    if (std::abs(m_arcSweep) < 1e-3)
        return std::nullopt;
    return arcAround(*m_anchor, *m_arcSecond, m_arcSweep * 180 / M_PI);
}

bool PlanView::drawArcPreview(Vec2 p)
{
    if (!isWallTool() || m_wallShape == WallShape::Straight || !m_anchor)
        return false;
    const Project &proj = m_doc->project();
    const auto system = proj.unitSystem;
    const double thick = newWallLike().thickness;
    QPainterPath path;
    if (!m_arcSecond) {
        if (m_wallShape == WallShape::Arc)
            return false;  // the chord: drawn as a straight wall would be
        // From its centre, before the start: the radius and the circle it makes.
        const double r = distance(*m_anchor, p);
        path.moveTo(toScene(*m_anchor));
        path.lineTo(toScene(p));
        path.addEllipse(toScene(*m_anchor), r, r);
        m_preview = m_scene->addPath(path, arcPen());
        m_preview->setZValue(50);
        m_preview->setData(kKindRole, QStringLiteral("preview"));
        emit cursorInfo(tr("Radius %1").arg(units::formatLength(r, system)));
        return true;
    }
    if (m_wallShape == WallShape::ArcFromCentre && m_typed.isEmpty()) {
        // Follow the mouse round, so the turn can go past 180°.
        const double a = std::atan2(p.y - m_anchor->y, p.x - m_anchor->x);
        m_arcSweep += wrapPi(a - m_arcLastAngle);
        m_arcLastAngle = a;
    }
    const auto arc = pendingArc(p);
    if (m_wallShape == WallShape::ArcFromCentre) {
        path.moveTo(toScene(*m_anchor));
        path.lineTo(toScene(*m_arcSecond));
        path.moveTo(toScene(*m_anchor));
        path.lineTo(toScene(arc ? arc->end() : p));
    }
    if (!arc) {
        if (m_wallShape == WallShape::Arc) {
            path.moveTo(toScene(*m_anchor));
            path.lineTo(toScene(*m_arcSecond));
            emit cursorInfo(m_typed.isEmpty() ? tr("Move off the line to bend it")
                                              : tr("Too small a radius for these ends"));
        }
        m_preview = m_scene->addPath(path, arcPen());
        m_preview->setZValue(50);
        m_preview->setData(kKindRole, QStringLiteral("preview"));
        return true;
    }
    path.addPath(arcBand(*arc, thick));
    m_preview = m_scene->addPath(path, arcPen(), QColor(theme().selection.red(), theme().selection.green(), theme().selection.blue(), 50));
    m_preview->setZValue(50);
    m_preview->setData(kKindRole, QStringLiteral("preview"));
    emit cursorInfo(tr("Radius %1 · turn %2° · %3 along the curve")
                        .arg(units::formatLength(arc->radius, system))
                        .arg(QString::number(std::round(std::abs(arc->sweep) * 1800 / M_PI) / 10))
                        .arg(units::formatLength(arc->length(), system)));
    return true;
}

bool PlanView::commitArcPoint(Vec2 p)
{
    if (!isWallTool() || m_wallShape == WallShape::Straight)
        return false;
    if (!m_anchor) {
        m_anchor = p;
        m_chainStart = p;
        m_chainWalls.clear();
        m_arcSecond.reset();
        setTyped({});
        emit hintChanged(hintForTool());
        return true;
    }
    if (!m_arcSecond) {
        if (distance(*m_anchor, p) <= 1.0)
            return true;
        m_arcSecond = p;
        m_arcSweep = 0;
        m_arcLastAngle = std::atan2(p.y - m_anchor->y, p.x - m_anchor->x);
        setTyped({});
        clearPreview();
        emit hintChanged(hintForTool());
        return true;
    }
    const auto arc = pendingArc(p);
    if (!arc || arc->length() < units::inches(6)) {
        emit hintChanged(tr("That curve is too small. ") + arcHint());
        return true;
    }
    const Wall like = newWallLike();
    Id curve = 0;
    applyEdit(tr("Draw curved wall"), [&](Project &proj) { addCurvedWall(proj, *arc, like, 0, &curve); });
    const Vec2 end = arc->end();
    const bool fromCentre = m_wallShape == WallShape::ArcFromCentre;
    m_arcSecond.reset();
    setTyped({});
    clearPreview();
    // A curve from its centre ends the run; a curve by its ends chains on like a wall.
    if (fromCentre || (m_chainStart && distance(end, *m_chainStart) < 1.0)) {
        cancelTool();
        return true;
    }
    for (const Wall *f : curveFacets(m_doc->project(), curve))
        m_chainWalls.push_back(f->id);
    m_anchor = end;
    emit hintChanged(hintForTool());
    return true;
}
