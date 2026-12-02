#include "cloth.hpp"

#include <algorithm>
#include <cmath>

namespace rug {
namespace {

constexpr float separation = Cloth::thickness;
constexpr float epsilon = 1e-5f;
using Weights = std::array<float, 4>;
using Indices = std::array<std::uint16_t, 4>;

Vec3 lerp(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }

struct FaceSample {
    Vec3 normal;
    float height, u, v;
    bool inside() const { return u >= -epsilon && v >= -epsilon && u + v <= 1 + epsilon; }
};

FaceSample face(Vec3 p, Vec3 a, Vec3 b, Vec3 c) {
    const auto x = b - a, y = c - a, r = p - a;
    const auto n = cross(x, y);
    const float area = dot(n, n);
    if (area < epsilon) return {{}, 0, -1, -1};
    const auto unit = n * (1.0f / std::sqrt(area));
    return {unit, dot(r, unit), dot(cross(r, y), n) / area, dot(cross(x, r), n) / area};
}

struct SegmentSample {
    float s, t;
    Vec3 delta;
};

SegmentSample segments(Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
    const auto u = b - a, v = d - c, r = a - c;
    const float uu = dot(u, u), vv = dot(v, v), uv = dot(u, v);
    const float ur = dot(u, r), vr = dot(v, r);
    const float denominator = uu * vv - uv * uv;
    float s = denominator > epsilon ? std::clamp((uv * vr - vv * ur) / denominator, 0.0f, 1.0f) : 0.0f;
    float t = vv > epsilon ? (uv * s + vr) / vv : 0.0f;
    const float clampedT = std::clamp(t, 0.0f, 1.0f);
    if (clampedT != t && uu > epsilon) s = std::clamp((uv * clampedT - ur) / uu, 0.0f, 1.0f);
    t = clampedT;
    return {s, t, r + u * s - v * t};
}

void projectContact(std::span<Particle> p, std::span<const Vec3> old, int grab,
    Indices ids, Weights weights, Vec3 normal) {
    Vec3 relative{}, slip{};
    float denominator{};
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const auto at = p[ids[i]].position;
        relative += at * weights[i];
        slip += (at - old[ids[i]]) * weights[i];
        denominator += weights[i] * weights[i] * (ids[i] == grab ? 0.22f : 1.0f);
    }
    const float gap = std::clamp(separation - dot(relative, normal), 0.0f, 11.0f);
    if (gap <= epsilon || denominator <= epsilon) return;
    const auto tangent = slip - normal * dot(slip, normal);
    const float travel = length(tangent);
    const float drag = travel > epsilon ? std::min(0.6f, 0.46f * gap / travel) : 0.0f;
    const auto correction = (normal * gap - tangent * drag) * (1.0f / denominator);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        p[ids[i]].position += correction * (weights[i] * (ids[i] == grab ? 0.22f : 1.0f));
    }
}

void vertexFace(std::span<Particle> p, std::span<const Vec3> old, int grab,
    std::uint16_t vertex, Triangle tri) {
    const auto [a, b, c] = tri;
    const auto pt = p[vertex].position, ta = p[a].position, tb = p[b].position, tc = p[c].position;
    const auto now = face(pt, ta, tb, tc);
    const auto before = face(old[vertex], old[a], old[b], old[c]);
    const bool crossed = std::abs(before.height) > epsilon && now.height * before.height <= 0;
    if (!crossed && (!now.inside() || std::abs(now.height) >= separation)) return;
    auto contact = now;
    if (crossed) {
        const float time = before.height / (before.height - now.height);
        const auto impact = face(lerp(old[vertex], pt, time), lerp(old[a], ta, time),
            lerp(old[b], tb, time), lerp(old[c], tc, time));
        if (!impact.inside()) {
            if (!now.inside() || std::abs(now.height) >= separation) return;
        } else {
            contact = impact;
        }
    }
    if (dot(now.normal, now.normal) < 0.5f) return;
    const float side = std::abs(before.height) > epsilon ? before.height : now.height;
    const float u = std::clamp(contact.u, 0.0f, 1.0f);
    const float v = std::clamp(contact.v, 0.0f, 1.0f - u);
    projectContact(p, old, grab, {vertex, a, b, c}, {1, u + v - 1, -u, -v},
        now.normal * (side < 0 ? -1.0f : 1.0f));
}

void edgeEdge(std::span<Particle> p, std::span<const Vec3> old, int grab, Indices ids) {
    const auto [a, b, c, d] = ids;
    const auto pa = p[a].position, pb = p[b].position, pc = p[c].position, pd = p[d].position;
    auto hit = segments(pa, pb, pc, pd);
    // Closest points involving an endpoint are handled by the face pass. For
    // parallel edges keep the endpoint path as it supplies boundary thickness.
    const auto crossDir = cross(pb - pa, pd - pc);
    const bool skew = dot(crossDir, crossDir) > epsilon;
    Vec3 normal{};
    if (skew) {
        const auto n = normalized(crossDir);
        const float before = dot(lerp(old[a], old[b], hit.s) - lerp(old[c], old[d], hit.t), n);
        const float after = dot(hit.delta, n);
        if (std::abs(before) > epsilon && before * after < 0) {
            const float time = before / (before - after);
            const auto sweep = segments(lerp(old[a], pa, time), lerp(old[b], pb, time),
                lerp(old[c], pc, time), lerp(old[d], pd, time));
            if (dot(sweep.delta, sweep.delta) < separation * separation &&
                sweep.s > epsilon && sweep.s < 1 - epsilon && sweep.t > epsilon && sweep.t < 1 - epsilon) {
                hit = sweep;
                normal = n * (before < 0 ? -1.0f : 1.0f);
            }
        }
    }
    if (dot(normal, normal) < 0.5f) {
        if (dot(hit.delta, hit.delta) >= separation * separation) return;
        if (skew && (hit.s <= epsilon || hit.s >= 1 - epsilon ||
            hit.t <= epsilon || hit.t >= 1 - epsilon)) return;
        const auto earlier = lerp(old[a], old[b], hit.s) - lerp(old[c], old[d], hit.t);
        auto direction = hit.delta;
        if (dot(direction, direction) < epsilon || dot(direction, earlier) < 0) direction = earlier;
        normal = normalized(direction);
    }
    projectContact(p, old, grab, ids, {1 - hit.s, hit.s, hit.t - 1, -hit.t}, normal);
}

} // namespace

SelfCollision::SelfCollision(Vec2 area, int columns)
    : columns_(columns), gridWidth_(std::clamp(static_cast<int>(area.x / 28), 1, 256)),
      gridHeight_(std::clamp(static_cast<int>(area.y / 28), 1, 256)),
      heads_(static_cast<std::size_t>(gridWidth_) * gridHeight_) {
    cellScale_ = {static_cast<float>(gridWidth_) / area.x, static_cast<float>(gridHeight_) / area.y};
}

void SelfCollision::setTopology(std::span<const Triangle> triangles) {
    triangles_.assign(triangles.begin(), triangles.end());
    edges_.clear();
    for (const auto [a, b, c] : triangles_) {
        for (auto [x, y] : {Edge{a, b}, Edge{b, c}, Edge{c, a}}) {
            edges_.push_back({std::min(x, y), std::max(x, y)});
        }
    }
    std::ranges::sort(edges_);
    edges_.erase(std::unique(edges_.begin(), edges_.end()), edges_.end());
    boxes_.resize(std::max(triangles_.size(), edges_.size()));
    seen_.resize(boxes_.size());
}

SelfCollision::Box SelfCollision::sweep(std::span<const std::uint16_t> indices,
    std::span<const Particle> p, std::span<const Vec3> old) const {
    Box box{old[indices.front()], old[indices.front()]};
    for (auto i : indices) for (auto at : {p[i].position, old[i]}) {
        box.low = {std::min(box.low.x, at.x), std::min(box.low.y, at.y), std::min(box.low.z, at.z)};
        box.high = {std::max(box.high.x, at.x), std::max(box.high.y, at.y), std::max(box.high.z, at.z)};
    }
    return box;
}

SelfCollision::Cells SelfCollision::cells(Box box, float pad) const {
    const auto x = [&](float at) { return std::clamp(static_cast<int>(at * cellScale_.x), 0, gridWidth_ - 1); };
    const auto y = [&](float at) { return std::clamp(static_cast<int>(at * cellScale_.y), 0, gridHeight_ - 1); };
    return {x(box.low.x - pad), y(box.low.y - pad), x(box.high.x + pad), y(box.high.y + pad)};
}

void SelfCollision::clearGrid() {
    std::ranges::fill(heads_, -1);
    std::ranges::fill(seen_, -1);
    links_.clear();
}

void SelfCollision::index(Box box, int primitive) {
    const auto region = cells(box);
    for (int y = region.top; y <= region.bottom; ++y) {
        for (int x = region.left; x <= region.right; ++x) {
            auto& head = heads_[static_cast<std::size_t>(y) * gridWidth_ + x];
            links_.push_back({primitive, head});
            head = static_cast<int>(links_.size()) - 1;
        }
    }
}

bool SelfCollision::adjacent(int a, int b) const {
    return a == b || (columns_ > 0 && std::abs(a / columns_ - b / columns_) <= nearY_ &&
        std::abs(a % columns_ - b % columns_) <= nearX_);
}

void SelfCollision::setSpacing(Vec2 spacing) {
    const auto nearby = [](float distance) {
        return static_cast<int>(std::clamp(std::ceil(separation / distance), 1.0f, 12.0f));
    };
    nearX_ = nearby(spacing.x);
    nearY_ = nearby(spacing.y);
}

bool SelfCollision::overlaps(Box a, Box b) {
    return a.low.x <= b.high.x + separation && a.high.x + separation >= b.low.x &&
        a.low.y <= b.high.y + separation && a.high.y + separation >= b.low.y &&
        a.low.z <= b.high.z + separation && a.high.z + separation >= b.low.z;
}

void SelfCollision::solve(std::span<Particle> p, std::span<const Vec3> old, int grab) {
    clearGrid();
    const auto visit = [this](Box box, int key, const auto& test) {
        const auto region = cells(box, separation);
        for (int y = region.top; y <= region.bottom; ++y) {
            for (int x = region.left; x <= region.right; ++x) {
                int link = heads_[static_cast<std::size_t>(y) * gridWidth_ + x];
                for (; link >= 0; link = links_[link].next) {
                    const int other = links_[link].index;
                    if (seen_[other] == key) continue;
                    seen_[other] = key;
                    if (overlaps(box, boxes_[other])) test(other);
                }
            }
        }
    };
    for (int i = 0; i < static_cast<int>(triangles_.size()); ++i) {
        boxes_[i] = sweep(triangles_[i], p, old);
        index(boxes_[i], i);
    }
    for (std::uint16_t i = 0; i < p.size(); ++i) {
        visit(sweep(std::span{&i, 1}, p, old), i, [&](int j) {
            const auto tri = triangles_[j];
            if (std::ranges::none_of(tri, [&](int k) { return adjacent(i, k); })) vertexFace(p, old, grab, i, tri);
        });
    }
    clearGrid();
    for (int i = 0; i < static_cast<int>(edges_.size()); ++i) {
        const auto [a, b] = edges_[i];
        const auto box = sweep(edges_[i], p, old);
        visit(box, i, [&](int j) {
            const auto [c, d] = edges_[j];
            if (!adjacent(a, c) && !adjacent(a, d) && !adjacent(b, c) && !adjacent(b, d)) {
                edgeEdge(p, old, grab, {a, b, c, d});
            }
        });
        boxes_[i] = sweep(edges_[i], p, old);
        index(boxes_[i], i);
    }
}

} // namespace rug
