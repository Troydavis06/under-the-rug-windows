#include "render.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace rug {
namespace {

constexpr Vec2 cameraOffset{0.12f, -0.43f};

float cross2(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }

struct Weights {
    float a{}, b{}, c{};
    bool inside() const { return a >= -0.00001f && b >= -0.00001f && c >= -0.00001f; }
};

struct RasterTriangle {
    Vec2 origin, edgeB, edgeC;
    float inverseArea{};

    RasterTriangle(Vec2 a, Vec2 b, Vec2 c) : origin(a), edgeB(b - a), edgeC(c - a) {
        const float area = cross2(edgeB, edgeC);
        if (std::abs(area) > 0.0001f) inverseArea = 1.0f / area;
    }

    Weights at(Vec2 point) const {
        const Vec2 relative = point - origin;
        const float b = cross2(relative, edgeC) * inverseArea;
        const float c = cross2(edgeB, relative) * inverseArea;
        return {1.0f - b - c, b, c};
    }
};

PixelRect bounds(Vec2 a, Vec2 b, Vec2 c) {
    return {static_cast<int>(std::floor(std::min({a.x, b.x, c.x}))),
        static_cast<int>(std::floor(std::min({a.y, b.y, c.y}))),
        static_cast<int>(std::ceil(std::max({a.x, b.x, c.x}))),
        static_cast<int>(std::ceil(std::max({a.y, b.y, c.y})))};
}

PixelRect intersect(PixelRect a, PixelRect b) {
    return {std::max(a.left, b.left), std::max(a.top, b.top),
        std::min(a.right, b.right), std::min(a.bottom, b.bottom)};
}

int divideFloor(int value, int factor) {
    return value / factor - (value % factor < 0 ? 1 : 0);
}

int divideCeil(int value, int factor) {
    return value / factor + (value % factor > 0 ? 1 : 0);
}

PixelRect extent(std::span<const Vec2> points) {
    auto low = points.front();
    auto high = low;
    for (const auto p : points) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y)};
    }
    return bounds(low, high, high);
}

template<class Pixel>
void rasterize(Vec2 a, Vec2 b, Vec2 c, PixelRect clip, const Pixel& draw) {
    const RasterTriangle triangle(a, b, c);
    if (triangle.inverseArea == 0.0f) return;
    const auto region = intersect(bounds(a, b, c), clip);
    if (region.empty()) return;
    const float db = triangle.edgeC.y * triangle.inverseArea;
    const float dc = -triangle.edgeB.y * triangle.inverseArea;
    const bool front = triangle.inverseArea > 0.0f;
    for (int y = region.top; y < region.bottom; ++y) {
        auto w = triangle.at({static_cast<float>(region.left) + 0.5f, static_cast<float>(y) + 0.5f});
        auto index = static_cast<std::size_t>(y - clip.top) * clip.width() + region.left - clip.left;
        for (int x = region.left; x < region.right; ++x, ++index) {
            if (w.inside()) draw(index, w, front);
            w.b += db;
            w.c += dc;
            w.a = 1.0f - w.b - w.c;
        }
    }
}

std::uint32_t shadeTexel(std::uint32_t sample, float diffuse, bool front) {
    const float shade = 0.51f + 0.47f * std::max(0.0f, front ? diffuse : -diffuse);
    const auto channel = [sample, shade, front](int shift) {
        float value = static_cast<float>(sample >> shift & 255u);
        if (!front) value = value * 0.59f + 34.0f;
        return static_cast<std::uint32_t>(value * shade) << shift;
    };
    return 0xff000000u | channel(16) | channel(8) | channel(0);
}

void blur(std::span<const float> source, std::span<float> target, int length, int lines,
    int step, int pitch, int radius) {
    const float scale = 1.0f / static_cast<float>(radius * 2 + 1);
    for (int line = 0; line < lines; ++line) {
        const auto base = static_cast<std::size_t>(line) * pitch;
        float sum = 0.0f;
        for (int k = 0; k < std::min(length, radius); ++k) sum += source[base + k * step];
        for (int k = 0; k < length; ++k) {
            if (k + radius < length) sum += source[base + (k + radius) * step];
            if (k - radius > 0) sum -= source[base + (k - radius - 1) * step];
            target[base + k * step] = sum * scale;
        }
    }
}

} // namespace

Vec2 project(Vec3 position) {
    return Vec2{position.x, position.y} + cameraOffset * position.z;
}
Vec3 unproject(Vec2 at, float height) {
    const auto plane = at - cameraOffset * height;
    return {plane.x, plane.y, height};
}

std::optional<Hit> pick(MeshView mesh, Vec2 at, std::optional<Material> material) {
    std::optional<Hit> result;
    const auto p = mesh.points;
    const auto* surface = material ? &texture(*material) : nullptr;
    for (const auto [a, b, c] : mesh.faces) {
        const RasterTriangle projected(project(p[a].position), project(p[b].position),
            project(p[c].position));
        if (projected.inverseArea == 0.0f) continue;
        const auto w = projected.at(at);
        if (!w.inside()) continue;
        if (surface && !surface->sample(p[a].uv * w.a + p[b].uv * w.b + p[c].uv * w.c)) continue;
        const float height = p[a].position.z * w.a + p[b].position.z * w.b + p[c].position.z * w.c;
        if (result && height <= result->height) continue;
        const auto picked = w.a >= w.b && w.a >= w.c ? a : (w.b >= w.c ? b : c);
        result = Hit{picked, height};
    }
    return result;
}

void Renderer::draw(MeshView mesh, PixelRect clip, float scale, Material material, bool shadows,
    RenderQuality quality, int patternScale) {
    const int factor = quality == RenderQuality::interactive
        ? std::max(1, static_cast<int>(std::round(scale))) : 1;
    if (factor == 1) {
        drawMesh(mesh, clip, scale, material, shadows, patternScale, fabric_, shadow_);
        return;
    }
    const PixelRect reduced{divideFloor(clip.left, factor), divideFloor(clip.top, factor),
        divideCeil(clip.right, factor), divideCeil(clip.bottom, factor)};
    drawMesh(mesh, reduced, scale / static_cast<float>(factor), material, shadows, patternScale,
        rasterFabric_, rasterShadow_);
    expand(rasterFabric_, fabric_, clip, factor);
    expand(rasterShadow_, shadow_, clip, factor);
}

void Renderer::expand(const Image& source, Image& output, PixelRect clip, int factor) {
    const auto b = source.bounds;
    output.bounds = intersect({b.left * factor, b.top * factor, b.right * factor, b.bottom * factor}, clip);
    const auto dest = output.bounds;
    if (dest.empty()) {
        output.pixels.clear();
        return;
    }
    output.pixels.resize(static_cast<std::size_t>(dest.width()) * dest.height());
    // Duplicate nearest samples so transparent fringe pixels stay click-through.
    const int left = dest.left - b.left * factor;
    for (int y = dest.top; y < dest.bottom; ++y) {
        const auto row = static_cast<std::size_t>(divideFloor(y, factor) - b.top) * b.width();
        auto* out = output.pixels.data() + static_cast<std::size_t>(y - dest.top) * dest.width();
        if (factor == 2 && left == 0) {
            const int pairs = dest.width() / 2;
            for (int x = 0; x < pairs; ++x) {
                out[2 * x] = out[2 * x + 1] = source.pixels[row + x];
            }
            if (dest.width() & 1) out[2 * pairs] = source.pixels[row + pairs];
        } else {
            for (int x = 0; x < dest.width(); ++x) out[x] = source.pixels[row + (x + left) / factor];
        }
    }
}

void Renderer::drawMesh(MeshView mesh, PixelRect clip, float scale, Material material,
    bool shadows, int patternScale, Image& fabric, Image& shadow) {
    const auto particles = mesh.points;
    if (particles.empty()) {
        fabric = {};
        shadow = {};
        return;
    }
    projected_.resize(particles.size());
    for (std::size_t i = 0; i < particles.size(); ++i) {
        projected_[i] = project(particles[i].position) * scale;
    }
    fabric.bounds = intersect(extent(projected_), clip);
    shadow.bounds = {};
    shadow.pixels.clear();
    const auto area = fabric.bounds;
    if (area.empty()) {
        fabric.pixels.clear();
        return;
    }
    const auto count = static_cast<std::size_t>(area.width()) * area.height();
    fabric.pixels.assign(count, 0);
    depth_.assign(count, -std::numeric_limits<float>::infinity());
    normals_.assign(particles.size(), Vec3{});
    light_.resize(particles.size());
    const auto& surface = texture(material, patternScale);

    for (const auto [a, b, c] : mesh.faces) {
        const auto face = cross(particles[b].position - particles[a].position,
            particles[c].position - particles[a].position);
        normals_[a] += face;
        normals_[b] += face;
        normals_[c] += face;
    }
    static const auto lightDir = normalized({-0.45f, -0.32f, 0.84f});
    for (std::size_t i = 0; i < normals_.size(); ++i) {
        const float diffuse = dot(normalized(normals_[i]), lightDir);
        const float contact = std::clamp((particles[i].position.z - Cloth::thickness * 0.5f) /
            28.0f, 0.0f, 1.0f);
        light_[i] = diffuse * (0.94f + 0.06f * contact);
    }

    for (const auto [a, b, c] : mesh.faces) {
        const auto pa = projected_[a], pb = projected_[b], pc = projected_[c];
        const auto& va = particles[a];
        const auto& vb = particles[b];
        const auto& vc = particles[c];
        rasterize(pa, pb, pc, area, [&](std::size_t index, Weights w, bool front) {
            const float depth = w.a * va.position.z + w.b * vb.position.z + w.c * vc.position.z;
            if (depth <= depth_[index]) return;
            const auto texel = surface.sample(va.uv * w.a + vb.uv * w.b + vc.uv * w.c);
            if (texel == 0) return;
            depth_[index] = depth;
            const float light = w.a * light_[a] + w.b * light_[b] + w.c * light_[c];
            fabric.pixels[index] = shadeTexel(texel, light, front);
        });
    }
    if (shadows) drawShadow(mesh, clip, scale, shadow);
}

void Renderer::drawShadow(MeshView mesh, PixelRect clip, float scale, Image& shadow) {
    const auto p = mesh.points;
    shadowProjection_.resize(p.size());
    float meanHeight = 0.0f;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const auto pt = p[i].position;
        shadowProjection_[i] = Vec2{pt.x + pt.z * 0.38f, pt.y + pt.z * 0.29f} * scale;
        meanHeight += pt.z;
    }
    meanHeight /= static_cast<float>(p.size());

    constexpr int reduction = 2;
    const int radius = std::clamp(static_cast<int>((3.7f + meanHeight * 0.11f) * scale / reduction), 1, 23);
    const int margin = reduction * (radius * 2 + 2);
    const auto shape = extent(shadowProjection_);
    shadow.bounds = intersect({shape.left - margin, shape.top - margin,
        shape.right + margin, shape.bottom + margin}, clip);
    if (shadow.bounds.empty()) return;
    const auto b = shadow.bounds;
    const int width = (b.width() + reduction - 1) / reduction + 1;
    const int height = (b.height() + reduction - 1) / reduction + 1;
    const PixelRect maskRect{0, 0, width, height};
    const auto count = static_cast<std::size_t>(width) * height;
    mask_.assign(count, 0.0f);
    scratch_.resize(count);
    const Vec2 origin{static_cast<float>(b.left), static_cast<float>(b.top)};
    for (auto& at : shadowProjection_) at = (at - origin) * (1.0f / reduction);

    for (const auto [a, bIdx, c] : mesh.faces) {
        rasterize(shadowProjection_[a], shadowProjection_[bIdx], shadowProjection_[c], maskRect,
            [&](std::size_t index, Weights w, bool) {
                const float z = w.a * p[a].position.z + w.b * p[bIdx].position.z + w.c * p[c].position.z;
                mask_[index] = std::max(mask_[index], std::max(0.20f, 0.57f - z * 0.0024f));
            });
    }
    for (int pass = 0; pass < 2; ++pass) {
        blur(mask_, scratch_, width, height, 1, width, radius);
        blur(scratch_, mask_, height, width, width, 1, radius);
    }
    shadow.pixels.resize(static_cast<std::size_t>(b.width()) * b.height());
    for (int y = 0; y < b.height(); ++y) {
        const float ty = static_cast<float>(y % reduction) / reduction;
        const auto row = static_cast<std::size_t>(y / reduction) * width;
        for (int x = 0; x < b.width(); ++x) {
            const auto base = row + x / reduction;
            const float tx = static_cast<float>(x % reduction) / reduction;
            const float top = mask_[base] + (mask_[base + 1] - mask_[base]) * tx;
            const float bottom = mask_[base + width] + (mask_[base + width + 1] - mask_[base + width]) * tx;
            const float opacity = top + (bottom - top) * ty;
            const auto alpha = static_cast<std::uint32_t>(std::clamp(opacity * 255.0f, 0.0f, 255.0f));
            shadow.pixels[static_cast<std::size_t>(y) * b.width() + x] = alpha << 24;
        }
    }
}

} // namespace rug
