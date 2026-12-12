#pragma once
#include "model.h"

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
    bool isModified() const { return !m_undo.isClean(); }

    void newProject();
    bool load(const QString &path, QString *error);
    bool save(const QString &path, QString *error);

    // Called by undo commands after every model edit.
    void notifyChanged() { emit changed(); }

signals:
    void changed();

private:
    hewn::Project m_project;
    QUndoStack m_undo;
    QString m_path;
};
