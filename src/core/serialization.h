#pragma once
// .hewn files are versioned JSON. Bump kFormatVersion and add a migration in
// fromJson() whenever the layout changes.
#include "model.h"

#include <QJsonObject>
#include <QString>

namespace hewn {

constexpr int kFormatVersion = 1;

QJsonObject toJson(const Project &project);

// Returns false and fills `error` with a plain-language message on failure.
bool fromJson(const QJsonObject &json, Project &project, QString *error = nullptr);

bool saveProject(const Project &project, const QString &path, QString *error = nullptr);
bool loadProject(const QString &path, Project &project, QString *error = nullptr);

} // namespace hewn
