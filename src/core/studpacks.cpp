#include "studpacks.h"

#include "materials.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace hewn {

namespace {

constexpr double kKerf = 25.4 / 8;      // a saw cut
constexpr double kEighth = 25.4 / 8;
constexpr double kLap = units::inches(48);  // cap plate joints lap the plate joints below by 4'

double eighths(double mm) { return std::round(mm / kEighth) * kEighth; }

QString feetText(double mm) { return QStringLiteral("%1'").arg(std::lround(mm / units::kMmPerFoot)); }

QString lengthText(double mm, units::System system)
{
    return system == units::System::Metric ? QStringLiteral("%1 mm").arg(std::lround(mm)) : units::formatInches(mm, system);
}

QString csvField(QString s)
{
    if (s.contains(QLatin1Char(',')) || s.contains(QLatin1Char('"')) || s.contains(QLatin1Char('\n')))
        s = QLatin1Char('"') + s.replace(QLatin1String("\""), QLatin1String("\"\"")) + QLatin1Char('"');
    return s;
}

QString csvRow(const QStringList &fields)
{
    QStringList out;
    for (const QString &f : fields)
        out << csvField(f);
    return out.join(QLatin1Char(',')) + QLatin1Char('\n');
}

// Dimensional lumber ("2x6", "2x10") is bought by the board; anything else
// (LVL, PSL, glulam, steel) by the foot.
bool dimensional(const QString &stock)
{
    static const QStringList sizes{QStringLiteral("2x4"), QStringLiteral("2x6"), QStringLiteral("2x8"), QStringLiteral("2x10"),
                                   QStringLiteral("2x12")};
    return sizes.contains(stock);
}

int stockRank(const QString &stock)
{
    static const QStringList sizes{QStringLiteral("2x4"), QStringLiteral("2x6"), QStringLiteral("2x8"), QStringLiteral("2x10"),
                                   QStringLiteral("2x12")};
    const int i = int(sizes.indexOf(stock));
    return i < 0 ? 100 : i;
}

int partRank(const QString &part)
{
    static const QStringList order{QStringLiteral("Bottom plate"), QStringLiteral("Top plate"),     QStringLiteral("Top plate (cap)"),
                                   QStringLiteral("Stud"),         QStringLiteral("Panel end stud"), QStringLiteral("King stud"),
                                   QStringLiteral("Jack stud"),    QStringLiteral("Header"),        QStringLiteral("Header ply"),
                                   QStringLiteral("Rough sill"),   QStringLiteral("Cripple"),       QStringLiteral("Corner backer"),
                                   QStringLiteral("T backer"),     QStringLiteral("Fire block")};
    const int i = int(order.indexOf(part));
    return i < 0 ? 100 : i;
}

// The precut stud length a piece can be cut from with little waste, or 0.
double precutFor(const PackPiece &pc)
{
    using K = FramePiece::Kind;
    if (!pc.vertical || !dimensional(pc.stock) || pc.kind == K::Jack || pc.kind == K::Cripple)
        return 0.0;
    for (double p : precutStudLengths())
        if (p - pc.length >= -0.5 && p - pc.length <= units::inches(1.5))
            return p;
    return 0.0;
}

QString precutText(double mm) { return units::formatInches(mm) + QStringLiteral(" precut"); }

// Cuts a run [a, b] at the given breaks.
std::vector<std::pair<double, double>> splitRun(double a, double b, const std::vector<double> &breaks)
{
    std::vector<std::pair<double, double>> out;
    double from = a;
    for (double x : breaks)
        if (x > from + 1.0 && x < b - 1.0) {
            out.push_back({from, x});
            from = x;
        }
    out.push_back({from, b});
    return out;
}

// Breaks for runs no longer than `max`, each at least a foot long.
std::vector<double> evenBreaks(double length, double max)
{
    std::vector<double> out;
    const int n = int(std::ceil(length / max - 1e-6));
    for (int k = 1; k < n; ++k)
        out.push_back(length * k / n);
    return out;
}

void packBoards(StudPack &pack)
{
    // First fit, longest first, into boards up to 16' (longer pieces get a board
    // their own length); each board is then cut back to the shortest that holds it.
    std::map<QString, std::vector<double>> byStock;
    for (const PackPiece &pc : pack.pieces)
        if (dimensional(pc.stock) && precutFor(pc) == 0.0)
            byStock[pc.stock].push_back(eighths(pc.length));
    const auto &lengths = standardLumberLengths();
    for (auto &[stock, cuts] : byStock) {
        std::sort(cuts.begin(), cuts.end(), std::greater<>());
        std::vector<PackBoard> boards;
        std::vector<double> capacity;
        for (double c : cuts) {
            bool placed = false;
            for (size_t i = 0; i < boards.size() && !placed; ++i) {
                double used = 0;
                for (double x : boards[i].cuts)
                    used += x + kKerf;
                if (used + c <= capacity[i] + 0.01) {
                    boards[i].cuts.push_back(c);
                    placed = true;
                }
            }
            if (placed)
                continue;
            double cap = units::feet(16);
            if (c > cap)
                cap = *std::find_if(lengths.begin(), lengths.end(), [&](double l) { return l >= c - 0.01; });
            boards.push_back({stock, cap, {c}});
            capacity.push_back(cap);
        }
        for (PackBoard &b : boards) {
            double used = 0;
            for (size_t i = 0; i < b.cuts.size(); ++i)
                used += b.cuts[i] + (i + 1 < b.cuts.size() ? kKerf : 0.0);
            b.length = *std::find_if(lengths.begin(), lengths.end(), [&](double l) { return l >= used - 0.01; });
        }
        std::sort(boards.begin(), boards.end(), [](const PackBoard &a, const PackBoard &b) { return a.length > b.length; });
        pack.boards.insert(pack.boards.end(), boards.begin(), boards.end());
    }
}

StudPack makePack(const Project &p, const WallFramingElevation &e, double maxPanel)
{
    using K = FramePiece::Kind;
    StudPack pack;
    pack.mark = e.mark;
    pack.title = e.title;
    pack.stud = e.stud;
    pack.wall = e.wall;
    pack.level = e.level;
    pack.length = e.length;
    pack.height = e.height;
    pack.openings = e.openings;
    if (const Level *l = p.level(e.level))
        pack.floor = l->name;
    const double t = kStudThickness;

    // Panel breaks: at the outside face of a full-height stud, so the next
    // panel starts with an end stud of its own. Never through an opening.
    std::vector<double> candidates;
    for (const FramePiece &pc : e.pieces)
        if ((pc.kind == K::Stud || pc.kind == K::King) && pc.z0 < t + 1.0)
            candidates.push_back(pc.to);
    std::sort(candidates.begin(), candidates.end());
    std::vector<double> breaks;
    double x0 = 0;
    while (e.length - x0 > maxPanel + 0.5) {
        // Even panels: aim for the rest split into as few panels as it takes, all about the same length.
        const int n = int(std::ceil((e.length - x0) / maxPanel - 1e-6));
        const double target = x0 + (e.length - x0) / n;
        double best = -1;
        for (double c : candidates)
            if (c - x0 <= maxPanel + 0.5 && c - x0 >= units::feet(2) && e.length - c <= (n - 1) * maxPanel + 0.5 &&
                (best < 0 || std::abs(c - target) < std::abs(best - target)))
                best = c;
        if (best < 0)  // the openings are in the way of even panels: the longest that ends at a stud
            for (double c : candidates)
                if (c - x0 <= maxPanel + 0.5 && c - x0 >= units::feet(2) && e.length - c >= units::feet(2))
                    best = c;
        if (best < 0) {
            // No stud to break at: a straight cut (the shop adds studs), clear of any rough opening.
            best = x0 + maxPanel;
            for (const auto &o : e.openings)
                if (best > o.x0 - t && best < o.x1 + t && o.x0 - t > x0 + units::feet(2))
                    best = o.x0 - t;
        }
        breaks.push_back(best);
        x0 = best;
    }
    std::vector<double> edges{0.0};
    edges.insert(edges.end(), breaks.begin(), breaks.end());
    edges.push_back(e.length);
    const bool split = edges.size() > 2;
    for (size_t i = 0; i + 1 < edges.size(); ++i)
        pack.panels.push_back({split ? QStringLiteral("%1-%2").arg(e.mark, QChar(QLatin1Char('A').unicode() + int(i))) : e.mark,
                               edges[i], edges[i + 1]});
    auto panelAt = [&](double x) {
        for (size_t i = 0; i < pack.panels.size(); ++i)
            if (x < pack.panels[i].x1 - 0.01 || i + 1 == pack.panels.size())
                return int(i);
        return 0;
    };

    // Header stock from the labels over each header.
    auto headerSizeAt = [&](double from) {
        for (const auto &l : e.labels)
            if (std::abs(l.x0 - from) < 1.0)
                return l.text;
        return QString();
    };

    const double plateTop = e.height - 2 * t;
    for (const FramePiece &pc : e.pieces) {
        const bool vertical = pc.vertical();
        PackPiece base;
        base.kind = pc.kind;
        base.part = framePieceName(pc.kind);
        base.stock = e.stud;
        base.vertical = vertical;
        base.x = pc.from;
        base.z = pc.z0;
        if (pc.kind == K::BottomPlate || pc.kind == K::TopPlate) {
            const bool cap = pc.kind == K::TopPlate && pc.z0 > plateTop + t / 2;
            std::vector<double> at = breaks;
            if (cap) {
                // The cap plate laps the joints below, nailed on once the panels stand.
                base.part = QStringLiteral("Top plate (cap)");
                at.clear();
                for (double b : breaks) {
                    const double prev = at.empty() ? 0.0 : at.back();
                    at.push_back(b - kLap >= prev + units::feet(2) ? b - kLap : b + kLap);
                }
                std::vector<double> more;
                double from = 0;
                at.push_back(e.length);
                for (double b : at) {
                    for (double x : evenBreaks(b - from, maxPanel))
                        more.push_back(from + x);
                    from = b;
                }
                at.pop_back();
                at.insert(at.end(), more.begin(), more.end());
                std::sort(at.begin(), at.end());
            } else if (!split) {
                // A wall in one piece longer than the longest board: plates spliced.
                at = evenBreaks(e.length, kMaxPanel);
            }
            for (const auto &[a, b] : splitRun(pc.from, pc.to, at)) {
                PackPiece piece = base;
                piece.x = a;
                piece.length = b - a;
                piece.panel = cap ? -1 : panelAt((a + b) / 2);
                pack.pieces.push_back(piece);
            }
            continue;
        }
        if (pc.kind == K::Header) {
            const QString size = headerSizeAt(pc.from);
            const HeaderOption *o = headerOption(size);
            base.length = pc.to - pc.from;
            base.panel = panelAt((pc.from + pc.to) / 2);
            if (o && *o->stock) {
                base.part = o->plies > 1 ? QStringLiteral("Header ply") : QStringLiteral("Header");
                base.stock = QString::fromLatin1(o->stock);
                for (int k = 0; k < o->plies; ++k)
                    pack.pieces.push_back(base);
            } else {
                base.stock = o ? QString::fromLatin1(o->material) : size;
                for (int k = 0; k < (o ? o->plies : 1); ++k)
                    pack.pieces.push_back(base);
            }
            continue;
        }
        double from = pc.from;
        if (pc.kind == K::FireBlock)
            for (double b : breaks)
                if (std::abs(from - b) < 1.0)
                    from += t;  // the next panel's end stud is there
        base.x = from;
        base.length = vertical ? pc.z1 - pc.z0 : pc.to - from;
        base.panel = panelAt(vertical ? (pc.from + pc.to) / 2 : (from + pc.to) / 2);
        if (base.length > 1.0)
            pack.pieces.push_back(base);
    }
    // An end stud at the start of each panel after a break.
    for (size_t i = 1; i < pack.panels.size(); ++i) {
        PackPiece end;
        end.kind = K::Stud;
        end.part = QStringLiteral("Panel end stud");
        end.stock = e.stud;
        end.vertical = true;
        end.x = pack.panels[i].x0;
        end.z = t;
        end.length = plateTop - t;
        end.panel = int(i);
        pack.pieces.push_back(end);
    }
    std::stable_sort(pack.pieces.begin(), pack.pieces.end(), [](const PackPiece &a, const PackPiece &b) {
        if (a.panel != b.panel)
            return (a.panel < 0 ? 1000 : a.panel) < (b.panel < 0 ? 1000 : b.panel);
        return a.x < b.x - 0.01 || (std::abs(a.x - b.x) <= 0.01 && a.z < b.z);
    });

    // The cut list.
    for (const PackPiece &pc : pack.pieces) {
        const double len = eighths(pc.length);
        QString source;
        if (const double pre = precutFor(pc); pre > 0)
            source = precutText(pre);
        else if (dimensional(pc.stock))
            source = QStringLiteral("Board");
        else
            source = QStringLiteral("By the foot");
        auto it = std::find_if(pack.lines.begin(), pack.lines.end(), [&](const PackLine &l) {
            return l.part == pc.part && l.stock == pc.stock && std::abs(l.length - len) < 0.5 && l.source == source;
        });
        if (it == pack.lines.end())
            pack.lines.push_back({pc.part, pc.stock, len, 1, source});
        else
            ++it->count;
    }
    std::sort(pack.lines.begin(), pack.lines.end(), [](const PackLine &a, const PackLine &b) {
        if (partRank(a.part) != partRank(b.part))
            return partRank(a.part) < partRank(b.part);
        return a.length > b.length;
    });
    packBoards(pack);
    return pack;
}

} // namespace

const std::vector<double> &standardLumberLengths()
{
    static const std::vector<double> lengths{units::feet(8),  units::feet(10), units::feet(12), units::feet(14), units::feet(16),
                                             units::feet(18), units::feet(20), units::feet(22), units::feet(24)};
    return lengths;
}

const std::vector<double> &precutStudLengths()
{
    static const std::vector<double> lengths{units::inches(92.625), units::inches(104.625), units::inches(116.625)};
    return lengths;
}

double PackBoard::waste() const
{
    double used = 0;
    for (double c : cuts)
        used += c;
    return std::max(0.0, length - used - kKerf * double(cuts.size() > 0 ? cuts.size() - 1 : 0));
}

int StudPack::pieceCount() const { return int(pieces.size()); }

int StudPackReport::pieces() const
{
    int n = 0;
    for (const StudPack &p : packs)
        n += p.pieceCount();
    return n;
}

StudPackReport studPacks(const Project &project, double maxPanelLength)
{
    StudPackReport r;
    r.maxPanelLength = std::clamp(maxPanelLength, kMinPanel, kMaxPanel);
    for (const WallFramingElevation &e : wallFramingElevations(project))
        r.packs.push_back(makePack(project, e, r.maxPanelLength));

    // The order: precut studs and boards by stock and length, engineered by the foot, each by floor.
    struct Key {
        QString stock, what;
        double length;
        QString unit;
        bool operator<(const Key &o) const
        {
            if (stockRank(stock) != stockRank(o.stock))
                return stockRank(stock) < stockRank(o.stock);
            if (stock != o.stock)
                return stock < o.stock;
            const bool pre = what.contains(QLatin1String("precut")), opre = o.what.contains(QLatin1String("precut"));
            if (pre != opre)
                return pre;
            return length < o.length;
        }
    };
    std::map<Key, std::vector<std::pair<QString, double>>> totals;  // floors in plan order
    auto addTo = [&](const Key &k, const QString &floor, double q) {
        auto &floors = totals[k];
        auto it = std::find_if(floors.begin(), floors.end(), [&](const auto &f) { return f.first == floor; });
        if (it == floors.end())
            floors.push_back({floor, q});
        else
            it->second += q;
    };
    for (const StudPack &pack : r.packs) {
        for (const PackPiece &pc : pack.pieces)
            if (const double pre = precutFor(pc); pre > 0)
                addTo({pc.stock, units::formatInches(pre) + QStringLiteral(" precut stud"), pre, QStringLiteral("pcs")}, pack.floor, 1);
            else if (!dimensional(pc.stock))
                addTo({pc.stock, QStringLiteral("by the foot"), 0, QStringLiteral("lin ft")}, pack.floor, pc.length / units::kMmPerFoot);
        for (const PackBoard &b : pack.boards)
            addTo({b.stock, feetText(b.length), b.length, QStringLiteral("pcs")}, pack.floor, 1);
    }
    for (const auto &[k, floors] : totals) {
        StockOrderLine line{k.stock, k.what, k.length, 0, k.unit, {}};
        for (const auto &[floor, q] : floors) {
            const double rounded = k.unit == QLatin1String("lin ft") ? std::ceil(q * 1.05) : q;
            line.quantity += rounded;
            line.floors << QStringLiteral("%1: %2").arg(floor.isEmpty() ? QStringLiteral("Floor") : floor, formatQuantity(rounded));
        }
        r.order.push_back(line);
    }
    return r;
}

QString studPacksCsv(const StudPackReport &r, units::System system)
{
    const bool metric = system == units::System::Metric;
    QString out = csvRow({QStringLiteral("Pack"), QStringLiteral("Floor"), QStringLiteral("Wall"), QStringLiteral("Part"),
                          QStringLiteral("Stock"), QStringLiteral("Cut length"), metric ? QStringLiteral("Cut length (mm)") : QStringLiteral("Cut length (in)"),
                          QStringLiteral("Count"), QStringLiteral("Cut from")});
    for (const StudPack &pack : r.packs)
        for (const PackLine &l : pack.lines)
            out += csvRow({pack.mark, pack.floor, pack.title, l.part, l.stock, lengthText(l.length, system),
                           metric ? QString::number(std::lround(l.length)) : QString::number(l.length / 25.4, 'f', 3),
                           QString::number(l.count), l.source});
    out += QLatin1Char('\n');
    out += csvRow({QStringLiteral("Order"), QStringLiteral("Stock"), QStringLiteral("Length"), QStringLiteral("Quantity"), QStringLiteral("Unit"),
                   QStringLiteral("By floor")});
    for (const StockOrderLine &l : r.order)
        out += csvRow({QString(), l.stock, l.what, formatQuantity(l.quantity).remove(QLatin1Char(',')), l.unit, l.floors.join(QStringLiteral("; "))});
    return out;
}

QString panelScheduleCsv(const StudPackReport &r, units::System system)
{
    const bool metric = system == units::System::Metric;
    auto num = [&](double mm) { return metric ? QString::number(std::lround(mm)) : QString::number(mm / 25.4, 'f', 3); };
    const QString u = metric ? QStringLiteral("(mm)") : QStringLiteral("(in)");
    QString out = csvRow({QStringLiteral("Panel"), QStringLiteral("Wall"), QStringLiteral("Floor"), QStringLiteral("Panel length ") + u,
                          QStringLiteral("Panel height ") + u, QStringLiteral("Piece"), QStringLiteral("Part"), QStringLiteral("Stock"),
                          QStringLiteral("Length ") + u, QStringLiteral("Length"), QStringLiteral("X from panel left ") + u,
                          QStringLiteral("Z from bottom ") + u, QStringLiteral("Orientation")});
    for (const StudPack &pack : r.packs) {
        int n = 0;
        for (size_t i = 0; i <= pack.panels.size(); ++i) {
            const bool field = i == pack.panels.size();
            const WallPanel panel = field ? WallPanel{pack.mark + QStringLiteral(" field"), 0, pack.length} : pack.panels[i];
            for (const PackPiece &pc : pack.pieces) {
                if (pc.panel != (field ? -1 : int(i)))
                    continue;
                out += csvRow({panel.mark, pack.mark, pack.floor, num(panel.x1 - panel.x0), num(pack.height), QString::number(++n), pc.part,
                               pc.stock, num(eighths(pc.length)), lengthText(eighths(pc.length), system), num(pc.x - panel.x0), num(pc.z),
                               pc.vertical ? QStringLiteral("Vertical") : QStringLiteral("Horizontal")});
            }
            if (field)
                continue;
            for (const auto &o : pack.openings) {
                const double mid = (o.x0 + o.x1) / 2;
                if (mid < panel.x0 || mid >= panel.x1)
                    continue;
                out += csvRow({panel.mark, pack.mark, pack.floor, num(panel.x1 - panel.x0), num(pack.height), QString(),
                               o.door ? QStringLiteral("Rough opening, door") : QStringLiteral("Rough opening, window"),
                               QStringLiteral("%1 x %2").arg(lengthText(o.x1 - o.x0, system), lengthText(o.z1 - o.z0, system)), num(o.x1 - o.x0),
                               QString(), num(o.x0 - panel.x0), num(o.z0), QString()});
            }
        }
    }
    return out;
}

QString studPacksHtml(const StudPackReport &r, const QString &title, units::System system)
{
    auto len = [&](double mm) { return lengthText(mm, system).toHtmlEscaped(); };
    auto ft = [&](double mm) { return units::formatLength(mm, system, 8).toHtmlEscaped(); };
    QString html = QStringLiteral("<html><body style='font-family: Helvetica, Arial, sans-serif'>");
    html += QStringLiteral("<h2>Stud packs and cut lists: %1</h2>").arg(title.toHtmlEscaped());
    if (r.packs.empty())
        return html + QStringLiteral("<p>Draw some walls and their stud packs appear here.</p></body></html>");
    html += QStringLiteral("<p>%1 walls, %2 pieces. Panels and plates up to %3 long. Each pack is one wall's framing, bundled and "
                           "tagged with its mark (as on the wall framing elevations) and sent to its floor.</p>")
                .arg(r.packs.size())
                .arg(r.pieces())
                .arg(ft(r.maxPanelLength));
    html += QStringLiteral("<h3>Order</h3><table border='1' cellspacing='0' cellpadding='4' style='border-collapse: collapse'>"
                           "<tr style='background:#eee'><th>Stock</th><th>Length</th><th>Quantity</th><th>By floor</th></tr>");
    for (const StockOrderLine &l : r.order)
        html += QStringLiteral("<tr><td>%1</td><td>%2</td><td align='right'>%3 %4</td><td>%5</td></tr>")
                    .arg(l.stock.toHtmlEscaped(), l.what.toHtmlEscaped(), formatQuantity(l.quantity), l.unit, l.floors.join(QStringLiteral(", ")).toHtmlEscaped());
    html += QStringLiteral("</table><p style='color:#555'>Boards are counted from each pack's cutting plan, short pieces nested into the "
                           "offcuts; no extra is added. Engineered lumber is by the foot, plus 5%.</p>");
    for (const StudPack &pack : r.packs) {
        html += QStringLiteral("<h3>%1: %2</h3><p>%3 studs, %4 long, %5 tall, %6 pieces")
                    .arg(pack.mark, pack.title.toHtmlEscaped(), pack.stud, ft(pack.length), ft(pack.height))
                    .arg(pack.pieceCount());
        if (pack.panels.size() > 1) {
            QStringList panels;
            for (const WallPanel &p : pack.panels)
                panels << QStringLiteral("%1 (%2)").arg(p.mark, ft(p.x1 - p.x0));
            html += QStringLiteral("<br>Panels, left to right seen from %1: %2; the cap plate goes on in the field, lapping the joints by 4'")
                        .arg(pack.title.contains(QLatin1String("exterior")) ? QStringLiteral("outside") : QStringLiteral("the front"),
                             panels.join(QStringLiteral(", ")));
        }
        if (!pack.openings.empty()) {
            QStringList ros;
            for (const auto &o : pack.openings)
                ros << QStringLiteral("%1 %2 x %3 at %4").arg(o.door ? QStringLiteral("door") : QStringLiteral("window"), len(o.x1 - o.x0), len(o.z1 - o.z0),
                                                               ft(o.x0));
            html += QStringLiteral("<br>Rough openings: ") + ros.join(QStringLiteral("; "));
        }
        html += QStringLiteral("</p><table border='1' cellspacing='0' cellpadding='3' style='border-collapse: collapse'>"
                               "<tr style='background:#eee'><th>Part</th><th>Stock</th><th>Cut length</th><th>Count</th><th>Cut from</th></tr>");
        for (const PackLine &l : pack.lines)
            html += QStringLiteral("<tr><td>%1</td><td>%2</td><td>%3</td><td align='right'>%4</td><td>%5</td></tr>")
                        .arg(l.part, l.stock.toHtmlEscaped(), len(l.length))
                        .arg(l.count)
                        .arg(l.source.toHtmlEscaped());
        html += QStringLiteral("</table>");
        if (!pack.boards.empty()) {
            html += QStringLiteral("<p><b>Cutting plan</b><br>");
            // Like boards with like cuts together.
            std::vector<std::pair<const PackBoard *, int>> groups;
            for (const PackBoard &b : pack.boards) {
                auto it = std::find_if(groups.begin(), groups.end(), [&](const auto &g) {
                    return g.first->stock == b.stock && std::abs(g.first->length - b.length) < 1 && g.first->cuts == b.cuts;
                });
                if (it == groups.end())
                    groups.push_back({&b, 1});
                else
                    ++it->second;
            }
            for (const auto &[b, n] : groups) {
                QStringList cuts;
                for (double c : b->cuts)
                    cuts << len(c);
                html += QStringLiteral("%1 &times; %2 x %3: %4 (offcut %5)<br>")
                            .arg(n)
                            .arg(b->stock, feetText(b->length), cuts.join(QStringLiteral(", ")), len(b->waste()));
            }
            html += QStringLiteral("</p>");
        }
    }
    return html + QStringLiteral("</body></html>");
}

} // namespace hewn
