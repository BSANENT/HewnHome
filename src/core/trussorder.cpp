#include "trussorder.h"

#include "bonusroom.h"
#include "framing.h"
#include "geometry.h"
#include "roof.h"
#include "units.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

namespace hewn {

namespace {

constexpr double kSheathing = 12.7;  // 1/2" roof sheathing over the top chords

double cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }

Polygon planOf(const RoofFace &f)
{
    Polygon out;
    for (const Vec3 &v : f.outline)
        out.push_back({v.x, v.y});
    return out;
}

// A face that ends at a level ridge or step at its top carries trusses down
// its slope; one that rises to a point (a hip end) is framed with jacks.
bool trussFace(const RoofModel &roof, const RoofFace &f)
{
    if (f.outline.size() < 3)
        return false;
    double top = -1e18, bottom = 1e18;
    for (const Vec3 &v : f.outline) {
        top = std::max(top, v.z);
        bottom = std::min(bottom, v.z);
    }
    auto levelEdge = [&](double at, Vec2 &a, Vec2 &b) {
        std::vector<Vec2> pts;
        for (const Vec3 &v : f.outline)
            if (std::abs(v.z - at) < 10.0)
                pts.push_back({v.x, v.y});
        double longest = 0;
        for (size_t i = 0; i < pts.size(); ++i)
            for (size_t j = i + 1; j < pts.size(); ++j)
                if (distance(pts[i], pts[j]) > longest) {
                    longest = distance(pts[i], pts[j]);
                    a = pts[i];
                    b = pts[j];
                }
        return longest;
    };
    Vec2 a, b, c, d;
    const double topLen = levelEdge(top, a, b);
    if (topLen < units::feet(1))
        return false;
    // A Dutch hip's end: its level top stops under the gable, with more roof
    // rising beyond it, and it is narrower at the top than at the eave.
    const double bottomLen = levelEdge(bottom, c, d);
    const Vec2 up = Vec2{f.plane.a, f.plane.b}.normalized();
    double beyond = 0;
    const Vec2 past = (a + b) * 0.5 + up * 150.0;
    if (topLen < 0.85 * bottomLen && roofHeightAt(roof, past, beyond) && beyond > top + 20.0) {
        // Unless the roof beyond slopes the same way (a slope that breaks, as on a gambrel).
        for (const RoofFace &g : roof.faces) {
            Polygon plan;
            for (const Vec3 &v : g.outline)
                plan.push_back({v.x, v.y});
            if (&g != &f && containsPoint(plan, past)) {
                const Vec2 gu = Vec2{g.plane.a, g.plane.b};
                return gu.length() > 0.01 && dot(gu.normalized(), up) > 0.95;
            }
        }
        return false;
    }
    return true;
}

double roundTo(double v, double step) { return std::round(v / step) * step; }

double pitchOf(double slope) { return roundTo(slope * 12.0, 0.5); }

struct Line {
    Vec2 d, across;
    double s = 0;
    bool truss = false;  // a member of it lies on a truss face
};

// Where the line {x : dot(x, across) = s} is inside the polygon, as ranges of dot(x, d).
std::vector<std::pair<double, double>> insideRanges(const Polygon &poly, Vec2 d, Vec2 across, double s)
{
    std::vector<double> ts;
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const Vec2 p = poly[i], q = poly[(i + 1) % n];
        const double sp = dot(p, across) - s, sq = dot(q, across) - s;
        if ((sp < 0) == (sq < 0))
            continue;
        const double u = sp / (sp - sq);
        ts.push_back(dot(p + (q - p) * u, d));
    }
    std::sort(ts.begin(), ts.end());
    std::vector<std::pair<double, double>> out;
    for (size_t i = 0; i + 1 < ts.size(); i += 2)
        if (ts[i + 1] - ts[i] > units::inches(6))
            out.push_back({ts[i], ts[i + 1]});
    return out;
}

} // namespace

QString trussTypeName(TrussRow::Type type)
{
    switch (type) {
    case TrussRow::Type::Common: return QStringLiteral("Common");
    case TrussRow::Type::GableEnd: return QStringLiteral("Gable end");
    case TrussRow::Type::Girder: return QStringLiteral("Hip girder");
    case TrussRow::Type::StepDown: return QStringLiteral("Hip step-down");
    case TrussRow::Type::Mono: return QStringLiteral("Mono");
    case TrussRow::Type::CornerJack: return QStringLiteral("Corner jack");
    case TrussRow::Type::EndJack: return QStringLiteral("End jack");
    case TrussRow::Type::Valley: return QStringLiteral("Valley set");
    case TrussRow::Type::Attic: return QStringLiteral("Room-in-attic");
    }
    return {};
}

int TrussOrder::total() const
{
    int n = 0;
    for (const TrussRow &r : rows)
        n += r.quantity;
    return n;
}

TrussOrder trussOrder(const Project &p)
{
    TrussOrder order;
    order.spacing = roofMemberSpacing(RoofFraming::Trusses);
    order.hipSetback = units::feet(7);
    if (!p.roof.enabled) {
        order.problem = QStringLiteral("The automatic roof is off. Turn it on under Roof to order trusses for it.");
        return order;
    }
    if (p.roof.framing != RoofFraming::Trusses) {
        order.problem = QStringLiteral("The roof is framed with rafters. Choose trusses under Roof to make a truss order.");
        return order;
    }
    if (p.roof.style == RoofStyle::Flat) {
        order.problem = QStringLiteral("A flat roof is framed with joists or floor trusses; there is no pitched truss order to make.");
        return order;
    }
    const RoofModel roof = buildRoof(p);
    if (!roof.valid()) {
        order.problem = QStringLiteral("The exterior walls don't close yet, so there is no roof to order trusses for.");
        return order;
    }
    order.wallTop = roof.wallTop;
    // Bearing walls: the exterior walls of the top floor.
    double thick = 0;
    int walls = 0;
    for (const Wall &w : p.walls())
        if (w.level == roof.level && w.kind == WallKind::Exterior) {
            thick += w.thickness;
            ++walls;
        }
    const double half = walls ? thick / walls / 2 : units::inches(3.25);
    const double heel = std::max(0.0, roof.heel - kSheathing);

    std::vector<bool> isTruss(roof.faces.size());
    bool any = false;
    for (size_t i = 0; i < roof.faces.size(); ++i) {
        const RoofFace &f = roof.faces[i];
        const double slope = Vec2{f.plane.a, f.plane.b}.length();
        isTruss[i] = slope > 0.01 && slope < 1.75 && trussFace(roof, f);  // past 21 in 12 is a wall-like face (Dutch hip, mansard)
        any = any || isTruss[i];
    }
    if (!any) {
        // A pyramid: every face rises to the peak. Trusses run one way, jacks the other.
        for (size_t i = 0; i < roof.faces.size(); ++i) {
            const Vec2 g{roof.faces[i].plane.a, roof.faces[i].plane.b};
            isTruss[i] = g.length() > 0.01 && std::abs(g.x) > std::abs(g.y);
        }
    }
    std::vector<Polygon> plans;
    for (const RoofFace &f : roof.faces)
        plans.push_back(planOf(f));
    auto faceAt = [&](Vec2 x) -> int {
        for (size_t i = 0; i < roof.faces.size(); ++i)
            if (containsPoint(plans[i], x))
                return int(i);
        return -1;
    };

    // Lines of trusses, from the members laid out on the roof.
    const std::vector<RoofMember> members = roofMembers(roof, RoofFraming::Trusses);
    std::map<std::pair<long, long>, Line> lines;
    std::vector<std::pair<RoofMember, int>> jackMembers;
    // A dormer's own roof is framed on the trusses, not by them (see the
    // dormer framing): its members are left out of the truss lines.
    auto onDormerRoof = [&](Vec2 x, int face) {
        if (face < 0)
            return false;
        const RoofPlane &pl = roof.faces[size_t(face)].plane;
        for (const RoofModel::DormerModel &dm : roof.dormers)
            if (dm.eaves.size() >= 3 && containsPoint(dm.eaves, x) &&
                (std::abs(pl.a - dm.mainPlane.a) > 1e-3 || std::abs(pl.b - dm.mainPlane.b) > 1e-3 || std::abs(pl.c - dm.mainPlane.c) > 2.0))
                return true;
        return false;
    };
    for (const RoofMember &m : members) {
        Vec2 d = (m.a - m.b).normalized();
        if (d.x < -1e-6 || (std::abs(d.x) <= 1e-6 && d.y < 0))
            d = d * -1.0;
        const Vec2 across = d.perpendicular();
        const int face = faceAt((m.a + m.b) * 0.5);
        if (onDormerRoof((m.a + m.b) * 0.5, face))
            continue;
        const long angle = std::lround(std::atan2(d.y, d.x) * 100);
        long at = std::lround(dot(m.a, across) / 50.0);
        // The same line laid out from the faces either side can land a hair apart.
        for (long k : {at - 1, at + 1})
            if (auto it = lines.find({angle, k}); it != lines.end() && std::abs(it->second.s - dot(m.a, across)) < 30.0)
                at = k;
        Line &l = lines[{angle, at}];
        l.d = d;
        l.across = across;
        l.s = dot(m.a, across);
        if (face >= 0 && isTruss[size_t(face)])
            l.truss = true;
        else if (face >= 0)
            jackMembers.push_back({m, face});
    }

    struct Raw {
        TrussRow row;
        Vec2 d;
        double s = 0;
        bool cut = false;          // a hip cut in the middle: step-down, girder or corner jacks
        double setbackL = 0, setbackR = 0;
        int range = 0;
        long dirKey = 0;
        bool oneOpen = false;      // runs into another wing at one end
        double extSpan = 0;        // to the line of the wall it meets there
        double coveredSpan = 0, valleyHeight = 0;
    };
    std::vector<Raw> raws;
    const BonusRoomLayout bonus = bonusRoomLevel(p) ? bonusRoomLayout(p) : BonusRoomLayout{};

    for (const auto &[key, l] : lines) {
        if (!l.truss)
            continue;
        std::vector<int> own;
        for (size_t i = 0; i < roof.faces.size(); ++i) {
            const Vec2 g{roof.faces[i].plane.a, roof.faces[i].plane.b};
            if (isTruss[i] && g.length() > 0.01 && std::abs(cross(g.normalized(), l.d)) < 0.05)
                own.push_back(int(i));
        }
        auto ranges = insideRanges(roof.wallOutline, l.d, l.across, l.s);
        // A gable-end truss stands flush with the outside of the wall, just
        // outside the wall's centre line: find its bearing from just inside.
        for (double nudge : {half + 25.0, -(half + 25.0)})
            if (ranges.empty())
                ranges = insideRanges(roof.wallOutline, l.d, l.across, l.s + nudge);
        int rangeNo = 0;
        for (const auto &[t0, t1] : ranges) {
            ++rangeNo;
            const int n = std::max(60, int((t1 - t0) / 25.0));
            std::vector<double> t(size_t(n + 1)), z(size_t(n + 1)), top(size_t(n + 1));
            std::vector<int> face(size_t(n + 1), -1);
            for (int i = 0; i <= n; ++i) {
                t[size_t(i)] = t0 + (t1 - t0) * i / n;
                const Vec2 x = l.d * t[size_t(i)] + l.across * l.s;
                double best = -1e18;
                for (int f : own)
                    if (containsPoint(plans[size_t(f)], x)) {
                        const double h = roof.faces[size_t(f)].plane.at(x);
                        if (h > best) {
                            best = h;
                            face[size_t(i)] = f;
                        }
                    }
                z[size_t(i)] = best;
                double h = 0;
                top[size_t(i)] = roofHeightAt(roof, x, h) ? h : roof.wallTop;
            }
            if (std::none_of(face.begin(), face.end(), [](int f) { return f >= 0; }))
                continue;
            // Gaps where no truss face is on top: under another roof (carried
            // through), at the line's ends (it stops there), or cut down by a hip.
            int first = 0, last = n;
            while (face[size_t(first)] < 0)
                ++first;
            while (face[size_t(last)] < 0)
                --last;
            const bool openL = first > 2, openR = last < n - 2;
            int cutFrom = -1, cutTo = -1;
            for (int i = first; i <= last;) {
                if (face[size_t(i)] >= 0) {
                    ++i;
                    continue;
                }
                int j = i;
                while (face[size_t(j)] < 0)
                    ++j;
                const RoofPlane &L = roof.faces[size_t(face[size_t(i - 1)])].plane, &R = roof.faces[size_t(face[size_t(j)])].plane;
                const int mid = (i + j) / 2;
                const Vec2 xm = l.d * t[size_t(mid)] + l.across * l.s;
                const double ext = std::min(L.at(xm), R.at(xm));
                if (top[size_t(mid)] >= ext - 5.0) {
                    for (int k = i; k < j; ++k) {
                        const Vec2 x = l.d * t[size_t(k)] + l.across * l.s;
                        z[size_t(k)] = std::min(L.at(x), R.at(x));
                        face[size_t(k)] = -2;  // filled
                    }
                } else if (cutFrom < 0) {
                    cutFrom = i;
                    cutTo = j;
                    for (int k = i; k < j; ++k)
                        z[size_t(k)] = std::max(z[size_t(i - 1)], z[size_t(j)]);
                }
                i = j;
            }
            const double a = t[size_t(first)], b = t[size_t(last)];
            double peak = -1e18, rise = 0, fall = 0, riseRun = 0, fallRun = 0;
            for (int i = first; i < last; ++i) {
                peak = std::max(peak, z[size_t(i)]);
                const double dz = z[size_t(i + 1)] - z[size_t(i)], dt = t[size_t(i + 1)] - t[size_t(i)];
                if (dz > 0.01 * dt) {
                    rise += dz;
                    riseRun += dt;
                } else if (dz < -0.01 * dt) {
                    fall -= dz;
                    fallRun += dt;
                }
            }
            peak = std::max(peak, z[size_t(last)]);
            // Pitches from the faces themselves, steepest each side.
            double upSlope = 0, downSlope = 0;
            for (int i = first; i <= last; ++i)
                if (face[size_t(i)] >= 0) {
                    const RoofPlane &pl = roof.faces[size_t(face[size_t(i)])].plane;
                    const double g = dot(Vec2{pl.a, pl.b}, l.d);
                    (g > 0 ? upSlope : downSlope) = std::max(g > 0 ? upSlope : downSlope, std::abs(g));
                }
            if (riseRun > 1)
                rise = upSlope * riseRun;
            if (fallRun > 1)
                fall = downSlope * fallRun;
            Raw r;
            r.d = l.d;
            r.s = l.s;
            r.range = rangeNo;
            r.dirKey = key.first;
            TrussRow &row = r.row;
            row.pitchLeft = riseRun > 1 ? pitchOf(rise / riseRun) : 0;
            row.pitchRight = fallRun > 1 ? pitchOf(fall / fallRun) : 0;
            if (openL && openR) {
                // Sits on the roof below: a valley set piece.
                row.type = TrussRow::Type::Valley;
                row.span = b - a;
                row.height = peak - std::min(z[size_t(first)], z[size_t(last)]);
                row.notes = QStringLiteral("On the sheathing of the roof below");
                raws.push_back(r);
                continue;
            }
            if (openL != openR) {
                // Where it meets the other wing: the line of the wall that stops at
                // the inside corner there, else where its own roof stops.
                r.oneOpen = true;
                const double tc = openL ? a : b;
                double best = tc;
                double bestGap = 1e18;
                const size_t nv = roof.wallOutline.size();
                for (size_t v = 0; v < nv; ++v) {
                    const Vec2 prev = roof.wallOutline[(v + nv - 1) % nv], cur = roof.wallOutline[v], nxt = roof.wallOutline[(v + 1) % nv];
                    if (cross(cur - prev, nxt - cur) >= -1.0)
                        continue;  // not an inside corner
                    const bool across = std::abs(cross((cur - prev).normalized(), l.across)) < 0.05 ||
                                        std::abs(cross((nxt - cur).normalized(), l.across)) < 0.05;
                    if (!across)
                        continue;
                    const double tv = dot(cur, l.d);
                    const bool beyond = openL ? (tv < tc + units::feet(1) && tv > t0 - 1) : (tv > tc - units::feet(1) && tv < t1 + 1);
                    if (beyond && std::abs(tv - tc) < bestGap) {
                        bestGap = std::abs(tv - tc);
                        best = tv;
                    }
                }
                r.extSpan = (openL ? b - best : best - a) + half;
                r.coveredSpan = b - a;
                r.valleyHeight = peak - std::min(z[size_t(first)], z[size_t(last)]);
            }
            row.span = (b - a) + (openL ? 0 : half) + (openR ? 0 : half);
            row.heel = heel;
            row.height = std::max(0.0, peak - kSheathing - roof.wallTop);
            const bool lowL = z[size_t(first)] < peak - 10.0, lowR = z[size_t(last)] < peak - 10.0;
            row.overhangLeft = openL ? 0 : roof.overhang;
            row.overhangRight = openR ? 0 : roof.overhang;
            if (cutFrom >= 0) {
                r.cut = true;
                row.type = TrussRow::Type::StepDown;
                row.flatTop = t[size_t(cutTo)] - t[size_t(cutFrom)];
                row.height = std::max(0.0, z[size_t(cutFrom)] - kSheathing - roof.wallTop);
                r.setbackL = t[size_t(cutFrom)] - a + (openL ? 0 : half);
                r.setbackR = b - t[size_t(cutTo)] + (openR ? 0 : half);
            } else if (lowL && lowR) {
                row.type = TrussRow::Type::Common;
            } else {
                row.type = TrussRow::Type::Mono;
                const double highZ = lowL ? z[size_t(last)] : z[size_t(first)];
                row.notes = QStringLiteral("High end %1 above the plate").arg(units::formatLength(highZ - kSheathing - roof.wallTop,
                                                                                                    units::System::Imperial, 16));
            }
            // A gable-end truss stands on the gable wall.
            if (row.type == TrussRow::Type::Common || row.type == TrussRow::Type::Mono)
                for (const RoofModel::GableWall &gw : roof.gableWalls) {
                    const Wall *w = p.wall(gw.wall);
                    if (!w || w->length() < 1.0)
                        continue;
                    const Vec2 wd = (w->end - w->start).normalized();
                    if (std::abs(cross(wd, l.d)) > 0.05)
                        continue;
                    // Flush with the wall's outside face (centred 3/4" in from it).
                    const double off = std::abs(dot((w->start + w->end) * 0.5, l.across) - l.s);
                    if (std::abs(off - (w->thickness / 2 - units::inches(0.75))) < 10.0) {
                        row.type = TrussRow::Type::GableEnd;
                        row.notes = roof.overhang > 50 ? QStringLiteral("Dropped 1 1/2\" for flat 2x4 lookouts; studs at 16\" for sheathing")
                                                       : QStringLiteral("Studs at 16\" for sheathing and siding");
                        break;
                    }
                }
            // Room-in-attic trusses over the bonus room.
            if (bonus.valid && row.type == TrussRow::Type::Common) {
                const double along = dot(l.across * l.s, bonus.along);
                if (along > bonus.from - 1 && along < bonus.to + 1 && std::abs(cross(l.d, bonus.across)) < 0.05) {
                    row.type = TrussRow::Type::Attic;
                    row.notes = QStringLiteral("Room %1 wide, %2 knee walls, %3 ceiling")
                                    .arg(units::formatLength(bonus.width, units::System::Imperial),
                                         units::formatLength(bonus.kneeHeight, units::System::Imperial),
                                         units::formatLength(bonus.ceiling, units::System::Imperial));
                }
            }
            raws.push_back(r);
        }
    }

    // Where two wings meet, the wing with the most truss length runs through:
    // its trusses run on to the line of the other's wall and bear on a girder
    // there; the other wing's trusses over it become a valley set.
    {
        std::map<long, double> length;
        for (const Raw &r : raws)
            if (!r.oneOpen && !r.cut && r.row.type != TrussRow::Type::Valley)
                length[r.dirKey] += r.row.span;
        long primary = 0;
        double most = -1;
        for (const auto &[k, len] : length)
            if (len > most) {
                most = len;
                primary = k;
            }
        for (Raw &r : raws) {
            if (!r.oneOpen)
                continue;
            TrussRow &row = r.row;
            if (r.dirKey == primary && !r.cut) {
                row.span = r.extSpan;
                if (row.pitchRight == 0)
                    row.pitchRight = row.pitchLeft;
                if (row.pitchLeft == 0)
                    row.pitchLeft = row.pitchRight;
                row.type = TrussRow::Type::Common;
                row.height = row.heel + (row.span / 2) * std::max(row.pitchLeft, row.pitchRight) / 12.0;
                row.notes = QStringLiteral("No tail at the wing: bears on a girder across the wing opening");
            } else if (!r.cut) {
                if (std::max(r.row.pitchLeft, r.row.pitchRight) <= 0) {
                    row.quantity = -1;  // no slope of its own there: nothing to order
                    continue;
                }
                row = TrussRow{};
                row.type = TrussRow::Type::Valley;
                row.span = r.coveredSpan;
                row.height = r.valleyHeight;
                row.pitchLeft = row.pitchRight = std::max(r.row.pitchLeft, r.row.pitchRight);
                row.notes = QStringLiteral("On the sheathing of the roof below, out to its eave");
            }
        }
    }

    // Hip sets: lines cut by a hip, side by side, form one hip end. The one
    // nearest the setback is the girder; closer to the end wall are corner jacks.
    std::vector<TrussRow> rows;
    std::vector<size_t> cuts;
    for (size_t i = 0; i < raws.size(); ++i)
        if (raws[i].cut)
            cuts.push_back(i);
    std::sort(cuts.begin(), cuts.end(), [&](size_t x, size_t y) {
        const double ax = std::atan2(raws[x].d.y, raws[x].d.x), ay = std::atan2(raws[y].d.y, raws[y].d.x);
        return std::abs(ax - ay) > 0.01 ? ax < ay : raws[x].s < raws[y].s;
    });
    std::vector<std::vector<size_t>> groups;
    for (size_t k = 0; k < cuts.size(); ++k) {
        const Raw &r = raws[cuts[k]];
        if (k > 0) {
            const Raw &q = raws[cuts[k - 1]];
            if (std::abs(cross(q.d, r.d)) < 0.05 && std::abs(r.s - q.s) < order.spacing + 30.0) {
                groups.back().push_back(cuts[k]);
                continue;
            }
        }
        groups.push_back({cuts[k]});
    }
    std::vector<double> girderSetbacks;
    for (const auto &g : groups) {
        auto setback = [&](size_t i) { return std::min(raws[i].setbackL, raws[i].setbackR); };
        std::optional<size_t> girder;
        for (size_t i : g)
            if (setback(i) >= order.hipSetback - units::inches(1) && (!girder || setback(i) < setback(*girder)))
                girder = i;
        if (!girder)
            for (size_t i : g)
                if (!girder || setback(i) > setback(*girder))
                    girder = i;
        girderSetbacks.push_back(setback(*girder));
        for (size_t i : g) {
            Raw &r = raws[i];
            if (i == *girder) {
                r.row.type = TrussRow::Type::Girder;
                r.row.plies = r.row.span > units::feet(32) ? 3 : 2;
                r.row.notes = QStringLiteral("Carries the end jacks; plies and hangers per the truss maker");
            } else if (setback(i) < setback(*girder) - 1.0) {
                // Two corner jacks, one each side, from the wall up to the hip.
                for (int side = 0; side < 2; ++side) {
                    TrussRow j;
                    j.type = TrussRow::Type::CornerJack;
                    j.span = side ? r.setbackR : r.setbackL;
                    j.pitchLeft = side ? r.row.pitchRight : r.row.pitchLeft;
                    j.heel = heel;
                    j.overhangLeft = roof.overhang;
                    j.height = j.span * j.pitchLeft / 12.0 + heel;
                    j.notes = QStringLiteral("Hangs on the hip");
                    rows.push_back(j);
                }
                r.row.quantity = -1;  // replaced by the jacks
            }
        }
    }
    // End jacks: down the hip-end faces, from the wall to the girder.
    const double endReach = girderSetbacks.empty() ? order.hipSetback : *std::min_element(girderSetbacks.begin(), girderSetbacks.end());
    for (const auto &[m, f] : jackMembers) {
        const double run = std::max(0.0, distance(m.a, m.b) - roof.overhang) + half;
        if (run < units::inches(12))
            continue;
        const Vec2 g{roof.faces[size_t(f)].plane.a, roof.faces[size_t(f)].plane.b};
        TrussRow j;
        j.type = TrussRow::Type::EndJack;
        j.span = std::min(run, endReach);
        j.pitchLeft = pitchOf(g.length());
        j.heel = heel;
        j.overhangLeft = roof.overhang;
        j.height = j.span * j.pitchLeft / 12.0 + heel;
        j.notes = run > endReach + 1 ? QStringLiteral("Bears on the hip girder") : QStringLiteral("Hangs on the hip");
        rows.push_back(j);
    }
    for (const Raw &r : raws)
        if (r.row.quantity != -1)
            rows.push_back(r.row);

    // Like trusses together, under one mark.
    auto key = [](const TrussRow &r) {
        return std::make_tuple(int(r.type), r.plies, std::lround(r.span / (25.4 / 2)), std::lround(r.pitchLeft * 2), std::lround(r.pitchRight * 2),
                               std::lround(r.heel / (25.4 / 8)), std::lround(r.overhangLeft / 25.4), std::lround(r.overhangRight / 25.4),
                               std::lround(r.flatTop / 25.4), r.notes);
    };
    std::map<decltype(key(TrussRow{})), TrussRow> grouped;
    for (TrussRow r : rows) {
        if (r.span < units::inches(18))
            continue;  // slivers at a corner are blocked, not ordered
        // A truss is the same whichever way round it is set: put the steeper or longer side first.
        if (r.type != TrussRow::Type::Mono && r.type != TrussRow::Type::CornerJack && r.type != TrussRow::Type::EndJack &&
            (r.pitchRight > r.pitchLeft || (r.pitchRight == r.pitchLeft && r.overhangRight > r.overhangLeft))) {
            std::swap(r.pitchLeft, r.pitchRight);
            std::swap(r.overhangLeft, r.overhangRight);
        }
        if (r.type == TrussRow::Type::Mono && r.pitchLeft == 0)
            std::swap(r.pitchLeft, r.pitchRight);
        r.span = roundTo(r.span, 25.4 / 2);
        auto [it, fresh] = grouped.try_emplace(key(r), r);
        if (fresh)
            it->second.quantity = 1;
        else
            ++it->second.quantity;
    }
    for (auto &[k, r] : grouped)
        order.rows.push_back(r);
    std::stable_sort(order.rows.begin(), order.rows.end(), [](const TrussRow &x, const TrussRow &y) {
        return x.type != y.type ? int(x.type) < int(y.type) : x.span > y.span;
    });
    std::map<TrussRow::Type, int> next;
    for (TrussRow &r : order.rows) {
        static const std::map<TrussRow::Type, const char *> prefix = {
            {TrussRow::Type::Common, "T"},     {TrussRow::Type::GableEnd, "GE"}, {TrussRow::Type::Girder, "G"},
            {TrussRow::Type::StepDown, "H"},   {TrussRow::Type::Mono, "M"},      {TrussRow::Type::CornerJack, "CJ"},
            {TrussRow::Type::EndJack, "EJ"},   {TrussRow::Type::Valley, "V"},    {TrussRow::Type::Attic, "A"}};
        r.mark = QString::fromLatin1(prefix.at(r.type)) + QString::number(++next[r.type]);
    }
    order.valid = std::any_of(order.rows.begin(), order.rows.end(), [](const TrussRow &r) {
        return r.type != TrussRow::Type::CornerJack && r.type != TrussRow::Type::EndJack && r.type != TrussRow::Type::Valley;
    });
    if (!order.valid) {
        order.rows.clear();
        order.problem = QStringLiteral("This roof's shape is too involved for an automatic truss list. Send the roof plan to the truss maker for a layout.");
    }

    const ProjectInfo &info = p.info;
    auto len = [](double mm) { return units::formatLength(mm, units::System::Imperial, 16); };
    const QString job = !info.projectName.isEmpty() ? info.projectName : p.planSet.projectName;
    if (!job.isEmpty())
        order.header << QStringLiteral("Job: %1").arg(job);
    if (!info.owner.isEmpty())
        order.header << QStringLiteral("Owner: %1").arg(info.owner);
    const QString address = QStringList{info.address, info.cityStateZip}.join(QStringLiteral(", ")).trimmed();
    if (address.size() > 1)
        order.header << QStringLiteral("Address: %1").arg(address);
    order.header << QStringLiteral("Roof: %1, %2 in 12, %3 overhang").arg(roofStyleName(p.roof.style)).arg(p.roof.pitch).arg(len(roof.overhang));
    order.header << QStringLiteral("Bearing: exterior walls, plate %1 above the floor, %2 walls")
                        .arg(len(roof.wallTop - (p.level(roof.level) ? p.level(roof.level)->elevation : 0.0)))
                        .arg(len(2 * half));
    order.header << QStringLiteral("Spacing: %1 o.c.").arg(len(order.spacing));
    order.header << QStringLiteral("Heel: %1, top of plate to top of top chord at the outside of the wall").arg(len(heel));
    order.header << QStringLiteral("Loads: snow %1, wind %2")
                        .arg(info.snowLoad.isEmpty() ? QStringLiteral("per local code") : info.snowLoad,
                             info.windSpeed.isEmpty() ? QStringLiteral("per local code") : info.windSpeed);
    order.notes << QStringLiteral("Spans are outside of bearing wall to outside of bearing wall; overhangs are level, beyond the outside of the wall.")
                << QStringLiteral("Hip sets are laid out with the girder about %1 from the end wall; the truss maker sets the final setback.")
                       .arg(len(order.hipSetback))
                << QStringLiteral("Ceiling: flat, 1/2\" drywall on the bottom chords unless noted.")
                << (p.roof.style == RoofStyle::Gambrel || p.roof.style == RoofStyle::Mansard
                        ? QStringLiteral("Gambrel and mansard trusses break slope part way up: pitches listed are the lower slope; see the building section for the upper.")
                        : QStringLiteral("Mixed pitches are listed left / right as the truss is drawn."))
                << QStringLiteral("The truss maker designs every truss, its bracing and its hangers to the loads above and sends sealed drawings.")
                << QStringLiteral("Check every span and bearing on site before the order is released.");
    return order;
}

namespace {
QString csvField(QString s)
{
    if (s.contains(QLatin1Char(',')) || s.contains(QLatin1Char('"')) || s.contains(QLatin1Char('\n')))
        return QLatin1Char('"') + s.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"');
    return s;
}
QString pitchText(double p) { return p > 0 ? QStringLiteral("%1/12").arg(p) : QString(); }
} // namespace

QString trussOrderCsv(const TrussOrder &order, units::System system)
{
    auto len = [&](double mm) { return mm > 0 ? units::formatLength(mm, system, 16) : QString(); };
    auto row = [](const QStringList &cells) {
        QStringList out;
        for (const QString &c : cells)
            out << csvField(c);
        return out.join(QLatin1Char(','));
    };
    QStringList out;
    for (const QString &h : order.header)
        out << csvField(h);
    out << QString();
    out << row({QStringLiteral("Mark"), QStringLiteral("Type"), QStringLiteral("Qty"), QStringLiteral("Plies"), QStringLiteral("Span"),
                QStringLiteral("Pitch left"), QStringLiteral("Pitch right"), QStringLiteral("Heel"), QStringLiteral("Overhang left"),
                QStringLiteral("Overhang right"), QStringLiteral("Height"), QStringLiteral("Flat top"), QStringLiteral("Notes")});
    for (const TrussRow &r : order.rows)
        out << row({r.mark, trussTypeName(r.type), QString::number(r.quantity), QString::number(r.plies), len(r.span), pitchText(r.pitchLeft),
                    pitchText(r.pitchRight), len(r.heel), len(r.overhangLeft), len(r.overhangRight), len(r.height), len(r.flatTop), r.notes});
    out << row({QStringLiteral("Total"), QString(), QString::number(order.total())});
    out << QString();
    for (const QString &n : order.notes)
        out << csvField(n);
    return out.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

QString trussOrderHtml(const TrussOrder &order, const QString &title, units::System system)
{
    auto len = [&](double mm) { return mm > 0 ? units::formatLength(mm, system, 16).toHtmlEscaped() : QString(); };
    QString html = QStringLiteral("<html><body style='font-family: Helvetica, Arial, sans-serif'>");
    html += QStringLiteral("<h2>Truss order: %1</h2>").arg(title.toHtmlEscaped());
    if (!order.valid)
        return html + QStringLiteral("<p>%1</p></body></html>").arg(order.problem.toHtmlEscaped());
    html += QStringLiteral("<p>");
    for (const QString &h : order.header)
        html += h.toHtmlEscaped() + QStringLiteral("<br>");
    html += QStringLiteral("</p><table border='1' cellspacing='0' cellpadding='4' style='border-collapse: collapse'>"
                           "<tr style='background:#eee'><th>Mark</th><th>Type</th><th>Qty</th><th>Plies</th><th>Span</th>"
                           "<th>Pitch</th><th>Heel</th><th>Overhangs</th><th>Height</th><th>Flat top</th><th>Notes</th></tr>");
    for (const TrussRow &r : order.rows) {
        QString pitch = pitchText(r.pitchLeft);
        if (r.pitchRight > 0)
            pitch += QStringLiteral(" / ") + pitchText(r.pitchRight);
        QString over = len(r.overhangLeft);
        if (r.overhangRight > 0 || r.pitchRight > 0)
            over += QStringLiteral(" / ") + (r.overhangRight > 0 ? len(r.overhangRight) : QStringLiteral("none"));
        html += QStringLiteral("<tr><td><b>%1</b></td><td>%2</td><td align='right'>%3</td><td align='right'>%4</td><td>%5</td><td>%6</td>"
                               "<td>%7</td><td>%8</td><td>%9</td><td>%10</td><td>%11</td></tr>")
                    .arg(r.mark, trussTypeName(r.type))
                    .arg(r.quantity)
                    .arg(r.plies)
                    .arg(len(r.span), pitch, len(r.heel), over, len(r.height), len(r.flatTop), r.notes.toHtmlEscaped());
    }
    html += QStringLiteral("<tr><td colspan='2'><b>Total</b></td><td align='right'><b>%1</b></td><td colspan='8'></td></tr></table>")
                .arg(order.total());
    html += QStringLiteral("<ul>");
    for (const QString &n : order.notes)
        html += QStringLiteral("<li>%1</li>").arg(n.toHtmlEscaped());
    return html + QStringLiteral("</ul></body></html>");
}

} // namespace hewn
