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

std::uint32_t color(Vec2 uv, Vec3 normal, bool front) {
    static const Vec3 light = normalized({-0.45f, -0.32f, 0.84f});
    const float shade = 0.53f + 0.47f * std::max(0.0f, dot(normal, light));
    const float edge = std::min({uv.x, uv.y, 1.0f - uv.x, 1.0f - uv.y});
    Vec3 rgb = edge < 0.034f ? Vec3{198, 157, 96} : Vec3{137, 63, 57};
    if (!front) rgb = rgb * 0.66f + Vec3{28, 28, 28};
    const auto channel = [shade](float value) { return static_cast<std::uint32_t>(value * shade); };
    return 0xff000000u | (channel(rgb.x) << 16) | (channel(rgb.y) << 8) | channel(rgb.z);
}

} // namespace

Vec2 project(Vec3 position) {
    return Vec2{position.x, position.y} + cameraOffset * position.z;
}
Vec3 unproject(Vec2 at, float height) {
    const auto plane = at - cameraOffset * height;
    return {plane.x, plane.y, height};
}

std::optional<Hit> pick(const Cloth& cloth, Vec2 at) {
    std::optional<Hit> result;
    const auto p = cloth.particles();
    for (const auto [a, b, c] : cloth.triangles()) {
        const RasterTriangle projected(project(p[a].position), project(p[b].position),
            project(p[c].position));
        if (projected.inverseArea == 0.0f) continue;
        const auto w = projected.at(at);
        if (!w.inside()) continue;
        const float height = p[a].position.z * w.a + p[b].position.z * w.b + p[c].position.z * w.c;
        if (result && height <= result->height) continue;
        const auto picked = w.a >= w.b && w.a >= w.c ? a : (w.b >= w.c ? b : c);
        result = Hit{picked, height};
    }
    return result;
}

void Renderer::draw(const Cloth& cloth, PixelRect clip, float scale) {
    const auto particles = cloth.particles();
    projected_.resize(particles.size());
    normals_.assign(particles.size(), Vec3{});
    Vec2 low{std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    Vec2 high = low * -1.0f;
    for (std::size_t i = 0; i < particles.size(); ++i) {
        const Vec2 p = project(particles[i].position) * scale;
        projected_[i] = p;
        low = {std::min(low.x, p.x), std::min(low.y, p.y)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y)};
    }
    fabric_.bounds = intersect(bounds(low, high, high), clip);
    const auto area = fabric_.bounds;
    if (area.empty()) {
        fabric_.pixels.clear();
        return;
    }
    const auto count = static_cast<std::size_t>(area.width()) * area.height();
    fabric_.pixels.assign(count, 0);
    depth_.assign(count, -std::numeric_limits<float>::infinity());

    for (const auto [a, b, c] : cloth.triangles()) {
        const auto face = cross(particles[b].position - particles[a].position,
            particles[c].position - particles[a].position);
        normals_[a] += face;
        normals_[b] += face;
        normals_[c] += face;
    }
    for (auto& n : normals_) n = normalized(n);

    for (const auto [a, b, c] : cloth.triangles()) {
        const auto pa = projected_[a], pb = projected_[b], pc = projected_[c];
        const RasterTriangle triangle(pa, pb, pc);
        if (triangle.inverseArea == 0.0f) continue;
        const auto region = intersect(bounds(pa, pb, pc), area);
        const bool front = triangle.inverseArea > 0.0f;
        for (int y = region.top; y < region.bottom; ++y) {
            for (int x = region.left; x < region.right; ++x) {
                const auto w = triangle.at({static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f});
                if (!w.inside()) continue;
                const float depth = w.a * particles[a].position.z + w.b * particles[b].position.z +
                    w.c * particles[c].position.z;
                const auto index = static_cast<std::size_t>(y - area.top) * area.width() + x - area.left;
                if (depth <= depth_[index]) continue;
                depth_[index] = depth;
                const Vec2 uv = particles[a].uv * w.a + particles[b].uv * w.b + particles[c].uv * w.c;
                const auto n = normals_[a] * w.a + normals_[b] * w.b + normals_[c] * w.c;
                fabric_.pixels[index] = color(uv, normalized(n) * (front ? 1.0f : -1.0f), front);
            }
        }
    }
}

} // namespace rug
