#include "resize.hpp"

#include <algorithm>
#include <cmath>

namespace rug {
namespace {

Vec2 maximum(Vec2 area) { return area * 0.97f; }

Vec2 minimum(Vec2 area) {
    const auto max = maximum(area);
    return {std::min(52.0f, max.x), std::min(52.0f, max.y)};
}

Vec2 scaleWithAspect(Vec2 start, float factor, Vec2 area) {
    const auto min = minimum(area);
    const auto max = maximum(area);
    const float high = std::min(max.x / start.x, max.y / start.y);
    const float low = std::min(high, std::max(min.x / start.x, min.y / start.y));
    return start * std::clamp(factor, low, high);
}

} // namespace

Vec2 constrainRugSize(Vec2 requested, Vec2 area) {
    const auto min = minimum(area);
    const auto max = maximum(area);
    const auto x = std::isfinite(requested.x) ? requested.x : min.x;
    const auto y = std::isfinite(requested.y) ? requested.y : min.y;
    return {std::clamp(x, min.x, max.x), std::clamp(y, min.y, max.y)};
}

Vec2 resizeByDrag(Vec2 start, Vec2 delta, ResizeDirection handle, bool lockAspect, Vec2 area) {
    const Vec2 change{delta.x * static_cast<float>(handle.x), delta.y * static_cast<float>(handle.y)};
    if (!lockAspect) return constrainRugSize(start + change, area);
    const float x = change.x / start.x, y = change.y / start.y;
    const float effect = std::abs(x) >= std::abs(y) ? x : y;
    return scaleWithAspect(start, 1 + effect, area);
}

Vec2 fitRugSize(Vec2 current, Vec2 area, bool lockAspect) {
    return lockAspect ? scaleWithAspect(current, std::max(area.x, area.y), area) : maximum(area);
}

Vec2 nextRugSize(Vec2 current, Vec2 target) {
    return {std::clamp(target.x, current.x * 0.89f, current.x * 1.12f),
        std::clamp(target.y, current.y * 0.89f, current.y * 1.12f)};
}

} // namespace rug
