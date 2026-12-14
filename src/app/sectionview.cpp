#include "sectionview.h"
#include "pdflinks.h"
#include "details.h"
#include "wallsections.h"
#include "elevation.h"

#include "pdfexport.h"

#include <QDate>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFontMetricsF>
#include <QLabel>
#include <QMessageBox>
#include <QPageLayout>
#include <QPainter>
#include <QPixmap>
#include <QPainterPath>
#include <QPdfWriter>
#include <QPushButton>
#include <QStandardPaths>
#include <QTabWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <numbers>

using namespace hewn;

namespace {

constexpr double kGap = 10;

double colWidth(double fontPt, bool left) { return (left ? 105 : 128) * fontPt / 7.0; }

QFont sectionFont(double pt, bool bold = false)
{
    QFont f(QStringLiteral("Helvetica"));
    f.setPointSizeF(pt);
    f.setBold(bold);
    return f;
}

void hatch(QPainter &p, const QRectF &r, double spacing, bool forward)
{
    for (double c = -r.height(); c < r.width(); c += spacing) {
        if (forward)
            p.drawLine(QPointF(r.left() + c, r.bottom()), QPointF(r.left() + c + r.height(), r.top()));
        else
            p.drawLine(QPointF(r.left() + c, r.top()), QPointF(r.left() + c + r.height(), r.bottom()));
    }
}

void dots(QPainter &p, const QRectF &r, double spacing, double radius)
{
    int row = 0;
    for (double y = r.top() + spacing / 2; y < r.bottom(); y += spacing, ++row)
        for (double x = r.left() + (row % 2 ? spacing / 2 : 0); x < r.right(); x += spacing)
            p.drawEllipse(QPointF(x, y), radius, radius);
}

void wave(QPainter &p, const QRectF &r)
{
    // Batt insulation: a loose wave along the longer side.
    QPainterPath path;
    const bool alongX = r.width() >= r.height();
    const double across = alongX ? r.height() : r.width();
    const double length = alongX ? r.width() : r.height();
    const double amp = across * 0.4, period = std::max(2.0, across * 0.9);
    const double mid = alongX ? r.center().y() : r.center().x();
    for (double s = 0; s <= length; s += period / 12) {
        const double off = amp * std::sin(2 * std::numbers::pi * s / period);
        const QPointF pt = alongX ? QPointF(r.left() + s, mid + off) : QPointF(mid + off, r.top() + s);
        if (s == 0)
            path.moveTo(pt);
        else
            path.lineTo(pt);
    }
    p.drawPath(path);
}

struct Place {
    double drawX = 0, marksX = 0, rightX = 0;
};

Place placeOf(const SectionLayout &l)
{
    Place pl;
    if (l.marksLeft) {
        pl.marksX = 0;
        pl.drawX = l.marksCol > 0 ? l.marksCol + kGap : 0;
        pl.rightX = pl.drawX + l.drawing.width() + kGap;
        return pl;
    }
    pl.drawX = l.leftCol > 0 ? l.leftCol + kGap : 0;
    pl.marksX = pl.drawX + l.drawing.width() + kGap;
    pl.rightX = pl.marksX + (l.marksCol > 0 ? l.marksCol + kGap : 0);
    return pl;
}

} // namespace

QSizeF SectionLayout::size() const
{
    const double w = (leftCol > 0 ? leftCol + kGap : 0) + drawing.width() + kGap + (marksCol > 0 ? marksCol + kGap : 0) + rightCol;
    return {w, drawing.height()};
}

SectionLayout layoutSection(const SectionDrawing &d, double k, double fontPt)
{
    SectionLayout l;
    l.k = k;
    l.fontPt = fontPt;
    l.drawing = QSizeF((d.xMax - d.xMin) * k, (d.yMax - d.yMin) * k);
    const bool anyLeft = std::any_of(d.callouts.begin(), d.callouts.end(), [](const SectionCallout &c) { return c.left; });
    const bool anyRight = std::any_of(d.callouts.begin(), d.callouts.end(), [](const SectionCallout &c) { return !c.left; });
    l.leftCol = anyLeft ? colWidth(fontPt, true) : 0;
    l.rightCol = anyRight ? colWidth(fontPt, false) : 0;
    l.marksCol = d.marks.empty() ? 0 : d.storyPole ? storyPoleWidth(d.marks, fontPt) : 104 * fontPt / 7.0;
    l.marksLeft = !anyLeft;
    return l;
}

void paintSection(QPainter &painter, QPointF topLeft, const SectionDrawing &d, const SectionLayout &l)
{
    const Place pl = placeOf(l);
    const double k = l.k;
    auto map = [&](Vec2 v) { return QPointF(topLeft.x() + pl.drawX + (v.x - d.xMin) * k, topLeft.y() + (d.yMax - v.y) * k); };
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);

    for (const SectionShape &s : d.shapes) {
        QPolygonF poly;
        for (Vec2 v : s.shape)
            poly << map(v);
        QPainterPath path;
        path.addPolygon(poly);
        path.closeSubpath();
        const QRectF r = path.boundingRect();
        QColor fill;
        switch (s.part) {
        case SectionPart::Earth: fill = QColor(0xea, 0xe2, 0xd0); break;
        case SectionPart::Gravel: fill = QColor(0xec, 0xe8, 0xe0); break;
        case SectionPart::Concrete: fill = QColor(0xd9, 0xd6, 0xd0); break;
        case SectionPart::Framing: fill = QColor(0xee, 0xe4, 0xd0); break;
        case SectionPart::Lumber: fill = QColor(0xe6, 0xcf, 0xa4); break;
        case SectionPart::Insulation: fill = QColor(0xf8, 0xe6, 0xe8); break;
        case SectionPart::Board: fill = Qt::white; break;
        case SectionPart::Siding: fill = QColor(0xf2, 0xee, 0xe6); break;
        case SectionPart::Roofing: fill = QColor(0x5a, 0x5d, 0x62); break;
        case SectionPart::Glass: fill = QColor(0xc4, 0xdf, 0xee); break;
        case SectionPart::LumberEnd: fill = QColor(0xe6, 0xcf, 0xa4); break;
        case SectionPart::Rigid: fill = QColor(0xdc, 0xe8, 0xf0); break;
        case SectionPart::Steel: fill = QColor(0x50, 0x52, 0x56); break;
        case SectionPart::Membrane: fill = QColor(0x30, 0x30, 0x30); break;
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawPath(path);
        painter.save();
        painter.setClipPath(path);
        painter.setBrush(Qt::NoBrush);
        switch (s.part) {
        case SectionPart::Earth:
            painter.setPen(QPen(QColor(0xa8, 0x94, 0x70), 0.5));
            hatch(painter, r, 5, true);
            break;
        case SectionPart::Gravel:
            painter.setPen(QPen(QColor(0x80, 0x7a, 0x70), 0.5));
            dots(painter, r, 3.2, 0.9);
            break;
        case SectionPart::Concrete:
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(0x8a, 0x86, 0x80));
            dots(painter, r, 4.5, 0.45);
            break;
        case SectionPart::Lumber:
            painter.setPen(QPen(QColor(0x8a, 0x6a, 0x3a), 0.4));
            if (r.width() < 16 && r.height() < 16 && poly.size() == 5) {
                painter.drawLine(r.topLeft(), r.bottomRight());
                painter.drawLine(r.bottomLeft(), r.topRight());
            }
            break;
        case SectionPart::Insulation:
            painter.setPen(QPen(QColor(0xc0, 0x6a, 0x7a), 0.5));
            wave(painter, r);
            break;
        case SectionPart::LumberEnd:
            painter.setPen(QPen(QColor(0x8a, 0x6a, 0x3a), 0.4));
            painter.drawLine(r.topLeft(), r.bottomRight());
            painter.drawLine(r.bottomLeft(), r.topRight());
            break;
        case SectionPart::Rigid:
            painter.setPen(QPen(QColor(0x6a, 0x8a, 0xa8), 0.4));
            hatch(painter, r, 3, true);
            hatch(painter, r, 3, false);
            break;
        case SectionPart::Siding:
            painter.setPen(QPen(QColor(0x8a, 0x84, 0x78), 0.4));
            hatch(painter, r, 2.5, false);
            break;
        default: break;
        }
        painter.restore();
        if (s.part != SectionPart::Earth) {
            painter.setPen(QPen(Qt::black, s.part == SectionPart::Board || s.part == SectionPart::Glass ? 0.35 : 0.6));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(path);
        }
    }
    painter.setPen(QPen(Qt::black, 1.0));
    for (const auto &[a, b] : d.lines)
        painter.drawLine(map(a), map(b));
    painter.setPen(QPen(Qt::black, 0.5, Qt::DashLine));
    for (const auto &[a, b] : d.dashed)
        painter.drawLine(map(a), map(b));

    // Dimensions: extension lines, ticks and the length over the line.
    if (!d.dims.empty()) {
        painter.setFont(sectionFont(l.fontPt));
        const QFontMetricsF dfm(painter.font());
        for (const SectionDim &dm : d.dims) {
            const Vec2 dir = (dm.b - dm.a).normalized();
            const Vec2 n = dir.perpendicular();
            const Vec2 a = dm.a + n * dm.offset, b = dm.b + n * dm.offset;
            const QPointF pa = map(a), pb = map(b);
            painter.setPen(QPen(Qt::black, 0.35));
            const double gap = 2 / k * (dm.offset >= 0 ? 1 : -1);
            painter.drawLine(map(dm.a + n * gap), map(a + n * (gap * 1.5)));
            painter.drawLine(map(dm.b + n * gap), map(b + n * (gap * 1.5)));
            painter.drawLine(pa, pb);
            const Vec2 t = (dir + n) * (2.2 / k);
            painter.setPen(QPen(Qt::black, 0.8));
            painter.drawLine(map(a - t), map(a + t));
            painter.drawLine(map(b - t), map(b + t));
            const QString text = dm.text.isEmpty() ? units::formatLength(distance(dm.a, dm.b), d.unitSystem) : dm.text;
            const QPointF mid = (pa + pb) / 2;
            double angle = std::atan2(pb.y() - pa.y(), pb.x() - pa.x()) * 180 / std::numbers::pi;
            if (angle > 90.01 || angle < -89.99)
                angle += 180;
            painter.save();
            painter.translate(mid);
            painter.rotate(angle);
            const double w = dfm.horizontalAdvance(text);
            painter.setPen(Qt::black);
            painter.drawText(QRectF(-w / 2 - 1, -dfm.height() - 0.5, w + 2, dfm.height()), Qt::AlignCenter, text);
            painter.restore();
        }
    }

    painter.setFont(sectionFont(l.fontPt + 0.5, true));
    const QFontMetricsF bfm(painter.font());
    for (const SectionLabel &lab : d.labels) {
        const QPointF c = map(lab.at);
        const double w = bfm.horizontalAdvance(lab.text);
        if (lab.room > 0 && w + 4 > lab.room * k)
            continue;  // too narrow a room to name here
        painter.drawText(QRectF(c.x() - w / 2 - 2, c.y() - bfm.height() / 2, w + 4, bfm.height()), Qt::AlignCenter, lab.text);
    }

    // Floor heights, to the right of the drawing.
    painter.setFont(sectionFont(l.fontPt));
    const QFontMetricsF fm(painter.font());
    if (l.marksCol > 0 && d.storyPole) {
        const double x0 = topLeft.x() + pl.marksX;
        painter.setPen(QPen(QColor(0x88, 0x88, 0x88), 0.4, Qt::DashLine));
        const double poleX = x0 + l.fontPt * 1.5;
        for (const auto &[h, text] : d.marks) {
            const double y = map({d.xMax, h}).y();
            if (l.marksLeft)
                painter.drawLine(QPointF(x0 + l.marksCol + 2, y), QPointF(topLeft.x() + pl.drawX - 2, y));
            else
                painter.drawLine(QPointF(topLeft.x() + pl.drawX + l.drawing.width() + 2, y), QPointF(poleX, y));
        }
        paintStoryPole(painter, x0, [&](double z) { return map({d.xMax, z}).y(); }, d.marks, l.fontPt, d.unitSystem);
    } else if (l.marksCol > 0) {
        const double x0 = topLeft.x() + pl.marksX;
        for (const auto &[h, text] : d.marks) {
            const double y = map({d.xMax, h}).y();
            painter.setPen(QPen(QColor(0x88, 0x88, 0x88), 0.4, Qt::DashLine));
            if (l.marksLeft)
                painter.drawLine(QPointF(x0 + l.marksCol, y), QPointF(topLeft.x() + pl.drawX - 2, y));
            else
                painter.drawLine(QPointF(topLeft.x() + pl.drawX + l.drawing.width() + 2, y), QPointF(x0, y));
            painter.setPen(QPen(Qt::black, 0.6));
            painter.drawLine(QPointF(x0, y), QPointF(x0 + l.marksCol, y));
            QPolygonF tri;
            tri << QPointF(x0 + 4, y) << QPointF(x0 + 1, y - 4) << QPointF(x0 + 7, y - 4);
            painter.setBrush(Qt::black);
            painter.drawPolygon(tri);
            painter.setBrush(Qt::NoBrush);
            painter.drawText(QRectF(x0 + 10, y - fm.height() - 1, l.marksCol - 10, fm.height()), Qt::AlignLeft | Qt::AlignBottom, text);
        }
    }

    // Callouts in their columns, kept from overlapping, with leaders.
    for (bool left : {true, false}) {
        const double colW = left ? l.leftCol : l.rightCol;
        if (colW <= 0)
            continue;
        const double colX = topLeft.x() + (left ? 0 : pl.rightX);
        struct Item {
            QPointF target;
            QString text;
            double h;
        };
        std::vector<Item> items;
        for (const SectionCallout &c : d.callouts)
            if (c.left == left) {
                const QRectF br = fm.boundingRect(QRectF(0, 0, colW, 10000), Qt::TextWordWrap, c.text);
                items.push_back({map(c.target), c.text, br.height()});
            }
        std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) { return a.target.y() < b.target.y(); });
        std::vector<double> ys(items.size());
        double bottom = -1e18;
        for (size_t i = 0; i < items.size(); ++i) {
            ys[i] = std::max(items[i].target.y() - fm.height() / 2, bottom + 3);
            bottom = ys[i] + items[i].h;
        }
        for (size_t i = 0; i < items.size(); ++i) {
            const Item &it = items[i];
            const QRectF box(colX, ys[i], colW, it.h);
            painter.setPen(Qt::black);
            painter.drawText(box, (left ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignTop | Qt::TextWordWrap, it.text);
            pdflinks::add(painter, box, pdflinks::sheetInCallout(it.text));  // "see 3/A-9" jumps there in a PDF
            const QPointF end(left ? colX + colW + 3 : colX - 3, ys[i] + fm.height() / 2);
            painter.setPen(QPen(Qt::black, 0.45));
            painter.drawLine(it.target, end);
            painter.setBrush(Qt::black);
            painter.drawEllipse(it.target, 1.1, 1.1);
            painter.setBrush(Qt::NoBrush);
        }
    }
    painter.restore();
}

namespace {

std::vector<DrawingScale> detailScales(units::System system)
{
    std::vector<DrawingScale> out;
    if (system == units::System::Metric) {
        for (int ratio : {5, 10, 20, 25, 50})
            out.push_back({72.0 / 25.4 / ratio, QStringLiteral("1:%1").arg(ratio)});
        return out;
    }
    const std::pair<double, const char *> imperial[] = {
        {1.5, "1 1/2\" = 1'-0\""}, {1.0, "1\" = 1'-0\""}, {0.75, "3/4\" = 1'-0\""},
        {0.5, "1/2\" = 1'-0\""},   {0.375, "3/8\" = 1'-0\""}, {0.25, "1/4\" = 1'-0\""},
    };
    for (const auto &[inchesPerFoot, label] : imperial)
        out.push_back({inchesPerFoot * 72.0 / units::kMmPerFoot, QString::fromLatin1(label)});
    return out;
}

// Height the callouts need when stacked, at this font size.
double calloutStack(const SectionDrawing &d, const SectionLayout &l)
{
    QFont f(QStringLiteral("Helvetica"));
    f.setPointSizeF(l.fontPt);
    const QFontMetricsF fm(f);
    double left = 0, right = 0;
    for (const SectionCallout &c : d.callouts) {
        const double w = c.left ? l.leftCol : l.rightCol;
        const double h = fm.boundingRect(QRectF(0, 0, w, 10000), Qt::TextWordWrap, c.text).height() + 3;
        (c.left ? left : right) += h;
    }
    return std::max(left, right);
}

// How far below the drawing's top the stacked callouts reach, as paintSection sets them.
double calloutBottom(const SectionDrawing &d, const SectionLayout &l)
{
    QFont f(QStringLiteral("Helvetica"));
    f.setPointSizeF(l.fontPt);
    const QFontMetricsF fm(f);
    double most = l.drawing.height();
    for (bool left : {true, false}) {
        const double w = left ? l.leftCol : l.rightCol;
        std::vector<std::pair<double, double>> items;  // target y, height
        for (const SectionCallout &c : d.callouts)
            if (c.left == left)
                items.push_back({(d.yMax - c.target.y) * l.k, fm.boundingRect(QRectF(0, 0, w, 10000), Qt::TextWordWrap, c.text).height()});
        std::sort(items.begin(), items.end());
        double bottom = -1e18;
        for (const auto &[y, h] : items)
            bottom = std::max(y - fm.height() / 2, bottom + 3) + h;
        most = std::max(most, bottom);
    }
    return most;
}

// Paints `d` centred in `cell` at the largest scale that fits, with a caption. Returns false if it is empty.
bool paintFitted(QPainter &painter, const QRectF &cell, const SectionDrawing &d, const std::vector<DrawingScale> &scales,
                 const QString &caption)
{
    if (d.empty())
        return false;
    const double captionH = 30, fontPt = 6.5;
    const DrawingScale *chosen = &scales.back();
    for (const DrawingScale &s : scales) {
        const SectionLayout l = layoutSection(d, s.ptPerMm, fontPt);
        const QSizeF size = l.size();
        if (size.width() <= cell.width() && calloutBottom(d, l) + captionH + 24 <= cell.height()) {
            chosen = &s;
            break;
        }
    }
    const SectionLayout l = layoutSection(d, chosen->ptPerMm, fontPt);
    const QSizeF size(l.size().width(), calloutBottom(d, l));
    const double top = cell.top() + std::max(12.0, (cell.height() - captionH - size.height()) / 2);
    paintSection(painter, QPointF(cell.left() + std::max(0.0, (cell.width() - size.width()) / 2), top), d, l);
    painter.save();
    painter.setPen(Qt::black);
    painter.setFont(sectionFont(11, true));
    const double capY = top + size.height() + 12;
    // Long titles wrap onto a second line.
    const QRectF capBox = QFontMetricsF(painter.font()).boundingRect(QRectF(cell.left(), capY, cell.width(), 40),
                                                                     Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, caption);
    painter.drawText(QRectF(cell.left(), capY, cell.width(), capBox.height() + 1), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, caption);
    painter.setFont(sectionFont(8));
    painter.drawText(QRectF(cell.left(), capY + std::max(15.0, capBox.height() + 1), cell.width(), 12), Qt::AlignHCenter | Qt::AlignTop,
                     chosen->label);
    painter.restore();
    return true;
}

} // namespace

bool paintSectionsSheet(QPainter &painter, const QRectF &printable, const Project &project, const QString &title, const QString &sheet,
                        int page)
{
    const std::vector<WallSectionType> types = wallSectionTypes(project);
    const auto refs = detailRefs(project);
    auto drawingOf = [&](size_t i) {
        SectionDrawing d = wallSectionDrawing(project, types[i]);
        addDetailReferences(d, refs);
        return d;
    };
    auto captionOf = [&](size_t i) { return QStringLiteral("%1   %2").arg(wallSectionLetter(int(i)), types[i].title.toUpper()); };
    const QRectF area = printable.adjusted(0, 0, 0, -kTitleBlockHeight - 12);
    painter.save();
    painter.setPen(QPen(Qt::black, 0.5));
    if (page <= 0) {
        const SectionDrawing building = buildingSection(project, defaultSectionCut(project));
        if (building.empty()) {
            painter.restore();
            return false;
        }
        const QRectF left(area.left(), area.top(), area.width() * 0.58, area.height());
        const QRectF right(left.right() + 12, area.top(), area.right() - left.right() - 12, area.height());
        paintFitted(painter, left, building, drawingScales(project.unitSystem), QObject::tr("A   BUILDING SECTION"));
        if (types.empty())
            paintFitted(painter, right, wallSectionDetail(project), detailScales(project.unitSystem), QObject::tr("B   TYPICAL WALL SECTION"));
        else
            paintFitted(painter, right, drawingOf(0), detailScales(project.unitSystem), captionOf(0));
        painter.drawLine(QPointF(left.right() + 6, area.top() + 10), QPointF(left.right() + 6, area.bottom() - 10));
    } else {
        // Further wall sections, three side by side.
        const size_t first = size_t(kWallSectionsOnFirstSheet + (page - 1) * kWallSectionsPerSheet);
        if (first >= types.size()) {
            painter.restore();
            return false;
        }
        const int count = int(std::min<size_t>(kWallSectionsPerSheet, types.size() - first));
        const double cw = area.width() / std::max(2, count);
        for (int j = 0; j < count; ++j) {
            const QRectF cell(area.left() + j * cw + 6, area.top(), cw - 12, area.height());
            paintFitted(painter, cell, drawingOf(first + size_t(j)), detailScales(project.unitSystem), captionOf(first + size_t(j)));
            if (j > 0)
                painter.drawLine(QPointF(area.left() + j * cw, area.top() + 10), QPointF(area.left() + j * cw, area.bottom() - 10));
        }
    }
    painter.restore();
    paintTitleBlock(painter, printable, {QObject::tr("Project"), QObject::tr("Sheet"), QObject::tr("Scale"), QObject::tr("Date")},
                    {title, QStringLiteral("%1  %2").arg(sheet, page <= 0 ? QObject::tr("Sections") : QObject::tr("Wall sections")),
                     QObject::tr("As noted"), QDate::currentDate().toString(Qt::ISODate)});
    return true;
}

namespace {

// One detail in its cell: the largest standard scale where the drawing and its
// callouts fit, then a numbered bubble and the title under it.
void paintDetailCell(QPainter &painter, const QRectF &cell, const Project &project, const QString &id, int number, const QString &sheet)
{
    const SectionDrawing d = buildDetail(project, id);
    if (d.empty())
        return;
    const DetailInfo *info = detailInfo(id);
    const double captionH = 34, fontPt = 6.5;
    const auto scales = detailScales(project.unitSystem);
    const DrawingScale *chosen = &scales.back();
    for (const DrawingScale &s : scales) {
        const SectionLayout l = layoutSection(d, s.ptPerMm, fontPt);
        const double h = std::max(l.size().height(), calloutStack(d, l));
        if (l.size().width() <= cell.width() && h + captionH + 8 <= cell.height()) {
            chosen = &s;
            break;
        }
    }
    const SectionLayout l = layoutSection(d, chosen->ptPerMm, fontPt);
    const double h = std::max(l.size().height(), calloutStack(d, l));
    const double top = cell.top() + std::max(4.0, (cell.height() - captionH - h) / 2);
    paintSection(painter, QPointF(cell.left() + std::max(0.0, (cell.width() - l.size().width()) / 2), top), d, l);

    // Bubble: detail number over sheet number, then the title and scale.
    painter.save();
    const double capY = cell.bottom() - captionH + 4, r = 13;
    const QPointF c(cell.left() + r + 4, capY + r);
    painter.setPen(QPen(Qt::black, 0.9));
    painter.setBrush(Qt::white);
    painter.drawEllipse(c, r, r);
    painter.drawLine(QPointF(c.x() - r, c.y()), QPointF(c.x() + r, c.y()));
    painter.setFont(sectionFont(8.5, true));
    painter.drawText(QRectF(c.x() - r, c.y() - r, 2 * r, r), Qt::AlignCenter, QString::number(number));
    painter.setFont(sectionFont(6));
    painter.drawText(QRectF(c.x() - r, c.y(), 2 * r, r), Qt::AlignCenter, sheet);
    const QRectF text(c.x() + r + 6, capY, cell.right() - c.x() - r - 6, captionH);
    painter.setFont(sectionFont(9, true));
    const QFontMetricsF fm(painter.font());
    const QString title = fm.elidedText((info ? info->title : id).toUpper(), Qt::ElideRight, text.width());
    painter.drawText(QRectF(text.left(), text.top(), text.width(), 13), Qt::AlignLeft | Qt::AlignVCenter, title);
    painter.drawLine(QPointF(text.left(), text.top() + 14), QPointF(text.right(), text.top() + 14));
    painter.setFont(sectionFont(7));
    painter.drawText(QRectF(text.left(), text.top() + 15, text.width(), 11), Qt::AlignLeft | Qt::AlignVCenter,
                     QStringLiteral("%1   ·   %2").arg(chosen->label, id));
    painter.restore();
}

} // namespace

void paintDetailsSheet(QPainter &painter, const QRectF &printable, const Project &project, const QStringList &ids, int firstNumber,
                       const QString &title, const QString &sheet)
{
    const double noteH = 30;
    const QRectF area = printable.adjusted(0, 0, 0, -kTitleBlockHeight - 8 - noteH);
    const int cols = 2, rows = 2;
    const double cw = area.width() / cols, ch = area.height() / rows;
    for (int i = 0; i < ids.size() && i < cols * rows; ++i) {
        const QRectF cell(area.left() + (i % cols) * cw + 8, area.top() + (i / cols) * ch + 6, cw - 16, ch - 12);
        paintDetailCell(painter, cell, project, ids[i], firstNumber + i, sheet);
    }
    painter.save();
    painter.setPen(QPen(Qt::black, 0.5));
    painter.drawLine(QPointF(area.left() + cw, area.top() + 8), QPointF(area.left() + cw, area.bottom() - 8));
    painter.drawLine(QPointF(area.left() + 8, area.top() + ch), QPointF(area.right() - 8, area.top() + ch));
    painter.setFont(sectionFont(7.5));
    painter.drawText(QRectF(area.left(), area.bottom() + 4, area.width(), noteH - 4), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                     QObject::tr("NOTE: %1").arg(detailNote(project)));
    painter.restore();
    paintTitleBlock(painter, printable, {QObject::tr("Project"), QObject::tr("Sheet"), QObject::tr("Scale"), QObject::tr("Date")},
                    {title, QStringLiteral("%1  %2").arg(sheet, QObject::tr("Construction details")), QObject::tr("As noted"),
                     QDate::currentDate().toString(Qt::ISODate)});
}

QPixmap detailPreview(const Project &project, const QString &id, QSize size, qreal dpr)
{
    return sectionPreview(buildDetail(project, id), size, dpr);
}

QPixmap sectionPreview(const SectionDrawing &d, QSize size, qreal dpr)
{
    QPixmap pm(size * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::white);
    if (d.empty())
        return pm;
    const double fontPt = 7.5;
    const SectionLayout probe = layoutSection(d, 1.0, fontPt);
    const double cols = probe.size().width() - probe.drawing.width();
    const double k = std::min((size.width() - 30 - cols) / (d.xMax - d.xMin), (size.height() - 30) / (d.yMax - d.yMin));
    const SectionLayout l = layoutSection(d, std::max(0.01, k), fontPt);
    QPainter p(&pm);
    paintSection(p, QPointF((size.width() - l.size().width()) / 2, (size.height() - l.size().height()) / 2), d, l);
    return pm;
}

namespace {

bool exportSectionsPdf(const Project &project, const QString &title, const QString &path, QString *error)
{
    QPdfWriter pdf(path);
    pdf.setResolution(72);
    pdf.setPageLayout(QPageLayout(sheetSize(project.unitSystem), QPageLayout::Landscape, QMarginsF(36, 36, 36, 36)));
    pdf.setTitle(title);
    pdf.setCreator(QStringLiteral("HewnHome"));
    QPainter painter;
    if (!painter.begin(&pdf)) {
        *error = QObject::tr("Could not write the PDF to %1.").arg(path);
        return false;
    }
    const QRectF page = pdf.pageLayout().paintRect(QPageLayout::Point);
    const bool ok = paintSectionsSheet(painter, QRectF(0, 0, page.width(), page.height()), project, title, QStringLiteral("A-3"));
    const int pages = sectionsPages(project);
    for (int i = 1; ok && i < pages; ++i) {
        pdf.newPage();
        paintSectionsSheet(painter, QRectF(0, 0, page.width(), page.height()), project, title, QStringLiteral("A-%1").arg(3 + i), i);
    }
    painter.end();
    if (!ok)
        *error = QObject::tr("There is nothing to cut through yet. Draw the first floor's exterior walls first.");
    return ok;
}

} // namespace

SectionsDialog::SectionsDialog(const Project &project, const QString &planName, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Sections"));
    resize(1100, 700);
    auto *layout = new QVBoxLayout(this);
    auto *tabs = new QTabWidget(this);
    layout->addWidget(tabs, 1);
    const QSize view(1040, 600);
    std::vector<SectionDrawing> drawings{buildingSection(project, defaultSectionCut(project))};
    QStringList names{tr("Building section")};
    const std::vector<WallSectionType> types = wallSectionTypes(project);
    const auto refs = detailRefs(project);
    for (size_t i = 0; i < types.size(); ++i) {
        drawings.push_back(wallSectionDrawing(project, types[i]));
        addDetailReferences(drawings.back(), refs);
        names << QStringLiteral("%1  %2").arg(wallSectionLetter(int(i)), types[i].title);
    }
    if (types.empty()) {
        drawings.push_back(wallSectionDetail(project));
        names << tr("Typical wall section");
    }
    for (size_t i = 0; i < drawings.size(); ++i) {
        auto *label = new QLabel(tabs);
        label->setAlignment(Qt::AlignCenter);
        label->setStyleSheet(QStringLiteral("background: white; color: black;"));
        const SectionDrawing &d = drawings[i];
        if (d.empty()) {
            label->setText(tr("Draw the first floor's exterior walls, and the sections appear here."));
        } else {
            const double fontPt = 8;
            const SectionLayout probe = layoutSection(d, 1.0, fontPt);
            const double cols = probe.size().width() - probe.drawing.width();
            const double k = std::min((view.width() - 40 - cols) / (d.xMax - d.xMin), (view.height() - 60) / (d.yMax - d.yMin));
            const SectionLayout l = layoutSection(d, k, fontPt);
            const qreal dpr = devicePixelRatioF();
            QPixmap pm(view * dpr);
            pm.setDevicePixelRatio(dpr);
            pm.fill(Qt::white);
            QPainter p(&pm);
            paintSection(p, QPointF((view.width() - l.size().width()) / 2, (view.height() - l.size().height()) / 2), d, l);
            p.end();
            label->setPixmap(pm);
        }
        tabs->addTab(label, names[int(i)]);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton *pdf = buttons->addButton(tr("Save as PDF…"), QDialogButtonBox::ActionRole);
    pdf->setEnabled(!drawings[0].empty());
    connect(pdf, &QPushButton::clicked, this, [this, &project, planName] {
        const QString path = QFileDialog::getSaveFileName(
            this, tr("Save sections"),
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') + planName + tr(" sections.pdf"),
            tr("PDF (*.pdf)"));
        if (path.isEmpty())
            return;
        QString error;
        if (!exportSectionsPdf(project, planName, path, &error))
            QMessageBox::warning(this, tr("Save sections"), error);
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}
