// PlanView's plan helpers: the bump-out tool (click a wall, pull it out) and
// fixtures that make their plumbing wall 2x6 as they are placed. The model work
// is in core/planassist.
#include "planview.h"

#include "commands.h"
#include "document.h"
#include "fixtures.h"
#include "planassist.h"
#include "planscene.h"
#include "theme.h"

#include <QGraphicsPathItem>
#include <QRegularExpression>

using namespace hewn;

namespace {
QPolygonF scenePoly(const Polygon &pts)
{
    QPolygonF q;
    for (Vec2 v : pts)
        q << toScene(v);
    return q;
}

QPen bumpPen()
{
    QPen pen(theme().selection, 2.0, Qt::DashLine);
    pen.setCosmetic(true);
    return pen;
}

// "8' x 2'" (width x out) or just "2'" (out).
std::optional<std::pair<std::optional<double>, double>> parseBump(const QString &text, units::System system)
{
    const QStringList parts = text.split(QRegularExpression(QStringLiteral("\\s*[xX*]\\s*")), Qt::SkipEmptyParts);
    if (parts.size() == 1) {
        if (const auto d = units::parseLength(parts[0], system))
            return std::pair<std::optional<double>, double>{std::nullopt, *d};
    } else if (parts.size() == 2) {
        const auto w = units::parseLength(parts[0], system), d = units::parseLength(parts[1], system);
        if (w && d)
            return std::pair<std::optional<double>, double>{*w, *d};
    }
    return std::nullopt;
}
} // namespace

QString PlanView::bumpHint() const
{
    if (!m_bumpWall)
        return m_bumpCurve != 0
                   ? tr("Curved bay: click an outside wall where the bay should be centred. It bows out in a curve%1.")
                         .arg(m_bumpCurve > 0 ? tr(" of %1 flat sections").arg(m_bumpCurve) : QString())
                   : tr("Bump-out: click an outside wall where the bump should be centred. A bay, a box window or a bump for a "
                        "tub; pull inward for a box-in.");
    return tr("Move out from the wall and click, or type the width and how far out, like 8' x 2', and press Return. "
              "Pull into the room for a box-in. Esc to pick another wall.");
}

const Wall *PlanView::wallUnder(Vec2 p) const
{
    const Project &proj = m_doc->project();
    const double slack = 8.0 / std::max(1e-6, transform().m11());  // 8 px
    const Wall *best = nullptr;
    double bestD = 1e18;
    for (const Wall &w : proj.walls()) {
        if (!proj.onActiveLevel(w))
            continue;
        const double d = distance(p, closestPointOnSegment(p, w.start, w.end));
        if (d <= w.thickness / 2 + slack && d < bestD)
            best = &w, bestD = d;
    }
    return best;
}

void PlanView::bumpClick(Vec2 p)
{
    if (!m_bumpWall) {
        const Wall *w = wallUnder(p);
        if (!w) {
            emit hintChanged(tr("Click on a wall."));
            return;
        }
        m_bumpWall = w->id;
        const Vec2 dir = (w->end - w->start).normalized();
        m_bumpCentre = dot(p - w->start, dir);
        if (m_snapOn)
            m_bumpCentre = std::round(m_bumpCentre / units::inches(1)) * units::inches(1);
        emit hintChanged(bumpHint());
        updateBumpPreview(p);
        return;
    }
    commitBump();
}

void PlanView::updateBumpPreview(Vec2 p)
{
    m_cursor = p;
    clearPreview();
    const Project &proj = m_doc->project();
    const Wall *w = m_bumpWall ? proj.wall(m_bumpWall) : wallUnder(p);
    if (!w) {
        emit cursorInfo({});
        return;
    }
    if (!m_bumpWall) {
        // Before the first click: highlight the wall under the pointer.
        QPainterPath path;
        QPolygonF poly = scenePoly(w->outline());
        poly << poly.first();
        path.addPolygon(poly);
        m_preview = m_scene->addPath(path, bumpPen());
        m_preview->setZValue(50);
        m_preview->setData(kKindRole, QStringLiteral("preview"));
        return;
    }
    const Vec2 out = wallOutside(proj, *w);
    double depth = dot(p - w->start, out);
    depth = depth > 0 ? depth - w->thickness / 2 : depth + w->thickness / 2;  // from the face
    if (m_snapOn)
        depth = std::round(depth / units::inches(1)) * units::inches(1);
    if (!m_typed.isEmpty())
        if (const auto typed = parseBump(m_typed, proj.unitSystem)) {
            if (typed->first)
                m_bumpWidth = *typed->first;
            depth = typed->second * (depth < 0 && typed->second > 0 ? -1.0 : 1.0);
        }
    m_bumpDepth = depth;
    if (std::abs(depth) < units::inches(1)) {
        emit cursorInfo(tr("%1 wide: move away from the wall").arg(units::formatLength(m_bumpWidth, proj.unitSystem)));
        return;
    }
    Project trial = proj;
    // The width is outside face to outside face, like the plan's dimension strings.
    const bool curved = m_bumpCurve != 0;
    const auto front = curved ? curvedBay(trial, m_bumpWall, m_bumpCentre, m_bumpWidth - w->thickness, depth, std::max(0, m_bumpCurve))
                              : bumpOut(trial, m_bumpWall, m_bumpCentre, m_bumpWidth - w->thickness, depth);
    if (!front) {
        emit cursorInfo(tr("Too close to the end of the wall"));
        return;
    }
    QPainterPath path;
    for (const Wall &t : trial.walls())
        if (!proj.wall(t.id) || t.id == m_bumpWall) {
            QPolygonF poly = scenePoly(t.outline());
            poly << poly.first();
            path.addPolygon(poly);
        }
    m_preview = m_scene->addPath(path, bumpPen(),
                                 QColor(theme().selection.red(), theme().selection.green(), theme().selection.blue(), 60));
    m_preview->setZValue(50);
    m_preview->setData(kKindRole, QStringLiteral("preview"));
    if (curved) {
        const auto arc = curveArc(trial, *front);
        emit cursorInfo(tr("Curved bay %1 x %2, radius %3")
                            .arg(units::formatLength(m_bumpWidth, proj.unitSystem), units::formatLength(std::abs(depth), proj.unitSystem),
                                 arc ? units::formatLength(arc->radius, proj.unitSystem) : QString()));
        return;
    }
    const Wall *f = trial.wall(*front);
    emit cursorInfo(tr("%1 %2 x %3 (outside)")
                        .arg(depth > 0 ? tr("Bump-out") : tr("Box-in"), units::formatLength(f->length() + f->thickness, proj.unitSystem),
                             units::formatLength(std::abs(depth), proj.unitSystem)));
}

void PlanView::commitBump()
{
    if (!m_bumpWall || std::abs(m_bumpDepth) < units::inches(1))
        return;
    const Id wall = m_bumpWall;
    const Wall *w = m_doc->project().wall(wall);
    if (!w)
        return;
    const double centre = m_bumpCentre, width = m_bumpWidth - w->thickness, depth = m_bumpDepth;
    const int sections = m_bumpCurve;
    auto bump = [=](Project &p) {
        return sections != 0 ? curvedBay(p, wall, centre, width, depth, std::max(0, sections)) : bumpOut(p, wall, centre, width, depth);
    };
    Project trial = m_doc->project();
    if (!bump(trial)) {
        emit hintChanged(tr("That bump doesn't fit on the wall. Try a narrower one."));
        return;
    }
    setTyped({});
    clearPreview();
    m_bumpWall = 0;
    applyEdit(sections != 0 ? tr("Curved bay") : depth > 0 ? tr("Bump out wall") : tr("Box in wall"), [&](Project &p) { bump(p); });
    emit hintChanged(bumpHint());
}

void PlanView::cancelBump()
{
    m_bumpWall = 0;
    setTyped({});
    clearPreview();
    emit hintChanged(bumpHint());
}

void PlanView::setBumpCurve(int sections)
{
    m_bumpCurve = sections;
    if (m_tool != Tool::BumpOut)
        setTool(Tool::BumpOut);
    else
        emit hintChanged(bumpHint());
}

QString PlanView::bumpEntryText(bool *ok) const
{
    *ok = parseBump(m_typed, m_doc->project().unitSystem).has_value();
    return tr("Width x out");
}

void PlanView::placeFixtureChecked(const Fixture &f)
{
    // A toilet, tub, shower or sink against a 2x4 wall makes it 2x6, in the same undo step.
    if (m_autoPlumbingWalls) {
        Project trial = m_doc->project();
        trial.addFixture(f);
        const auto before = thinPlumbingWalls(m_doc->project(), f.level);
        const auto after = thinPlumbingWalls(trial, f.level);
        if (after.size() > before.size()) {
            applyEdit(tr("Place %1 (2x6 plumbing wall)").arg(fixtureSpec(f.kind).name.toLower()), [&](Project &p) {
                p.addFixture(f);
                std::vector<Id> fresh;
                for (Id id : after)
                    if (std::find(before.begin(), before.end(), id) == before.end())
                        fresh.push_back(id);
                thickenWalls(p, f.level, fresh);
            });
            emit cursorInfo(tr("The wall behind it is now 2x6 for the drain and vent"));
            return;
        }
    }
    m_doc->undoStack()->push(new AddFixtureCommand(m_doc, f));
}
