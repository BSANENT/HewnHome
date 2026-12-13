#pragma once
#include "model.h"
#include "refpoints.h"

#include <QObject>
#include <QUndoStack>

// One open house plan: the model, its undo history and where it is saved.
class Document : public QObject {
    Q_OBJECT
public:
    explicit Document(QObject *parent = nullptr);

    hewn::Project &project() { return m_project; }
    const hewn::Project &project() const { return m_project; }
    QUndoStack *undoStack() { return &m_undo; }

    QString filePath() const { return m_path; }
    void setFilePath(const QString &path) { m_path = path; }
    bool isModified() const { return m_recovered || !m_undo.isClean(); }

    // Loads a recovered autosave. The plan counts as unsaved until saved.
    bool recover(const QString &autosavePath, const QString &originalPath, QString *error);

    void newProject();
    // A new, unsaved plan that starts as `start` (a starter template).
    void newProject(const hewn::Project &start);
    bool load(const QString &path, QString *error);
    bool save(const QString &path, QString *error);

    // Called by undo commands after every model edit.
    // Reference points follow their walls and fixtures, and dimensions their points.
    void notifyChanged()
    {
        hewn::resolveReferences(m_project);
        emit changed();
    }

signals:
    void changed();

private:
    hewn::Project m_project;
    QUndoStack m_undo;
    QString m_path;
    bool m_recovered = false;
};
