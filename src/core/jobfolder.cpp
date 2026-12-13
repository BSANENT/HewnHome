#include "jobfolder.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QUuid>
#include <algorithm>

namespace hewn {

QString jobFilesDir(const QString &planPath)
{
    if (planPath.isEmpty())
        return {};
    const QFileInfo fi(planPath);
    return fi.absoluteDir().filePath(fi.completeBaseName() + QStringLiteral(" job files"));
}

QString addJobFile(const QString &planPath, const QString &source, QString *error)
{
    const QString dir = jobFilesDir(planPath);
    if (dir.isEmpty()) {
        if (error)
            *error = QStringLiteral("Save the plan first, so its job files have a folder to go in.");
        return {};
    }
    if (!QDir().mkpath(dir)) {
        if (error)
            *error = QStringLiteral("Could not make the folder %1.").arg(dir);
        return {};
    }
    const QFileInfo src(source);
    QString name = src.fileName();
    for (int n = 2; QFileInfo::exists(QDir(dir).filePath(name)); ++n)
        name = QStringLiteral("%1 (%2)%3").arg(src.completeBaseName()).arg(n).arg(src.suffix().isEmpty() ? QString() : QLatin1Char('.') + src.suffix());
    if (!QFile::copy(source, QDir(dir).filePath(name))) {
        if (error)
            *error = QStringLiteral("Could not copy %1 into the job folder.").arg(src.fileName());
        return {};
    }
    return name;
}

QString jobFilePath(const QString &planPath, const JobEntry &e)
{
    if (e.file.isEmpty() || planPath.isEmpty())
        return {};
    return QDir(jobFilesDir(planPath)).filePath(e.file);
}

JobEntry makeJobEntry(JobEntryKind kind, const QString &title, QDate date)
{
    JobEntry e;
    e.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    e.kind = kind;
    e.title = title;
    e.date = date.toString(Qt::ISODate);
    if (kind == JobEntryKind::Inspection)
        e.result = QStringLiteral("Scheduled");
    return e;
}

std::vector<JobEntry> jobEntriesByDate(const Project &p)
{
    std::vector<JobEntry> v = p.contract.job;
    std::stable_sort(v.begin(), v.end(), [](const JobEntry &a, const JobEntry &b) { return a.date > b.date; });
    return v;
}

QStringList jobAttention(const Project &p, QDate today, int days)
{
    QStringList out;
    for (const JobEntry &e : p.contract.job) {
        if (e.kind == JobEntryKind::Permit && !e.expires.isEmpty()) {
            const QDate ex = QDate::fromString(e.expires, Qt::ISODate);
            if (ex.isValid() && ex < today)
                out << QStringLiteral("Permit %1 ran out on %2").arg(e.number.isEmpty() ? e.title : e.number, e.expires);
            else if (ex.isValid() && today.daysTo(ex) <= days)
                out << QStringLiteral("Permit %1 runs out on %2").arg(e.number.isEmpty() ? e.title : e.number, e.expires);
        }
        if (e.kind == JobEntryKind::Inspection) {
            if (e.result.compare(QLatin1String("Failed"), Qt::CaseInsensitive) == 0 || e.result.compare(QLatin1String("Partial"), Qt::CaseInsensitive) == 0)
                out << QStringLiteral("%1 inspection %2 on %3: re-inspect").arg(e.title, e.result.toLower(), e.date);
            else if (e.result.compare(QLatin1String("Scheduled"), Qt::CaseInsensitive) == 0)
                out << QStringLiteral("%1 inspection scheduled for %2").arg(e.title, e.date);
        }
    }
    return out;
}

QString jobLogHtml(const Project &p, const QString &planPath)
{
    auto esc = [](const QString &s) { return s.toHtmlEscaped(); };
    const QString project = !p.info.projectName.isEmpty() ? p.info.projectName : p.planSet.projectName;
    QString h = QStringLiteral("<html><head><meta charset='utf-8'><style>body{font-family:sans-serif;font-size:10pt}"
                               ".e{border-bottom:1px solid #ccc;padding:6px 0}.k{color:#666;font-size:9pt}"
                               ".bad{color:#b00020}</style></head><body>");
    h += QStringLiteral("<h2>Job log%1</h2>").arg(project.isEmpty() ? QString() : QStringLiteral(": ") + esc(project));
    const QStringList attention = jobAttention(p);
    if (!attention.isEmpty()) {
        h += QStringLiteral("<p class='bad'><b>Needs attention</b></p><ul>");
        for (const QString &a : attention)
            h += QStringLiteral("<li class='bad'>%1</li>").arg(esc(a));
        h += QStringLiteral("</ul>");
    }
    for (const JobEntry &e : jobEntriesByDate(p)) {
        h += QStringLiteral("<div class='e'><div class='k'>%1 · %2</div><b>%3</b>").arg(esc(e.date), jobEntryKindName(e.kind), esc(e.title));
        QStringList facts;
        if (!e.number.isEmpty())
            facts << QStringLiteral("No. ") + esc(e.number);
        if (!e.issuer.isEmpty())
            facts << esc(e.issuer);
        if (!e.expires.isEmpty())
            facts << QStringLiteral("expires ") + esc(e.expires);
        if (!e.inspector.isEmpty())
            facts << QStringLiteral("inspector ") + esc(e.inspector);
        if (!e.result.isEmpty())
            facts << esc(e.result);
        if (!facts.isEmpty())
            h += QStringLiteral("<div>%1</div>").arg(facts.join(QStringLiteral(", ")));
        if (!e.notes.isEmpty())
            h += QStringLiteral("<div>%1</div>").arg(esc(e.notes).replace(QLatin1Char('\n'), QStringLiteral("<br>")));
        const QString path = jobFilePath(planPath, e);
        if (!path.isEmpty()) {
            const QString suffix = QFileInfo(path).suffix().toLower();
            if (e.kind == JobEntryKind::Photo && QFileInfo::exists(path) &&
                (suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg") || suffix == QLatin1String("png")))
                h += QStringLiteral("<div><img src='%1' width='360'></div>").arg(QUrl::fromLocalFile(path).toString());
            else
                h += QStringLiteral("<div class='k'>File: %1</div>").arg(esc(e.file));
        }
        h += QStringLiteral("</div>");
    }
    if (p.contract.job.empty())
        h += QStringLiteral("<p>Nothing in the job folder yet.</p>");
    h += QStringLiteral("</body></html>");
    return h;
}

} // namespace hewn
