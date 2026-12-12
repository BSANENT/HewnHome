#pragma once
// Every change to the model is a QUndoCommand, so undo/redo always works.
#include "model.h"

#include <QUndoCommand>
#include <vector>

class Document;

class AddWallCommand : public QUndoCommand {
public:
    AddWallCommand(Document *doc, const hewn::Wall &wall, QUndoCommand *parent = nullptr);
    void redo() override;
    void undo() override;

private:
    Document *m_doc;
    hewn::Wall m_wall;
};

class AddRoomCommand : public QUndoCommand {
public:
    AddRoomCommand(Document *doc, const hewn::Room &room, QUndoCommand *parent = nullptr);
    void redo() override;
    void undo() override;

private:
    Document *m_doc;
    hewn::Room m_room;
};

class AddOpeningCommand : public QUndoCommand {
public:
    AddOpeningCommand(Document *doc, const hewn::Opening &opening, QUndoCommand *parent = nullptr);
    void redo() override;
    void undo() override;

private:
    Document *m_doc;
    hewn::Opening m_opening;
};

class AddFixtureCommand : public QUndoCommand {
public:
    AddFixtureCommand(Document *doc, const hewn::Fixture &fixture);
    void redo() override;
    void undo() override;

private:
    Document *m_doc;
    hewn::Fixture m_fixture;
};

class AddStairCommand : public QUndoCommand {
public:
    AddStairCommand(Document *doc, const hewn::Stair &stair);
    void redo() override;
    void undo() override;

private:
    Document *m_doc;
    hewn::Stair m_stair;
};

class DeleteCommand : public QUndoCommand {
public:
    DeleteCommand(Document *doc, const std::vector<hewn::Id> &ids);
    void redo() override;
    void undo() override;
    bool isEmpty() const { return m_walls.empty() && m_rooms.empty() && m_openings.empty() && m_stairs.empty() && m_fixtures.empty() && m_annotations.empty() && m_decks.empty(); }

private:
    Document *m_doc;
    std::vector<hewn::Wall> m_walls;
    std::vector<hewn::Room> m_rooms;
    std::vector<hewn::Opening> m_openings;  // includes openings hosted by deleted walls
    std::vector<hewn::Stair> m_stairs;
    std::vector<hewn::Fixture> m_fixtures;
    std::vector<hewn::Annotation> m_annotations;
    std::vector<hewn::Deck> m_decks;
};

// Records an edit that was already applied live (a drag): redo the first time
// does nothing, then undo and redo swap the whole model before/after.
class SnapshotCommand : public QUndoCommand {
public:
    SnapshotCommand(Document *doc, const QString &text, hewn::Project before, hewn::Project after);
    void redo() override;
    void undo() override;

private:
    void apply(const hewn::Project &state);
    Document *m_doc;
    hewn::Project m_before;
    hewn::Project m_after;
    bool m_firstRedo = true;
};

// Draws a room and, in one undo step, builds walls along any edge that has none.
QUndoCommand *makeRoomWithWallsCommand(Document *doc, const hewn::Polygon &boundary, bool buildWalls);
