#include "trace.h"

#include <algorithm>

namespace hewn {

const TraceImage *traceFor(const Project &p, Id level)
{
    auto it = std::find_if(p.traces.begin(), p.traces.end(), [&](const TraceImage &t) { return t.level == level; });
    return it == p.traces.end() ? nullptr : &*it;
}

TraceImage *traceFor(Project &p, Id level)
{
    return const_cast<TraceImage *>(traceFor(std::as_const(p), level));
}

void setTrace(Project &p, const TraceImage &t)
{
    if (TraceImage *old = traceFor(p, t.level))
        *old = t;
    else
        p.traces.push_back(t);
}

bool removeTrace(Project &p, Id level)
{
    const auto n = p.traces.size();
    std::erase_if(p.traces, [&](const TraceImage &t) { return t.level == level; });
    return p.traces.size() != n;
}

Vec2 tracePixelToModel(const TraceImage &t, Vec2 pixel)
{
    return t.origin + Vec2{pixel.x * t.mmPerPixel, -pixel.y * t.mmPerPixel};
}

Vec2 traceModelToPixel(const TraceImage &t, Vec2 model)
{
    const Vec2 d = model - t.origin;
    return {d.x / t.mmPerPixel, -d.y / t.mmPerPixel};
}

bool calibrateTrace(TraceImage &t, Vec2 a, Vec2 b, double realLength)
{
    const double measured = (b - a).length();
    if (measured < 1e-6 || realLength <= 0)
        return false;
    const double k = realLength / measured;
    t.mmPerPixel *= k;
    t.origin = a + (t.origin - a) * k;
    return true;
}

void fitTraceWidth(TraceImage &t, int pixelWidth, Vec2 centre, int pixelHeight, double width)
{
    t.mmPerPixel = width / std::max(1, pixelWidth);
    t.origin = centre + Vec2{-pixelWidth * t.mmPerPixel / 2, pixelHeight * t.mmPerPixel / 2};
}

} // namespace hewn
