#include "cloth.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace rug {
namespace {

constexpr float cellSize = 8.0f;
constexpr float gravity = 1130.0f;
constexpr float contactCell = Cloth::thickness;

Vec2 xy(Vec3 v) { return {v.x, v.y}; }

Vec3 limitLength(Vec3 v, float maximum) {
    const float squared = dot(v, v);
    return squared > maximum * maximum ? v * (maximum / std::sqrt(squared)) : v;
}

int samples(float extent, float spacing) {
    if (!std::isfinite(extent) || extent <= 0.0f || extent > 16384.0f) {
        throw std::invalid_argument("Invalid simulation area");
    }
    return static_cast<int>(std::ceil(extent / spacing)) + 1;
}

} // namespace

float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float length(Vec3 v) { return std::sqrt(dot(v, v)); }
Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 normalized(Vec3 v) {
    const float n = length(v);
    return n > 0.0001f ? v * (1.0f / n) : Vec3{0, 0, 1};
}

Ground::Ground(Vec2 area)
    : width_(samples(area.x, cellSize)), height_(samples(area.y, cellSize)),
      values_(static_cast<std::size_t>(width_) * height_) {}

void Ground::set(std::span<const Bump> bumps) {
    hasBumps_ = !bumps.empty();
    if (!hasBumps_) return;
    std::ranges::fill(values_, 0.0f);
    for (const Bump& bump : bumps) {
        if (bump.radius <= 0 || bump.height <= 0) continue;
        const int x0 = std::max(0, static_cast<int>(std::floor((bump.center.x - bump.radius) / cellSize)));
        const int y0 = std::max(0, static_cast<int>(std::floor((bump.center.y - bump.radius) / cellSize)));
        const int x1 = std::min(width_ - 1, static_cast<int>(std::ceil((bump.center.x + bump.radius) / cellSize)));
        const int y1 = std::min(height_ - 1, static_cast<int>(std::ceil((bump.center.y + bump.radius) / cellSize)));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const Vec2 offset = (Vec2{static_cast<float>(x), static_cast<float>(y)} * cellSize -
                    bump.center) * (1.0f / bump.radius);
                const float falloff = std::max(0.0f, 1.0f - offset.x * offset.x - offset.y * offset.y);
                auto& value = values_[static_cast<std::size_t>(y) * width_ + x];
                value = std::max(value, bump.height * falloff * falloff);
            }
        }
    }
}

float Ground::height(Vec2 at) const {
    if (!hasBumps_) return 0.0f;
    const float x = std::clamp(at.x / cellSize, 0.0f, static_cast<float>(width_ - 1));
    const float y = std::clamp(at.y / cellSize, 0.0f, static_cast<float>(height_ - 1));
    const int ix = std::min(static_cast<int>(x), width_ - 2);
    const int iy = std::min(static_cast<int>(y), height_ - 2);
    const auto base = static_cast<std::size_t>(iy) * width_ + ix;
    const float top = std::lerp(values_[base], values_[base + 1], x - static_cast<float>(ix));
    const float bottom = std::lerp(values_[base + width_], values_[base + width_ + 1],
        x - static_cast<float>(ix));
    return std::lerp(top, bottom, y - static_cast<float>(iy));
}

Cloth::Cloth(Vec2 area, Vec2 size, int columns)
    : area_(area), ground_(area), columns_(std::clamp(columns, 3, 64)) {
    if (!std::isfinite(size.x) || !std::isfinite(size.y) ||
        size.x <= 0 || size.y <= 0 || size.x > area.x || size.y > area.y) {
        throw std::invalid_argument("Invalid cloth size");
    }
    rows_ = static_cast<int>(std::clamp(
        std::round(static_cast<float>(columns_ - 1) * size.y / size.x) + 1.0f, 3.0f, 64.0f));
    const auto count = static_cast<std::size_t>(columns_) * rows_;
    particles_.resize(count);
    rest_.resize(count);
    previous_.resize(count);
    velocity_.resize(count);
    next_.resize(count);
    // A larger bucket on very large desktops keeps the broad-phase table bounded.
    gridWidth_ = std::min(512, samples(area.x, contactCell));
    gridHeight_ = std::min(512, samples(area.y, contactCell));
    head_.resize(static_cast<std::size_t>(gridWidth_) * gridHeight_);

    const auto index = [this](int x, int y) { return static_cast<std::uint16_t>(y * columns_ + x); };
    for (int y = 0; y < rows_; ++y) {
        for (int x = 0; x < columns_; ++x) {
            const auto i = index(x, y);
            const Vec2 uv{static_cast<float>(x) / static_cast<float>(columns_ - 1),
                static_cast<float>(y) / static_cast<float>(rows_ - 1)};
            particles_[i].uv = uv;
            rest_[i] = {(uv.x - 0.5f) * size.x, (uv.y - 0.5f) * size.y, 0.0f};
            if (x + 1 < columns_ && y + 1 < rows_) {
                triangles_.push_back({i, index(x + 1, y), index(x, y + 1)});
                triangles_.push_back({index(x + 1, y), index(x + 1, y + 1), index(x, y + 1)});
            }
        }
    }
    constexpr std::array offsets{
        std::array{1, 0}, std::array{0, 1}, std::array{1, 1}, std::array{-1, 1},
        std::array{2, 0}, std::array{0, 2}};
    constexpr std::array compliance{2e-7f, 2e-7f, 1e-6f, 1e-6f, 7e-4f, 7e-4f};
    for (int y = 0; y < rows_; ++y) {
        for (int x = 0; x < columns_; ++x) {
            const auto a = index(x, y);
            for (std::size_t k = 0; k < offsets.size(); ++k) {
                const int nx = x + offsets[k][0];
                const int ny = y + offsets[k][1];
                if (nx < 0 || nx >= columns_ || ny >= rows_) continue;
                const auto b = index(nx, ny);
                constraints_.push_back({a, b, length(rest_[b] - rest_[a]), compliance[k], 0.0f});
            }
        }
    }
    reset(area * 0.5f);
}

void Cloth::reset(Vec2 center, float angle, float lift) {
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    release();
    for (std::size_t i = 0; i < particles_.size(); ++i) {
        const auto p = rest_[i];
        auto at = bounded({center.x + p.x * c - p.y * s, center.y + p.x * s + p.y * c, lift});
        at.z = std::max(at.z, ground_.height(xy(at)) + thickness * 0.5f);
        particles_[i].position = at;
    }
    std::ranges::fill(velocity_, Vec3{});
    speed_ = 0;
}

Vec3 Cloth::bounded(Vec3 at) const {
    return {std::clamp(at.x, 0.0f, area_.x), std::clamp(at.y, 0.0f, area_.y),
        std::clamp(at.z, 0.0f, 280.0f)};
}

void Cloth::beginGrab(std::uint16_t particle, Vec3 target) {
    if (particle >= particles_.size()) return;
    grab_ = particle;
    grabPosition_ = particles_[particle].position;
    moveGrab(target);
}

void Cloth::moveGrab(Vec3 target) { grabTarget_ = bounded(target); }
void Cloth::release() { grab_ = -1; }

Vec2 Cloth::center() const {
    Vec2 sum;
    for (const auto& particle : particles_) sum = sum + xy(particle.position);
    return sum * (1.0f / static_cast<float>(particles_.size()));
}

float Cloth::stretch() const {
    float maximum = 1.0f;
    for (const auto& c : constraints_) {
        if (c.compliance > 1e-6f) continue;
        maximum = std::max(maximum, length(particles_[c.b].position - particles_[c.a].position) / c.rest);
    }
    return maximum;
}

void Cloth::step() {
    constexpr int substeps = 4;
    for (int i = 0; i < substeps; ++i) substep(frameTime / substeps);
}

void Cloth::substep(float dt) {
    grabPosition_ += limitLength((grabTarget_ - grabPosition_) * (24.0f * dt), 690.0f * dt);
    for (std::size_t i = 0; i < particles_.size(); ++i) {
        auto& p = particles_[i].position;
        previous_[i] = p;
        if (static_cast<int>(i) == grab_) {
            p = grabPosition_;
            continue;
        }
        velocity_[i].z -= gravity * dt;
        p += limitLength(velocity_[i], 900.0f) * (dt * 0.992f);
    }
    for (auto& c : constraints_) c.lambda = 0.0f;
    for (int iteration = 0; iteration < 3; ++iteration) {
        solve(dt, iteration == 1);
        if (iteration == 2) selfContact();
        for (auto& particle : particles_) {
            auto& p = particle.position;
            p = bounded(p);
            p.z = std::max(p.z, ground_.height(xy(p)) + thickness * 0.5f);
        }
    }
    speed_ = 0.0f;
    for (std::size_t i = 0; i < particles_.size(); ++i) {
        const auto p = particles_[i].position;
        auto v = (p - previous_[i]) * (1.0f / dt);
        if (p.z <= ground_.height(xy(p)) + thickness * 0.5f + 0.005f) {
            const float lateral = std::sqrt(v.x * v.x + v.y * v.y);
            const float friction = lateral > 0.0f
                ? std::max(0.0f, 1.0f - gravity * dt * 0.64f / lateral) : 0.0f;
            v = {v.x * friction, v.y * friction, std::max(v.z, 0.0f)};
        }
        velocity_[i] = v;
        speed_ = std::max(speed_, dot(v, v));
    }
    speed_ = std::sqrt(speed_);
}

void Cloth::solve(float dt, bool reverse) {
    const float inverseSquared = 1.0f / (dt * dt);
    for (std::size_t i = 0; i < constraints_.size(); ++i) {
        auto& c = constraints_[reverse ? constraints_.size() - 1 - i : i];
        auto& a = particles_[c.a].position;
        auto& b = particles_[c.b].position;
        const auto delta = b - a;
        const float len = length(delta);
        if (len < 0.0001f) continue;
        const float wa = c.a != grab_ ? 1.0f : 0.0f;
        const float wb = c.b != grab_ ? 1.0f : 0.0f;
        const float alpha = c.compliance * inverseSquared;
        const float dl = (c.rest - len - alpha * c.lambda) / (wa + wb + alpha);
        c.lambda += dl;
        const auto correction = delta * (dl / len);
        a -= correction * wa;
        b += correction * wb;
    }
}

int Cloth::cell(float coordinate, int count) const {
    return std::clamp(static_cast<int>(coordinate / contactCell), 0, count - 1);
}

void Cloth::selfContact() {
    // Scale cell coordinates so wide monitors don't collapse into the last bucket.
    const Vec2 scale{std::min(1.0f, static_cast<float>(gridWidth_ - 1) * contactCell / area_.x),
        std::min(1.0f, static_cast<float>(gridHeight_ - 1) * contactCell / area_.y)};
    std::ranges::fill(head_, -1);
    for (int i = 0; i < static_cast<int>(particles_.size()); ++i) {
        auto& a = particles_[i].position;
        const int cx = cell(a.x * scale.x, gridWidth_);
        const int cy = cell(a.y * scale.y, gridHeight_);
        for (int y = std::max(0, cy - 1); y <= std::min(gridHeight_ - 1, cy + 1); ++y) {
            for (int x = std::max(0, cx - 1); x <= std::min(gridWidth_ - 1, cx + 1); ++x) {
                for (int j = head_[static_cast<std::size_t>(y) * gridWidth_ + x]; j >= 0; j = next_[j]) {
                    if (std::abs(i / columns_ - j / columns_) <= 1 &&
                        std::abs(i % columns_ - j % columns_) <= 1) continue;
                    auto& b = particles_[j].position;
                    const auto d = a - b;
                    const float minimum = std::min(thickness, length(rest_[i] - rest_[j]));
                    const float squared = dot(d, d);
                    if (squared >= minimum * minimum) continue;
                    const float distance = std::sqrt(squared);
                    const auto direction = distance > 0.0001f ? d * (1.0f / distance)
                        : normalized(previous_[i] - previous_[j]);
                    const float wa = i != grab_ ? 1.0f : 0.0f;
                    const float wb = j != grab_ ? 1.0f : 0.0f;
                    const auto push = direction * ((minimum - distance) / (wa + wb));
                    a += push * wa;
                    b -= push * wb;
                }
            }
        }
        auto& head = head_[static_cast<std::size_t>(cy) * gridWidth_ + cx];
        next_[i] = head;
        head = i;
    }
}

} // namespace rug
