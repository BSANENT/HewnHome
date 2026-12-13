#pragma once
// Checks that a project hangs together: every reference points at something
// that exists, every number is finite, every door and window fits its wall.
// The tests run it after every edit; a broken plan is a bug somewhere upstream.
#include "model.h"

#include <QStringList>

namespace hewn {

// One line per problem, empty when the project is sound.
QStringList validateProject(const Project &p);

} // namespace hewn
