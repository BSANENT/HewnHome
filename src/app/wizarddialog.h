#pragma once
#include "wizard.h"
#include <optional>
class QWidget;
// Asks for the brief; nothing if cancelled.
std::optional<hewn::HouseBrief> askHouseBrief(QWidget *parent);
