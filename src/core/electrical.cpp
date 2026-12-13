#include "electrical.h"

#include "cabinets.h"
#include "finishes.h"
#include "geometry.h"
#include "units.h"

#include <QObject>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace hewn {

using K = FixtureKind;

bool isLightFixture(FixtureKind k)
{
    return k == K::CeilingLight || k == K::RecessedLight || k == K::WallLight || k == K::CeilingFan || k == K::ExhaustFan;
}
bool isSwitchFixture(FixtureKind k) { return k == K::Switch || k == K::ThreeWaySwitch; }
bool isOutletFixture(FixtureKind k) { return k == K::Outlet || k == K::GfciOutlet; }

const Room *roomAt(const Project &p, Id level, Vec2 at)
{
    const Room *best = nullptr;
    for (const Room &r : p.rooms())
        if (r.level == level && r.boundary.size() >= 3 && containsPoint(r.boundary, at))
            if (!best || std::abs(r.area()) < std::abs(best->area()))
                best = &r;  // the smallest: a closet inside a bigger outline
    return best;
}

namespace {

const double kIn = units::inches(1);
const double kFt = units::feet(1);

double segDist(Vec2 p, Vec2 a, Vec2 b) { return distance(p, closestPointOnSegment(p, a, b)); }

// A room's outline walked as one loop: point and inward normal at a distance along it.
struct Loop {
    Polygon poly;
    std::vector<double> starts;  // distance at each corner
    double length = 0;
    bool ccw = true;
    explicit Loop(const Polygon &p) : poly(p)
    {
        ccw = signedArea(p) > 0;
        for (size_t i = 0; i < p.size(); ++i) {
            starts.push_back(length);
            length += distance(p[i], p[(i + 1) % p.size()]);
        }
    }
    size_t edgeAt(double t) const
    {
        t = std::fmod(std::fmod(t, length) + length, length);
        size_t i = size_t(std::upper_bound(starts.begin(), starts.end(), t) - starts.begin());
        return i == 0 ? 0 : i - 1;
    }
    Vec2 at(double t) const
    {
        t = std::fmod(std::fmod(t, length) + length, length);
        const size_t i = edgeAt(t);
        const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
        const double len = distance(a, b);
        return len > 0 ? a + (b - a) * ((t - starts[i]) / len) : a;
    }
    Vec2 inward(double t) const
    {
        const size_t i = edgeAt(t);
        const Vec2 d = (poly[(i + 1) % poly.size()] - poly[i]).normalized();
        return ccw ? Vec2{-d.y, d.x} : Vec2{d.y, -d.x};
    }
    // The distance along the loop nearest a point.
    double project(Vec2 q, double *dist = nullptr) const
    {
        double best = std::numeric_limits<double>::max(), bt = 0;
        for (size_t i = 0; i < poly.size(); ++i) {
            const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
            const Vec2 c = closestPointOnSegment(q, a, b);
            const double d = distance(q, c);
            if (d < best)
                best = d, bt = starts[i] + distance(a, c);
        }
        if (dist)
            *dist = best;
        return bt;
    }
};

// A device on the wall at `t` along the room's outline: pushed off the wall's face.
Vec2 onWallFace(const Project &p, Id level, const Loop &loop, double t, double depth)
{
    const Vec2 n = loop.inward(t);
    Vec2 q = loop.at(t);
    for (int k = 0; k < 24; ++k) {
        bool inWall = false;
        for (const Wall &w : p.walls())
            if (w.level == level && segDist(q, w.start, w.end) < w.thickness / 2 - 1)
                inWall = true;
        if (!inWall)
            break;
        q = q + n * kIn;
    }
    return q + n * (depth / 2);
}

struct DoorGap {
    double from, to;  // along the loop
    Vec2 latch;       // the latch jamb
    Vec2 along;       // from the hinge toward the latch
};

std::vector<DoorGap> doorGaps(const Project &p, Id level, const Loop &loop)
{
    std::vector<DoorGap> out;
    for (const Opening &o : p.openings()) {
        if (o.kind != OpeningKind::Door)
            continue;
        const Wall *w = p.wall(o.wallId);
        if (!w || w->level != level)
            continue;
        const Vec2 dir = (w->end - w->start).normalized();
        const Vec2 c = w->start + dir * o.offset;
        double d = 0;
        const double t = loop.project(c, &d);
        if (d > w->thickness / 2 + 3 * kIn)
            continue;
        const Vec2 hinge = c + dir * (o.hingeAtEnd ? o.width / 2 : -o.width / 2);
        const Vec2 latch = c + dir * (o.hingeAtEnd ? -o.width / 2 : o.width / 2);
        out.push_back({t - o.width / 2 - 2 * kIn, t + o.width / 2 + 2 * kIn, latch, (latch - hinge).normalized()});
    }
    return out;
}

// Free stretches of the loop between blocked intervals.
std::vector<std::pair<double, double>> freeRuns(double length, std::vector<std::pair<double, double>> blocked)
{
    if (blocked.empty())
        return {{0, length}};
    std::vector<std::pair<double, double>> b;
    for (auto [a, c] : blocked) {
        const double span = std::clamp(c - a, 0.0, length);
        a = std::fmod(std::fmod(a, length) + length, length);
        if (a + span <= length) {
            b.push_back({a, a + span});
        } else {
            b.push_back({a, length});
            b.push_back({0, a + span - length});
        }
    }
    std::sort(b.begin(), b.end());
    std::vector<std::pair<double, double>> merged;
    for (auto iv : b)
        if (!merged.empty() && iv.first <= merged.back().second)
            merged.back().second = std::max(merged.back().second, iv.second);
        else
            merged.push_back(iv);
    std::vector<std::pair<double, double>> out;
    for (size_t i = 0; i < merged.size(); ++i) {
        const double s = merged[i].second;
        const double e = i + 1 < merged.size() ? merged[i + 1].first : merged.front().first + length;
        if (e - s > 1)
            out.push_back({s, e});
    }
    return out;
}

bool habitable(RoomType t)
{
    switch (t) {
    case RoomType::Living: case RoomType::Kitchen: case RoomType::Dining: case RoomType::Bedroom:
    case RoomType::Office: case RoomType::Entry: case RoomType::Other: case RoomType::Unset:
        return true;
    default:
        return false;
    }
}

Vec2 insidePoint(const Room &r)
{
    Vec2 c = centroid(r.boundary);
    if (containsPoint(r.boundary, c))
        return c;
    // An L-shaped room: the middle of its longest edge, a little in.
    Loop loop(r.boundary);
    for (double f : {0.5, 0.25, 0.75})
        for (double in = units::feet(2); in <= units::feet(8); in += units::feet(1)) {
            const Vec2 q = loop.at(loop.length * f) + loop.inward(loop.length * f) * in;
            if (containsPoint(r.boundary, q))
                return q;
        }
    return c;
}

} // namespace

ElectricalLayout autoElectrical(const Project &p, Id level, const ElectricalOptions &opt)
{
    ElectricalLayout out;
    Project scratch = p;  // for ids
    scratch.setActiveLevel(level);
    std::set<Id> removed;
    if (opt.replace)
        for (const Fixture &f : p.fixtures())
            if (f.level == level && (isLightFixture(f.kind) || isSwitchFixture(f.kind) || isOutletFixture(f.kind) || f.kind == K::SmokeAlarm)) {
                out.remove.push_back(f.id);
                removed.insert(f.id);
            }
    auto existing = [&](const Room &r, auto pred) {
        for (const Fixture &f : p.fixtures())
            if (f.level == level && !removed.count(f.id) && pred(f.kind) && containsPoint(r.boundary, f.position))
                return true;
        return false;
    };
    auto make = [&](FixtureKind k, Vec2 at, Vec2 facing) {
        Fixture f = scratch.makeFixture(k, at, facing);
        f.level = level;
        out.add.push_back(f);
        return f.id;
    };
    int outlets = 0, gfci = 0, lights = 0, switches = 0, alarms = 0;

    // Counters: GFCI so no point along the wall line is more than 24" from one.
    std::vector<const Fixture *> counterCabs;
    for (const Fixture &f : p.fixtures())
        if (f.level == level && isCabinet(f.kind) && hasCountertop(f.kind) && f.elevation < kIn)
            counterCabs.push_back(&f);
    if (opt.counters) {
        struct Run { Vec2 a, b, facing; bool sink = false; };
        std::vector<Run> runs;
        for (const Fixture *f : counterCabs) {
            const bool vanity = f->kind == K::Vanity || f->kind == K::DoubleVanity || f->kind == K::VanityDrawers;
            if (f->kind == K::Island) {
                // One at the end of the island.
                const Vec2 fw = f->facing.normalized(), right{-fw.y, fw.x};
                make(K::GfciOutlet, f->position + right * (f->width / 2 + 2 * kIn), right);
                out.add.back().elevation = units::inches(24);
                ++gfci;
                continue;
            }
            if (vanity) {
                // Within 3' of the basin: on the wall at the vanity's end.
                const Room *r = roomAt(p, level, f->position);
                if (r && existing(*r, isOutletFixture))
                    continue;
                const Vec2 at = cabinetToPlan(*f, {f->width - 4 * kIn, -2 * kIn});
                make(K::GfciOutlet, at, f->facing);
                ++gfci;
                continue;
            }
            runs.push_back({cabinetToPlan(*f, {0, 0}), cabinetToPlan(*f, {f->width, 0}), f->facing.normalized(), f->kind == K::SinkBase});
        }
        // Join backs that line up end to end.
        bool joined = true;
        while (joined) {
            joined = false;
            for (size_t i = 0; i < runs.size() && !joined; ++i)
                for (size_t j = 0; j < runs.size() && !joined; ++j)
                    if (i != j && dot(runs[i].facing, runs[j].facing) > 0.99 && distance(runs[i].b, runs[j].a) < 2 * kIn) {
                        runs[i].b = runs[j].b;
                        runs.erase(runs.begin() + long(j));
                        joined = true;
                    }
        }
        for (const Run &r : runs) {
            const double L = distance(r.a, r.b);
            if (L < 12 * kIn)
                continue;
            const Room *room = roomAt(p, level, (r.a + r.b) * 0.5 + r.facing * units::feet(2));
            if (room && !opt.replace && existing(*room, [](FixtureKind k) { return k == K::GfciOutlet; }))
                continue;
            const int n = std::max(1, int(std::ceil(L / (48 * kIn) - 1e-6)));
            for (int i = 0; i < n; ++i) {
                const Vec2 at = r.a + (r.b - r.a) * ((i + 0.5) / n) - r.facing * (2 * kIn);
                make(K::GfciOutlet, at, r.facing);
                ++gfci;
            }
        }
    }

    // Rooms.
    for (const Room &r : p.rooms()) {
        if (r.level != level || r.boundary.size() < 3)
            continue;
        const RoomType type = roomTypeOf(r);
        const Loop loop(r.boundary);
        const std::vector<DoorGap> doors = doorGaps(p, level, loop);
        const double areaSf = std::abs(r.area()) / (kFt * kFt);
        const Vec2 mid = insidePoint(r);

        // Receptacles.
        const bool garage = type == RoomType::Garage;
        if (opt.outlets && !existing(r, isOutletFixture)) {
            if (habitable(type) || garage) {
                std::vector<std::pair<double, double>> blocked;
                for (const DoorGap &d : doors)
                    blocked.push_back({d.from, d.to});
                // Behind counters the counter receptacles take over.
                for (const Fixture *f : counterCabs) {
                    if (f->kind == K::Island)
                        continue;
                    double d0 = 0, d1 = 0;
                    const double t0 = loop.project(cabinetToPlan(*f, {0, 0}), &d0), t1 = loop.project(cabinetToPlan(*f, {f->width, 0}), &d1);
                    if (d0 < units::inches(8) && d1 < units::inches(8))
                        blocked.push_back(t1 >= t0 && t1 - t0 < loop.length / 2 ? std::pair{t0, t1} : std::pair{t1, t0});
                }
                const double spacing = garage ? units::feet(20) : units::feet(12);
                for (auto [s, e] : freeRuns(loop.length, blocked)) {
                    const double L = e - s;
                    if (L < units::feet(2))
                        continue;
                    const int n = std::max(1, int(std::ceil(L / spacing - 1e-6)));
                    for (int i = 0; i < n; ++i) {
                        const double t = s + L * (i + 0.5) / n;
                        make(garage ? K::GfciOutlet : K::Outlet, onWallFace(p, level, loop, t, units::inches(6)), loop.inward(t));
                        ++(garage ? gfci : outlets);
                    }
                }
            } else if ((type == RoomType::Hallway && std::max(loop.length / 2 - units::feet(3), 0.0) >= units::feet(10)) ||
                       type == RoomType::Laundry || type == RoomType::Utility) {
                // A hall of 10' or more gets one (210.52(H)); laundry and utility a GFCI.
                std::vector<std::pair<double, double>> blocked;
                for (const DoorGap &d : doors)
                    blocked.push_back({d.from, d.to});
                auto runs = freeRuns(loop.length, blocked);
                if (!runs.empty()) {
                    auto longest = *std::max_element(runs.begin(), runs.end(), [](auto a, auto b) { return a.second - a.first < b.second - b.first; });
                    const double t = (longest.first + longest.second) / 2;
                    const bool wet = type != RoomType::Hallway;
                    make(wet ? K::GfciOutlet : K::Outlet, onWallFace(p, level, loop, t, units::inches(6)), loop.inward(t));
                    if (wet)
                        out.add.back().elevation = units::inches(42);
                    ++(wet ? gfci : outlets);
                }
            }
        }

        // Lights and fans.
        std::vector<Id> roomLights;
        if (opt.lights && !existing(r, isLightFixture) && type != RoomType::Porch) {
            Vec2 lo{1e300, 1e300}, hi{-1e300, -1e300};
            for (Vec2 v : r.boundary)
                lo = {std::min(lo.x, v.x), std::min(lo.y, v.y)}, hi = {std::max(hi.x, v.x), std::max(hi.y, v.y)};
            const double w = hi.x - lo.x, h = hi.y - lo.y;
            auto grid = [&](double spacing) {
                const int nx = std::max(1, int(std::round(w / spacing))), ny = std::max(1, int(std::round(h / spacing)));
                for (int i = 0; i < nx; ++i)
                    for (int j = 0; j < ny; ++j) {
                        const Vec2 q{lo.x + w * (i + 0.5) / nx, lo.y + h * (j + 0.5) / ny};
                        if (containsPoint(r.boundary, q)) {
                            roomLights.push_back(make(K::RecessedLight, q, {0, -1}));
                            ++lights;
                        }
                    }
            };
            switch (type) {
            case RoomType::Kitchen:
            case RoomType::Living:
                if (areaSf > 60)
                    grid(units::feet(type == RoomType::Kitchen ? 5 : 6));
                else
                    roomLights.push_back(make(K::CeilingLight, mid, {0, -1})), ++lights;
                break;
            case RoomType::Bedroom:
                roomLights.push_back(make(K::CeilingFan, mid, {0, -1}));
                ++lights;
                break;
            case RoomType::Bathroom: {
                roomLights.push_back(make(K::CeilingLight, mid, {0, -1}));
                roomLights.push_back(make(K::ExhaustFan, mid + Vec2{units::feet(2), 0}, {0, -1}));
                if (!containsPoint(r.boundary, out.add.back().position))
                    out.add.back().position = mid - Vec2{units::feet(2), 0};
                lights += 2;
                // Over each vanity, a light at 80".
                for (const Fixture *f : counterCabs)
                    if ((f->kind == K::Vanity || f->kind == K::DoubleVanity || f->kind == K::VanityDrawers) && containsPoint(r.boundary, f->position)) {
                        roomLights.push_back(make(K::WallLight, cabinetToPlan(*f, {f->width / 2, -2 * kIn}), f->facing));
                        out.add.back().elevation = units::inches(80);
                        ++lights;
                    }
                break;
            }
            case RoomType::Hallway: {
                const bool alongX = w >= h;
                const double L = alongX ? w : h;
                const int n = std::max(1, int(std::ceil(L / units::feet(10) - 1e-6)));
                for (int i = 0; i < n; ++i) {
                    Vec2 q = alongX ? Vec2{lo.x + w * (i + 0.5) / n, mid.y} : Vec2{mid.x, lo.y + h * (i + 0.5) / n};
                    if (!containsPoint(r.boundary, q))
                        q = mid;
                    roomLights.push_back(make(K::CeilingLight, q, {0, -1}));
                    ++lights;
                }
                break;
            }
            case RoomType::Garage: {
                for (double fx : {0.3, 0.7}) {
                    const Vec2 q{lo.x + w * fx, mid.y};
                    if (containsPoint(r.boundary, q))
                        roomLights.push_back(make(K::CeilingLight, q, {0, -1})), ++lights;
                }
                break;
            }
            default:
                roomLights.push_back(make(K::CeilingLight, mid, {0, -1}));
                ++lights;
            }
        }

        // Switches at the doors, wired to the room's new lights.
        std::vector<DoorGap> switchDoors = doors;
        if (switchDoors.empty()) {
            // An open room (a kitchen open to the living room): beside the opening.
            auto nearWall = [&](Vec2 q) {
                for (const Wall &w : p.walls())
                    if (w.level == level && segDist(q, w.start, w.end) <= w.thickness / 2 + 2 * kIn)
                        return true;
                return false;
            };
            double bestLen = 0;
            for (size_t i = 0; i < r.boundary.size(); ++i) {
                const Vec2 a = r.boundary[i], b = r.boundary[(i + 1) % r.boundary.size()];
                const double len = distance(a, b);
                if (len < units::feet(3) || nearWall((a + b) * 0.5) || len <= bestLen)
                    continue;
                for (const auto &[end, back] : {std::pair{a, b}, std::pair{b, a}}) {
                    // The wall the opening ends at, 4" past its edge.
                    const double t = loop.project(end);
                    for (double sgn : {-1.0, 1.0}) {
                        const Vec2 q = loop.at(t + sgn * 6 * kIn);
                        if (nearWall(q) && distance(q, back) > distance(end, back)) {
                            bestLen = len;
                            switchDoors = {{t, t, end, (q - end).normalized()}};
                            break;
                        }
                    }
                    if (bestLen == len)
                        break;
                }
            }
        }
        if (opt.switches && !roomLights.empty() && !existing(r, isSwitchFixture) && !switchDoors.empty()) {
            const std::vector<DoorGap> &doors = switchDoors;
            auto switchAt = [&](const DoorGap &d) {
                // On the latch side, 4" past the casing, on the room's side of the wall.
                const Vec2 q = d.latch + d.along * (4 * kIn);
                const double t = loop.project(q);
                return std::pair{onWallFace(p, level, loop, t, units::inches(6)), loop.inward(t)};
            };
            const bool threeWay = doors.size() >= 2 && (type == RoomType::Hallway || areaSf > 150 || type == RoomType::Garage);
            const auto [at0, n0] = switchAt(doors[0]);
            const Id main = make(threeWay ? K::ThreeWaySwitch : K::Switch, at0, n0);
            ++switches;
            if (threeWay) {
                // The partner at the door farthest from the first.
                size_t far = 1;
                for (size_t i = 1; i < doors.size(); ++i)
                    if (distance(doors[i].latch, doors[0].latch) > distance(doors[far].latch, doors[0].latch))
                        far = i;
                const auto [at1, n1] = switchAt(doors[far]);
                make(K::ThreeWaySwitch, at1, n1);
                out.add.back().switchedBy = main;
                ++switches;
            }
            for (Fixture &f : out.add)
                if (std::find(roomLights.begin(), roomLights.end(), f.id) != roomLights.end())
                    f.switchedBy = main;
        }

        // Smoke alarms: every bedroom, and the hall outside them (R314.3).
        if (opt.smoke && !existing(r, [](FixtureKind k) { return k == K::SmokeAlarm; }) &&
            (type == RoomType::Bedroom || type == RoomType::Hallway)) {
            Vec2 at = mid;
            // Clear of a fan's blades by 3': toward the door.
            if (!doors.empty()) {
                const Vec2 toward = (doors[0].latch - mid);
                if (toward.length() > units::feet(6)) {
                    const Vec2 q = mid + toward.normalized() * units::feet(5.5);
                    if (containsPoint(r.boundary, q))
                        at = q;
                }
            }
            if (type == RoomType::Hallway)
                at = mid + Vec2{0, units::feet(1.5)};
            make(K::SmokeAlarm, at, {0, -1});
            ++alarms;
        }
    }
    // Every floor gets one, bedrooms or not (R314.3 item 3).
    if (opt.smoke) {
        bool any = false;
        for (const Fixture &f : p.fixtures())
            any |= f.level == level && f.kind == K::SmokeAlarm && !removed.count(f.id);
        for (const Fixture &f : out.add)
            any |= f.kind == K::SmokeAlarm;
        if (!any) {
            const Room *biggest = nullptr;
            for (const Room &r : p.rooms())
                if (r.level == level && r.boundary.size() >= 3 && (!biggest || std::abs(r.area()) > std::abs(biggest->area())))
                    biggest = &r;
            if (biggest) {
                make(K::SmokeAlarm, insidePoint(*biggest) + Vec2{units::feet(3), 0}, {0, -1});
                ++alarms;
            }
        }
    }
    out.notes << QObject::tr("%1 outlets, %2 GFCI outlets, %3 lights and fans, %4 switches, %5 smoke alarms.")
                     .arg(outlets).arg(gfci).arg(lights).arg(switches).arg(alarms);
    return out;
}

void applyElectrical(Project &p, const ElectricalLayout &layout)
{
    for (Id id : layout.remove)
        p.removeFixture(id);
    for (const Fixture &f : layout.add)
        p.addFixture(f);
    // The ids came from a copy: make sure new ones don't collide later.
    Id top = 0;
    for (const Fixture &f : layout.add)
        top = std::max(top, f.id);
    while (p.nextId() < top) {
    }
}

Id switchFor(const Project &p, const Fixture &light)
{
    if (light.switchedBy)
        if (const Fixture *s = p.fixture(light.switchedBy); s && isSwitchFixture(s->kind) && s->level == light.level)
            return s->id;
    const Room *r = roomAt(p, light.level, light.position);
    Id best = 0;
    double bestD = std::numeric_limits<double>::max();
    for (const Fixture &f : p.fixtures()) {
        if (f.level != light.level || !isSwitchFixture(f.kind))
            continue;
        if (f.kind == K::ThreeWaySwitch && f.switchedBy)
            continue;  // the partner: the legs go to the first one
        // A switch belongs to the room it's in (pushed a touch off the wall).
        const Vec2 probe = f.position + f.facing.normalized() * units::inches(6);
        if (r && !containsPoint(r->boundary, probe) && !containsPoint(r->boundary, f.position))
            continue;
        const double d = distance(f.position, light.position);
        if (d < bestD)
            bestD = d, best = f.id;
    }
    return best;
}

std::vector<SwitchLeg> switchLegs(const Project &p, Id level)
{
    std::vector<SwitchLeg> out;
    for (const Fixture &f : p.fixtures()) {
        if (f.level != level)
            continue;
        if (isLightFixture(f.kind)) {
            if (const Id s = switchFor(p, f))
                out.push_back({s, f.id, p.fixture(s)->position, f.position, false});
        } else if (f.kind == K::ThreeWaySwitch && f.switchedBy) {
            if (const Fixture *other = p.fixture(f.switchedBy))
                out.push_back({f.id, other->id, f.position, other->position, true});
        }
    }
    return out;
}

QStringList electricalNotes(const Project &)
{
    return {QObject::tr("All work per the NEC as adopted locally. Verify panel location and service size with the utility."),
            QObject::tr("Receptacles so no point along a wall is more than 6' from one (NEC 210.52(A)); counters so no point is more than 24\" from one (210.52(C))."),
            QObject::tr("GFCI protection in kitchens, baths, laundry, garage, outdoors and unfinished basements (210.8). AFCI on bedroom and living circuits (210.12)."),
            QObject::tr("Tamper-resistant receptacles throughout (406.12)."),
            QObject::tr("Smoke alarms hard-wired and interconnected with battery backup (IRC R314); carbon monoxide alarms outside sleeping areas where there is fuel-fired equipment or an attached garage (R315)."),
            QObject::tr("Bath fans ducted to the outside, 50 cfm minimum (M1505)."),
            QObject::tr("Switches at 46\" to centre, receptacles at 16\" unless noted; counter receptacles at 42\".")};
}

void addSmokeAlarms(Project &p)
{
    ElectricalOptions o;
    o.outlets = o.counters = o.lights = o.switches = false;
    o.smoke = true;
    const Id active = p.activeLevel();
    std::vector<Id> levels;
    for (const Level &l : p.levels())
        levels.push_back(l.id);
    for (Id level : levels)
        applyElectrical(p, autoElectrical(p, level, o));
    p.setActiveLevel(active);
}

} // namespace hewn
