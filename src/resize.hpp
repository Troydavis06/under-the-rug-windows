#pragma once

#include "cloth.hpp"

namespace rug {

struct ResizeDirection {
    int x{}, y{};
};

Vec2 constrainRugSize(Vec2 requested, Vec2 area);
Vec2 resizeByDrag(Vec2 start, Vec2 delta, ResizeDirection handle, bool lockAspect, Vec2 area);
Vec2 fitRugSize(Vec2 current, Vec2 area, bool lockAspect);
Vec2 nextRugSize(Vec2 current, Vec2 target);

} // namespace rug
