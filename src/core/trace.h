#pragma once
// Tracing a sketch: a photo, scan or PDF page laid under a floor's plan.
// The user sets its scale by picking two points a known distance apart.
#include "model.h"

namespace hewn {

const TraceImage *traceFor(const Project &p, Id level);
TraceImage *traceFor(Project &p, Id level);
void setTrace(Project &p, const TraceImage &t);  // replaces that floor's sketch
bool removeTrace(Project &p, Id level);

// Image pixels are y-down from the top-left; the model is y-up.
Vec2 tracePixelToModel(const TraceImage &t, Vec2 pixel);
Vec2 traceModelToPixel(const TraceImage &t, Vec2 model);

// Rescales about `a` so the distance from a to b (model points on the
// sketch) becomes `realLength`. False if the points are too close.
bool calibrateTrace(TraceImage &t, Vec2 a, Vec2 b, double realLength);

// A first guess at the scale so the sketch spans `width` millimetres.
void fitTraceWidth(TraceImage &t, int pixelWidth, Vec2 centre, int pixelHeight, double width);

} // namespace hewn
