// Details for more than one selected thing: change them all at once.
// Boxes show a value when every selected item has the same one and stand
// empty ("Mixed") when they differ; whatever is typed goes to all of them.
// A box also takes +6" or -1' to add to or take from each one's own value.
#include "propertiespanel.h"

#include "commands.h"
#include "document.h"
#include "editing.h"
#include "finishes.h"
#include "planscene.h"
#include "similar.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QUndoStack>
#include <algorithm>
#include <cmath>
#include <map>

using namespace hewn;

namespace {
bool allSame(const std::vector<double> &values)
{
    return std::all_of(values.begin(), values.end(), [&](double v) { return std::abs(v - values.front()) < 0.5; });
}
} // namespace

void PropertiesPanel::selectOnlyIds(const std::vector<Id> &ids)
{
    // Picking items on the scene changes the selection, which refreshes this panel.
    for (QGraphicsItem *item : m_scene->items()) {
        const Id id = item->data(kIdRole).toULongLong();
        if (id)
            item->setSelected(std::find(ids.begin(), ids.end(), id) != ids.end());
    }
}

QLineEdit *PropertiesPanel::multiLengthField(const QString &label, const std::vector<Id> &ids,
                                             const std::function<double(const Project &, Id)> &value, const QString &undoText,
                                             const std::function<void(Project &, Id, double)> &apply, double minimum)
{
    const auto system = m_doc->project().unitSystem;
    std::vector<double> values;
    for (Id id : ids)
        values.push_back(value(m_doc->project(), id));
    const bool same = !values.empty() && allSame(values);
    auto *field = new QLineEdit(same ? units::formatLength(values.front(), system) : QString(), m_form);
    if (!same)
        field->setPlaceholderText(tr("Mixed"));
    field->setToolTip(tr("Type a length for all of them, or +6\" or -1' to change each by that much. "
                         "Sums such as 12' + 6\" work too."));
    m_layout->addRow(label, field);
    connect(field, &QLineEdit::editingFinished, this, [=, this] {
        const QString text = field->text().trimmed();
        if (text.isEmpty() || (same && text == units::formatLength(values.front(), system)))
            return;
        std::vector<std::pair<Id, double>> next;
        for (size_t i = 0; i < ids.size(); ++i) {
            const auto v = units::parseLengthChange(text, values[i], system);
            if (!v || *v < minimum) {
                field->setText(same ? units::formatLength(values.front(), system) : QString());
                return;
            }
            next.push_back({ids[i], *v});
        }
        edit(undoText, [&](Project &p) {
            for (auto [id, v] : next)
                apply(p, id, v);
        });
    });
    return field;
}

void PropertiesPanel::showMany(const std::vector<Id> &ids)
{
    const Project &proj = m_doc->project();
    std::map<ItemKind, std::vector<Id>> groups;
    for (Id id : ids)
        groups[itemKind(proj, id)].push_back(id);

    auto *title = new QLabel(QStringLiteral("<b>%1</b>").arg(tr("%1 selected").arg(describeItems(proj, ids))), m_form);
    title->setWordWrap(true);
    m_layout->addRow(title);

    // Narrow a mixed selection to one kind, or widen it to everything like it.
    auto *buttons = new QWidget(m_form);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 0, 0, 0);
    auto *similar = new QPushButton(tr("Select similar"), buttons);
    similar->setToolTip(tr("Add everything on this floor like what is selected: walls of the same type and thickness, "
                           "doors and windows of the same style and size, cabinets of the same kind and width."));
    connect(similar, &QPushButton::clicked, this, [this, ids] { selectOnlyIds(similarItems(m_doc->project(), ids)); });
    row->addWidget(similar);
    row->addStretch();
    m_layout->addRow(buttons);

    if (groups.size() > 1) {
        showMessage(tr("Pick one kind to change them all at once:"));
        for (const auto &[kind, group] : groups) {
            if (kind == ItemKind::None)
                continue;
            auto *only = new QPushButton(tr("Only the %1 %2").arg(group.size()).arg(itemKindName(kind, group.size() != 1)), m_form);
            const std::vector<Id> keep = group;
            connect(only, &QPushButton::clicked, this, [this, keep] { selectOnlyIds(keep); });
            m_layout->addRow(only);
        }
        return;
    }

    const ItemKind kind = groups.begin()->first;
    const QString hint = tr("Changes go to all %1. An empty box means they differ; type +6\" to add to each.").arg(ids.size());

    switch (kind) {
    case ItemKind::Wall: {
        std::vector<int> kinds;
        for (Id id : ids)
            kinds.push_back(int(proj.wall(id)->kind));
        auto *type = new QComboBox(m_form);
        type->addItems({tr("Exterior wall"), tr("Interior wall")});
        if (std::adjacent_find(kinds.begin(), kinds.end(), std::not_equal_to<>()) == kinds.end())
            type->setCurrentIndex(kinds.front() == int(WallKind::Exterior) ? 0 : 1);
        else {
            type->insertItem(0, tr("Mixed"));
            type->setCurrentIndex(0);
        }
        m_layout->addRow(tr("Type"), type);
        connect(type, &QComboBox::activated, this, [this, ids, type](int index) {
            if (type->itemText(index) == tr("Mixed"))
                return;
            const bool exterior = type->itemText(index) == tr("Exterior wall");
            edit(tr("Change %1 walls' type").arg(ids.size()), [&](Project &p) {
                const double t = exterior ? p.defaults.exteriorWallThickness : p.defaults.interiorWallThickness;
                for (Id id : ids) {
                    Wall w = *p.wall(id);
                    w.kind = exterior ? WallKind::Exterior : WallKind::Interior;
                    p.replaceWall(w);
                    if (w.curve) {
                        w.thickness = t;
                        p.replaceWall(w);
                    } else {
                        setWallThickness(p, id, t);
                    }
                }
            });
        });
        multiLengthField(tr("Thickness"), ids, [](const Project &p, Id id) { return p.wall(id)->thickness; },
                         tr("Change %1 walls' thickness").arg(ids.size()), [](Project &p, Id id, double t) {
                             Wall w = *p.wall(id);
                             if (w.curve) {
                                 w.thickness = t;
                                 p.replaceWall(w);
                             } else {
                                 setWallThickness(p, id, t);
                             }
                         });
        multiLengthField(tr("Height"), ids, [](const Project &p, Id id) { return p.wall(id)->height; },
                         tr("Change %1 walls' height").arg(ids.size()), [](Project &p, Id id, double h) {
                             Wall w = *p.wall(id);
                             w.height = h;
                             p.replaceWall(w);
                         });
        multiLengthField(tr("Length"), ids, [](const Project &p, Id id) { return p.wall(id)->length(); },
                         tr("Change %1 walls' length").arg(ids.size()), [](Project &p, Id id, double len) {
                             if (!p.wall(id)->curve)
                                 setWallLength(p, id, len);
                         });
        phaseField(proj.wall(ids.front())->phase, true, [ids](Project &p, Phase ph) {
            for (Id id : ids) {
                Wall w = *p.wall(id);
                w.phase = ph;
                p.replaceWall(w);
            }
        });
        break;
    }
    case ItemKind::Door:
    case ItemKind::Window: {
        const bool door = kind == ItemKind::Door;
        auto *style = new QComboBox(m_form);
        std::vector<int> styles;
        for (Id id : ids)
            styles.push_back(door ? int(proj.opening(id)->doorStyle) : int(proj.opening(id)->windowStyle));
        if (door)
            for (int i = 0; i <= int(kLastDoorStyle); ++i)
                style->addItem(doorStyleName(DoorStyle(i)), i);
        else
            for (int i = 0; i <= int(WindowStyle::DoubleHung); ++i)
                style->addItem(windowStyleName(WindowStyle(i)), i);
        if (std::adjacent_find(styles.begin(), styles.end(), std::not_equal_to<>()) == styles.end())
            style->setCurrentIndex(style->findData(styles.front()));
        else {
            style->insertItem(0, tr("Mixed"), -1);
            style->setCurrentIndex(0);
        }
        m_layout->addRow(tr("Style"), style);
        connect(style, &QComboBox::activated, this, [this, ids, style, door](int index) {
            const int s = style->itemData(index).toInt();
            if (s < 0)
                return;
            edit(door ? tr("Change %1 doors' style").arg(ids.size()) : tr("Change %1 windows' style").arg(ids.size()), [&](Project &p) {
                for (Id id : ids) {
                    Opening o = *p.opening(id);
                    if (door) {
                        hewn::setDoorStyle(o, DoorStyle(s), p.defaults);
                    } else {
                        if (std::abs(o.width - typicalWidth(o.windowStyle)) < 1.0)
                            o.width = typicalWidth(WindowStyle(s));
                        o.windowStyle = WindowStyle(s);
                    }
                    p.replaceOpening(o);
                }
            });
        });
        auto setter = [](double Opening::*member) {
            return [member](Project &p, Id id, double v) {
                Opening o = *p.opening(id);
                o.*member = v;
                p.replaceOpening(o);
            };
        };
        const QString what = door ? tr("doors'") : tr("windows'");
        multiLengthField(tr("Width"), ids, [](const Project &p, Id id) { return p.opening(id)->width; },
                         tr("Change %1 %2 width").arg(ids.size()).arg(what), setter(&Opening::width));
        multiLengthField(tr("Height"), ids, [](const Project &p, Id id) { return p.opening(id)->height; },
                         tr("Change %1 %2 height").arg(ids.size()).arg(what), setter(&Opening::height));
        if (!door)
            multiLengthField(tr("Sill height"), ids, [](const Project &p, Id id) { return p.opening(id)->sill; },
                             tr("Change %1 windows' sill height").arg(ids.size()), setter(&Opening::sill), 0.0);
        break;
    }
    case ItemKind::Fixture: {
        multiLengthField(tr("Width"), ids, [](const Project &p, Id id) { return p.fixture(id)->width; },
                         tr("Change %1 widths").arg(ids.size()), [](Project &p, Id id, double v) {
                             Fixture f = *p.fixture(id);
                             f.width = v;
                             p.replaceFixture(f);
                         }, units::inches(6));
        multiLengthField(tr("Depth"), ids, [](const Project &p, Id id) { return p.fixture(id)->depth; },
                         tr("Change %1 depths").arg(ids.size()), [](Project &p, Id id, double v) {
                             Fixture f = *p.fixture(id);
                             // Keep the back where it is, so cabinets stay against the wall.
                             f.position = f.position + f.facing * ((v - f.depth) / 2);
                             f.depth = v;
                             p.replaceFixture(f);
                         }, units::inches(6));
        multiLengthField(tr("Height"), ids, [](const Project &p, Id id) { return p.fixture(id)->height; },
                         tr("Change %1 heights").arg(ids.size()), [](Project &p, Id id, double v) {
                             Fixture f = *p.fixture(id);
                             f.height = v;
                             p.replaceFixture(f);
                         });
        multiLengthField(tr("Height above floor"), ids, [](const Project &p, Id id) { return p.fixture(id)->elevation; },
                         tr("Change %1 heights above floor").arg(ids.size()), [](Project &p, Id id, double v) {
                             Fixture f = *p.fixture(id);
                             f.elevation = v;
                             p.replaceFixture(f);
                         }, 0.0);
        break;
    }
    case ItemKind::Room: {
        auto *type = new QComboBox(m_form);
        std::vector<int> types;
        for (Id id : ids)
            types.push_back(int(roomTypeOf(*proj.room(id))));
        for (int i = 1; i <= int(kLastRoomType); ++i)
            type->addItem(roomTypeName(RoomType(i)), i);
        if (std::adjacent_find(types.begin(), types.end(), std::not_equal_to<>()) == types.end())
            type->setCurrentIndex(type->findData(types.front()));
        else {
            type->insertItem(0, tr("Mixed"), -1);
            type->setCurrentIndex(0);
        }
        m_layout->addRow(tr("Type"), type);
        connect(type, &QComboBox::activated, this, [this, ids, type](int index) {
            const int t = type->itemData(index).toInt();
            if (t < 0)
                return;
            edit(tr("Change %1 rooms' type").arg(ids.size()), [&](Project &p) {
                for (Id id : ids) {
                    Room r = *p.room(id);
                    r.type = RoomType(t);
                    r.floor = usualFloorForType(RoomType(t));
                    if (r.name.trimmed().isEmpty())
                        r.name = roomTypeName(RoomType(t)).section(QLatin1Char(' '), 0, 0);
                    p.replaceRoom(r);
                }
            });
        });
        break;
    }
    default:
        showMessage(tr("Select one at a time to change it, or Delete to remove them all."));
        return;
    }
    showMessage(hint);
}
