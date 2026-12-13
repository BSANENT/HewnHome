#pragma once
// Tricky footprints for the roof engine, shared by the tests and the
// roofshot developer tool (tools/roofshot.cpp).
#include "model.h"
#include "units.h"

#include <QString>
#include <vector>

namespace hewn {

struct RoofCase {
    QString name;
    Project project;
};

inline void roofCaseLoop(Project &p, const std::vector<Vec2> &ft, std::vector<RoofRole> roles = {})
{
    const double f = units::feet(1);
    for (size_t i = 0; i < ft.size(); ++i) {
        Wall w = p.makeWall(ft[i] * f, ft[(i + 1) % ft.size()] * f);
        if (i < roles.size())
            w.roofRole = roles[i];
        p.addWall(w);
    }
}

inline void roofCaseInterior(Project &p, Vec2 a, Vec2 b, WallKind kind = WallKind::Interior)
{
    const double f = units::feet(1);
    p.addWall(p.makeWall(a * f, b * f, kind));
}

inline Project roofCaseProject(RoofStyle style, double pitch = 6)
{
    Project p;
    p.roof.enabled = true;
    p.roof.style = style;
    p.roof.pitch = pitch;
    return p;
}

inline std::vector<RoofCase> roofCases()
{
    std::vector<RoofCase> out;
    auto add = [&](const QString &name, RoofStyle style, const std::vector<Vec2> &ft, std::vector<RoofRole> roles = {},
                   double pitch = 6) {
        Project p = roofCaseProject(style, pitch);
        roofCaseLoop(p, ft, roles);
        out.push_back({name, p});
        return &out.back().project;
    };
    using R = RoofRole;
    const R A = R::Auto, G = R::Gable;
    // Brandon's plan: a wide block, a narrower block offset beside it (sharing
    // the back wall) and a wing off the back of that.
    const std::vector<Vec2> offset3{{0, 0}, {27.5, 0}, {27.5, 5}, {47.5, 5}, {47.5, 43}, {35, 43}, {35, 23.5}, {0, 23.5}};
    for (RoofStyle s : {RoofStyle::Gable, RoofStyle::Hip}) {
        Project *p = add(QStringLiteral("offset-wings-%1").arg(s == RoofStyle::Gable ? "gable" : "hip"), s, offset3, {}, 5);
        roofCaseInterior(*p, {27.5, 5}, {27.5, 23.5});
        roofCaseInterior(*p, {35, 23.5}, {47.5, 23.5});
    }
    // The same drawn as three boxes of exterior walls, as Brandon drew it.
    {
        Project p = roofCaseProject(RoofStyle::Gable, 5);
        roofCaseLoop(p, {{0, 0}, {27.5, 0}, {27.5, 23.5}, {0, 23.5}});
        roofCaseLoop(p, {{27.5, 5}, {47.5, 5}, {47.5, 23.5}, {27.5, 23.5}});
        roofCaseLoop(p, {{35, 23.5}, {47.5, 23.5}, {47.5, 43}, {35, 43}});
        out.push_back({QStringLiteral("offset-wings-boxes"), p});
    }
    // A narrower block stepped off a wider one (lower roof beside a gable end).
    add(QStringLiteral("step-gable"), RoofStyle::Gable, {{0, 0}, {30, 0}, {30, 4}, {50, 4}, {50, 24}, {30, 24}, {30, 28}, {0, 28}});
    add(QStringLiteral("step-gable-one-side"), RoofStyle::Gable, {{0, 0}, {30, 0}, {30, 6}, {50, 6}, {50, 28}, {0, 28}});
    const std::vector<Vec2> L{{0, 0}, {40, 0}, {40, 24}, {24, 24}, {24, 44}, {0, 44}};
    add(QStringLiteral("L-gable"), RoofStyle::Gable, L);
    add(QStringLiteral("L-hip"), RoofStyle::Hip, L);
    // Gutters and downspouts on an L hip and a long gable (downspouts at 40' at most).
    add(QStringLiteral("gutters-L-hip"), RoofStyle::Hip, L)->roof.gutters = true;
    add(QStringLiteral("gutters-long-gable"), RoofStyle::Gable, {{0, 0}, {64, 0}, {64, 30}, {0, 30}}, {}, 8)->roof.gutters = true;
    const std::vector<Vec2> T{{0, 20}, {16, 20}, {16, 0}, {32, 0}, {32, 20}, {48, 20}, {48, 44}, {0, 44}};
    add(QStringLiteral("T-gable"), RoofStyle::Gable, T);
    add(QStringLiteral("T-hip"), RoofStyle::Hip, T);
    const std::vector<Vec2> U{{0, 0}, {16, 0}, {16, 24}, {36, 24}, {36, 0}, {52, 0}, {52, 40}, {0, 40}};
    add(QStringLiteral("U-gable"), RoofStyle::Gable, U);
    add(QStringLiteral("U-hip"), RoofStyle::Hip, U);
    // Wings of different widths: a narrow wing off a wide body.
    add(QStringLiteral("narrow-wing-gable"), RoofStyle::Gable, {{0, 0}, {44, 0}, {44, 28}, {30, 28}, {30, 46}, {16, 46}, {16, 28}, {0, 28}});
    // A plus.
    add(QStringLiteral("cross-gable"), RoofStyle::Gable, {{12, 0}, {28, 0}, {28, 14}, {40, 14}, {40, 30}, {28, 30}, {28, 44}, {12, 44}, {12, 30}, {0, 30}, {0, 14}, {12, 14}});
    // Angled walls: a 45 degree corner and a bay.
    add(QStringLiteral("angled-corner-hip"), RoofStyle::Hip, {{0, 0}, {32, 0}, {40, 8}, {40, 30}, {0, 30}});
    add(QStringLiteral("angled-corner-gable"), RoofStyle::Gable, {{0, 0}, {32, 0}, {40, 8}, {40, 30}, {0, 30}});
    add(QStringLiteral("bay-hip"), RoofStyle::Hip, {{0, 0}, {14, 0}, {16, -3}, {24, -3}, {26, 0}, {40, 0}, {40, 28}, {0, 28}});
    add(QStringLiteral("octagon-hip"), RoofStyle::Hip, {{8, 0}, {20, 0}, {28, 8}, {28, 20}, {20, 28}, {8, 28}, {0, 20}, {0, 8}});
    add(QStringLiteral("angled-wing-gable"), RoofStyle::Gable, {{0, 0}, {36, 0}, {36, 24}, {30, 24}, {40, 38}, {28, 46}, {18, 32}, {18, 24}, {0, 24}});
    // A hip roof with one gable, and a gable roof with one hip end.
    add(QStringLiteral("rect-hip-one-gable"), RoofStyle::Hip, {{0, 0}, {40, 0}, {40, 28}, {0, 28}}, {A, G, A, A});
    add(QStringLiteral("L-gable-hip-end"), RoofStyle::Gable, L, {A, R::Hip});
    add(QStringLiteral("rect-dutch-hip"), RoofStyle::DutchHip, {{0, 0}, {40, 0}, {40, 28}, {0, 28}});
    add(QStringLiteral("L-dutch-hip"), RoofStyle::DutchHip, L);
    add(QStringLiteral("L-mansard"), RoofStyle::Mansard, L);
    add(QStringLiteral("L-gambrel"), RoofStyle::Gambrel, L);
    add(QStringLiteral("L-shed"), RoofStyle::Gable, L, {R::LowShed});
    // Dormers on a steep gable roof: gable, hip and shed.
    {
        Project *p = add(QStringLiteral("dormers-gable-roof"), RoofStyle::Gable, {{0, 0}, {44, 0}, {44, 28}, {0, 28}}, {}, 10);
        const double f = units::feet(1);
        for (int i = 0; i < 3; ++i) {
            Dormer d;
            d.id = p->nextId();
            d.kind = DormerKind(i);
            d.at = Vec2{8.0 + 14.0 * i, 3.5} * f;
            p->dormers.push_back(d);
        }
        Dormer back;
        back.id = p->nextId();
        back.kind = DormerKind::Shed;
        back.at = Vec2{22, 24.5} * f;
        back.width = 20 * f;
        back.windowWidth = 6 * f;
        p->dormers.push_back(back);
    }
    {
        Project *p = add(QStringLiteral("dormers-hip-L"), RoofStyle::Hip, L, {}, 9);
        const double f = units::feet(1);
        Dormer d;
        d.id = p->nextId();
        d.at = Vec2{12, 3.5} * f;
        p->dormers.push_back(d);
        d.id = p->nextId();
        d.kind = DormerKind::Hip;
        d.at = Vec2{36.5, 12} * f;
        p->dormers.push_back(d);
    }
    // A wide chimney on a hip roof gets a cricket; a narrow one on the gable doesn't.
    {
        Project *p = add(QStringLiteral("chimneys-cricket"), RoofStyle::Hip, {{0, 0}, {40, 0}, {40, 28}, {0, 28}}, {}, 8);
        const double f = units::feet(1);
        Chimney c;
        c.id = p->nextId();
        c.at = Vec2{14, 5} * f;
        c.width = 48 * units::inches(1);
        p->chimneys.push_back(c);
        c.id = p->nextId();
        c.at = Vec2{30, 22} * f;
        c.width = 24 * units::inches(1);
        p->chimneys.push_back(c);
    }
    add(QStringLiteral("rect-gable"), RoofStyle::Gable, {{0, 0}, {40, 0}, {40, 30}, {0, 30}});
    // Wall framing: 12' walls (a fire block row), a door and windows on the
    // front, interior walls teed into the front and back and into each other.
    {
        Project *p = add(QStringLiteral("framing-details"), RoofStyle::Gable, {{0, 0}, {32, 0}, {32, 24}, {0, 24}});
        const double f = units::feet(1);
        for (Wall w : std::vector<Wall>(p->walls().begin(), p->walls().end())) {
            w.height = units::feet(12);
            p->replaceWall(w);
        }
        roofCaseInterior(*p, {16, 0}, {16, 24});
        roofCaseInterior(*p, {0, 12}, {16, 12});
        const Id front = p->walls().front().id;
        Opening o;
        o.wallId = front;
        o.kind = OpeningKind::Window;
        o.width = units::inches(48);
        o.height = units::inches(48);
        o.sill = units::inches(36);
        o.offset = 6 * f;
        o.id = p->nextId();
        p->addOpening(o);
        o.offset = 25 * f;
        o.width = units::inches(72);
        o.id = p->nextId();
        p->addOpening(o);
        Opening d;
        d.wallId = front;
        d.kind = OpeningKind::Door;
        d.width = units::inches(36);
        d.height = units::inches(80);
        d.offset = 12 * f;
        d.id = p->nextId();
        p->addOpening(d);
    }
    // Mixed pitches: steep ends on a hip, a shallow front slope on a gable L.
    {
        Project *p = add(QStringLiteral("rect-hip-steep-ends"), RoofStyle::Hip, {{0, 0}, {40, 0}, {40, 28}, {0, 28}});
        for (Wall w : std::vector<Wall>(p->walls().begin(), p->walls().end()))
            if (std::abs(w.start.x - w.end.x) < 1) {
                w.roofPitch = 12;
                p->replaceWall(w);
            }
    }
    {
        Project *p = add(QStringLiteral("L-gable-shallow-front"), RoofStyle::Gable, L);
        Wall w = p->walls().front();
        w.roofPitch = 3;
        p->replaceWall(w);
    }
    // A garage on a slab beside the house, its front wall stepped back from the
    // house's front corner, so a short piece of the house's side wall is outside.
    {
        Project p = roofCaseProject(RoofStyle::Gable, 6);
        roofCaseLoop(p, {{0, 0}, {0, 40}, {40, 40}, {40, 0}});
        roofCaseInterior(p, {40, 6}, {64, 6}, WallKind::Exterior);
        roofCaseInterior(p, {64, 6}, {64, 34}, WallKind::Exterior);
        roofCaseInterior(p, {64, 34}, {40, 34}, WallKind::Exterior);
        const double f = units::feet(1);
        p.addRoom(p.makeRoom({{40 * f, 6 * f}, {64 * f, 6 * f}, {64 * f, 34 * f}, {40 * f, 34 * f}}, QStringLiteral("Garage")));
        out.push_back({QStringLiteral("step-garage-slab"), p});
    }
    return out;
}

} // namespace hewn
