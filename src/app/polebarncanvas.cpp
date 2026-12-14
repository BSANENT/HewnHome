// The Pole Barn drawing on screen: picking, dragging and resizing everything
// on the plan, elevations and framing drawings, drawing inside walls, the
// temporary dimensions and the quick-tools bar beside what is selected.
#include "polebarnhelpers.h"
#include "polebarnworkspace.h"
#include "theme.h"

#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QTimer>
#include <QToolButton>
#include <QWheelEvent>

#include <cmath>

using namespace barnhelp;
using barnview::Grip;
using barnview::Part;
using barnview::Selection;
using hewn::Vec2;
namespace units = hewn::units;

namespace {
OpeningKind kindFor(BarnTool t)
{
    switch (t) {
    case BarnTool::Overhead: return OpeningKind::Overhead;
    case BarnTool::Sliding: return OpeningKind::Sliding;
    case BarnTool::WalkDoor: return OpeningKind::WalkDoor;
    default: return OpeningKind::Window;
    }
}
bool isOpeningTool(BarnTool t)
{
    return t == BarnTool::Overhead || t == BarnTool::Sliding || t == BarnTool::WalkDoor || t == BarnTool::Window;
}
bool placesOpenings(barnview::Drawing d)
{
    return d == barnview::Drawing::Plan || d == barnview::Drawing::Elevations || d == barnview::Drawing::WallFraming;
}
QString len(double mm) { return units::formatLength(mm); }
Vec2 inwardOf(Wall w)
{
    switch (w) {
    case Wall::Front: return {0, 1};
    case Wall::Back: return {0, -1};
    case Wall::Left: return {1, 0};
    case Wall::Right: return {-1, 0};
    }
    return {};
}
QPointF qp(Vec2 v) { return {v.x, v.y}; }
// Keeps Return and Escape typed into the quick tools from reaching the canvas and the workspace.
class KeySink : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject *, QEvent *e) override
    {
        if (e->type() == QEvent::KeyPress) {
            const int k = static_cast<QKeyEvent *>(e)->key();
            return k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_Escape;
        }
        return false;
    }
};
// A dimension's offset that puts it on the outside of wall `w`, `k` out.
double outside(Wall w, Vec2 a, Vec2 b, double k)
{
    const Vec2 n = (b - a).normalized().perpendicular();
    return dot(n, inwardOf(w)) > 0 ? -k : k;
}
} // namespace

BarnCanvas::BarnCanvas(PoleBarnWorkspace *ws, QWidget *parent) : QWidget(parent), m_ws(ws)
{
    setMinimumSize(300, 240);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
}

void BarnCanvas::setDrawing(barnview::Drawing d)
{
    m_drawing = d;
    m_preview.reset();
    m_partStart.reset();
    resetView();
    selectionChanged();
}

void BarnCanvas::resetView()
{
    m_zoom = 1;
    m_pan = {};
    update();
}

QPointF BarnCanvas::toModel(QPointF pos) const
{
    const QPointF c = QRectF(rect()).center();
    const QPointF painter = (pos - c - m_pan) / m_zoom + c;
    return m_map.toModel(painter);
}

QPointF BarnCanvas::toWidget(QPointF model) const
{
    const QPointF painter(m_map.ox + model.x() * m_map.s, m_map.oy - model.y() * m_map.s);
    const QPointF c = QRectF(rect()).center();
    return (painter - c) * m_zoom + c + m_pan;
}

double BarnCanvas::tolerance() const { return 7 / std::max(1e-9, m_map.s * m_zoom); }

std::optional<Opening> BarnCanvas::placing(QPointF pos) const
{
    if (!isOpeningTool(m_ws->tool()) || !placesOpenings(m_drawing))
        return std::nullopt;
    const PoleBarn &b = m_ws->barn();
    const barnview::WallSpot spot = barnview::wallSpotAt(m_drawing, b, toModel(pos));
    if (!spot.valid || (m_drawing == barnview::Drawing::Plan && spot.distance > feet(5)))
        return std::nullopt;
    Opening o = defaultOpening(kindFor(m_ws->tool()), b.eaveHeight);
    o.wall = spot.wall;
    const double wl = wallLength(b, o.wall);
    o.width = std::min(o.width, wl);
    o.offset = snapToBay(b, o, snapInch(std::clamp(spot.along - o.width / 2, 0.0, wl - o.width)));
    if (o.kind == OpeningKind::Window && m_drawing != barnview::Drawing::Plan)
        o.sill = snapInch(std::clamp(spot.height - o.height / 2, inches(12), std::max(inches(12), b.eaveHeight - o.height - inches(12))));
    return o;
}

// ---------------------------------------------------------------- Painting

void BarnCanvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const barnview::Style st = barnview::Style::screen();
    p.fillRect(rect(), st.paper);
    p.save();
    p.translate(QRectF(rect()).center() + m_pan);
    p.scale(m_zoom, m_zoom);
    p.translate(-QRectF(rect()).center());
    PoleBarn b = m_ws->barn();
    Selection sel = m_ws->selection();
    if (m_preview) {
        b.openings.push_back(*m_preview);
        sel = {Part::Opening, int(b.openings.size()) - 1};
    }
    m_map = barnview::paintDrawing(p, QRectF(rect()).adjusted(16, 16, -16, -16), m_drawing, b, st, 0, sel);
    p.restore();
    p.setRenderHint(QPainter::Antialiasing);

    // An inside wall being drawn
    if (m_partStart && m_drawing == barnview::Drawing::Plan) {
        const QPointF a = toWidget(qp(*m_partStart)), z = toWidget(qp(m_cursor));
        p.setPen(QPen(st.accent, 3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(a, z);
        p.setBrush(st.accent);
        p.drawEllipse(a, 3.5, 3.5);
        const QString t = m_typed.isEmpty() ? len(distance(*m_partStart, m_cursor)) : m_typed + QStringLiteral("…");
        QFont f = font();
        f.setPointSizeF(9);
        f.setBold(true);
        p.setFont(f);
        const QRectF box = QFontMetricsF(f).boundingRect(t).adjusted(-5, -3, 5, 3).translated((a + z) / 2 + QPointF(10, -10));
        p.setPen(QPen(st.accent, 1));
        p.setBrush(st.paper);
        p.drawRoundedRect(box, 4, 4);
        p.setPen(st.ink);
        p.drawText(box, Qt::AlignCenter, t);
    }

    // Temporary dimensions for what is selected
    buildTempDims();
    m_dimLabels.assign(m_dims.size(), QRectF());
    QFont df = font();
    df.setPointSizeF(9);
    p.setFont(df);
    for (size_t i = 0; i < m_dims.size(); ++i) {
        const TempDim &d = m_dims[i];
        const QPointF a = toWidget(d.a), z = toWidget(d.b);
        const QPointF dir = z - a;
        const double L = std::hypot(dir.x(), dir.y());
        if (L < 4)
            continue;
        // Offset in model mm to the left of a->b, turned into pixels on screen (y flips).
        const Vec2 mdir = (Vec2{d.b.x(), d.b.y()} - Vec2{d.a.x(), d.a.y()}).normalized();
        const Vec2 mleft = mdir.perpendicular() * d.off;
        const QPointF shift = toWidget(d.a + qp(mleft)) - a;
        const QPointF a2 = a + shift, z2 = z + shift;
        QPen pen(st.accent, 1.2);
        p.setPen(pen);
        p.drawLine(a, a2 + shift * (4 / std::max(1.0, std::hypot(shift.x(), shift.y()))));
        p.drawLine(z, z2 + shift * (4 / std::max(1.0, std::hypot(shift.x(), shift.y()))));
        p.drawLine(a2, z2);
        const QPointF u = dir / L;
        const QPointF n(-u.y(), u.x());
        for (QPointF e : {a2, z2})
            p.drawLine(e - (u + n) * 4, e + (u + n) * 4);
        const QString t = len(d.value);
        const QFontMetricsF fm(df);
        QRectF box = fm.boundingRect(t).adjusted(-5, -2, 5, 2);
        box.moveCenter((a2 + z2) / 2);
        m_dimLabels[i] = box;
        p.setBrush(st.paper);
        p.setPen(QPen(st.accent, d.set ? 1.4 : 0.8));
        p.drawRoundedRect(box, 4, 4);
        p.setPen(st.ink);
        p.drawText(box, Qt::AlignCenter, t);
    }

    if (barnview::isEditable(m_drawing)) {
        p.setPen(st.faint);
        QFont f = font();
        f.setPointSizeF(9);
        p.setFont(f);
        QString hint;
        if (!m_dragInfo.isEmpty())
            hint = m_dragInfo;
        else if (m_ws->tool() == BarnTool::Partition)
            hint = m_partStart ? tr("Click where the wall ends, or type a length and press Return. Double-click or Esc to stop.")
                               : tr("Click where the inside wall starts. Ends snap to the walls, other inside walls and a 6\" grid.");
        else if (m_ws->tool() == BarnTool::LeanTo)
            hint = tr("Click a wall to put a lean-to along it.");
        else if (m_ws->tool() == BarnTool::Porch)
            hint = tr("Click an endwall to carry the roof out over a porch.");
        else if (m_ws->tool() != BarnTool::Select)
            hint = tr("Click a wall to place it. Esc to stop.");
        else if (m_drawing == barnview::Drawing::Plan)
            hint = tr("Drag walls, posts, roof edges, doors, windows, lean-tos and inside walls; drag ends to resize. Click a number to type it.");
        else if (m_drawing == barnview::Drawing::RoofFraming)
            hint = tr("Drag a truss to change the truss spacing, or a purlin to change the purlin spacing.");
        else if (m_drawing == barnview::Drawing::WallFraming)
            hint = tr("Drag a girt for the girt spacing, the eave for its height, or a door or window.");
        else
            hint = tr("Drag the eave, the peak (pitch), the wainscot line, or a door or window; its edges and top resize it.");
        const QRectF area = QRectF(rect()).adjusted(12, 0, -12, -8);
        p.drawText(area, Qt::AlignBottom | Qt::AlignLeft, QFontMetricsF(f).elidedText(hint, Qt::ElideRight, area.width()));
    }
    placeQuickTools();
}

void BarnCanvas::buildTempDims()
{
    m_dims.clear();
    if (m_dragging && m_hit.part != Part::Opening && m_hit.part != Part::AddOn && m_hit.part != Part::Partition &&
        m_hit.part != Part::Wall)
        return;
    const PoleBarn &b = m_ws->barn();
    const Selection sel = m_ws->selection();
    PoleBarnWorkspace *ws = m_ws;
    auto add = [&](QPointF a, QPointF z, double off, double value, const QString &what, std::function<void(double)> set) {
        m_dims.push_back({a, z, off, what, std::move(set), value});
    };
    const double W = b.width, L = b.length;
    const bool plan = m_drawing == barnview::Drawing::Plan;
    const bool elev = m_drawing == barnview::Drawing::Elevations || m_drawing == barnview::Drawing::WallFraming;
    const int i = sel.index;
    switch (sel.part) {
    case Part::Opening: {
        if (i < 0 || i >= int(b.openings.size()))
            return;
        const Opening o = b.openings[size_t(i)];
        const double wl = wallLength(b, o.wall);
        auto setOffset = [ws, i](double v) {
            ws->change(QObject::tr("Move opening"), [&](PoleBarn &x) {
                Opening &q = x.openings[size_t(i)];
                q.offset = std::clamp(v, 0.0, std::max(0.0, wallLength(x, q.wall) - q.width));
            });
        };
        auto setRight = [ws, i](double v) {
            ws->change(QObject::tr("Move opening"), [&](PoleBarn &x) {
                Opening &q = x.openings[size_t(i)];
                const double wl2 = wallLength(x, q.wall);
                q.offset = std::clamp(wl2 - q.width - v, 0.0, std::max(0.0, wl2 - q.width));
            });
        };
        auto setWidth = [ws, i](double v) {
            ws->change(QObject::tr("Resize opening"), [&](PoleBarn &x) {
                Opening &q = x.openings[size_t(i)];
                q.width = std::clamp(v, inches(12), wallLength(x, q.wall) - q.offset);
            });
        };
        if (plan) {
            const Vec2 c0 = wallPoint(b, o.wall, 0), a = wallPoint(b, o.wall, o.offset), z = wallPoint(b, o.wall, o.offset + o.width),
                       c1 = wallPoint(b, o.wall, wl);
            const double k = feet(2.2);
            add(qp(c0), qp(a), outside(o.wall, c0, a, k), o.offset, {}, setOffset);
            add(qp(a), qp(z), outside(o.wall, a, z, k), o.width, {}, setWidth);
            add(qp(z), qp(c1), outside(o.wall, z, c1, k), wl - o.offset - o.width, {}, setRight);
        } else if (elev) {
            const QPointF org = barnview::wallOrigin(m_drawing, b, o.wall);
            const double bottom = o.kind == OpeningKind::Window ? o.sill : 0;
            auto P = [&](double u, double v) { return org + QPointF(u, v); };
            add(P(0, 0), P(o.offset, 0), -feet(1.5), o.offset, {}, setOffset);
            add(P(o.offset, bottom + o.height), P(o.offset + o.width, bottom + o.height), feet(1.2), o.width, {}, setWidth);
            add(P(o.offset + o.width, bottom), P(o.offset + o.width, bottom + o.height), -feet(1.2), o.height, {}, [ws, i](double v) {
                ws->change(QObject::tr("Resize opening"), [&](PoleBarn &x) {
                    Opening &q = x.openings[size_t(i)];
                    q.height = std::clamp(v, inches(12), std::max(inches(12), x.eaveHeight - (q.kind == OpeningKind::Window ? q.sill : 0)));
                });
            });
            if (o.kind == OpeningKind::Window)
                add(P(o.offset, 0), P(o.offset, o.sill), feet(1.2), o.sill, {}, [ws, i](double v) {
                    ws->change(QObject::tr("Change sill height"), [&](PoleBarn &x) {
                        Opening &q = x.openings[size_t(i)];
                        q.sill = std::clamp(v, 0.0, std::max(0.0, x.eaveHeight - q.height));
                    });
                });
        }
        return;
    }
    case Part::AddOn: {
        const auto gs = addOnGeometry(b);
        if (!plan || i < 0 || i >= int(gs.size()))
            return;
        const AddOnGeometry &g = gs[size_t(i)];
        const Vec2 dir = (g.b - g.a).normalized();
        auto Q = [&](double u, double d) { return qp(g.a + dir * u + g.out * d); };
        const Vec2 n = dir.perpendicular();
        const double side = dot(n, g.out) > 0 ? 1 : -1;  // left of `dir` is outward
        add(Q(g.length, 0), Q(g.length, g.depth), -side * feet(1.8), g.depth, {}, [ws, i](double v) {
            ws->change(QObject::tr("Change add-on depth"), [&](PoleBarn &x) { x.addOns[size_t(i)].depth = v; });
        });
        if (g.kind == AddOnKind::LeanTo) {
            const double from = g.from, length = g.length;
            add(Q(0, g.depth), Q(g.length, g.depth), side * feet(1.8), g.length, {}, [ws, i, from](double v) {
                ws->change(QObject::tr("Change lean-to length"), [&](PoleBarn &x) {
                    AddOn &a = x.addOns[size_t(i)];
                    const double wl = wallLength(x, a.wall);
                    a.from = from;
                    a.to = std::clamp(from + v, from + feet(2), wl);
                    if (a.from < 1 && a.to > wl - 1)
                        a.from = a.to = 0;
                });
            });
            const Vec2 c0 = wallPoint(b, g.wall, 0);
            if (g.from > 1)
                add(qp(c0), qp(g.a), outside(g.wall, c0, g.a, -feet(1.2)), g.from, {}, [ws, i, length](double v) {
                    ws->change(QObject::tr("Move lean-to"), [&](PoleBarn &x) {
                        AddOn &a = x.addOns[size_t(i)];
                        const double wl = wallLength(x, a.wall);
                        a.from = std::clamp(v, 0.0, std::max(0.0, wl - length));
                        a.to = a.from + length;
                    });
                });
        }
        return;
    }
    case Part::Partition: {
        if (!plan || i < 0 || i >= int(b.partitions.size()))
            return;
        const Partition q = b.partitions[size_t(i)];
        const double Lq = distance(q.a, q.b);
        add(qp(q.a), qp(q.b), feet(1.5), Lq, {}, [ws, i](double v) {
            ws->change(QObject::tr("Change inside wall length"), [&](PoleBarn &x) {
                Partition &p = x.partitions[size_t(i)];
                const Vec2 d = (p.b - p.a).normalized();
                p.b = p.a + d * std::max(v, inches(12));
            });
        });
        auto shift = [ws, i](Vec2 by) {
            ws->change(QObject::tr("Move inside wall"), [&](PoleBarn &x) {
                Partition &p = x.partitions[size_t(i)];
                p.a = p.a + by;
                p.b = p.b + by;
            });
        };
        const bool horiz = std::abs(q.a.y - q.b.y) < 1, vert = std::abs(q.a.x - q.b.x) < 1;
        if (horiz) {
            const double y = q.a.y, xm = (q.a.x + q.b.x) / 2, x0 = std::min(q.a.x, q.b.x), x1 = std::max(q.a.x, q.b.x);
            add({xm, 0}, {xm, y}, feet(0.01), y, {}, [shift, y](double v) { shift({0, v - y}); });
            add({xm, y}, {xm, W}, feet(0.01), W - y, {}, [shift, y, W](double v) { shift({0, W - v - y}); });
            if (x0 > 1)
                add({0, y}, {x0, y}, -feet(1.2), x0, {}, [shift, x0](double v) { shift({v - x0, 0}); });
            if (x1 < L - 1)
                add({x1, y}, {L, y}, -feet(1.2), L - x1, {}, [shift, x1, L](double v) { shift({L - v - x1, 0}); });
        } else if (vert) {
            const double x = q.a.x, ym = (q.a.y + q.b.y) / 2, y0 = std::min(q.a.y, q.b.y), y1 = std::max(q.a.y, q.b.y);
            add({0, ym}, {x, ym}, feet(0.01), x, {}, [shift, x](double v) { shift({v - x, 0}); });
            add({x, ym}, {L, ym}, feet(0.01), L - x, {}, [shift, x, L](double v) { shift({L - v - x, 0}); });
            if (y0 > 1)
                add({x, 0}, {x, y0}, feet(1.2), y0, {}, [shift, y0](double v) { shift({0, v - y0}); });
            if (y1 < W - 1)
                add({x, y1}, {x, W}, feet(1.2), W - y1, {}, [shift, y1, W](double v) { shift({0, W - v - y1}); });
        }
        return;
    }
    case Part::Wall:
    case Part::Eave:
    case Part::Ridge:
    case Part::Wainscot: {
        const Wall w = Wall(std::clamp(i, 0, 3));
        if (plan && sel.part == Part::Wall) {
            // Width across the selected wall's movement, length along it.
            const Wall across = w, along = isEndwall(w) ? Wall::Back : Wall::Right;
            auto resize = [ws](Wall moved) {
                return [ws, moved](double v) {
                    ws->change(isEndwall(moved) ? QObject::tr("Change building length") : QObject::tr("Change building width"),
                               [&](PoleBarn &x) { resizeBarn(x, moved, std::max(v, feet(8))); });
                };
            };
            // Inside the building, clear of its notes in the middle.
            const double x = w == Wall::Right ? L * 0.82 : L * 0.18, y = w == Wall::Back ? W * 0.8 : W * 0.2;
            if (isEndwall(w)) {
                add({0, y}, {L, y}, feet(0.01), L, {}, resize(across));
                add({x, 0}, {x, W}, feet(0.01), W, {}, resize(along));
            } else {
                add({x, 0}, {x, W}, feet(0.01), W, {}, resize(across));
                add({0, y}, {L, y}, feet(0.01), L, {}, resize(along));
            }
            return;
        }
        if (!elev)
            return;
        const QPointF org = barnview::wallOrigin(m_drawing, b, w);
        const double wl = wallLength(b, w);
        add(org + QPointF(0, 0), org + QPointF(0, b.eaveHeight), feet(2.5), b.eaveHeight, {}, [ws](double v) {
            ws->change(QObject::tr("Change eave height"), [&](PoleBarn &x) { x.eaveHeight = std::max(v, feet(6)); });
        });
        if (isEndwall(w))
            add(org + QPointF(wl / 2, 0), org + QPointF(wl / 2, wallTop(b, w, wl / 2)), feet(0.01), wallTop(b, w, wl / 2), {}, {});
        if (b.wainscotHeight > 0)
            add(org + QPointF(wl, 0), org + QPointF(wl, b.wainscotHeight), -feet(2.5), b.wainscotHeight, {}, [ws](double v) {
                ws->change(QObject::tr("Change wainscot height"), [&](PoleBarn &x) { x.wainscotHeight = std::clamp(v, 0.0, x.eaveHeight); });
            });
        return;
    }
    case Part::Roof: {
        if (!plan && m_drawing != barnview::Drawing::RoofFraming)
            return;
        add({L * 0.3, 0}, {L * 0.3, -b.eaveOverhang}, feet(0.01), b.eaveOverhang, {}, [ws](double v) {
            ws->change(QObject::tr("Change eave overhang"), [&](PoleBarn &x) { x.eaveOverhang = std::clamp(v, 0.0, feet(4)); });
        });
        const double porch = roofRunLeft(b) - b.gableOverhang;
        if (porch < 1)
            add({0, W * 0.3}, {-b.gableOverhang, W * 0.3}, feet(0.01), b.gableOverhang, {}, [ws](double v) {
                ws->change(QObject::tr("Change gable overhang"), [&](PoleBarn &x) { x.gableOverhang = std::clamp(v, 0.0, feet(4)); });
            });
        else
            add({L, W * 0.3}, {L + b.gableOverhang, W * 0.3}, feet(0.01), b.gableOverhang, {}, [ws](double v) {
                ws->change(QObject::tr("Change gable overhang"), [&](PoleBarn &x) { x.gableOverhang = std::clamp(v, 0.0, feet(4)); });
            });
        return;
    }
    case Part::Truss: {
        if (m_drawing != barnview::Drawing::RoofFraming)
            return;
        const BarnLayout l = hewn::barn::layout(b);
        if (l.trusses.size() < 3)
            return;
        add({l.trusses[1], W * 0.35}, {l.trusses[2], W * 0.35}, feet(0.01), l.trussSpacing, {}, [ws](double v) {
            ws->change(QObject::tr("Change truss spacing"), [&](PoleBarn &x) {
                if (x.bearing == TrussBearing::AtPosts)
                    x.baySpacing = std::max(v, feet(2));
                else
                    x.trussSpacing = std::max(v, feet(1));
            });
        });
        return;
    }
    default: return;
    }
}

// ---------------------------------------------------------------- Mouse

void BarnCanvas::wheelEvent(QWheelEvent *e)
{
    const double f = std::pow(1.0015, e->angleDelta().y());
    const QPointF c = QRectF(rect()).center();
    const QPointF at = e->position();
    const QPointF model = (at - c - m_pan) / m_zoom;
    m_zoom = std::clamp(m_zoom * f, 0.2, 40.0);
    m_pan = at - c - model * m_zoom;
    update();
}

Vec2 BarnCanvas::snapPartitionPoint(Vec2 p, const Vec2 *from, int skip) const
{
    const PoleBarn &b = m_ws->barn();
    const double reach = std::max(inches(9), tolerance() * 1.5);
    for (int i = 0; i < int(b.partitions.size()); ++i) {
        if (i == skip)
            continue;
        for (Vec2 e : {b.partitions[size_t(i)].a, b.partitions[size_t(i)].b})
            if (distance(p, e) <= reach)
                return e;
    }
    if (from) {
        const double dx = std::abs(p.x - from->x), dy = std::abs(p.y - from->y);
        if (dx < dy * 0.09)
            p.x = from->x;
        else if (dy < dx * 0.09)
            p.y = from->y;
    }
    const double grid = inches(6);
    if (!from || p.x != from->x)
        p.x = snapTo(p.x, grid);
    if (!from || p.y != from->y)
        p.y = snapTo(p.y, grid);
    if (p.x < reach) p.x = 0;
    if (p.y < reach) p.y = 0;
    if (p.x > b.length - reach) p.x = b.length;
    if (p.y > b.width - reach) p.y = b.width;
    p.x = std::clamp(p.x, 0.0, b.length);
    p.y = std::clamp(p.y, 0.0, b.width);
    return p;
}

void BarnCanvas::finishPartition(Vec2 end)
{
    if (!m_partStart || distance(*m_partStart, end) < inches(12))
        return;
    Partition q;
    q.a = *m_partStart;
    q.b = end;
    q.height = std::min(feet(8), m_ws->barn().eaveHeight);
    m_ws->change(tr("Add inside wall"), [q](PoleBarn &b) { b.partitions.push_back(q); });
    m_partStart = end;  // keep going from here
    m_typed.clear();
    update();
}

void BarnCanvas::mousePressEvent(QMouseEvent *e)
{
    m_last = e->position();
    m_press = e->position();
    if (m_dimEdit) {
        m_dimEdit->deleteLater();
        m_dimEdit = nullptr;
    }
    if (e->button() != Qt::LeftButton || !barnview::isEditable(m_drawing)) {
        m_panning = true;
        return;
    }
    for (size_t i = 0; i < m_dimLabels.size() && i < m_dims.size(); ++i)
        if (m_dims[i].set && m_dimLabels[i].contains(e->position())) {
            editDimension(int(i));
            return;
        }
    const QPointF model = toModel(e->position());
    const Vec2 mp{model.x(), model.y()};
    const PoleBarn &b = m_ws->barn();
    const bool plan = m_drawing == barnview::Drawing::Plan;
    switch (m_ws->tool()) {
    case BarnTool::Partition:
        if (!plan)
            break;
        if (!m_partStart) {
            m_partStart = snapPartitionPoint(mp, nullptr, -1);
            m_cursor = *m_partStart;
        } else {
            const Vec2 start = *m_partStart;
            finishPartition(snapPartitionPoint(mp, &start, -1));
        }
        update();
        return;
    case BarnTool::LeanTo:
    case BarnTool::Porch: {
        if (!plan)
            break;
        const barnview::WallSpot spot = barnview::wallSpotAt(m_drawing, b, model);
        if (!spot.valid || spot.distance > feet(8))
            return;
        AddOn a;
        a.wall = spot.wall;
        if (m_ws->tool() == BarnTool::Porch) {
            a.kind = AddOnKind::GablePorch;
            if (!isEndwall(a.wall))
                a.wall = mp.x < b.length / 2 ? Wall::Left : Wall::Right;
            a.depth = std::max(feet(4), std::round(b.baySpacing / feet(1)) * feet(1));
        } else {
            a.depth = isEndwall(a.wall) ? std::min(feet(12), b.length / 2) : feet(12);
        }
        m_ws->change(a.kind == AddOnKind::LeanTo ? tr("Add lean-to") : tr("Add gable porch"), [a](PoleBarn &x) { x.addOns.push_back(a); });
        m_ws->setTool(BarnTool::Select);
        m_ws->setSelection({Part::AddOn, int(m_ws->barn().addOns.size()) - 1});
        return;
    }
    default: break;
    }
    if (auto o = placing(e->position())) {
        const Opening add = *o;
        m_ws->change(tr("Add %1").arg(openingKindName(add.kind).toLower()), [add](PoleBarn &x) { x.openings.push_back(add); });
        m_ws->select(int(m_ws->barn().openings.size()) - 1);
        m_preview.reset();
        return;
    }
    if (m_ws->tool() != BarnTool::Select && isOpeningTool(m_ws->tool()))
        return;
    const barnview::PartHit hit = barnview::partAt(m_drawing, b, model, tolerance());
    if (hit.part == Part::None) {
        m_ws->setSelection({});
        m_panning = true;
        return;
    }
    m_ws->setSelection({hit.part, hit.index});
    m_hit = hit;
    m_before = m_ws->barn();
    m_pressModel = mp;
    m_dragging = false;
    if (hit.part == Part::Opening) {
        const Opening &o = m_before.openings[size_t(hit.index)];
        const barnview::WallSpot spot = barnview::wallSpotAt(m_drawing, m_before, model);
        m_grabOffset = spot.along - o.offset;
        m_grabHeight = spot.height - o.sill;
    }
}

void BarnCanvas::drag(QPointF pos, Qt::KeyboardModifiers mods)
{
    const QPointF model = toModel(pos);
    const Vec2 mp{model.x(), model.y()};
    const Vec2 delta = mp - m_pressModel;
    PoleBarn next = m_before;
    const PoleBarn &b0 = m_before;
    const bool fine = mods & Qt::ShiftModifier;  // Shift: inch steps instead of the usual ones
    const int i = m_hit.index;
    switch (m_hit.part) {
    case Part::Opening: {
        const barnview::WallSpot spot = barnview::wallSpotAt(m_drawing, b0, model);
        if (!spot.valid)
            return;
        Opening &o = next.openings[size_t(i)];
        const Opening &was = b0.openings[size_t(i)];
        const double minW = inches(12);
        switch (m_hit.grip) {
        case Grip::Body: {
            if (m_drawing == barnview::Drawing::Plan && spot.distance > feet(6))
                return;
            o.wall = spot.wall;
            const double wl = wallLength(next, o.wall);
            o.width = std::min(o.width, wl);
            o.offset = snapToBay(next, o, snapInch(std::clamp(spot.along - (spot.wall == was.wall ? m_grabOffset : o.width / 2), 0.0, wl - o.width)));
            if (o.kind == OpeningKind::Window && m_drawing != barnview::Drawing::Plan)
                o.sill = snapInch(std::clamp(spot.height - m_grabHeight, 0.0, std::max(0.0, next.eaveHeight - o.height)));
            m_dragInfo = tr("%1 from the left corner of the %2").arg(len(o.offset), wallName(o.wall).toLower());
            break;
        }
        case Grip::Left: {
            if (spot.wall != o.wall)
                break;
            const double right = o.offset + o.width;
            o.offset = snapInch(std::clamp(spot.along, 0.0, right - minW));
            o.width = right - o.offset;
            m_dragInfo = tr("Width %1 (%2)").arg(len(o.width), hewn::sizeName(o.width, o.height, hewn::usesSizeCode(sizeFamily(o.kind))));
            break;
        }
        case Grip::Right:
            if (spot.wall != o.wall)
                break;
            o.width = snapInch(std::clamp(spot.along - o.offset, minW, wallLength(next, o.wall) - o.offset));
            m_dragInfo = tr("Width %1 (%2)").arg(len(o.width), hewn::sizeName(o.width, o.height, hewn::usesSizeCode(sizeFamily(o.kind))));
            break;
        case Grip::Outer: {
            const double bottom = o.kind == OpeningKind::Window ? o.sill : 0;
            o.height = snapInch(std::clamp(spot.height - bottom, minW, std::max(minW, next.eaveHeight - bottom)));
            m_dragInfo = tr("Height %1 (%2)").arg(len(o.height), hewn::sizeName(o.width, o.height, hewn::usesSizeCode(sizeFamily(o.kind))));
            break;
        }
        default: break;
        }
        break;
    }
    case Part::AddOn: {
        const auto gs = addOnGeometry(b0);
        if (i < 0 || i >= int(gs.size()))
            return;
        const AddOnGeometry &g = gs[size_t(i)];
        AddOn &a = next.addOns[size_t(i)];
        const Vec2 dir = (g.b - g.a).normalized();
        const double wl = wallLength(b0, g.wall);
        const double step = fine ? inches(1) : inches(6);
        switch (m_hit.grip) {
        case Grip::Outer:
            a.depth = std::clamp(snapTo(dot(mp - g.a, g.out), step), feet(2), feet(40));
            m_dragInfo = tr("Depth %1").arg(len(a.depth));
            break;
        case Grip::Left:
        case Grip::Right: {
            const double u = std::clamp(snapTo(dot(mp - wallPoint(b0, g.wall, 0), dir), step), 0.0, wl);
            a.from = g.from;
            a.to = g.to;
            if (m_hit.grip == Grip::Left)
                a.from = std::min(u, g.to - feet(4));
            else
                a.to = std::max(u, g.from + feet(4));
            a.from = std::max(0.0, a.from);
            a.to = std::min(wl, a.to);
            m_dragInfo = tr("Lean-to %1 long, %2 from the corner").arg(len(a.to - a.from), len(a.from));
            if (a.from < 1 && a.to > wl - 1)
                a.from = a.to = 0;
            break;
        }
        case Grip::Body: {
            // Onto another wall when the mouse is nearer it; else slide along this one.
            const barnview::WallSpot spot = barnview::wallSpotAt(barnview::Drawing::Plan, b0, model);
            const Vec2 out = g.out;
            const bool beyond = dot(mp - g.a, out) > -feet(1);
            if (spot.valid && spot.wall != g.wall && !beyond) {
                if (a.kind == AddOnKind::GablePorch && !isEndwall(spot.wall))
                    break;
                a.wall = spot.wall;
                a.from = a.to = 0;
                m_dragInfo = tr("Onto the %1").arg(wallName(a.wall).toLower());
                break;
            }
            if (a.kind == AddOnKind::GablePorch || g.length > wl - 1)
                break;
            const double move = snapTo(dot(delta, dir), step);
            a.from = std::clamp(g.from + move, 0.0, wl - g.length);
            a.to = a.from + g.length;
            m_dragInfo = tr("%1 from the corner").arg(len(a.from));
            break;
        }
        default: break;
        }
        break;
    }
    case Part::Partition: {
        Partition &q = next.partitions[size_t(i)];
        const Partition &was = b0.partitions[size_t(i)];
        if (m_hit.grip == Grip::EndA)
            q.a = snapPartitionPoint(mp, &was.b, i);
        else if (m_hit.grip == Grip::EndB)
            q.b = snapPartitionPoint(mp, &was.a, i);
        else {
            Vec2 d{snapTo(delta.x, fine ? inches(1) : inches(6)), snapTo(delta.y, fine ? inches(1) : inches(6))};
            const double x0 = std::min(was.a.x, was.b.x), x1 = std::max(was.a.x, was.b.x);
            const double y0 = std::min(was.a.y, was.b.y), y1 = std::max(was.a.y, was.b.y);
            d.x = std::clamp(d.x, -x0, b0.length - x1);
            d.y = std::clamp(d.y, -y0, b0.width - y1);
            q.a = was.a + d;
            q.b = was.b + d;
        }
        m_dragInfo = tr("Inside wall %1 long").arg(len(distance(q.a, q.b)));
        break;
    }
    case Part::Wall: {
        if (m_drawing != barnview::Drawing::Plan)
            return;
        const Wall w = Wall(i);
        double size = 0;
        switch (w) {
        case Wall::Front: size = b0.width - mp.y; break;
        case Wall::Back: size = mp.y; break;
        case Wall::Left: size = b0.length - mp.x; break;
        case Wall::Right: size = mp.x; break;
        }
        size = std::clamp(snapTo(size, fine ? inches(1) : feet(1)), feet(8), feet(300));
        resizeBarn(next, w, size);
        m_dragInfo = tr("%1 x %2 building").arg(len(next.width), len(next.length));
        break;
    }
    case Part::Roof: {
        if (m_hit.grip != Grip::Outer)
            return;
        const Wall w = Wall(i);
        double out = 0;
        switch (w) {
        case Wall::Front: out = -mp.y; break;
        case Wall::Back: out = mp.y - b0.width; break;
        case Wall::Left: out = -mp.x - (roofRunLeft(b0) - b0.gableOverhang); break;
        case Wall::Right: out = mp.x - b0.length - (roofRunRight(b0) - b0.gableOverhang); break;
        }
        out = std::clamp(snapTo(out, fine ? inches(0.5) : inches(1)), 0.0, feet(4));
        if (isEndwall(w)) {
            next.gableOverhang = out;
            m_dragInfo = tr("Gable overhang %1").arg(len(out));
        } else {
            next.eaveOverhang = out;
            m_dragInfo = tr("Eave overhang %1").arg(len(out));
        }
        break;
    }
    case Part::Post:
    case Part::Truss: {
        const BarnLayout l = hewn::barn::layout(b0);
        double k = 0, spacing = 0;
        if (m_hit.part == Part::Post) {
            const Post &p = l.posts[size_t(i)];
            spacing = l.sidewallPostSpacing;
            k = std::round(p.center.x / spacing);
        } else {
            spacing = l.trussSpacing;
            k = std::round(l.trusses[size_t(i)] / spacing);
        }
        if (k < 1)
            return;
        const double target = std::max(mp.x, feet(1)) / k;
        const int n = std::max(1, int(std::round(b0.length / target)));
        const double s = b0.length / n;
        const bool bays = m_hit.part == Part::Post || b0.bearing == TrussBearing::AtPosts;
        if (bays) {
            next.baySpacing = std::max(s, feet(2));
            m_dragInfo = tr("%n bay(s) at %1", nullptr, n).arg(len(s));
        } else {
            next.trussSpacing = std::max(s, feet(1));
            m_dragInfo = tr("Trusses at %1 o.c.").arg(len(s));
        }
        break;
    }
    case Part::Purlin: {
        const double cosT = std::cos(std::atan(b0.pitch / 12.0));
        const double y = mp.y < b0.width / 2 ? mp.y : b0.width - mp.y;
        const double off = y + b0.eaveOverhang - inches(1);
        next.purlinSpacing = std::clamp(snapTo(off / (i * cosT), inches(1)), inches(12), inches(48));
        m_dragInfo = tr("Purlins at %1 o.c.").arg(units::formatInches(next.purlinSpacing));
        break;
    }
    case Part::Girt: {
        const barnview::PartHit now = m_hit;
        // The row's height above the slab under the mouse, on the wall it was grabbed on.
        const barnview::WallSpot spot = barnview::wallSpotAt(m_drawing, b0, model);
        if (!spot.valid)
            return;
        const double base = now.height - b0.girtSpacing;  // the first row sits one spacing above this
        next.girtSpacing = std::clamp(snapTo((spot.height - base) / (i + 1), inches(1)), inches(12), inches(48));
        m_dragInfo = tr("Girts at %1 o.c.").arg(units::formatInches(next.girtSpacing));
        break;
    }
    case Part::Eave: {
        const barnview::WallSpot spot = barnview::wallSpotAt(m_drawing, b0, model);
        if (!spot.valid)
            return;
        next.eaveHeight = std::clamp(snapTo(spot.height, fine ? inches(1) : inches(6)), feet(6), feet(30));
        m_dragInfo = tr("Eave height %1").arg(len(next.eaveHeight));
        break;
    }
    case Part::Ridge: {
        const barnview::WallSpot spot = barnview::wallSpotAt(m_drawing, b0, model);
        if (!spot.valid)
            return;
        const double rise = spot.height - b0.eaveHeight;
        next.pitch = std::clamp(std::round(rise / (b0.width / 2) * 12 * (fine ? 4 : 2)) / (fine ? 4 : 2), 1.0, 12.0);
        m_dragInfo = tr("Roof pitch %1 in 12").arg(next.pitch, 0, 'g', 3);
        break;
    }
    case Part::Wainscot: {
        const barnview::WallSpot spot = barnview::wallSpotAt(m_drawing, b0, model);
        if (!spot.valid)
            return;
        next.wainscotHeight = std::clamp(snapTo(spot.height, fine ? inches(1) : inches(3)), inches(12), b0.eaveHeight - feet(1));
        m_dragInfo = tr("Wainscot %1").arg(len(next.wainscotHeight));
        break;
    }
    default: return;
    }
    m_ws->preview(next);
}

void BarnCanvas::mouseMoveEvent(QMouseEvent *e)
{
    if (m_panning) {
        m_pan += e->position() - m_last;
        m_last = e->position();
        update();
        return;
    }
    if (m_hit.part != Part::None && (e->buttons() & Qt::LeftButton)) {
        if (!m_dragging && (e->position() - m_press).manhattanLength() > 3) {
            m_dragging = true;
            if (m_quick)
                m_quick->hide();
        }
        if (m_dragging)
            drag(e->position(), e->modifiers());
        return;
    }
    const QPointF model = toModel(e->position());
    if (m_ws->tool() == BarnTool::Partition && m_drawing == barnview::Drawing::Plan) {
        const Vec2 mp{model.x(), model.y()};
        const Vec2 start = m_partStart.value_or(mp);
        m_cursor = snapPartitionPoint(mp, m_partStart ? &start : nullptr, -1);
        setCursor(Qt::CrossCursor);
        update();
        return;
    }
    // Hover: a preview of what a click would place, or a cursor that says what a drag does.
    const auto pv = placing(e->position());
    if (pv.has_value() != m_preview.has_value() || (pv && (pv->offset != m_preview->offset || pv->wall != m_preview->wall || pv->sill != m_preview->sill))) {
        m_preview = pv;
        update();
    }
    for (size_t i = 0; i < m_dimLabels.size() && i < m_dims.size(); ++i)
        if (m_dims[i].set && m_dimLabels[i].contains(e->position())) {
            setCursor(Qt::IBeamCursor);
            setToolTip(tr("Click to type a new size"));
            return;
        }
    setToolTip(QString());
    if (m_ws->tool() != BarnTool::Select) {
        setCursor(Qt::CrossCursor);
        return;
    }
    if (!barnview::isEditable(m_drawing)) {
        setCursor(Qt::ArrowCursor);
        return;
    }
    const barnview::PartHit hit = barnview::partAt(m_drawing, m_ws->barn(), model, tolerance());
    const bool plan = m_drawing == barnview::Drawing::Plan;
    Qt::CursorShape shape = Qt::ArrowCursor;
    auto across = [&](Wall w) { return isEndwall(w) ? Qt::SizeHorCursor : Qt::SizeVerCursor; };   // moving out from the wall
    auto along = [&](Wall w) { return isEndwall(w) ? Qt::SizeVerCursor : Qt::SizeHorCursor; };    // moving along the wall
    switch (hit.part) {
    case Part::Opening: {
        const Wall w = m_ws->barn().openings[size_t(hit.index)].wall;
        shape = hit.grip == Grip::Left || hit.grip == Grip::Right ? (plan ? along(w) : Qt::SizeHorCursor)
                : hit.grip == Grip::Outer                         ? Qt::SizeVerCursor
                                                                  : Qt::SizeAllCursor;
        break;
    }
    case Part::AddOn: {
        const Wall w = m_ws->barn().addOns[size_t(hit.index)].wall;
        shape = hit.grip == Grip::Outer ? across(w) : hit.grip == Grip::Left || hit.grip == Grip::Right ? along(w) : Qt::SizeAllCursor;
        break;
    }
    case Part::Partition: shape = hit.grip == Grip::Body ? Qt::SizeAllCursor : Qt::CrossCursor; break;
    case Part::Wall: shape = plan ? across(Wall(hit.index)) : Qt::PointingHandCursor; break;
    case Part::Roof: shape = hit.grip == Grip::Outer ? across(Wall(hit.index)) : Qt::PointingHandCursor; break;
    case Part::Post:
    case Part::Truss: shape = Qt::SizeHorCursor; break;
    case Part::Purlin:
    case Part::Girt:
    case Part::Eave:
    case Part::Ridge:
    case Part::Wainscot: shape = Qt::SizeVerCursor; break;
    case Part::None: break;
    }
    setCursor(shape);
}

void BarnCanvas::mouseReleaseEvent(QMouseEvent *)
{
    m_panning = false;
    if (m_dragging) {
        QString what;
        switch (m_hit.part) {
        case Part::Opening:
            what = (m_hit.grip == Grip::Body ? tr("Move %1") : tr("Resize %1")).arg(openingKindName(m_before.openings[size_t(m_hit.index)].kind).toLower());
            break;
        case Part::AddOn: what = m_hit.grip == Grip::Body ? tr("Move add-on") : tr("Resize add-on"); break;
        case Part::Partition: what = m_hit.grip == Grip::Body ? tr("Move inside wall") : tr("Resize inside wall"); break;
        case Part::Wall: what = tr("Resize building"); break;
        case Part::Roof: what = tr("Change overhang"); break;
        case Part::Post: what = tr("Change bay spacing"); break;
        case Part::Truss: what = tr("Change truss spacing"); break;
        case Part::Purlin: what = tr("Change purlin spacing"); break;
        case Part::Girt: what = tr("Change girt spacing"); break;
        case Part::Eave: what = tr("Change eave height"); break;
        case Part::Ridge: what = tr("Change roof pitch"); break;
        case Part::Wainscot: what = tr("Change wainscot height"); break;
        case Part::None: break;
        }
        m_dragging = false;
        m_dragInfo.clear();
        m_ws->commit(m_before, what);
    }
    m_hit = {};
    selectionChanged();
}

void BarnCanvas::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (m_ws->tool() == BarnTool::Partition) {
        m_partStart.reset();
        m_typed.clear();
        update();
        return;
    }
    if (barnview::partAt(m_drawing, m_ws->barn(), toModel(e->position()), tolerance()).part == Part::None)
        resetView();
}

void BarnCanvas::keyPressEvent(QKeyEvent *e)
{
    if (m_partStart) {
        const QString t = e->text();
        if (e->key() == Qt::Key_Escape) {
            m_partStart.reset();
            m_typed.clear();
            update();
            return;
        }
        if (e->key() == Qt::Key_Backspace && !m_typed.isEmpty()) {
            m_typed.chop(1);
            update();
            return;
        }
        if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && !m_typed.isEmpty()) {
            if (const auto v = units::parseLength(m_typed); v && *v > inches(12)) {
                const Vec2 start = *m_partStart;
                Vec2 dir = (m_cursor - start).normalized();
                if (distance(m_cursor, start) < 1)
                    dir = {1, 0};
                const Vec2 end{std::clamp(start.x + dir.x * *v, 0.0, m_ws->barn().length), std::clamp(start.y + dir.y * *v, 0.0, m_ws->barn().width)};
                finishPartition(end);
            }
            m_typed.clear();
            update();
            return;
        }
        if (!t.isEmpty() && QStringLiteral("0123456789'\". /-mc").contains(t)) {
            m_typed += t;
            update();
            return;
        }
    }
    QWidget::keyPressEvent(e);
}

void BarnCanvas::leaveEvent(QEvent *)
{
    if (m_preview) {
        m_preview.reset();
        update();
    }
}

void BarnCanvas::resizeEvent(QResizeEvent *)
{
    update();
}

// ---------------------------------------------------------------- Typing a temporary dimension

void BarnCanvas::editDimension(int i)
{
    if (i < 0 || i >= int(m_dims.size()) || !m_dims[size_t(i)].set)
        return;
    if (m_dimEdit)
        m_dimEdit->deleteLater();
    const TempDim d = m_dims[size_t(i)];
    QRectF at = i < int(m_dimLabels.size()) ? m_dimLabels[size_t(i)] : QRectF(width() / 2.0, height() / 2.0, 60, 20);
    auto *edit = new QLineEdit(this);
    m_dimEdit = edit;
    edit->setObjectName(QStringLiteral("barnDimEdit"));
    edit->setText(len(d.value));
    edit->selectAll();
    edit->setAlignment(Qt::AlignCenter);
    edit->setFixedWidth(std::max(90, int(at.width()) + 30));
    edit->move(int(at.center().x() - edit->width() / 2.0), int(at.center().y() - edit->sizeHint().height() / 2.0));
    edit->show();
    edit->setFocus();
    auto set = d.set;
    connect(edit, &QLineEdit::returnPressed, this, [this, edit, set] {
        const auto v = units::parseLength(edit->text());
        if (m_dimEdit == edit)
            m_dimEdit = nullptr;
        edit->deleteLater();
        setFocus();
        if (v && *v >= 0)
            set(*v);
    });
    connect(edit, &QLineEdit::editingFinished, this, [this, edit] {
        if (m_dimEdit != edit)
            return;
        m_dimEdit = nullptr;
        edit->deleteLater();
    });
}

// ---------------------------------------------------------------- Quick tools

QRectF BarnCanvas::selectionBox() const
{
    const PoleBarn &b = m_ws->barn();
    const Selection sel = m_ws->selection();
    const bool plan = m_drawing == barnview::Drawing::Plan;
    const bool elev = m_drawing == barnview::Drawing::Elevations || m_drawing == barnview::Drawing::WallFraming;
    std::vector<QPointF> pts;
    const int i = sel.index;
    auto wallPts = [&](Wall w) {
        if (plan) {
            pts.push_back(qp(wallPoint(b, w, 0)));
            pts.push_back(qp(wallPoint(b, w, wallLength(b, w))));
        } else if (elev) {
            const QPointF o = barnview::wallOrigin(m_drawing, b, w);
            pts.push_back(o);
            pts.push_back(o + QPointF(wallLength(b, w), wallTop(b, w, wallLength(b, w) / 2)));
        }
    };
    switch (sel.part) {
    case Part::Opening: {
        if (i < 0 || i >= int(b.openings.size()))
            break;
        const Opening &o = b.openings[size_t(i)];
        if (plan) {
            const Vec2 in = inwardOf(o.wall);
            for (double u : {o.offset, o.offset + o.width})
                for (double d : {-feet(1), feet(1.2)})
                    pts.push_back(qp(wallPoint(b, o.wall, u) + in * d));
        } else if (elev) {
            const QPointF org = barnview::wallOrigin(m_drawing, b, o.wall);
            const double bottom = o.kind == OpeningKind::Window ? o.sill : 0;
            pts.push_back(org + QPointF(o.offset, bottom));
            pts.push_back(org + QPointF(o.offset + o.width, bottom + o.height));
        }
        break;
    }
    case Part::AddOn: {
        const auto gs = addOnGeometry(b);
        if (!plan || i < 0 || i >= int(gs.size()))
            break;
        const AddOnGeometry &g = gs[size_t(i)];
        pts = {qp(g.a), qp(g.b), qp(g.a + g.out * g.depth), qp(g.b + g.out * g.depth)};
        break;
    }
    case Part::Partition:
        if (plan && i >= 0 && i < int(b.partitions.size()))
            pts = {qp(b.partitions[size_t(i)].a), qp(b.partitions[size_t(i)].b)};
        break;
    case Part::Wall:
    case Part::Eave:
    case Part::Ridge:
    case Part::Wainscot:
    case Part::Girt:
        if (i >= 0 && i <= 3)
            wallPts(Wall(i));
        break;
    case Part::Roof:
    case Part::Purlin:
        if (plan || m_drawing == barnview::Drawing::RoofFraming)
            pts = {{-roofRunLeft(b), -b.eaveOverhang}, {b.length + roofRunRight(b), b.width + b.eaveOverhang}};
        break;
    case Part::Post: {
        const BarnLayout l = hewn::barn::layout(b);
        if (plan && i >= 0 && i < int(l.posts.size()))
            pts = {qp(l.posts[size_t(i)].center)};
        break;
    }
    case Part::Truss: {
        const BarnLayout l = hewn::barn::layout(b);
        if (m_drawing == barnview::Drawing::RoofFraming && i >= 0 && i < int(l.trusses.size()))
            pts = {{l.trusses[size_t(i)], -b.eaveOverhang}, {l.trusses[size_t(i)], b.width + b.eaveOverhang}};
        break;
    }
    case Part::None: break;
    }
    QRectF box;
    for (QPointF p : pts) {
        const QPointF w = toWidget(p);
        box = box.isNull() ? QRectF(w, QSizeF(1, 1)) : box.united(QRectF(w, QSizeF(1, 1)));
    }
    return box;
}

void BarnCanvas::selectionChanged()
{
    if (m_dimEdit) {
        m_dimEdit->deleteLater();
        m_dimEdit = nullptr;
    }
    delete m_quick;
    m_quick = nullptr;
    const Selection sel = m_ws->selection();
    if (sel.part == Part::None || !barnview::isEditable(m_drawing)) {
        update();
        return;
    }
    const std::vector<BarnAction> actions = m_ws->actionsFor(sel);
    if (actions.empty()) {
        update();
        return;
    }
    auto *frame = new QFrame(this);
    m_quick = frame;
    frame->installEventFilter(new KeySink(frame));
    frame->setObjectName(QStringLiteral("barnQuickTools"));
    const Theme &t = theme();
    frame->setStyleSheet(QStringLiteral("QFrame#barnQuickTools { background: %1; border: 1px solid %2; border-radius: 6px; }"
                                        "QToolButton { color: %3; border: none; padding: 3px 7px; border-radius: 4px; }"
                                        "QToolButton:hover { background: %2; color: %1; }"
                                        "QLabel { color: %4; padding-left: 4px; }")
                             .arg(t.paper.name(), t.selection.name(), t.ink.name(), t.mutedText.name()));
    // Each action is one piece (a label stays with its list); pieces wrap onto more rows when the bar is too wide.
    std::vector<QWidget *> pieces;
    for (const BarnAction &a : actions) {
        auto *piece = new QWidget(frame);
        auto *row = new QHBoxLayout(piece);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(3);
        pieces.push_back(piece);
        if (!a.choices.isEmpty()) {
            if (!a.text.isEmpty())
                row->addWidget(new QLabel(a.text, piece));
            auto *combo = new QComboBox(piece);
            combo->setObjectName(a.name);
            combo->setToolTip(a.tip);
            combo->setFocusPolicy(Qt::ClickFocus);
            for (int k = 0; k < a.choices.size(); ++k) {
                if (k < int(a.swatches.size()) && a.swatches[size_t(k)]) {
                    QPixmap px(14, 14);
                    px.fill(QColor(QRgb(0xff000000u | a.swatches[size_t(k)])));
                    combo->addItem(QIcon(px), a.choices[k]);
                } else {
                    combo->addItem(a.choices[k]);
                }
            }
            if (a.typed) {
                combo->setEditable(true);
                combo->setInsertPolicy(QComboBox::NoInsert);
                combo->setMinimumContentsLength(9);
            }
            combo->setCurrentIndex(a.current);
            if (a.current < 0 && a.typed)
                combo->setEditText(a.shown);
            else if (a.current < 0 && !a.shown.isEmpty()) {
                combo->insertItem(0, a.shown);
                combo->setCurrentIndex(0);
            }
            const int skew = a.current < 0 && !a.typed && !a.shown.isEmpty() ? 1 : 0;
            const auto choose = a.choose;
            connect(combo, &QComboBox::activated, this, [this, choose, skew](int k) {
                if (k - skew >= 0 && choose)
                    QMetaObject::invokeMethod(this, [choose, k, skew] { choose(k - skew); }, Qt::QueuedConnection);
            });
            if (a.typed) {
                const auto typed = a.typed;
                connect(combo->lineEdit(), &QLineEdit::returnPressed, this, [this, combo, typed] {
                    const QString text = combo->currentText();
                    QMetaObject::invokeMethod(this, [typed, text] { typed(text); }, Qt::QueuedConnection);
                });
            }
            row->addWidget(combo);
            continue;
        }
        auto *b = new QToolButton(piece);
        b->setObjectName(a.name);
        b->setText(a.text);
        b->setToolTip(a.tip);
        b->setFocusPolicy(Qt::NoFocus);
        const auto run = a.run;
        // Later, so the bar can be rebuilt (and this button deleted) by the change it makes.
        connect(b, &QToolButton::clicked, this, [this, run] { QMetaObject::invokeMethod(this, run, Qt::QueuedConnection); });
        row->addWidget(b);
    }
    auto *rows = new QVBoxLayout(frame);
    rows->setContentsMargins(3, 3, 3, 3);
    rows->setSpacing(3);
    const int maxWidth = std::max(240, width() - 40);
    QHBoxLayout *line = nullptr;
    int used = 0;
    for (QWidget *piece : pieces) {
        const int w = piece->sizeHint().width() + 6;
        if (!line || used + w > maxWidth) {
            line = new QHBoxLayout;
            line->setSpacing(6);
            rows->addLayout(line);
            used = 0;
        }
        line->addWidget(piece);
        used += w;
    }
    for (int k = 0; k < rows->count(); ++k)
        if (auto *l = qobject_cast<QHBoxLayout *>(rows->itemAt(k)->layout()))
            l->addStretch(1);
    frame->adjustSize();
    frame->hide();
    update();
}

void BarnCanvas::placeQuickTools()
{
    if (!m_quick)
        return;
    if (m_dragging) {
        m_quick->hide();
        return;
    }
    const QRectF boxF = selectionBox();
    if (boxF.isNull()) {
        m_quick->hide();
        return;
    }
    const QRect r = boxF.toAlignedRect();
    const QSize s = m_quick->size();
    const int gap = 14;
    const QPoint above{r.center().x() - s.width() / 2, r.top() - s.height() - gap}, below{r.center().x() - s.width() / 2, r.bottom() + gap},
        left{r.left() - s.width() - gap, r.center().y() - s.height() / 2}, right{r.right() + gap, r.center().y() - s.height() / 2};
    std::vector<QPoint> tries{above, below, left, right};
    // On the plan, outside the wall what is selected is on, where it covers the least.
    const PoleBarn &b = m_ws->barn();
    const Selection sel = m_ws->selection();
    std::optional<Wall> wall;
    if (sel.part == Part::Opening && sel.index >= 0 && sel.index < int(b.openings.size()))
        wall = b.openings[size_t(sel.index)].wall;
    else if (sel.part == Part::AddOn && sel.index >= 0 && sel.index < int(b.addOns.size()))
        wall = b.addOns[size_t(sel.index)].wall;
    else if (sel.part == Part::Wall)
        wall = Wall(sel.index);
    if (wall && m_drawing == barnview::Drawing::Plan) {
        switch (*wall) {
        case Wall::Front: tries = {below, left, right, above}; break;
        case Wall::Back: tries = {above, left, right, below}; break;
        case Wall::Left: tries = {left, above, below, right}; break;
        case Wall::Right: tries = {right, above, below, left}; break;
        }
    }
    tries.push_back({above.x(), above.y() - 36});
    tries.push_back({below.x(), below.y() + 36});
    auto clampIn = [&](QPoint p) {
        return QPoint(std::clamp(p.x(), 4, std::max(4, width() - s.width() - 4)), std::clamp(p.y(), 4, std::max(4, height() - s.height() - 28)));
    };
    QPoint best = clampIn(tries[0]);
    for (const QPoint &t : tries) {
        const QPoint c = clampIn(t);
        const QRect at(c, s);
        if (c == t && std::none_of(m_dimLabels.begin(), m_dimLabels.end(), [&](const QRectF &g) { return g.toAlignedRect().intersects(at); })) {
            best = c;
            break;
        }
    }
    if (m_quick->pos() != best)
        m_quick->move(best);
    if (!m_quick->isVisible())
        m_quick->show();
}
