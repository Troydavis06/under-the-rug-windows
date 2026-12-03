#pragma once

#include "cloth.hpp"
#include "material.hpp"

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

enum class RenderQuality { full, interactive };

Vec2 project(Vec3 position);
Vec3 unproject(Vec2 at, float height);
std::optional<Hit> pick(MeshView mesh, Vec2 at, std::optional<Material> material = {});
inline std::optional<Hit> pick(const Cloth& cloth, Vec2 at, std::optional<Material> material = {}) {
    return pick(cloth.mesh(), at, material);
}

class Renderer {
public:
    void draw(const Cloth& cloth, PixelRect clip, float scale,
        Material material = Material::garnet, bool shadows = true,
        RenderQuality quality = RenderQuality::full, int patternScale = 1) {
        draw(cloth.mesh(), clip, scale, material, shadows, quality, patternScale);
    }
    void draw(MeshView mesh, PixelRect clip, float scale, Material material = Material::garnet,
        bool shadows = true, RenderQuality quality = RenderQuality::full, int patternScale = 1);
    const Image& fabric() const { return fabric_; }
    const Image& shadow() const { return shadow_; }

private:
    void drawMesh(MeshView mesh, PixelRect clip, float scale, Material material,
        bool shadows, int patternScale, Image& fabric, Image& shadow);
    void drawShadow(MeshView mesh, PixelRect clip, float scale, Image& shadow);
    void expand(const Image& source, Image& output, PixelRect clip, int factor);

    Image fabric_, shadow_, rasterFabric_, rasterShadow_;
    std::vector<Vec2> projected_, shadowProjection_;
    std::vector<Vec3> normals_;
    std::vector<float> depth_, light_, mask_, scratch_;
};

} // namespace rug
