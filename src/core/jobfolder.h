#pragma once
// The job folder: photos, permits, inspections, documents and notes kept with
// the plan. The list is saved in the plan file (ContractData::job); the files
// themselves are copied into a folder beside it, "<plan name> job files", so
// the plan stays small and the folder can be opened in Finder.
#include "model.h"

#include <QDate>
#include <QString>

namespace hewn {

// Where a plan's job files go; empty for a plan that hasn't been saved.
QString jobFilesDir(const QString &planPath);

// Copies `source` into the job folder under a name not already used there and
// returns that name, or empty with `error` set.
QString addJobFile(const QString &planPath, const QString &source, QString *error);

// The full path of an entry's file, or empty if it has none.
QString jobFilePath(const QString &planPath, const JobEntry &entry);

JobEntry makeJobEntry(JobEntryKind kind, const QString &title, QDate date = QDate::currentDate());

// Entries sorted newest first (stable for the same date).
std::vector<JobEntry> jobEntriesByDate(const Project &project);

// Permits that run out within `days` (or have), and inspections that failed
// or are still to come, one line each, for the job's to-do list.
QStringList jobAttention(const Project &project, QDate today = QDate::currentDate(), int days = 30);

// The job log as a printable page: each entry with its details, photos
// inline (from the job folder) when `planPath` is given.
QString jobLogHtml(const Project &project, const QString &planPath);

} // namespace hewn
