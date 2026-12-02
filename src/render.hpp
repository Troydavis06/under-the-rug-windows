#pragma once

#include "cloth.hpp"

#include <optional>

namespace rug {

struct PixelRect {
    int left{}, top{}, right{}, bottom{};
    int width() const { return right - left; }
    int height() const { return bottom - top; }
    bool empty() const { return width() <= 0 || height() <= 0; }
};

struct Image {
    PixelRect bounds;
    std::vector<std::uint32_t> pixels;
};

struct Hit {
    std::uint16_t particle;
    float height;
};

Vec2 project(Vec3 position);
Vec3 unproject(Vec2 at, float height);
std::optional<Hit> pick(const Cloth& cloth, Vec2 at);

class Renderer {
public:
    void draw(const Cloth& cloth, PixelRect clip, float scale);
    const Image& fabric() const { return fabric_; }

private:
    Image fabric_;
    std::vector<Vec2> projected_;
    std::vector<Vec3> normals_;
    std::vector<float> depth_;
};

} // namespace rug
