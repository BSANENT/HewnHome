#pragma once
// Splitting a wall in two with one click, and joining two walls that run on in
// a line back into one. Doors, windows, reference points and note arrows on the
// walls stay where they are on the plan. Plain model code, no UI.
#include "model.h"

#include <QString>
#include <optional>

namespace hewn {

// Where a split at `along` (from the wall's start) would really go: rounded to
// the nearest inch, moved off a door or window to its nearer jamb, and kept off
// the wall's ends. Nothing when the wall can't be split there (a curve, or too
// close to an end).
std::optional<double> splitPoint(const Project &project, Id wallId, double along);

// Splits a wall in two at `along` (adjusted by splitPoint). Both halves keep the
// wall's type, thickness, height, finishes and roof setting; openings, points and
// note arrows past the cut ride on the new half. Returns the new (far) half's id.
std::optional<Id> splitWall(Project &project, Id wallId, double along);

// Why two walls can't be joined into one, or an empty string when they can:
// both straight, on the same floor, in one line and meeting end to end.
QString whyNotJoin(const Project &project, Id a, Id b);

// The one wall that `wallId` can be joined with: a straight wall on its floor that
// carries on from one of its ends in the same line. 0 when there is none, or more than one.
Id joinPartner(const Project &project, Id wallId);

// Joins two walls into one running from end to end. The longer one's type,
// thickness, height and settings win, and it keeps its id; doors, windows,
// points and note arrows on the other move onto it where they are. Returns the
// joined wall's id, or nothing (with `why` set) if they can't be joined.
std::optional<Id> joinWalls(Project &project, Id a, Id b, QString *why = nullptr);

} // namespace hewn
