#pragma once
// The recent projects list (File > Open recent, the New project window) and
// what HewnHome does when it starts. Kept in the app's settings, not the plan.
#include <QString>
#include <QStringList>

namespace recent {

constexpr int kMaxRecent = 10;

// Most recent first; files that are gone are left out.
QStringList projects();
void note(const QString &path);    // opened or saved: to the top of the list
void forget(const QString &path);  // gone: off the list
void clear();
QString last();                    // the project open last time, if it is still there
// "Name  —  folder" for a list.
QString describe(const QString &path);

enum class StartupAction { ReopenLast, StartWindow, BlankPlan };
StartupAction startupAction();
void setStartupAction(StartupAction action);

} // namespace recent
