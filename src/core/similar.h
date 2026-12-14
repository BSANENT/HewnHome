#pragma once
// Picking many things at once: "select similar" and plain-words counts of a
// mixed selection (for Details when more than one thing is selected).
#include "model.h"

#include <QString>
#include <vector>

namespace hewn {

// What kind of thing an id is, for grouping a selection.
enum class ItemKind { None, Wall, Divider, Door, Window, Room, Stair, Fixture, Note, Dimension, Point, Revision, Deck };
ItemKind itemKind(const Project &project, Id id);
// "wall", "walls" and so on.
QString itemKindName(ItemKind kind, bool plural);

// Everything on the same floor that matches the picked things: walls of the same
// type and thickness, doors or windows of the same style and size, cabinets and
// fixtures of the same kind and width, rooms of the same type, decks and patios
// of the same kind, notes, dimensions and stairs. The picked ids are included.
std::vector<Id> similarItems(const Project &project, const std::vector<Id> &picked);

// The layer a thing is drawn on (0 if it has none or isn't found).
Id itemLayer(const Project &project, Id id);
// True if the thing is on a locked layer: it shows, but can't be picked or changed.
bool itemLocked(const Project &project, Id id);

// "3 walls, 2 doors and 1 window"
QString describeItems(const Project &project, const std::vector<Id> &ids);

} // namespace hewn
