#include "commands.h"

#include "editing.h"
#include "fixtures.h"

#include "document.h"

#include <QObject>
#include <algorithm>

using namespace hewn;

AddWallCommand::AddWallCommand(Document *doc, const Wall &wall, QUndoCommand *parent)
    : QUndoCommand(QObject::tr("Draw wall"), parent), m_doc(doc), m_wall(wall)
{
}
void AddWallCommand::redo()
{
    m_doc->project().addWall(m_wall);
    m_doc->notifyChanged();
}
void AddWallCommand::undo()
{
    m_doc->project().removeWall(m_wall.id);
    m_doc->notifyChanged();
}

AddRoomCommand::AddRoomCommand(Document *doc, const Room &room, QUndoCommand *parent)
    : QUndoCommand(QObject::tr("Draw room"), parent), m_doc(doc), m_room(room)
{
}
void AddRoomCommand::redo()
{
    m_doc->project().addRoom(m_room);
    m_doc->notifyChanged();
}
void AddRoomCommand::undo()
{
    m_doc->project().removeRoom(m_room.id);
    m_doc->notifyChanged();
}

AddOpeningCommand::AddOpeningCommand(Document *doc, const Opening &opening, QUndoCommand *parent)
    : QUndoCommand(opening.kind == OpeningKind::Door ? QObject::tr("Place door") : QObject::tr("Place window"), parent),
      m_doc(doc), m_opening(opening)
{
}
void AddOpeningCommand::redo()
{
    m_doc->project().addOpening(m_opening);
    m_doc->notifyChanged();
}
void AddOpeningCommand::undo()
{
    m_doc->project().removeOpening(m_opening.id);
    m_doc->notifyChanged();
}

AddFixtureCommand::AddFixtureCommand(Document *doc, const Fixture &fixture)
    : QUndoCommand(QObject::tr("Place %1").arg(fixtureSpec(fixture.kind).name.toLower())), m_doc(doc), m_fixture(fixture)
{
}

void AddFixtureCommand::redo()
{
    m_doc->project().addFixture(m_fixture);
    m_doc->notifyChanged();
}

void AddFixtureCommand::undo()
{
    m_doc->project().removeFixture(m_fixture.id);
    m_doc->notifyChanged();
}

AddStairCommand::AddStairCommand(Document *doc, const Stair &stair)
    : QUndoCommand(QObject::tr("Place stairs")), m_doc(doc), m_stair(stair)
{
}
void AddStairCommand::redo()
{
    m_doc->project().addStair(m_stair);
    m_doc->notifyChanged();
}
void AddStairCommand::undo()
{
    m_doc->project().removeStair(m_stair.id);
    m_doc->notifyChanged();
}

DeleteCommand::DeleteCommand(Document *doc, const std::vector<Id> &ids) : m_doc(doc)
{
    const Project &p = doc->project();
    auto selected = [&ids](Id id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
    for (const Wall &w : p.allWalls())
        if (selected(w.id))
            m_walls.push_back(w);
    for (const Room &r : p.rooms())
        if (selected(r.id))
            m_rooms.push_back(r);
    for (const Stair &s : p.stairs())
        if (selected(s.id))
            m_stairs.push_back(s);
    for (const Fixture &f : p.fixtures())
        if (selected(f.id))
            m_fixtures.push_back(f);
    for (const Annotation &a : p.annotations())
        if (selected(a.id))
            m_annotations.push_back(a);
    for (const Deck &d : p.decks())
        if (selected(d.id))
            m_decks.push_back(d);
    for (const Opening &o : p.openings()) {
        const bool hostDeleted = std::any_of(m_walls.begin(), m_walls.end(), [&o](const Wall &w) { return w.id == o.wallId; });
        if (selected(o.id) || hostDeleted)
            m_openings.push_back(o);
    }
    const auto count = m_walls.size() + m_rooms.size() + m_openings.size() + m_stairs.size() + m_fixtures.size() + m_annotations.size() + m_decks.size();
    setText(count == 1 ? QObject::tr("Delete item") : QObject::tr("Delete %1 items").arg(count));
}

void DeleteCommand::redo()
{
    Project &p = m_doc->project();
    for (const Opening &o : m_openings)
        p.removeOpening(o.id);
    for (const Wall &w : m_walls)
        p.removeWall(w.id);
    for (const Room &r : m_rooms)
        p.removeRoom(r.id);
    for (const Stair &s : m_stairs)
        p.removeStair(s.id);
    for (const Fixture &f : m_fixtures)
        p.removeFixture(f.id);
    for (const Annotation &a : m_annotations)
        p.removeAnnotation(a.id);
    for (const Deck &d : m_decks)
        p.removeDeck(d.id);
    m_doc->notifyChanged();
}

void DeleteCommand::undo()
{
    Project &p = m_doc->project();
    for (const Wall &w : m_walls)
        p.addWall(w);
    for (const Room &r : m_rooms)
        p.addRoom(r);
    for (const Opening &o : m_openings)
        p.addOpening(o);
    for (const Stair &s : m_stairs)
        p.addStair(s);
    for (const Fixture &f : m_fixtures)
        p.addFixture(f);
    for (const Annotation &a : m_annotations)
        p.addAnnotation(a);
    for (const Deck &d : m_decks)
        p.addDeck(d);
    m_doc->notifyChanged();
}

SnapshotCommand::SnapshotCommand(Document *doc, const QString &text, Project before, Project after)
    : QUndoCommand(text), m_doc(doc), m_before(std::move(before)), m_after(std::move(after))
{
}

void SnapshotCommand::apply(const Project &state)
{
    // Keep the current layer visibility: hiding a layer is not an edit.
    std::vector<bool> visible;
    for (const Layer &l : m_doc->project().layers())
        visible.push_back(l.visible);
    // Ids only go up: something added after this state was saved keeps its id
    // in the redo history, so a new object must not be given it.
    const hewn::Id next = m_doc->project().peekNextId();
    m_doc->project() = state;
    m_doc->project().reserveId(next - 1);
    for (size_t i = 0; i < visible.size() && i < state.layers().size(); ++i)
        m_doc->project().setLayerVisible(state.layers()[i].id, visible[i]);
    m_doc->notifyChanged();
}

void SnapshotCommand::redo()
{
    if (m_firstRedo) {
        m_firstRedo = false;
        return;
    }
    apply(m_after);
}

void SnapshotCommand::undo() { apply(m_before); }

QUndoCommand *makeRoomWithWallsCommand(Document *doc, const Polygon &boundary, bool buildWalls)
{
    Project &p = doc->project();
    auto *macro = new QUndoCommand(buildWalls ? QObject::tr("Draw room with walls") : QObject::tr("Draw room"));
    new AddRoomCommand(doc, p.makeRoom(boundary), macro);
    if (buildWalls) {
        for (size_t i = 0; i < boundary.size(); ++i) {
            const Vec2 a = boundary[i];
            const Vec2 b = boundary[(i + 1) % boundary.size()];
            // Only the parts of this edge that no wall covers yet, so rooms
            // drawn against each other share one wall.
            for (const auto &[s, e] : uncoveredStretches(p, a, b))
                new AddWallCommand(doc, p.makeWall(s, e), macro);
        }
    }
    return macro;
}
