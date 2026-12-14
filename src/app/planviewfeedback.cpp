// Feedback on the plan: what the cursor snapped to, in words beside the snap
// marker, and why a click did nothing.
#include "planview.h"

#include "document.h"
#include "planscene.h"
#include "theme.h"
#include "units.h"

#include <QCursor>
#include <QFont>
#include <QGraphicsEllipseItem>
#include <QGraphicsPathItem>
#include <QGraphicsSimpleTextItem>
#include <QLabel>
#include <QPainter>
#include <QPen>
#include <QTimer>
#include <cmath>

using namespace hewn;

QString PlanView::snapLabelText(SnapKind kind)
{
    switch (kind) {
    case SnapKind::Endpoint: return tr("End");
    case SnapKind::Midpoint: return tr("Midpoint");
    case SnapKind::OnWall: return tr("On wall");
    case SnapKind::Face: return tr("Wall face");
    case SnapKind::Opening: return tr("Door or window edge");
    case SnapKind::Angle: return tr("Angle");
    default: return {};  // the grid and nothing at all go unlabelled: they would be on every move
    }
}

void PlanView::showSnapLabel(SnapKind kind)
{
    if (!m_snapMarker)
        return;
    if (!m_snapLabel) {
        // A child of the marker, which ignores zoom, so it sits a few pixels off it at any scale.
        m_snapLabel = new QGraphicsSimpleTextItem(m_snapMarker);
        QFont font = this->font();
        font.setPointSizeF(std::max(8.0, font.pointSizeF() - 1));
        font.setBold(true);
        m_snapLabel->setFont(font);
        m_snapLabel->setPos(9, 5);
        m_snapLabel->setData(kKindRole, QStringLiteral("preview"));
    }
    const QString text = snapOptionsShowLabels() ? snapLabelText(kind) : QString();
    m_snapLabel->setText(text);
    m_snapLabel->setBrush(theme().selection);
    m_snapLabel->setPen(Qt::NoPen);
    m_snapLabel->setVisible(!text.isEmpty());
}

QString PlanView::snapLabelShowing() const
{
    return m_snapMarker && m_snapMarker->isVisible() && m_snapLabel && m_snapLabel->isVisible() ? m_snapLabel->text() : QString();
}

// A click that did nothing says why, in a small note by the cursor that fades
// after a few seconds (and in the hint line at the bottom).
void PlanView::explainClick(const QString &why)
{
    emit hintChanged(why);
    if (why.isEmpty())
        return;
    if (!m_explain) {
        m_explain = new QLabel(viewport());
        m_explain->setObjectName(QStringLiteral("clickExplain"));
        m_explain->setWordWrap(true);
        m_explain->setMaximumWidth(320);
        m_explain->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_explain->setStyleSheet(QStringLiteral("QLabel { background: #fff8dc; color: #3a3000; border: 1px solid #d9b44a; "
                                                "border-radius: 5px; padding: 5px 8px; }"));
        m_explainTimer = new QTimer(this);
        m_explainTimer->setSingleShot(true);
        connect(m_explainTimer, &QTimer::timeout, m_explain, &QWidget::hide);
    }
    m_explain->setText(why);
    m_explain->adjustSize();
    // By the mouse when it is over the plan (a key press), else where the last click was.
    const QPoint mouse = viewport()->mapFromGlobal(QCursor::pos());
    const QPoint near = viewport()->rect().contains(mouse) ? mouse : m_lastPressPos;
    QPoint at = near + QPoint(16, 14);
    if (at.x() + m_explain->width() > viewport()->width())
        at.setX(std::max(0, near.x() - m_explain->width() - 8));
    if (at.y() + m_explain->height() > viewport()->height())
        at.setY(std::max(0, near.y() - m_explain->height() - 8));
    m_explain->move(at);
    m_explain->show();
    m_explain->raise();
    m_explainTimer->start(4000);
}

QString PlanView::clickExplanation() const
{
    return m_explain && m_explain->isVisible() ? m_explain->text() : QString();
}

// ----------------------------------------------------------------- problems on the plan

namespace {
// A round badge where the plan checker found a problem: red with "!" for a
// problem, amber for a suggestion. Same size at any zoom; never printed.
class IssueMarker : public QGraphicsItem {
public:
    IssueMarker(const PlanIssue &issue) : m_issue(issue)
    {
        setFlag(ItemIgnoresTransformations);
        setZValue(70);
        setData(kKindRole, QStringLiteral("issue"));
        setToolTip(issue.text + (issue.fixLabel.isEmpty() ? QString() : QStringLiteral("\n") + QObject::tr("Fix: %1 (in the plan checker)").arg(issue.fixLabel)));
        setCursor(Qt::PointingHandCursor);
        setAcceptHoverEvents(true);
    }
    QRectF boundingRect() const override { return {-10, -10, 20, 20}; }
    void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        p->setRenderHint(QPainter::Antialiasing);
        const QColor fill = m_issue.warning ? QColor(0xe0, 0xa1, 0x2b) : QColor(0xd9, 0x3d, 0x2f);
        p->setPen(QPen(Qt::white, 1.5));
        p->setBrush(fill);
        p->drawEllipse(QPointF(), m_issue.warning ? 7.0 : 8.5, m_issue.warning ? 7.0 : 8.5);
        QFont f = p->font();
        f.setBold(true);
        f.setPixelSize(m_issue.warning ? 10 : 12);
        p->setFont(f);
        p->setPen(Qt::white);
        p->drawText(boundingRect(), Qt::AlignCenter, m_issue.warning ? QStringLiteral("?") : QStringLiteral("!"));
    }
    const PlanIssue &issue() const { return m_issue; }

private:
    PlanIssue m_issue;
};
} // namespace

void PlanView::setIssueMarkers(const std::vector<PlanIssue> &issues)
{
    for (QGraphicsItem *item : m_issueMarkers) {
        m_scene->removeItem(item);
        delete item;
    }
    m_issueMarkers.clear();
    m_issues.clear();
    if (!m_showIssues || m_scene->mode() != PlanMode::Floor)
        return;
    const Id level = m_doc->project().activeLevel();
    for (const PlanIssue &issue : issues) {
        if (issue.level && issue.level != level)
            continue;
        if (issue.warning && !m_showSuggestions)
            continue;
        auto *marker = new IssueMarker(issue);
        marker->setPos(toScene(issue.at));
        m_scene->addItem(marker);
        m_issueMarkers.push_back(marker);
        m_issues.push_back(issue);
    }
}

void PlanView::setShowIssues(bool on)
{
    m_showIssues = on;
    if (!on)
        setIssueMarkers({});
}

// A click on a problem's badge picks what it is about and says what is wrong.
bool PlanView::issueMarkerClick(QPoint viewPos)
{
    for (QGraphicsItem *item : items(viewPos)) {
        if (auto *marker = dynamic_cast<IssueMarker *>(item)) {
            const PlanIssue issue = marker->issue();
            selectIds(issue.ids);
            QString text = issue.text.trimmed();
            if (!text.isEmpty() && !text.endsWith(QLatin1Char('.')) && !text.endsWith(QLatin1Char('?')) && !text.endsWith(QLatin1Char('!')))
                text += QLatin1Char('.');
            explainClick(text + (issue.fixLabel.isEmpty() ? QString() : QStringLiteral(" ") + tr("The plan checker can fix it: %1.").arg(issue.fixLabel)));
            emit issueClicked(issue);
            return true;
        }
    }
    return false;
}

// ----------------------------------------------------------------- tape measure

void PlanView::clearMeasure()
{
    m_measureStart.reset();
    m_measureEnd.reset();
    if (m_measureLine) {
        m_scene->removeItem(m_measureLine);
        delete m_measureLine;  // the words are its child
        m_measureLine = nullptr;
        m_measureText = nullptr;
    }
}

void PlanView::measureClick(Vec2 p)
{
    if (!m_measureStart || m_measureEnd) {
        clearMeasure();
        m_measureStart = p;
        showMeasure(p, p);
    } else {
        m_measureEnd = p;
        showMeasure(*m_measureStart, p);
    }
    emit hintChanged(hintForTool());
}

void PlanView::showMeasure(Vec2 a, Vec2 b)
{
    if (!m_measureLine) {
        m_measureLine = new QGraphicsPathItem;
        m_measureLine->setZValue(65);
        m_measureLine->setData(kKindRole, QStringLiteral("preview"));
        m_scene->addItem(m_measureLine);
        m_measureText = new QGraphicsSimpleTextItem;
        m_measureText->setFlag(QGraphicsItem::ItemIgnoresTransformations);
        m_measureText->setParentItem(m_measureLine);
        QFont font = this->font();
        font.setBold(true);
        m_measureText->setFont(font);
    }
    QPen pen(theme().selection, 2.0, Qt::DashLine);
    pen.setCosmetic(true);
    m_measureLine->setPen(pen);
    // The line with a tick across each end, the ticks a fixed size on screen.
    QPainterPath path;
    path.moveTo(toScene(a));
    path.lineTo(toScene(b));
    const double len = distance(a, b);
    const double tick = 6.0 / std::max(1e-6, transform().m11());
    if (len > 1) {
        const Vec2 n = ((b - a) * (1.0 / len)).perpendicular() * tick;
        for (Vec2 e : {a, b}) {
            path.moveTo(toScene(e + n));
            path.lineTo(toScene(e - n));
        }
    }
    m_measureLine->setPath(path);

    const units::System system = m_doc->project().unitSystem;
    const Vec2 d = b - a;
    double angle = std::atan2(d.y, d.x) * 180.0 / M_PI;
    if (angle < 0)
        angle += 360;
    const QString text = tr("%1\nacross %2, up %3, %4°")
                             .arg(units::formatLength(len, system, 16), units::formatLength(std::abs(d.x), system, 16),
                                  units::formatLength(std::abs(d.y), system, 16), QString::number(angle, 'f', 1));
    m_measureText->setText(text);
    m_measureText->setBrush(theme().selection);
    m_measureText->setPos(toScene((a + b) * 0.5));
    m_measureText->setVisible(len > 1);
    emit cursorInfo(text.section(QLatin1Char('\n'), 0, 0) + QStringLiteral("  (") + text.section(QLatin1Char('\n'), 1) + QLatin1Char(')'));
}

QString PlanView::measureReadout() const
{
    return m_measureText && m_measureText->isVisible() ? m_measureText->text() : QString();
}
