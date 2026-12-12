#pragma once
// Keeps a copy of unsaved work so a crash or power cut never loses a plan.
//
// Each running window writes <id>.hewn plus <id>.json (where the plan was
// saved, if anywhere) into the app's data folder, and holds <id>.lock while it
// runs. At start-up, any autosave whose lock is free was left behind by a
// session that did not close normally, and can be recovered.
#include <QDateTime>
#include <QLockFile>
#include <QObject>
#include <QString>
#include <QTimer>
#include <memory>
#include <vector>

class Document;

struct RecoverableAutosave {
    QString autosavePath;
    QString originalPath;  // empty for a plan that was never saved
    QDateTime savedAt;
};

class Autosave : public QObject {
    Q_OBJECT
public:
    explicit Autosave(Document *doc, QObject *parent = nullptr);
    ~Autosave() override;

    // Plans left behind by sessions that ended without closing normally.
    static std::vector<RecoverableAutosave> findRecoverable();
    // Deletes a recovered (or declined) autosave and its sidecar files.
    static void discard(const RecoverableAutosave &entry);

    static QString directory();

    // Writes now if there are unsaved changes; removes the copy if there are none.
    void writeNow();

private:
    void onChanged();
    void removeFiles();

    Document *m_doc;
    QString m_base;  // directory()/<id> without extension
    std::unique_ptr<QLockFile> m_lock;
    QTimer m_debounce;  // a few seconds after the last edit
    QTimer m_periodic;  // and at least once a minute while editing
};
