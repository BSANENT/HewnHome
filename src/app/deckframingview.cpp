#include "deckframingview.h"

#include "commands.h"
#include "decks.h"
#include "document.h"
#include "pdfexport.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QTextDocument>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using namespace hewn;

namespace {

constexpr double kMargin = 46;      // points around the plan for dimensions and labels
constexpr double kHouseStrip = 610; // mm of house drawn behind a ledger

QFont uiFont(double pt, bool bold = false)
{
    QFont f(QStringLiteral("Helvetica"));
    f.setPointSizeF(std::max(4.0, pt));
    f.setBold(bold);
    return f;
}

QString len(const Project &p, double mm) { return units::formatLength(mm, p.unitSystem); }

// Model mm to paper points.
struct Xf {
    QRectF bounds;
    QPointF origin;
    double k;
    QPointF operator()(Vec2 v) const { return {origin.x() + (v.x - bounds.left()) * k, origin.y() + (bounds.bottom() - v.y) * k}; }
    QPointF dir(Vec2 v) const { return {v.x, -v.y}; }
};

void grow(QRectF &r, Vec2 v)
{
    if (r.isNull()) {
        r = QRectF(v.x, v.y, 0.001, 0.001);
        return;
    }
    r.setLeft(std::min(r.left(), v.x));
    r.setRight(std::max(r.right(), v.x));
    r.setTop(std::min(r.top(), v.y));
    r.setBottom(std::max(r.bottom(), v.y));
}

QPolygonF poly(const Xf &x, const Polygon &p)
{
    QPolygonF out;
    for (const Vec2 &v : p)
        out << x(v);
    return out;
}

// Text centred on `at`, turned to read along `along` (never upside down), on a white backing.
void label(QPainter &painter, QPointF at, const QString &text, QPointF along = {1, 0}, double pt = 6.5, bool bold = false)
{
    double angle = std::atan2(along.y(), along.x()) * 180 / M_PI;
    if (angle > 90.01)
        angle -= 180;
    else if (angle < -90.01)
        angle += 180;
    painter.save();
    painter.translate(at);
    painter.rotate(angle);
    painter.setFont(uiFont(pt, bold));
    const QFontMetricsF fm(painter.font());
    const QRectF r(-fm.horizontalAdvance(text) / 2 - 2, -fm.height() / 2, fm.horizontalAdvance(text) + 4, fm.height());
    painter.fillRect(r, Qt::white);
    painter.setPen(Qt::black);
    painter.drawText(r, Qt::AlignCenter, text);
    painter.restore();
}

void arrowHead(QPainter &painter, QPointF tip, QPointF dir, double size = 4)
{
    const double l = std::hypot(dir.x(), dir.y());
    if (l < 1e-9)
        return;
    const QPointF u = dir / l, n(-u.y(), u.x());
    QPolygonF head;
    head << tip << tip - u * size + n * size * 0.4 << tip - u * size - n * size * 0.4;
    painter.save();
    painter.setBrush(painter.pen().color());
    painter.drawPolygon(head);
    painter.restore();
}

// A dimension between model points a and b, drawn `off` points out along `side` (a paper direction).
void dimension(QPainter &painter, const Xf &x, const Project &p, Vec2 a, Vec2 b, QPointF side, double off)
{
    if (distance(a, b) < 10)
        return;
    const QPointF pa = x(a), pb = x(b);
    const double sl = std::hypot(side.x(), side.y());
    const QPointF n = side / sl;
    const QPointF da = pa + n * off, db = pb + n * off;
    painter.save();
    painter.setPen(QPen(Qt::black, 0.35));
    painter.drawLine(pa + n * 3, da + n * 3);
    painter.drawLine(pb + n * 3, db + n * 3);
    painter.drawLine(da, db);
    const QPointF u = (db - da) / std::max(1e-9, std::hypot(db.x() - da.x(), db.y() - da.y()));
    const QPointF tick = (u + n) * 2.5;
    painter.setPen(QPen(Qt::black, 0.8));
    painter.drawLine(da - tick, da + tick);
    painter.drawLine(db - tick, db + tick);
    painter.restore();
    label(painter, (da + db) / 2 + n * 5, len(p, distance(a, b)), db - da, 6);
}

// The deck's outside edges in paper space, to put dimensions beyond them.
struct Extent {
    double lo, hi;
};
Extent extentAlong(const Polygon &poly, Vec2 axis)
{
    Extent e{1e18, -1e18};
    for (const Vec2 &v : poly) {
        e.lo = std::min(e.lo, dot(v, axis));
        e.hi = std::max(e.hi, dot(v, axis));
    }
    return e;
}

} // namespace

QRectF deckFramingBounds(const Deck &deck, const DeckPlan &plan)
{
    QRectF r;
    for (const Vec2 &v : deck.boundary)
        grow(r, v);
    for (const DeckStairPlan &s : plan.stairs) {
        for (const Vec2 &v : s.footprint)
            grow(r, v);
        for (const Vec2 &v : s.landing)
            grow(r, v);
    }
    const double fr = plan.footingDiameter / 2;
    for (const Vec2 &v : plan.posts) {
        grow(r, v + Vec2{fr, fr});
        grow(r, v - Vec2{fr, fr});
    }
    for (const DeckLine &l : plan.ledger) {
        grow(r, l.a - plan.out * kHouseStrip);
        grow(r, l.b - plan.out * kHouseStrip);
    }
    return r;
}

QSizeF deckFramingSize(const Deck &deck, const DeckPlan &plan, double k)
{
    const QRectF b = deckFramingBounds(deck, plan);
    return {b.width() * k + 2 * kMargin, b.height() * k + 2 * kMargin};
}

void paintDeckFraming(QPainter &painter, QPointF topLeft, const Project &p, const Deck &deck, const DeckPlan &plan, double k)
{
    if (!plan.valid)
        return;
    const Xf x{deckFramingBounds(deck, plan), topLeft + QPointF(kMargin, kMargin), k};
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);

    // The house behind the ledger, hatched.
    for (const DeckLine &l : plan.ledger) {
        const Polygon strip{l.a, l.b, l.b - plan.out * kHouseStrip, l.a - plan.out * kHouseStrip};
        painter.setPen(Qt::NoPen);
        painter.setBrush(QBrush(QColor(0x90, 0x90, 0x90), Qt::BDiagPattern));
        painter.drawPolygon(poly(x, strip));
        label(painter, x((l.a + l.b) * 0.5 - plan.out * (kHouseStrip * 0.55)), QObject::tr("HOUSE"), x.dir(plan.along), 7, true);
    }

    // Landings and stair footprints under everything else.
    for (const DeckStairPlan &s : plan.stairs) {
        painter.setPen(QPen(Qt::black, 0.5));
        painter.setBrush(QColor(0xe8, 0xe8, 0xe8));
        painter.drawPolygon(poly(x, s.landing));
        painter.setBrush(Qt::white);
        painter.drawPolygon(poly(x, s.footprint));
        for (int t = 1; t < s.risers; ++t) {
            const Vec2 o = s.down * (s.tread * t);
            painter.drawLine(x(s.a + o), x(s.b + o));
        }
        // Stringers, dashed.
        painter.setPen(QPen(QColor(0x80, 0x50, 0x20), 0.6, Qt::DashLine));
        const Vec2 across = (s.b - s.a).normalized();
        for (int i = 0; i < s.stringers; ++i) {
            const double at = s.stringers > 1 ? 19 + (s.width - 38) * i / (s.stringers - 1) : s.width / 2;
            painter.drawLine(x(s.a + across * at), x(s.a + across * at + s.down * s.run));
        }
        painter.setPen(QPen(Qt::black, 0.6));
        const Vec2 mid = (s.a + s.b) * 0.5;
        painter.drawLine(x(mid + s.down * (s.tread * 0.5)), x(mid + s.down * (s.run - s.tread * 0.3)));
        arrowHead(painter, x(mid + s.down * (s.run - s.tread * 0.3)), x.dir(s.down));
        label(painter, x(mid + s.down * (s.run * 0.5)),
              QObject::tr("DN %1R @ %2").arg(s.risers).arg(units::formatInches(s.riser, p.unitSystem)), x.dir(across), 5.5);
        label(painter, x(mid + s.down * (s.run + units::inches(18))), QObject::tr("CONC. LANDING"), x.dir(across), 5);
    }

    // Footings, dashed circles, then the deck outline.
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(0x55, 0x55, 0x55), 0.5, Qt::DashLine));
    const double fr = plan.footingDiameter / 2 * k;
    for (const Vec2 &v : plan.posts)
        painter.drawEllipse(x(v), fr, fr);
    painter.setPen(QPen(Qt::black, 0.5));
    painter.drawPolygon(poly(x, deck.boundary));

    // Joists.
    painter.setPen(QPen(QColor(0x30, 0x30, 0x30), 0.45));
    for (const DeckLine &l : plan.joists)
        painter.drawLine(x(l.a), x(l.b));
    // Blocking: a double line, the way solid blocking reads.
    painter.setPen(QPen(QColor(0x30, 0x30, 0x30), 0.4));
    for (const DeckLine &l : plan.blocking) {
        const QPointF o = x.dir(plan.out) * 0.9;
        painter.drawLine(x(l.a) + o, x(l.b) + o);
        painter.drawLine(x(l.a) - o, x(l.b) - o);
    }
    // Rim and ledger.
    painter.setPen(QPen(Qt::black, 1.6, Qt::SolidLine, Qt::FlatCap));
    for (const DeckLine &l : plan.rim)
        painter.drawLine(x(l.a), x(l.b));
    painter.setPen(QPen(Qt::black, 2.6, Qt::SolidLine, Qt::FlatCap));
    for (const DeckLine &l : plan.ledger)
        painter.drawLine(x(l.a), x(l.b));
    // Beams: heavy dashed.
    painter.setPen(QPen(QColor(0x1f, 0x4e, 0x99), 2.2, Qt::DashLine, Qt::FlatCap));
    for (const DeckBeamRow &b : plan.beams)
        painter.drawLine(x(b.line.a), x(b.line.b));
    // Posts.
    painter.setPen(QPen(Qt::black, 0.5));
    painter.setBrush(QColor(0x3a, 0x3a, 0x3a));
    const double pw = std::max(2.0, plan.postWidth * k);
    for (const Vec2 &v : plan.posts)
        painter.drawRect(QRectF(x(v) - QPointF(pw / 2, pw / 2), QSizeF(pw, pw)));
    // Guards: a line just inside the edge.
    painter.setPen(QPen(QColor(0x0b, 0x6e, 0x4f), 1.2));
    for (const DeckLine &g : plan.guards) {
        const Vec2 d = (g.b - g.a).normalized();
        Vec2 n = d.perpendicular();
        if (!containsPoint(deck.boundary, (g.a + g.b) * 0.5 + n * 20.0))
            n = n * -1.0;
        painter.drawLine(x(g.a + n * 45.0), x(g.b + n * 45.0));
    }

    // Labels.
    const QPointF alongP = x.dir(plan.along), outP = x.dir(plan.out);
    const Extent ea = extentAlong(deck.boundary, plan.along), eo = extentAlong(deck.boundary, plan.out);
    if (!plan.joists.empty()) {
        // A span arrow across the middle joist bay, with the joist call-out on it.
        const DeckLine &j = plan.joists[plan.joists.size() / 2];
        const Vec2 off = plan.along * (plan.spacing / 2);
        painter.setPen(QPen(Qt::black, 0.6));
        painter.drawLine(x(j.a + off), x(j.b + off));
        arrowHead(painter, x(j.a + off), x(j.a + off) - x(j.b + off));
        arrowHead(painter, x(j.b + off), x(j.b + off) - x(j.a + off));
        label(painter, x((j.a + j.b) * 0.5 + off),
              QObject::tr("%1 JOISTS @ %2 O.C.").arg(plan.joistSize, units::formatInches(plan.spacing, p.unitSystem)), outP, 6.5, true);
    }
    for (const DeckLine &l : plan.ledger)
        label(painter, x((l.a + l.b) * 0.5 + plan.out * 150.0),
              QObject::tr("%1 LEDGER, 1/2\" LAGS @ %2 STAGG.").arg(plan.joistSize, units::formatInches(plan.ledgerFastenerSpacing, p.unitSystem)),
              alongP, 5.5);
    for (size_t i = 0; i < plan.beams.size(); ++i) {
        const DeckBeamRow &b = plan.beams[i];
        const double t = plan.posts.size() > 1 ? 0.5 : 0.3;
        Vec2 at = b.line.a + (b.line.b - b.line.a) * t;
        // Between posts, not on one.
        for (const Vec2 &q : plan.posts)
            if (distance(q, at) < plan.footingDiameter)
                at = at + plan.along * plan.footingDiameter;
        label(painter, x(at - plan.out * 170.0), (plan.flushBeam ? QObject::tr("%1 FLUSH BEAM") : QObject::tr("%1 BEAM")).arg(plan.beamName), alongP, 6, true);
    }
    if (!plan.posts.empty()) {
        const Vec2 q = plan.posts.front();
        const QPointF at = x(q) + outP * (fr + 12);
        label(painter, at, QObject::tr("%1 POST ON %2Ø FTG., TYP.").arg(plan.postSize, units::formatInches(plan.footingDiameter, p.unitSystem)),
              {1, 0}, 5.5);
    }

    // Dimensions: overall along and out, the beam lines from the house edge, and the posts along the first beam.
    const Vec2 o0 = plan.along * ea.lo, o1 = plan.along * ea.hi;
    const Vec2 farOut = plan.out * eo.hi, nearOut = plan.out * eo.lo;
    double outerOff = 18;
    for (const DeckStairPlan &s : plan.stairs)
        if (dot(s.down, plan.out) > 0.5)
            outerOff = std::max(outerOff, (s.run + units::inches(36)) * k + 14);
    dimension(painter, x, p, o0 + farOut, o1 + farOut, outP, outerOff + 14);
    // Post spacing along the outer beam.
    if (!plan.beams.empty()) {
        const DeckBeamRow &b = plan.beams.back();
        std::vector<double> stops{ea.lo, ea.hi};
        for (const Vec2 &q : plan.posts)
            if (std::abs(dot(q, plan.out) - dot(b.line.a, plan.out)) < 10)
                stops.push_back(dot(q, plan.along));
        std::sort(stops.begin(), stops.end());
        for (size_t i = 0; i + 1 < stops.size(); ++i)
            dimension(painter, x, p, plan.along * stops[i] + farOut, plan.along * stops[i + 1] + farOut, outP, outerOff);
    }
    // Out from the house: beam rows, then the overall.
    std::vector<double> rows{eo.lo, eo.hi};
    for (const DeckBeamRow &b : plan.beams)
        rows.push_back(dot(b.line.a, plan.out));
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end(), [](double a, double b) { return std::abs(a - b) < 1; }), rows.end());
    const QPointF side = alongP;  // dimensions on the right end
    if (rows.size() > 2)
        for (size_t i = 0; i + 1 < rows.size(); ++i)
            dimension(painter, x, p, plan.out * rows[i] + o1, plan.out * rows[i + 1] + o1, side, 18);
    dimension(painter, x, p, nearOut + o1, farOut + o1, side, 32);
    painter.restore();
}

void paintDeckFramingSheet(QPainter &painter, const QRectF &printable, const Project &project, const Deck &deck, const QString &title,
                           const QString &sheet)
{
    const DeckPlan plan = deckPlan(project, deck);
    const QRectF area = printable.adjusted(0, 0, 0, -kTitleBlockHeight - 12);
    const double notesW = std::min(260.0, area.width() * 0.3);
    const QRectF drawArea(area.left(), area.top() + 20, area.width() - notesW - 16, area.height() - 20);
    const auto scales = drawingScales(project.unitSystem);
    const DrawingScale *chosen = &scales.back();
    for (const DrawingScale &s : scales) {
        const QSizeF size = deckFramingSize(deck, plan, s.ptPerMm);
        if (size.width() <= drawArea.width() && size.height() <= drawArea.height()) {
            chosen = &s;
            break;
        }
    }
    const QString name = deck.name.isEmpty() ? QObject::tr("Deck") : deck.name;
    painter.save();
    painter.setPen(Qt::black);
    painter.setFont(uiFont(11, true));
    painter.drawText(QPointF(area.left(), area.top() + 12), QObject::tr("%1 FRAMING PLAN").arg(name.toUpper()));
    painter.setFont(uiFont(7));
    painter.drawText(QPointF(area.left() + 4 + QFontMetricsF(uiFont(11, true)).horizontalAdvance(QObject::tr("%1 FRAMING PLAN").arg(name.toUpper())) + 8,
                             area.top() + 12),
                     QObject::tr("Scale %1").arg(chosen->label));
    painter.restore();
    const QSizeF size = deckFramingSize(deck, plan, chosen->ptPerMm);
    paintDeckFraming(painter, QPointF(drawArea.left() + (drawArea.width() - size.width()) / 2, drawArea.top() + (drawArea.height() - size.height()) / 2),
                     project, deck, plan, chosen->ptPerMm);

    // Schedule and notes on the right.
    auto esc = [](const QString &s) { return s.toHtmlEscaped(); };
    const auto sys = project.unitSystem;
    QString html = QStringLiteral("<h3>%1</h3><table cellspacing='0' cellpadding='2' border='1' style='border-collapse:collapse' width='100%'>")
                       .arg(QObject::tr("Deck schedule"));
    auto row = [&](const QString &k, const QString &v) { html += QStringLiteral("<tr><td><b>%1</b></td><td>%2</td></tr>").arg(esc(k), esc(v)); };
    row(QObject::tr("Surface"), QObject::tr("%1 above grade at most, %2").arg(units::formatLength(plan.highest, sys), deckBoardsName(deck.boards)));
    row(QObject::tr("Joists"), QObject::tr("%1 @ %2 o.c., %3 span").arg(plan.joistSize, units::formatInches(plan.spacing, sys), units::formatLength(plan.span, sys)));
    row(QObject::tr("Beam"), QObject::tr("%1, %n row(s)", nullptr, int(plan.beams.size())).arg(plan.beamName));
    row(QObject::tr("Posts"), QObject::tr("%1, %n total", nullptr, int(plan.posts.size())).arg(plan.postSize));
    row(QObject::tr("Footings"), QObject::tr("%1 dia. × %2 deep").arg(units::formatInches(plan.footingDiameter, sys), units::formatLength(plan.footingDepth, sys)));
    row(QObject::tr("Ledger"), plan.ledgered ? QObject::tr("%1, %2 lags").arg(plan.joistSize).arg(plan.ledgerFasteners) : QObject::tr("None, free-standing"));
    for (const DeckStairPlan &s : plan.stairs)
        row(QObject::tr("Stair"), QObject::tr("%1 risers @ %2, %3 wide").arg(s.risers).arg(units::formatInches(s.riser, sys), units::formatLength(s.width, sys)));
    if (!plan.guards.empty())
        row(QObject::tr("Guards"), deckRailName(deck.rail));
    html += QStringLiteral("</table><h3>%1</h3><ol>").arg(QObject::tr("Framing notes"));
    for (const QString &n : plan.notes)
        html += QStringLiteral("<li>%1</li>").arg(esc(n));
    html += QStringLiteral("<li>%1</li></ol>").arg(esc(QObject::tr("Sized from IRC 2021 R507 for southern pine, 40 psf live and 10 psf dead load. Check local amendments and soil.")));
    if (!plan.problems.isEmpty()) {
        html += QStringLiteral("<h3 style='color:#b91c1c'>%1</h3><ul>").arg(QObject::tr("To fix"));
        for (const QString &n : plan.problems)
            html += QStringLiteral("<li style='color:#b91c1c'>%1</li>").arg(esc(n));
        html += QStringLiteral("</ul>");
    }
    QTextDocument doc;
    doc.setDocumentMargin(0);
    doc.setDefaultFont(uiFont(6.5));
    doc.setDefaultStyleSheet(QStringLiteral("body, td, li, h3, b { color: #000000; } h3 { font-size: 8pt; }"));
    doc.setHtml(html);
    doc.setTextWidth(notesW);
    painter.save();
    painter.translate(area.right() - notesW, area.top());
    doc.drawContents(&painter, QRectF(0, 0, notesW, area.height()));
    painter.restore();

    paintTitleBlock(painter, printable, {QObject::tr("Project"), QObject::tr("Sheet"), QObject::tr("Scale"), QObject::tr("Date")},
                    {title, QStringLiteral("%1  %2").arg(sheet, QObject::tr("Deck framing plan")), chosen->label,
                     QDate::currentDate().toString(Qt::ISODate)});
}

// ---------------------------------------------------------------------------------------------
// The deck builder dialog.

namespace {

class DeckPreview : public QWidget {
public:
    DeckPreview(const Project *project, Id id, QWidget *parent) : QWidget(parent), m_project(project), m_id(id)
    {
        setMinimumSize(520, 420);
        setAutoFillBackground(true);
        QPalette pal = palette();
        pal.setColor(QPalette::Window, Qt::white);
        setPalette(pal);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Deck *deck = m_project->deck(m_id);
        if (!deck)
            return;
        const DeckPlan plan = deckPlan(*m_project, *deck);
        QPainter painter(this);
        painter.fillRect(rect(), Qt::white);
        if (!plan.valid) {
            painter.setPen(Qt::black);
            painter.drawText(rect(), Qt::AlignCenter, tr("This deck has no outline to frame."));
            return;
        }
        const QRectF b = deckFramingBounds(*deck, plan);
        const double k = std::min((width() - 2 * kMargin - 8) / std::max(1.0, b.width()), (height() - 2 * kMargin - 8) / std::max(1.0, b.height()));
        const QSizeF size = deckFramingSize(*deck, plan, k);
        paintDeckFraming(painter, QPointF((width() - size.width()) / 2, (height() - size.height()) / 2), *m_project, *deck, plan, k);
    }

private:
    const Project *m_project;
    Id m_id;
};

} // namespace

DeckBuilderDialog::DeckBuilderDialog(Document *doc, Id id, QWidget *parent)
    : QDialog(parent), m_doc(doc), m_id(id), m_work(doc->project()), m_deck(*doc->project().deck(id))
{
    setWindowTitle(tr("Deck builder"));
    resize(1100, 720);
    const auto sys = m_work.unitSystem;
    auto *top = new QHBoxLayout;
    auto *left = new QVBoxLayout;
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    auto combo = [&](auto last, auto nameOf, auto current, auto apply, const QString &label, const QString &tip) {
        using E = decltype(last);
        auto *c = new QComboBox(this);
        for (int i = 0; i <= int(last); ++i)
            c->addItem(nameOf(E(i)), i);
        c->setCurrentIndex(int(current));
        c->setToolTip(tip);
        form->addRow(label, c);
        connect(c, &QComboBox::activated, this, [this, c, apply] {
            apply(deck(), E(c->currentData().toInt()));
            changed();
        });
        return c;
    };
    const Deck &d = *m_work.deck(id);

    if (deckAgainstHouse(m_work, d)) {
        auto *note = new QLabel(tr("An inch below the floor inside; the ground sets how tall the posts are."), this);
        note->setWordWrap(true);
        form->addRow(tr("Surface"), note);
    } else {
        auto *height = new QLineEdit(units::formatLength(d.height, sys), this);
        height->setToolTip(tr("The deck surface above the highest ground under it"));
        form->addRow(tr("Above ground"), height);
        connect(height, &QLineEdit::editingFinished, this, [this, height, sys] {
            if (const auto v = units::parseLength(height->text(), sys); v && *v >= 0 && *v <= units::feet(20))
                deck().height = *v;
            height->setText(units::formatLength(deck().height, sys));
            changed();
        });
    }
    combo(DeckLumber::TwoBy12, deckLumberName, d.joists, [](Deck &dk, DeckLumber v) { dk.joists = v; }, tr("Joists"),
          tr("Auto picks the shallowest joist that spans to the beam (IRC R507.6)"));
    auto *spacing = new QComboBox(this);
    for (int in : {12, 16, 24})
        spacing->addItem(QStringLiteral("%1\" o.c.").arg(in), units::inches(in));
    spacing->setCurrentIndex(std::max(0, spacing->findData(d.joistSpacing)));
    form->addRow(tr("Joist spacing"), spacing);
    connect(spacing, &QComboBox::activated, this, [this, spacing] {
        deck().joistSpacing = spacing->currentData().toDouble();
        changed();
    });
    combo(DeckBeam::Three2x12, deckBeamName, d.beam, [](Deck &dk, DeckBeam v) { dk.beam = v; }, tr("Beam"),
          tr("Auto picks the smallest built-up beam that keeps posts about 8' apart (IRC R507.5)"));
    combo(DeckPost::FourByFour, [](DeckPost v) { return v == DeckPost::SixBySix ? tr("6x6") : tr("4x4"); }, d.post,
          [](Deck &dk, DeckPost v) { dk.post = v; }, tr("Posts"), tr("6x6 posts go to 14' tall, 4x4 to 8' (IRC R507.4)"));
    combo(DeckBoards::Composite, deckBoardsName, d.boards, [](Deck &dk, DeckBoards v) { dk.boards = v; }, tr("Boards"), QString());
    auto *railing = new QCheckBox(tr("Railing on the open sides"), this);
    railing->setChecked(d.railing);
    form->addRow(tr("Railing"), railing);
    connect(railing, &QCheckBox::toggled, this, [this](bool on) {
        deck().railing = on;
        changed();
    });
    combo(DeckRail::Cable, deckRailName, d.rail, [](Deck &dk, DeckRail v) { dk.rail = v; }, tr("Railing style"), QString());
    auto *free = new QCheckBox(tr("Free-standing (no ledger on the house)"), this);
    free->setChecked(d.freestanding);
    free->setToolTip(tr("A beam on posts along the house carries the joists, and nothing is fastened to the house"));
    form->addRow(tr("Support"), free);
    connect(free, &QCheckBox::toggled, this, [this](bool on) {
        deck().freestanding = on;
        changed();
    });
    left->addLayout(form);

    auto *stairs = new QGroupBox(tr("Stairs"), this);
    auto *stairsLayout = new QVBoxLayout(stairs);
    m_stairBox = new QVBoxLayout;
    stairsLayout->addLayout(m_stairBox);
    auto *addStair = new QPushButton(tr("Add stair"), stairs);
    addStair->setToolTip(tr("A stair down from the middle of the longest open side; pick another side below"));
    stairsLayout->addWidget(addStair);
    connect(addStair, &QPushButton::clicked, this, [this] {
        const DeckStair s = suggestDeckStair(m_work, deck());
        if (s.edge < 0)
            return;
        deck().stairs.push_back(s);
        m_work.replaceDeck(m_deck);
        rebuildStairs();
        changed();
    });
    left->addWidget(stairs);

    m_summary = new QLabel(this);
    m_summary->setWordWrap(true);
    m_summary->setTextFormat(Qt::RichText);
    left->addWidget(m_summary);
    m_problems = new QLabel(this);
    m_problems->setWordWrap(true);
    m_problems->setStyleSheet(QStringLiteral("color: #fcd34d;"));
    left->addWidget(m_problems);
    left->addStretch(1);

    auto *leftWidget = new QWidget(this);
    leftWidget->setLayout(left);
    auto *scroll = new QScrollArea(this);
    scroll->setWidget(leftWidget);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMinimumWidth(380);
    scroll->setMaximumWidth(440);
    top->addWidget(scroll);
    m_preview = new DeckPreview(&m_work, id, this);
    top->addWidget(m_preview, 1);

    auto *outer = new QVBoxLayout(this);
    outer->addLayout(top, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(buttons);
    rebuildStairs();
    changed();
}

Deck &DeckBuilderDialog::deck()
{
    return m_deck;
}

void DeckBuilderDialog::rebuildStairs()
{
    while (QLayoutItem *item = m_stairBox->takeAt(0)) {
        if (QWidget *w = item->widget())
            w->deleteLater();  // a control may be the one whose signal got us here
        delete item;
    }
    const Deck d = m_deck;
    const auto sys = m_work.unitSystem;
    for (size_t i = 0; i < d.stairs.size(); ++i) {
        auto *row = new QWidget(this);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        auto *edge = new QComboBox(row);
        for (size_t e = 0; e < d.boundary.size(); ++e) {
            if (deckEdgeAgainstHouse(m_work, d, e))
                continue;
            const double l = distance(d.boundary[e], d.boundary[(e + 1) % d.boundary.size()]);
            edge->addItem(tr("Side %1 (%2)").arg(e + 1).arg(units::formatLength(l, sys)), int(e));
        }
        edge->setCurrentIndex(std::max(0, edge->findData(d.stairs[i].edge)));
        edge->setToolTip(tr("The deck side the stair comes down from"));
        auto *offset = new QLineEdit(units::formatLength(d.stairs[i].offset, sys), row);
        offset->setToolTip(tr("Where the stair's centre is, measured from the start of the side"));
        auto *width = new QLineEdit(units::formatLength(d.stairs[i].width, sys), row);
        width->setToolTip(tr("Stair width; 36\" is the least"));
        auto *remove = new QPushButton(tr("Remove"), row);
        h->addWidget(edge, 2);
        h->addWidget(new QLabel(tr("at"), row));
        h->addWidget(offset, 1);
        h->addWidget(new QLabel(tr("wide"), row));
        h->addWidget(width, 1);
        h->addWidget(remove);
        m_stairBox->addWidget(row);
        connect(edge, &QComboBox::activated, this, [this, i, edge] {
            Deck &dk = deck();
            dk.stairs[i].edge = edge->currentData().toInt();
            const size_t e = size_t(dk.stairs[i].edge);
            const double l = distance(dk.boundary[e], dk.boundary[(e + 1) % dk.boundary.size()]);
            dk.stairs[i].offset = l / 2;
            dk.stairs[i].width = std::min(dk.stairs[i].width, l);
            rebuildStairs();
            changed();
        });
        connect(offset, &QLineEdit::editingFinished, this, [this, i, offset, sys] {
            Deck &dk = deck();
            if (const auto v = units::parseLength(offset->text(), sys); v && *v >= 0)
                dk.stairs[i].offset = *v;
            offset->setText(units::formatLength(dk.stairs[i].offset, sys));
            changed();
        });
        connect(width, &QLineEdit::editingFinished, this, [this, i, width, sys] {
            Deck &dk = deck();
            if (const auto v = units::parseLength(width->text(), sys); v && *v >= units::inches(36) && *v <= units::feet(20))
                dk.stairs[i].width = *v;
            width->setText(units::formatLength(dk.stairs[i].width, sys));
            changed();
        });
        connect(remove, &QPushButton::clicked, this, [this, i] {
            Deck &dk = deck();
            dk.stairs.erase(dk.stairs.begin() + long(i));
            QMetaObject::invokeMethod(this, [this] {
                rebuildStairs();
                changed();
            }, Qt::QueuedConnection);
        });
    }
    if (d.stairs.empty())
        m_stairBox->addWidget(new QLabel(tr("No stairs. Add one to get down to the yard."), this));
}

void DeckBuilderDialog::changed()
{
    // The controls edit m_deck; the plan and preview read it from the working project.
    m_work.replaceDeck(m_deck);
    const Deck *d = m_work.deck(m_id);
    const DeckPlan plan = deckPlan(m_work, *d);
    const auto sys = m_work.unitSystem;
    if (plan.valid) {
        QString s = tr("Surface %1 above the ground at most.<br>").arg(units::formatLength(plan.highest, sys));
        s += tr("<b>%1 joists</b> at %2 on centre, spanning %3 (%4 allowed).<br><b>%5 beam</b>, %n row(s), on ", nullptr,
                       int(plan.beams.size()))
                        .arg(plan.joistSize, units::formatInches(plan.spacing, sys), units::formatLength(plan.span, sys),
                             units::formatLength(plan.allowedSpan, sys), plan.beamName);
        s += tr("%n %1 post(s) on %2 footings.", nullptr, int(plan.posts.size())).arg(plan.postSize, units::formatInches(plan.footingDiameter, sys));
        if (plan.ledgered)
            s += tr("<br>Ledger with %n lag screw(s).", nullptr, plan.ledgerFasteners);
        for (const DeckStairPlan &st : plan.stairs)
            s += tr("<br>Stair: %1 risers at %2.").arg(st.risers).arg(units::formatInches(st.riser, sys));
        m_summary->setText(s);
    } else {
        m_summary->setText(tr("This deck has no outline to frame."));
    }
    m_problems->setText(plan.problems.join(QStringLiteral("\n")));
    m_problems->setVisible(!plan.problems.isEmpty());
    m_preview->update();
}

void DeckBuilderDialog::accept()
{
    const Deck *before = m_doc->project().deck(m_id);
    const Deck *after = m_work.deck(m_id);
    if (before && after) {
        Project old = m_doc->project();
        m_doc->project().replaceDeck(*after);
        m_doc->notifyChanged();
        m_doc->undoStack()->push(new SnapshotCommand(m_doc, tr("Edit deck"), std::move(old), m_doc->project()));
    }
    QDialog::accept();
}
