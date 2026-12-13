#pragma once
#include "wizard.h"
#include <optional>
class QWidget;
// Asks for the brief; nothing if cancelled.
// `start` fills in the size and floors (the guided start's); otherwise the last ones used.
std::optional<hewn::HouseBrief> askHouseBrief(QWidget *parent, const std::optional<hewn::HouseBrief> &start = std::nullopt);
