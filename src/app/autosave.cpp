#include "autosave.h"

#include "document.h"
#include "serialization.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUndoStack>
#include <QUuid>

namespace {
constexpr int kDebounceMs = 5000;
constexpr int kPeriodicMs = 60000;
} // namespace

QString Autosave::directory()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/autosave");
}

Autosave::Autosave(Document *doc, QObject *parent) : QObject(parent), m_doc(doc)
{
    QDir().mkpath(directory());
    m_base = directory() + QLatin1Char('/') + QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_lock = std::make_unique<QLockFile>(m_base + QStringLiteral(".lock"));
    m_lock->setStaleLockTime(0);  // only a live process holds it
    m_lock->tryLock(0);

    m_debounce.setSingleShot(true);
    m_debounce.setInterval(kDebounceMs);
    connect(&m_debounce, &QTimer::timeout, this, &Autosave::writeNow);
    m_periodic.setInterval(kPeriodicMs);
    connect(&m_periodic, &QTimer::timeout, this, &Autosave::writeNow);
    m_periodic.start();

    connect(doc, &Document::changed, this, &Autosave::onChanged);
    connect(doc->undoStack(), &QUndoStack::cleanChanged, this, [this](bool clean) {
        if (clean && !m_doc->isModified())
            removeFiles();  // saved: no need for a backup
    });
}

Autosave::~Autosave()
{
    // A normal close: the user already chose to save or discard.
    removeFiles();
    m_lock->unlock();
}

void Autosave::onChanged()
{
    if (!m_debounce.isActive())
        m_debounce.start();
}

void Autosave::writeNow()
{
    if (!m_doc->isModified()) {
        removeFiles();
        return;
    }
    if (!hewn::saveProject(m_doc->project(), m_base + QStringLiteral(".hewn")))
        return;  // autosave is best effort; the user's own saves report errors
    QFile meta(m_base + QStringLiteral(".json"));
    if (meta.open(QIODevice::WriteOnly)) {
        meta.write(QJsonDocument(QJsonObject{{"originalPath", m_doc->filePath()},
                                             {"savedAt", QDateTime::currentDateTime().toString(Qt::ISODate)}})
                       .toJson());
    }
}

void Autosave::removeFiles()
{
    QFile::remove(m_base + QStringLiteral(".hewn"));
    QFile::remove(m_base + QStringLiteral(".json"));
}

std::vector<RecoverableAutosave> Autosave::findRecoverable()
{
    std::vector<RecoverableAutosave> out;
    const QDir dir(directory());
    for (const QFileInfo &info : dir.entryInfoList({QStringLiteral("*.hewn")}, QDir::Files, QDir::Time)) {
        const QString base = dir.filePath(info.completeBaseName());
        QLockFile lock(base + QStringLiteral(".lock"));
        if (!lock.tryLock(0))
            continue;  // another HewnHome window is still running and owns it
        lock.unlock();

        RecoverableAutosave entry;
        entry.autosavePath = info.filePath();
        entry.savedAt = info.lastModified();
        QFile meta(base + QStringLiteral(".json"));
        if (meta.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(meta.readAll()).object();
            entry.originalPath = o.value("originalPath").toString();
        }
        out.push_back(entry);
    }
    return out;
}

void Autosave::discard(const RecoverableAutosave &entry)
{
    const QString base = entry.autosavePath.chopped(5);  // strip ".hewn"
    QFile::remove(entry.autosavePath);
    QFile::remove(base + QStringLiteral(".json"));
    QFile::remove(base + QStringLiteral(".lock"));
}
