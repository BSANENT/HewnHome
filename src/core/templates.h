#pragma once
// Starter plans: a finished small house to begin from instead of a blank
// page. Each one is an ordinary project, so everything in it can be changed.
#include "model.h"

#include <QString>
#include <vector>

namespace hewn {

enum class StarterTemplate { Ranch, TwoStory, Garage, Adu };

struct TemplateInfo {
    StarterTemplate kind;
    QString name;
    QString description;
};

const std::vector<TemplateInfo> &starterTemplates();

// A new project laid out as the template: walls, rooms with their usual
// floors, doors, windows, kitchen and bath fixtures, stairs and a roof.
Project buildTemplate(StarterTemplate kind);

} // namespace hewn
