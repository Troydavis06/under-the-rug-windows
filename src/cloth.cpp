#include "cloth.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace rug {
namespace {

constexpr float cellSize = 8.0f;
constexpr float gravity = 1130.0f;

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

Cloth::Cloth(Vec2 area, Vec2 size, int columns, int rows)
    : area_(area), size_(size), ground_(area), columns_(std::clamp(columns, 3, 65)), contact_(area, columns_) {
    if (!std::isfinite(size.x) || !std::isfinite(size.y) ||
        size.x <= 0 || size.y <= 0 || size.x > area.x || size.y > area.y) {
        throw std::invalid_argument("Invalid cloth size");
    }
    rows_ = rows > 0 ? std::clamp(rows, 3, 65) : static_cast<int>(std::clamp(
        std::round(static_cast<float>(columns_ - 1) * size.y / size.x) + 1.0f, 3.0f, 65.0f));
    const auto count = static_cast<std::size_t>(columns_) * rows_;
    particles_.resize(count);
    rest_.resize(count);
    previous_.resize(count);
    velocity_.resize(count);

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
    contact_.setTopology(triangles_);
    contact_.setSpacing({size.x / static_cast<float>(columns_ - 1), size.y / static_cast<float>(rows_ - 1)});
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

bool Cloth::resize(Vec2 dimensions, Vec2 pivot, float angle) {
    if (!std::isfinite(dimensions.x) || !std::isfinite(dimensions.y) || !std::isfinite(pivot.x) ||
        !std::isfinite(pivot.y) || !std::isfinite(angle) || dimensions.x < 0.001f || dimensions.y < 0.001f ||
        dimensions.x > area_.x || dimensions.y > area_.y) return false;
    if (size_ == dimensions) return true;
    const float xScale = dimensions.x / size_.x, yScale = dimensions.y / size_.y;
    if (!std::isfinite(xScale) || !std::isfinite(yScale)) return false;
    const float c = std::cos(angle), s = std::sin(angle);
    const float crossAxis = c * s * (xScale - yScale);
    transformPose(pivot, {c * c * xScale + s * s * yScale, crossAxis},
        {crossAxis, s * s * xScale + c * c * yScale});
    for (auto& rest : rest_) {
        rest.x *= xScale;
        rest.y *= yScale;
    }
    for (auto& constraint : constraints_) {
        constraint.rest = length(rest_[constraint.a] - rest_[constraint.b]);
        constraint.lambda = 0;
    }
    size_ = dimensions;
    contact_.setSpacing({size_.x / static_cast<float>(columns_ - 1), size_.y / static_cast<float>(rows_ - 1)});
    return true;
}

void Cloth::rotate(float radians) {
    if (!std::isfinite(radians)) return;
    const float c = std::cos(radians), s = std::sin(radians);
    transformPose(center(), {c, s}, {-s, c});
}

void Cloth::transformPose(Vec2 pivot, Vec2 basisX, Vec2 basisY) {
    const auto vector = [basisX, basisY](Vec3 point) {
        const auto xy = basisX * point.x + basisY * point.y;
        return Vec3{xy.x, xy.y, point.z};
    };
    const Vec3 origin{pivot.x, pivot.y, 0};
    const auto transform = [&](Vec3 original) { return origin + vector(original - origin); };
    Vec2 low = xy(transform(particles_.front().position)), high = low;
    for (auto& p : particles_) {
        p.position = transform(p.position);
        low = {std::min(low.x, p.position.x), std::min(low.y, p.position.y)};
        high = {std::max(high.x, p.position.x), std::max(high.y, p.position.y)};
    }
    // Keep the folded shape in bounds as a unit. A rotated sheet can have a
    // larger projected footprint than its rest dimensions.
    const Vec2 extent = high - low;
    const Vec2 fit{extent.x > area_.x ? area_.x / extent.x : 1.0f,
        extent.y > area_.y ? area_.y / extent.y : 1.0f};
    const Vec2 shift{std::clamp(0.0f, -low.x, std::max(-low.x, area_.x - high.x)),
        std::clamp(0.0f, -low.y, std::max(-low.y, area_.y - high.y))};
    const auto inward = [&](Vec3 p) {
        return Vec3{(p.x - low.x) * fit.x + low.x + shift.x,
            (p.y - low.y) * fit.y + low.y + shift.y, p.z};
    };
    float raise{};
    for (auto& p : particles_) {
        p.position = inward(p.position);
        raise = std::max(raise, ground_.height(xy(p.position)) + thickness * 0.5f - p.position.z);
    }
    for (std::size_t i = 0; i < particles_.size(); ++i) {
        particles_[i].position.z += raise;
        previous_[i] = particles_[i].position;
        velocity_[i] = limitLength(vector(velocity_[i]), 520);
    }
    if (grabbed()) grabTarget_ = bounded(inward(transform(grabTarget_)));
}

void Cloth::refineSpacing() {
    const float dx = size_.x / static_cast<float>(columns_ - 1);
    const float dy = size_.y / static_cast<float>(rows_ - 1);
    const auto [lowest, highest] = std::ranges::minmax_element(particles_, {}, [](const Particle& p) {
        return p.position.z;
    });
    const bool folded = highest->position.z - lowest->position.z > 2 * thickness;
    auto columns = columns_, rows = rows_;
    if (folded) {
        // A nested two-way subdivision keeps folds on the original triangles.
        if (std::max(dx, dy) > 38 && columns_ <= 33 && rows_ <= 33) {
            columns = 2 * columns_ - 1;
            rows = 2 * rows_ - 1;
        }
    } else {
        if (dx < 13 || dx > 32) columns = std::clamp(static_cast<int>(std::round(size_.x / 22)) + 1, 5, 65);
        if (dy < 13 || dy > 32) rows = std::clamp(static_cast<int>(std::round(size_.y / 22)) + 1, 5, 65);
    }
    if (columns == columns_ && rows == rows_) return;
    Cloth replacement(area_, size_, columns, rows);
    for (std::size_t i = 0; i < replacement.particles_.size(); ++i) {
        auto& p = replacement.particles_[i];
        const float x = p.uv.x * static_cast<float>(columns_ - 1), y = p.uv.y * static_cast<float>(rows_ - 1);
        const int cx = std::min(static_cast<int>(x), columns_ - 2), cy = std::min(static_cast<int>(y), rows_ - 2);
        const float u = x - static_cast<float>(cx), v = y - static_cast<float>(cy);
        const int top = cy * columns_ + cx;
        const auto interpolate = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
            return u + v <= 1 ? a * (1 - u - v) + b * u + c * v
                : b * (1 - v) + c * (1 - u) + d * (u + v - 1);
        };
        p.position = interpolate(particles_[top].position, particles_[top + 1].position,
            particles_[top + columns_].position, particles_[top + columns_ + 1].position);
        replacement.velocity_[i] = interpolate(velocity_[top], velocity_[top + 1],
            velocity_[top + columns_], velocity_[top + columns_ + 1]);
        replacement.previous_[i] = p.position;
    }
    if (grabbed()) {
        const auto uv = particles_[grab_].uv;
        replacement.grab_ = static_cast<int>(std::round(uv.y * static_cast<float>(rows - 1))) * columns +
            static_cast<int>(std::round(uv.x * static_cast<float>(columns - 1)));
        replacement.grabTarget_ = grabTarget_;
    }
    replacement.ground_ = std::move(ground_);
    replacement.speed_ = speed_;
    *this = std::move(replacement);
}

Vec3 Cloth::bounded(Vec3 at) const {
    return {std::clamp(at.x, 0.0f, area_.x), std::clamp(at.y, 0.0f, area_.y),
        std::clamp(at.z, 0.0f, 280.0f)};
}

void Cloth::beginGrab(std::uint16_t particle, Vec3 target) {
    if (particle >= particles_.size()) return;
    grab_ = particle;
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
    for (std::size_t i = 0; i < particles_.size(); ++i) {
        auto& p = particles_[i].position;
        previous_[i] = p;
        if (static_cast<int>(i) == grab_) {
            p += limitLength((grabTarget_ - p) * (27.0f * dt), 690.0f * dt);
            continue;
        }
        velocity_[i].z -= gravity * dt;
        p += limitLength(velocity_[i], 900.0f) * (dt * 0.992f);
    }
    for (auto& c : constraints_) c.lambda = 0.0f;
    for (int iteration = 0; iteration < 3; ++iteration) {
        solve(dt, iteration == 1);
        if (iteration == 2) contact_.solve(particles_, previous_, grab_);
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
        const float wa = c.a != grab_ ? 1.0f : 0.12f;
        const float wb = c.b != grab_ ? 1.0f : 0.12f;
        const float alpha = c.compliance * inverseSquared;
        const float dl = (c.rest - len - alpha * c.lambda) / (wa + wb + alpha);
        c.lambda += dl;
        const auto correction = delta * (dl / len);
        a -= correction * wa;
        b += correction * wb;
    }
}

} // namespace rug
