// The typing box by the cursor while drawing a line (a wall, a room side, a
// dimension, a beam): it shows the length and the angle as they are, and what is
// typed goes into one of them. Tab switches between the two, like CAD dynamic
// input. Under it all m_typed stays "length < angle", which typedPoint reads.
#include "planview.h"

#include "document.h"
#include "planscene.h"
#include "theme.h"

#include <QLabel>
#include <cmath>

using namespace hewn;

bool PlanView::typesLengthAndAngle() const
{
    // Lines from a first point; not a curve's last step, which takes a radius or a turn.
    return drawsLines() && m_anchor.has_value() && !(isWallTool() && m_arcSecond);
}

QString PlanView::typedLengthPart() const { return splitTypedAngle(m_typed).first.trimmed(); }

QString PlanView::typedAnglePart() const
{
    const qsizetype at = m_typed.indexOf(QRegularExpression(QStringLiteral("[<@,]")));
    return at < 0 ? QString() : m_typed.mid(at + 1).trimmed();
}

void PlanView::setTypedParts(const QString &length, const QString &angle)
{
    QString text = length;
    if (m_angleField || !angle.isEmpty())
        text += QStringLiteral(" < ") + angle;
    const bool field = m_angleField;
    setTyped(text.trimmed().isEmpty() && !field ? QString() : text);
    m_angleField = field;  // setTyped clears it for an empty box
    updateEntryLabel();
}

bool PlanView::switchTypingField()
{
    if (!typesLengthAndAngle())
        return false;
    m_angleField = !m_angleField;
    setTypedParts(typedLengthPart(), typedAnglePart());
    return true;
}

void PlanView::showLengthAngleBox()
{
    const Project &proj = m_doc->project();
    const Vec2 a = *m_anchor;
    const auto typed = typedPoint();
    const Vec2 p = typed.value_or(m_cursor);
    const Vec2 d = p - a;
    double deg = std::atan2(d.y, d.x) * 180.0 / M_PI;
    if (deg < 0)
        deg += 360;
    deg = std::fmod(std::round(deg * 10) / 10, 360.0);

    const QString len = typedLengthPart(), ang = typedAnglePart();
    const bool lenBad = !len.isEmpty() && !units::parseLength(len, proj.unitSystem);
    bool angOk = true;
    if (!ang.isEmpty())
        ang.toDouble(&angOk);

    const QString accent = theme().selection.name();
    auto field = [&](const QString &name, const QString &typedText, const QString &live, bool active, bool bad) {
        // Typed values in bold; the live value (following the mouse) in grey.
        const QString value = typedText.isEmpty() ? QStringLiteral("<span style='color:#6b7280'>%1</span>").arg(live.toHtmlEscaped())
                                                  : QStringLiteral("<b>%1</b>").arg(typedText.toHtmlEscaped());
        const QString box = active ? QStringLiteral("<span style='background:%1; color:white'>&nbsp;%2&nbsp;</span>")
                                         .arg(accent, typedText.isEmpty() ? live.toHtmlEscaped() : typedText.toHtmlEscaped())
                                   : QStringLiteral("&nbsp;%1&nbsp;").arg(value);
        return QStringLiteral("<span style='color:#6b7280'>%1</span>%2%3")
            .arg(name, box, bad ? QStringLiteral(" <span style='color:#b91c1c'>?</span>") : QString());
    };
    const bool radius = isWallTool() && m_wallShape == WallShape::ArcFromCentre;
    const QString lengthName = radius ? tr("Radius") : tr("Length");
    const QString html =
        field(lengthName + QStringLiteral(" "), len, units::formatLength(d.length(), proj.unitSystem), !m_angleField, lenBad) +
        QStringLiteral("&nbsp;&nbsp;") +
        field(tr("Angle") + QStringLiteral(" "), ang.isEmpty() ? QString() : ang + QStringLiteral("°"),
              QString::number(deg) + QStringLiteral("°"), m_angleField, !angOk) +
        QStringLiteral("&nbsp;&nbsp;<span style='color:#9ca3af; font-size:small'>%1</span>")
            .arg(m_typed.isEmpty() ? tr("type, or Tab for angle") : m_angleField ? tr("Tab: length") : tr("Tab: angle"));
    m_entry->setTextFormat(Qt::RichText);
    m_entry->setText(html);
    m_entry->adjustSize();
    placeEntryBox();
    m_entry->show();
}

void PlanView::placeEntryBox()
{
    // Below and right of the cursor; flipped to the other side near the edge of the plan.
    const QPoint c = mapFromScene(toScene(m_cursor));
    const QSize size = m_entry->size(), room = viewport()->size();
    QPoint at = c + QPoint(18, 18);
    if (at.x() + size.width() > room.width() - 4)
        at.setX(c.x() - 18 - size.width());
    if (at.y() + size.height() > room.height() - 4)
        at.setY(c.y() - 18 - size.height());
    at.setX(std::max(4, at.x()));
    at.setY(std::max(4, at.y()));
    m_entry->move(at);
}
