// Editing a pole barn: what each selected thing offers in the quick tools and
// the 3D right-click menu (sizes, spacings, colours), selecting from the 3D
// view, and removing what is selected.
#include "polebarnhelpers.h"
#include "polebarnworkspace.h"
#include "theme.h"
#include "view3d.h"

#include <QColorDialog>
#include <QGroupBox>
#include <QInputDialog>
#include <QMenu>
#include <QPixmap>
#include <QScrollArea>
#include <QTableWidget>

#include <cmath>

using namespace barnhelp;
using barnview::Part;
using barnview::Selection;
using hewn::Vec2;
using hewn::Vec3;
namespace units = hewn::units;

namespace {
QString len(double mm) { return units::formatLength(mm); }
bool near(double a, double b) { return std::abs(a - b) < 1.0; }

// A list of lengths to pick from that also takes a typed length.
BarnAction lengths(const QString &text, const QString &tip, const QString &name, const std::vector<double> &values, double current,
                   std::function<void(double)> set, std::function<QString(double)> label = {})
{
    BarnAction a;
    a.text = text;
    a.tip = tip;
    a.name = name;
    for (size_t i = 0; i < values.size(); ++i) {
        a.choices << (label ? label(values[i]) : len(values[i]));
        if (near(values[i], current))
            a.current = int(i);
    }
    a.shown = label ? label(current) : len(current);
    a.choose = [values, set](int i) {
        if (i >= 0 && i < int(values.size()))
            set(values[size_t(i)]);
    };
    a.typed = [set](const QString &t) {
        if (const auto v = units::parseLength(t); v && *v >= 0)
            set(*v);
    };
    return a;
}
std::vector<double> inFeet(std::initializer_list<double> f)
{
    std::vector<double> out;
    for (double x : f)
        out.push_back(feet(x));
    return out;
}
std::vector<double> inInches(std::initializer_list<double> f)
{
    std::vector<double> out;
    for (double x : f)
        out.push_back(inches(x));
    return out;
}
} // namespace

void PoleBarnWorkspace::select(int opening)
{
    setSelection(opening >= 0 && opening < int(m_barn.openings.size()) ? Selection{Part::Opening, opening} : Selection{});
}

void PoleBarnWorkspace::setSelection(Selection sel)
{
    auto valid = [&] {
        switch (sel.part) {
        case Part::Opening: return sel.index >= 0 && sel.index < int(m_barn.openings.size());
        case Part::AddOn: return sel.index >= 0 && sel.index < int(m_barn.addOns.size());
        case Part::Partition: return sel.index >= 0 && sel.index < int(m_barn.partitions.size());
        case Part::None: return false;
        default: return true;
        }
    };
    if (!valid())
        sel = {};
    m_sel = sel;
    refreshDetails();
    if (m_openings) {
        m_openings->clearSelection();
        if (sel.part == Part::Opening)
            m_openings->selectRow(sel.index);
    }
    showSelectedSettings();
    m_canvas->selectionChanged();
}

void PoleBarnWorkspace::removeSelection()
{
    const Selection sel = m_sel;
    const int i = sel.index;
    switch (sel.part) {
    case Part::Opening:
        setSelection({});
        change(tr("Remove opening"), [i](PoleBarn &b) {
            if (i < int(b.openings.size()))
                b.openings.erase(b.openings.begin() + i);
        });
        break;
    case Part::AddOn:
        setSelection({});
        change(tr("Remove add-on"), [i](PoleBarn &b) {
            if (i < int(b.addOns.size()))
                b.addOns.erase(b.addOns.begin() + i);
        });
        break;
    case Part::Partition:
        setSelection({});
        change(tr("Remove inside wall"), [i](PoleBarn &b) {
            if (i < int(b.partitions.size()))
                b.partitions.erase(b.partitions.begin() + i);
        });
        break;
    default: break;
    }
}

// Shows the settings for what is selected in the panel on the left.
void PoleBarnWorkspace::showSelectedSettings()
{
    for (QGroupBox *g : m_addOnBoxes)
        g->setStyleSheet(QString());
    QWidget *show = nullptr;
    switch (m_sel.part) {
    case Part::Opening: show = m_details; break;
    case Part::Partition: show = m_partDetails; break;
    case Part::AddOn:
        if (m_sel.index >= 0 && m_sel.index < int(m_addOnBoxes.size())) {
            QGroupBox *g = m_addOnBoxes[size_t(m_sel.index)];
            g->setStyleSheet(QStringLiteral("QGroupBox { border: 2px solid %1; border-radius: 4px; }").arg(theme().selection.name()));
            show = g;
        }
        break;
    case Part::Wall:
    case Part::Eave: show = m_buildingGroup; break;
    case Part::Post: show = m_postsGroup; break;
    case Part::Girt:
    case Part::Wainscot: show = m_wallsGroup; break;
    case Part::Roof:
    case Part::Ridge:
    case Part::Truss:
    case Part::Purlin: show = m_roofGroup; break;
    case Part::None: break;
    }
    if (show && m_scroll && show->isVisible())
        m_scroll->ensureWidgetVisible(show, 10, 10);
}

std::vector<BarnAction> PoleBarnWorkspace::actionsFor(Selection sel)
{
    std::vector<BarnAction> out;
    const PoleBarn &b = m_barn;
    const int i = sel.index;
    auto button = [&](const QString &text, const QString &tip, const QString &name, std::function<void()> run) {
        BarnAction a;
        a.text = text;
        a.tip = tip;
        a.name = name;
        a.run = std::move(run);
        out.push_back(a);
    };
    auto pick = [&](const QString &text, const QString &tip, const QString &name, const QStringList &choices, int current,
                    std::function<void(int)> choose) {
        BarnAction a;
        a.text = text;
        a.tip = tip;
        a.name = name;
        a.choices = choices;
        a.current = current;
        a.choose = std::move(choose);
        out.push_back(a);
    };
    auto colour = [&](const QString &text, const QString &name, unsigned Colors::*field) {
        BarnAction a;
        a.text = text;
        a.tip = tr("%1 colour").arg(text);
        a.name = name;
        const auto palette = steelColors();
        for (size_t k = 0; k < palette.size(); ++k) {
            a.choices << palette[k].name;
            a.swatches.push_back(palette[k].rgb);
            if (palette[k].rgb == (b.colors.*field & 0xffffff))
                a.current = int(k);
        }
        a.choices << tr("Custom…");
        a.swatches.push_back(0);
        if (a.current < 0)
            a.shown = tr("Custom");
        a.choose = [this, palette, field, text](int k) {
            unsigned rgb = 0;
            if (k >= 0 && k < int(palette.size())) {
                rgb = palette[size_t(k)].rgb;
            } else {
                const QColor c = QColorDialog::getColor(QColor(QRgb(m_barn.colors.*field)), this, text);
                if (!c.isValid())
                    return;
                rgb = c.rgb() & 0xffffff;
            }
            change(tr("Change %1 colour").arg(text.toLower()), [&](PoleBarn &x) { x.colors.*field = rgb; });
        };
        out.push_back(a);
    };
    auto set = [this](const QString &what, std::function<void(PoleBarn &)> fn) { change(what, fn); };

    switch (sel.part) {
    case Part::Opening: {
        if (i < 0 || i >= int(b.openings.size()))
            break;
        const Opening o = b.openings[size_t(i)];
        const auto sizes = hewn::standardSizes(sizeFamily(o.kind));
        BarnAction size;
        size.text = tr("Size");
        size.tip = tr("Pick a standard size, or type one: 3050, 3068, 9x7, 12' x 14', 36x80. The centre stays put.");
        size.name = QStringLiteral("barnQuickSize");
        for (size_t k = 0; k < sizes.size(); ++k) {
            size.choices << sizes[k].label;
            if (near(sizes[k].width, o.width) && near(sizes[k].height, o.height))
                size.current = int(k);
        }
        size.shown = hewn::sizeName(o.width, o.height, hewn::usesSizeCode(sizeFamily(o.kind)));
        auto apply = [this, i](double w, double h) {
            change(tr("Resize opening"), [&](PoleBarn &x) {
                if (i < int(x.openings.size()))
                    resizeOpening(x, x.openings[size_t(i)], w, h);
            });
        };
        size.choose = [sizes, apply](int k) {
            if (k >= 0 && k < int(sizes.size()))
                apply(sizes[size_t(k)].width, sizes[size_t(k)].height);
        };
        size.typed = [apply](const QString &t) {
            if (const auto s = hewn::parseOpeningSize(t))
                apply(s->first, s->second);
        };
        out.push_back(size);
        if (o.kind == OpeningKind::Overhead || o.kind == OpeningKind::Sliding) {
            const bool overhead = o.kind == OpeningKind::Overhead;
            button(overhead ? tr("Make slider") : tr("Make overhead"), tr("Switch between an overhead door and a sliding door"),
                   QStringLiteral("barnQuickKind"), [set, i, overhead] {
                       set(QObject::tr("Change door"), [&](PoleBarn &x) {
                           x.openings[size_t(i)].kind = overhead ? OpeningKind::Sliding : OpeningKind::Overhead;
                       });
                   });
        }
        button(tr("Centre"), tr("Slide it to the middle of its wall"), QStringLiteral("barnQuickCentre"), [set, i] {
            set(QObject::tr("Center opening"), [&](PoleBarn &x) {
                Opening &q = x.openings[size_t(i)];
                q.offset = std::max(0.0, (wallLength(x, q.wall) - q.width) / 2);
            });
        });
        if (!isEndwall(o.wall) && (o.kind == OpeningKind::WalkDoor || o.kind == OpeningKind::Window)) {
            button(tr("Centre in bay"), tr("Slide it to the middle of the bay between the posts it is in"), QStringLiteral("barnQuickBay"), [set, i] {
                set(QObject::tr("Center in bay"), [&](PoleBarn &x) {
                    Opening &q = x.openings[size_t(i)];
                    const double bay = hewn::barn::layout(x).sidewallPostSpacing;
                    const double mid = (std::floor((q.offset + q.width / 2) / bay) + 0.5) * bay;
                    q.offset = std::clamp(mid - q.width / 2, 0.0, std::max(0.0, wallLength(x, q.wall) - q.width));
                });
            });
        }
        button(tr("Duplicate"), tr("Place a copy beside it on the same wall"), QStringLiteral("barnQuickDuplicate"), [this, i] {
            change(tr("Duplicate opening"), [&](PoleBarn &x) {
                Opening q = x.openings[size_t(i)];
                const double wl = wallLength(x, q.wall), gap = isEndwall(q.wall) || q.kind == OpeningKind::Overhead ? feet(2) : hewn::barn::layout(x).sidewallPostSpacing - q.width;
                const double right = q.offset + q.width + std::max(gap, inches(12));
                q.offset = right + q.width <= wl ? right : std::max(0.0, q.offset - q.width - std::max(gap, inches(12)));
                x.openings.push_back(q);
            });
            select(int(m_barn.openings.size()) - 1);
        });
        button(tr("Delete"), tr("Remove it"), QStringLiteral("barnQuickDelete"), [this] { removeSelection(); });
        break;
    }
    case Part::AddOn: {
        const auto gs = addOnGeometry(b);
        if (i < 0 || i >= int(gs.size()))
            break;
        const AddOn a = b.addOns[size_t(i)];
        const AddOnGeometry &g = gs[size_t(i)];
        auto edit = [this, i](const QString &what, std::function<void(AddOn &)> fn) {
            change(what, [&](PoleBarn &x) {
                if (i < int(x.addOns.size()))
                    fn(x.addOns[size_t(i)]);
            });
        };
        out.push_back(lengths(tr("Depth"), tr("Out from the wall to the outside of the posts"), QStringLiteral("barnQuickDepth"),
                              inFeet({4, 6, 8, 10, 12, 14, 16, 20}), a.depth,
                              [edit](double v) { edit(QObject::tr("Change add-on depth"), [v](AddOn &x) { x.depth = v; }); }));
        if (a.kind == AddOnKind::LeanTo) {
            QStringList pitches;
            const std::vector<double> ps{1, 2, 3, 4};
            int cur = -1;
            for (size_t k = 0; k < ps.size(); ++k) {
                pitches << tr("%1 in 12").arg(ps[k]);
                if (std::abs(a.pitch - ps[k]) < 1e-6)
                    cur = int(k);
            }
            pick(tr("Pitch"), tr("The lean-to's roof slope"), QStringLiteral("barnQuickPitch"), pitches, cur, [edit, ps](int k) {
                edit(QObject::tr("Change lean-to pitch"), [&](AddOn &x) { x.pitch = ps[size_t(k)]; });
            });
            if (g.length < wallLength(b, a.wall) - 1)
                button(tr("Whole wall"), tr("Run it the full length of the wall"), QStringLiteral("barnQuickWhole"),
                       [edit] { edit(QObject::tr("Lean-to along the whole wall"), [](AddOn &x) { x.from = x.to = 0; }); });
            button(a.enclosed ? tr("Open it") : tr("Enclose"), tr("Steel walls on its open sides, or none"), QStringLiteral("barnQuickEnclose"),
                   [edit, on = !a.enclosed] { edit(on ? QObject::tr("Enclose lean-to") : QObject::tr("Open lean-to"), [on](AddOn &x) { x.enclosed = on; }); });
        }
        button(a.slab ? tr("No slab") : tr("Slab"), tr("A concrete slab under it, or none"), QStringLiteral("barnQuickSlab"),
               [edit, on = !a.slab] { edit(QObject::tr("Change add-on slab"), [on](AddOn &x) { x.slab = on; }); });
        button(tr("Delete"), tr("Remove it"), QStringLiteral("barnQuickDelete"), [this] { removeSelection(); });
        break;
    }
    case Part::Partition: {
        if (i < 0 || i >= int(b.partitions.size()))
            break;
        const Partition q = b.partitions[size_t(i)];
        auto edit = [this, i](const QString &what, std::function<void(Partition &)> fn) {
            change(what, [&](PoleBarn &x) {
                if (i < int(x.partitions.size()))
                    fn(x.partitions[size_t(i)]);
            });
        };
        BarnAction h = lengths(tr("Height"), tr("Slab to the top plate"), QStringLiteral("barnQuickHeight"), inFeet({8, 9, 10, 12}),
                               partitionHeight(b, q), [edit](double v) { edit(QObject::tr("Change inside wall height"), [v](Partition &x) { x.height = v; }); });
        h.choices << tr("To the trusses");
        if (q.height < 1)
            h.current = int(h.choices.size()) - 1;
        const auto choose = h.choose;
        const int last = int(h.choices.size()) - 1;
        h.choose = [choose, edit, last](int k) {
            if (k == last)
                edit(QObject::tr("Change inside wall height"), [](Partition &x) { x.height = 0; });
            else
                choose(k);
        };
        out.push_back(h);
        QStringList finishes;
        for (int k = 0; k <= int(kLastPartitionFinish); ++k)
            finishes << partitionFinishName(PartitionFinish(k));
        pick(QString(), tr("What covers both faces"), QStringLiteral("barnQuickFinish"), finishes, int(q.finish), [edit](int k) {
            edit(QObject::tr("Change inside wall finish"), [k](Partition &x) { x.finish = PartitionFinish(k); });
        });
        pick(QString(), tr("Stud size"), QStringLiteral("barnQuickStuds"), {QStringLiteral("2x4"), QStringLiteral("2x6")}, q.twoBySix ? 1 : 0,
             [edit](int k) { edit(QObject::tr("Change inside wall studs"), [k](Partition &x) { x.twoBySix = k == 1; }); });
        if (q.doorWidth > 1)
            button(tr("No door"), tr("Take the door out of this wall"), QStringLiteral("barnQuickDoor"),
                   [edit] { edit(QObject::tr("Remove door"), [](Partition &x) { x.doorWidth = 0; }); });
        else
            button(tr("Add door"), tr("A 3' 0\" door in the middle of this wall"), QStringLiteral("barnQuickDoor"), [edit] {
                edit(QObject::tr("Add door"), [](Partition &x) {
                    const double L = distance(x.a, x.b);
                    x.doorWidth = std::min(inches(36), std::max(0.0, L - inches(8)));
                    x.doorAt = std::max(0.0, (L - x.doorWidth) / 2);
                });
            });
        button(tr("Delete"), tr("Remove it"), QStringLiteral("barnQuickDelete"), [this] { removeSelection(); });
        break;
    }
    case Part::Wall:
    case Part::Eave: {
        const Wall w = Wall(std::clamp(i, 0, 3));
        if (sel.part == Part::Wall) {
            // Building sizes, width (truss span) by length.
            const std::vector<std::pair<int, int>> sizes{{24, 24}, {24, 32}, {30, 40}, {30, 48}, {36, 48}, {40, 56},
                                                         {40, 60}, {40, 64}, {40, 80}, {48, 72}, {50, 80}, {60, 100}};
            BarnAction a;
            a.text = tr("Size");
            a.tip = tr("Width (truss span) by length. Pick one or type one, like 32x48; the front left corner stays put.");
            a.name = QStringLiteral("barnQuickBuilding");
            for (size_t k = 0; k < sizes.size(); ++k) {
                a.choices << QStringLiteral("%1' x %2'").arg(sizes[k].first).arg(sizes[k].second);
                if (near(feet(sizes[k].first), b.width) && near(feet(sizes[k].second), b.length))
                    a.current = int(k);
            }
            a.shown = QStringLiteral("%1 x %2").arg(len(b.width), len(b.length));
            auto apply = [this](double w2, double l2) {
                change(tr("Change building size"), [&](PoleBarn &x) {
                    resizeBarn(x, Wall::Back, std::max(w2, feet(8)));
                    resizeBarn(x, Wall::Right, std::max(l2, feet(8)));
                });
            };
            a.choose = [sizes, apply](int k) { apply(feet(sizes[size_t(k)].first), feet(sizes[size_t(k)].second)); };
            a.typed = [apply](const QString &t) {
                if (const auto s = units::parseSize(t))
                    apply(s->first, s->second);
            };
            out.push_back(a);
        }
        out.push_back(lengths(tr("Eave"), tr("Top of slab to the bottom of the truss heel"), QStringLiteral("barnQuickEave"),
                              inFeet({8, 10, 12, 14, 16, 18, 20}), b.eaveHeight,
                              [set](double v) { set(QObject::tr("Change eave height"), [v](PoleBarn &x) { x.eaveHeight = std::max(v, feet(6)); }); }));
        if (sel.part == Part::Wall) {
            colour(tr("Walls"), QStringLiteral("barnQuickWallColor"), &Colors::walls);
            if (b.wainscotHeight > 0)
                colour(tr("Wainscot"), QStringLiteral("barnQuickWainscotColor"), &Colors::wainscot);
            button(tr("Lean-to here"), tr("Add a lean-to along this wall"), QStringLiteral("barnQuickLeanTo"), [this, w] {
                change(tr("Add lean-to"), [w](PoleBarn &x) {
                    AddOn a;
                    a.wall = w;
                    a.depth = isEndwall(w) ? std::min(feet(12), x.length / 2) : feet(12);
                    x.addOns.push_back(a);
                });
                setSelection({Part::AddOn, int(m_barn.addOns.size()) - 1});
            });
            if (isEndwall(w))
                button(tr("Porch here"), tr("Carry the roof out past this endwall on posts"), QStringLiteral("barnQuickPorch"), [this, w] {
                    change(tr("Add gable porch"), [w](PoleBarn &x) {
                        AddOn a;
                        a.kind = AddOnKind::GablePorch;
                        a.wall = w;
                        a.depth = std::max(feet(4), std::round(x.baySpacing / feet(1)) * feet(1));
                        x.addOns.push_back(a);
                    });
                    setSelection({Part::AddOn, int(m_barn.addOns.size()) - 1});
                });
        }
        break;
    }
    case Part::Ridge:
    case Part::Roof: {
        QStringList pitches;
        const std::vector<double> ps{1, 2, 3, 4, 5, 6, 7, 8, 10, 12};
        int cur = -1;
        for (size_t k = 0; k < ps.size(); ++k) {
            pitches << tr("%1 in 12").arg(ps[k]);
            if (std::abs(b.pitch - ps[k]) < 1e-6)
                cur = int(k);
        }
        pick(tr("Pitch"), tr("Roof slope, rise in 12"), QStringLiteral("barnQuickPitch"), pitches, cur,
             [set, ps](int k) { set(QObject::tr("Change roof pitch"), [&](PoleBarn &x) { x.pitch = ps[size_t(k)]; }); });
        if (sel.part == Part::Roof) {
            out.push_back(lengths(tr("Eaves"), tr("Eave overhang past the sidewalls"), QStringLiteral("barnQuickEaveOverhang"),
                                  inInches({0, 6, 12, 18, 24}), b.eaveOverhang,
                                  [set](double v) { set(QObject::tr("Change eave overhang"), [v](PoleBarn &x) { x.eaveOverhang = std::min(v, feet(4)); }); }));
            out.push_back(lengths(tr("Gables"), tr("Gable overhang past the endwalls"), QStringLiteral("barnQuickGableOverhang"),
                                  inInches({0, 6, 12, 18, 24}), b.gableOverhang,
                                  [set](double v) { set(QObject::tr("Change gable overhang"), [v](PoleBarn &x) { x.gableOverhang = std::min(v, feet(4)); }); }));
            colour(tr("Roof"), QStringLiteral("barnQuickRoofColor"), &Colors::roof);
            colour(tr("Trim"), QStringLiteral("barnQuickTrimColor"), &Colors::trim);
        }
        break;
    }
    case Part::Wainscot:
        out.push_back(lengths(tr("Wainscot"), tr("Height of the wainscot band"), QStringLiteral("barnQuickWainscot"),
                              inInches({30, 36, 42, 48}), b.wainscotHeight,
                              [set](double v) { set(QObject::tr("Change wainscot height"), [v](PoleBarn &x) { x.wainscotHeight = v; }); }));
        button(tr("No wainscot"), tr("Run the wall steel down to the base"), QStringLiteral("barnQuickNoWainscot"),
               [set] { set(QObject::tr("Remove wainscot"), [](PoleBarn &x) { x.wainscotHeight = 0; }); });
        colour(tr("Colour"), QStringLiteral("barnQuickWainscotColor"), &Colors::wainscot);
        break;
    case Part::Post: {
        out.push_back(lengths(tr("Bays"), tr("Sidewall post spacing, on centre (posts are spread evenly)"), QStringLiteral("barnQuickBays"),
                              inFeet({6, 7, 8, 9, 10, 12}), b.baySpacing,
                              [set](double v) { set(QObject::tr("Change bay spacing"), [v](PoleBarn &x) { x.baySpacing = std::max(v, feet(2)); }); }));
        QStringList sizes;
        for (int k = 0; k <= int(kLastPostSize); ++k)
            sizes << postSizeName(PostSize(k));
        pick(tr("Post"), tr("Post size"), QStringLiteral("barnQuickPostSize"), sizes, int(b.postSize),
             [set](int k) { set(QObject::tr("Change post"), [k](PoleBarn &x) { x.postSize = PostSize(k); }); });
        break;
    }
    case Part::Truss: {
        pick(tr("Trusses"), tr("Where the trusses bear"), QStringLiteral("barnQuickBearing"), {tr("At every post"), tr("On carriers")}, int(b.bearing),
             [set](int k) { set(QObject::tr("Change trusses"), [k](PoleBarn &x) { x.bearing = TrussBearing(k); }); });
        if (b.bearing == TrussBearing::OnCarriers)
            out.push_back(lengths(tr("Spacing"), tr("Truss spacing on the carriers"), QStringLiteral("barnQuickTrussSpacing"),
                                  inFeet({2, 4, 6, 8}), b.trussSpacing,
                                  [set](double v) { set(QObject::tr("Change truss spacing"), [v](PoleBarn &x) { x.trussSpacing = std::max(v, feet(1)); }); }));
        else
            out.push_back(lengths(tr("Bays"), tr("A truss at every post: the post spacing"), QStringLiteral("barnQuickBays"),
                                  inFeet({6, 7, 8, 9, 10, 12}), b.baySpacing,
                                  [set](double v) { set(QObject::tr("Change bay spacing"), [v](PoleBarn &x) { x.baySpacing = std::max(v, feet(2)); }); }));
        break;
    }
    case Part::Purlin: {
        out.push_back(lengths(tr("Purlins"), tr("Purlin spacing up the slope"), QStringLiteral("barnQuickPurlins"), inInches({16, 19.2, 24, 30, 36}),
                              b.purlinSpacing, [set](double v) { set(QObject::tr("Change purlin spacing"), [v](PoleBarn &x) { x.purlinSpacing = std::max(v, inches(12)); }); },
                              [](double v) { return units::formatInches(v); }));
        pick(QString(), tr("Purlin size"), QStringLiteral("barnQuickPurlinSize"), {tr("Suggest"), QStringLiteral("2x4"), QStringLiteral("2x6"), QStringLiteral("2x8")},
             int(b.purlinSize), [set](int k) { set(QObject::tr("Change purlin size"), [k](PoleBarn &x) { x.purlinSize = PurlinSize(k); }); });
        break;
    }
    case Part::Girt: {
        out.push_back(lengths(tr("Girts"), tr("Girt spacing up the wall"), QStringLiteral("barnQuickGirts"), inInches({16, 24, 30, 36}), b.girtSpacing,
                              [set](double v) { set(QObject::tr("Change girt spacing"), [v](PoleBarn &x) { x.girtSpacing = std::max(v, inches(12)); }); },
                              [](double v) { return units::formatInches(v); }));
        pick(QString(), tr("Girt size"), QStringLiteral("barnQuickGirtSize"), {QStringLiteral("2x4"), QStringLiteral("2x6")}, int(b.girtSize),
             [set](int k) { set(QObject::tr("Change girts"), [k](PoleBarn &x) { x.girtSize = GirtSize(k); }); });
        break;
    }
    case Part::None: break;
    }
    return out;
}

// ---------------------------------------------------------------- 3D

Selection PoleBarnWorkspace::pick3d(const Vec3 &p, bool roofSurface, Wall *wallOut, double *alongOut) const
{
    const PoleBarn &b = m_barn;
    const Vec2 q{p.x, p.y};
    const double L = b.length, W = b.width;
    const bool inside = q.x > inches(2) && q.x < L - inches(2) && q.y > inches(2) && q.y < W - inches(2);
    // Lean-tos and porches, outside the building's walls
    if (!inside) {
        const auto gs = addOnGeometry(b);
        for (int i = 0; i < int(gs.size()); ++i) {
            const AddOnGeometry &g = gs[size_t(i)];
            const Vec2 dir = (g.b - g.a).normalized();
            const double u = dot(q - g.a, dir), v = dot(q - g.a, g.out);
            const double reach = g.kind == AddOnKind::LeanTo ? g.depth + g.overhang : g.depth;
            if (u >= -inches(6) && u <= g.length + inches(6) && v >= inches(8) && v <= reach + inches(6))
                return {Part::AddOn, i};
        }
    }
    if (roofSurface)
        return {Part::Roof, -1};
    // Inside walls
    for (int i = 0; i < int(b.partitions.size()); ++i) {
        const Partition &w = b.partitions[size_t(i)];
        if (distance(q, closestPointOnSegment(q, w.a, w.b)) <= partitionThickness(w) / 2 + inches(3) && p.z <= partitionHeight(b, w) + inches(3))
            return {Part::Partition, i};
    }
    // The walls, and the doors and windows in them
    Wall best = Wall::Front;
    double bestD = 1e18, bestAlong = 0;
    for (Wall w : {Wall::Front, Wall::Back, Wall::Left, Wall::Right}) {
        const double wl = wallLength(b, w);
        const Vec2 a = wallPoint(b, w, 0), z = wallPoint(b, w, wl);
        const Vec2 dir = (z - a).normalized();
        const double u = dot(q - a, dir);
        if (u < -inches(8) || u > wl + inches(8))
            continue;
        const double d = std::abs(dot(q - a, dir.perpendicular()));
        if (d < bestD) {
            bestD = d;
            best = w;
            bestAlong = std::clamp(u, 0.0, wl);
        }
    }
    if (bestD > inches(10))
        return {};
    if (wallOut)
        *wallOut = best;
    if (alongOut)
        *alongOut = bestAlong;
    for (int i = 0; i < int(b.openings.size()); ++i) {
        const Opening &o = b.openings[size_t(i)];
        const double bottom = o.kind == OpeningKind::Window ? o.sill : 0;
        if (o.wall == best && bestAlong >= o.offset - inches(4) && bestAlong <= o.offset + o.width + inches(4) && p.z >= bottom - inches(4) &&
            p.z <= bottom + o.height + inches(4))
            return {Part::Opening, i};
    }
    if (b.wainscotHeight > 0 && p.z < b.wainscotHeight && p.z > inches(1))
        return {Part::Wainscot, int(best)};
    return {Part::Wall, int(best)};
}

void PoleBarnWorkspace::show3dMenu(const Vec3 &point, bool roof, QPoint globalPos)
{
    Wall wall = Wall::Front;
    double along = -1;
    const Selection sel = pick3d(point, roof, &wall, &along);
    setSelection(sel);
    QMenu menu(this);
    QString title;
    switch (sel.part) {
    case Part::Opening: title = openingKindName(m_barn.openings[size_t(sel.index)].kind); break;
    case Part::AddOn: title = addOnKindName(m_barn.addOns[size_t(sel.index)].kind); break;
    case Part::Partition: title = tr("Inside wall"); break;
    case Part::Wall: title = wallName(Wall(sel.index)); break;
    case Part::Wainscot: title = tr("Wainscot, %1").arg(wallName(Wall(sel.index)).toLower()); break;
    case Part::Roof: title = tr("Roof"); break;
    default: title = tr("Pole barn"); break;
    }
    menu.addSection(title);
    for (const BarnAction &a : actionsFor(sel)) {
        if (a.choices.isEmpty()) {
            QAction *act = menu.addAction(a.text);
            act->setToolTip(a.tip);
            connect(act, &QAction::triggered, this, a.run);
            continue;
        }
        QMenu *sub = menu.addMenu(a.text.isEmpty() ? a.tip : a.text);
        for (int k = 0; k < a.choices.size(); ++k) {
            QAction *act = sub->addAction(a.choices[k]);
            if (k < int(a.swatches.size()) && a.swatches[size_t(k)]) {
                QPixmap px(14, 14);
                px.fill(QColor(QRgb(0xff000000u | a.swatches[size_t(k)])));
                act->setIcon(QIcon(px));
            }
            act->setCheckable(true);
            act->setChecked(k == a.current);
            const auto choose = a.choose;
            connect(act, &QAction::triggered, this, [choose, k] { choose(k); });
        }
        if (a.typed) {
            sub->addSeparator();
            const auto typed = a.typed;
            const QString shown = a.current >= 0 ? a.choices[a.current] : a.shown, label = a.text;
            connect(sub->addAction(tr("Type…")), &QAction::triggered, this, [this, typed, shown, label] {
                bool ok = false;
                const QString t = QInputDialog::getText(this, label, tr("%1:").arg(label), QLineEdit::Normal, shown, &ok);
                if (ok && !t.trimmed().isEmpty())
                    typed(t);
            });
        }
    }
    // A wall: put a door or window where it was clicked.
    if (sel.part == Part::Wall || sel.part == Part::Wainscot) {
        menu.addSeparator();
        const double z = point.z;
        for (OpeningKind k : {OpeningKind::Overhead, OpeningKind::Sliding, OpeningKind::WalkDoor, OpeningKind::Window}) {
            connect(menu.addAction(tr("Add %1 here").arg(openingKindName(k).toLower())), &QAction::triggered, this, [this, k, wall, along, z] {
                Opening o = defaultOpening(k, m_barn.eaveHeight);
                o.wall = wall;
                const double wl = wallLength(m_barn, wall);
                o.width = std::min(o.width, wl);
                o.offset = snapToBay(m_barn, o, snapInch(std::clamp(along - o.width / 2, 0.0, wl - o.width)));
                if (k == OpeningKind::Window)
                    o.sill = snapInch(std::clamp(z - o.height / 2, inches(12), std::max(inches(12), m_barn.eaveHeight - o.height - inches(12))));
                change(tr("Add %1").arg(openingKindName(k).toLower()), [o](PoleBarn &b) { b.openings.push_back(o); });
                select(int(m_barn.openings.size()) - 1);
            });
        }
    }
    menu.exec(globalPos);
}
