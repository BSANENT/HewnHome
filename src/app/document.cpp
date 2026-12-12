#include "document.h"

#include "serialization.h"

Document::Document(QObject *parent) : QObject(parent) {}

void Document::newProject()
{
    m_recovered = false;
    m_undo.clear();
    m_project.clear();
    m_path.clear();
    emit changed();
}

void Document::newProject(const hewn::Project &start)
{
    m_recovered = false;
    m_undo.clear();
    m_project = start;
    m_path.clear();
    emit changed();
}

bool Document::load(const QString &path, QString *error)
{
    hewn::Project loaded;
    if (!hewn::loadProject(path, loaded, error))
        return false;
    m_recovered = false;
    m_undo.clear();
    m_project = std::move(loaded);
    m_path = path;
    emit changed();
    return true;
}

bool Document::recover(const QString &autosavePath, const QString &originalPath, QString *error)
{
    if (!load(autosavePath, error))
        return false;
    m_path = originalPath;
    m_recovered = true;
    emit changed();
    return true;
}

bool Document::save(const QString &path, QString *error)
{
    if (!hewn::saveProject(m_project, path, error))
        return false;
    m_path = path;
    m_recovered = false;
    m_undo.setClean();
    emit changed();
    return true;
}
