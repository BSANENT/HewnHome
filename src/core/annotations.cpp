#include "annotations.h"

#include <QStringList>

#include <algorithm>

namespace hewn {

std::pair<Vec2, Vec2> noteBox(const Annotation &note)
{
    const QStringList lines = note.text.split(QLatin1Char('\n'));
    qsizetype longest = 1;
    for (const QString &l : lines)
        longest = std::max(longest, l.size());
    // Average glyph width is a little over half the text height.
    const double w = double(longest) * kNoteTextHeight * 0.56;
    const double h = double(lines.size()) * kNoteTextHeight * 1.25;
    return {note.start - Vec2{w / 2, h / 2}, note.start + Vec2{w / 2, h / 2}};
}

std::pair<Vec2, Vec2> dimensionLine(const Annotation &dim)
{
    const Vec2 d = dim.end - dim.start;
    if (d.length() < 1e-9)
        return {dim.start, dim.end};
    const Vec2 left = d.normalized().perpendicular();
    return {dim.start + left * dim.offset, dim.end + left * dim.offset};
}

QString dimensionText(const Annotation &dim, units::System system)
{
    if (!dim.text.trimmed().isEmpty())
        return dim.text.trimmed();
    return units::formatLength(distance(dim.start, dim.end), system);
}

bool annotationHit(const Annotation &a, Vec2 p, double tolerance)
{
    if (a.kind == AnnotationKind::Point)
        return distance(p, a.start) <= tolerance + kNoteTextHeight * 0.5;
    if (a.kind == AnnotationKind::Note) {
        const auto [lo, hi] = noteBox(a);
        return p.x >= lo.x - tolerance && p.x <= hi.x + tolerance && p.y >= lo.y - tolerance && p.y <= hi.y + tolerance;
    }
    const auto [s, e] = dimensionLine(a);
    return distance(p, closestPointOnSegment(p, s, e)) <= tolerance + kNoteTextHeight * 0.6;
}

} // namespace hewn
