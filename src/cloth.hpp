#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace rug {

struct Vec2 {
    float x{}, y{};
    Vec2 operator+(Vec2 b) const { return {x + b.x, y + b.y}; }
    Vec2 operator-(Vec2 b) const { return {x - b.x, y - b.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    bool operator==(const Vec2&) const = default;
};

struct Vec3 {
    float x{}, y{}, z{};
    Vec3 operator+(Vec3 b) const { return {x + b.x, y + b.y, z + b.z}; }
    Vec3 operator-(Vec3 b) const { return {x - b.x, y - b.y, z - b.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3& operator+=(Vec3 b) { return *this = *this + b; }
    Vec3& operator-=(Vec3 b) { return *this = *this - b; }
};

float dot(Vec3 a, Vec3 b);
float length(Vec3 v);
Vec3 cross(Vec3 a, Vec3 b);
Vec3 normalized(Vec3 v);

struct Bump {
    Vec2 center;
    float radius{}, height{};
    bool operator==(const Bump&) const = default;
};

class Ground {
public:
    explicit Ground(Vec2 area);
    void set(std::span<const Bump> bumps);
    float height(Vec2 at) const;

private:
    int width_{}, height_{};
    bool hasBumps_{};
    std::vector<float> values_;
};

struct Particle {
    Vec3 position;
    Vec2 uv;
};

using Triangle = std::array<std::uint16_t, 3>;

struct MeshView {
    std::span<const Particle> points;
    std::span<const Triangle> faces;
};

class SelfCollision {
public:
    SelfCollision(Vec2 area, int columns);
    void setTopology(std::span<const Triangle> triangles);
    void setSpacing(Vec2 spacing);
    void solve(std::span<Particle> particles, std::span<const Vec3> previous, int grab = -1);

private:
    using Edge = std::array<std::uint16_t, 2>;
    struct Box { Vec3 low, high; };
    struct Link { int index, next; };
    struct Cells { int left, top, right, bottom; };

    Box sweep(std::span<const std::uint16_t> indices, std::span<const Particle> particles,
        std::span<const Vec3> previous) const;
    Cells cells(Box box, float pad = 0) const;
    void index(Box box, int primitive);
    void clearGrid();
    bool adjacent(int a, int b) const;
    static bool overlaps(Box a, Box b);

    Vec2 cellScale_;
    int columns_, gridWidth_, gridHeight_, nearX_{1}, nearY_{1};
    std::vector<Triangle> triangles_;
    std::vector<Edge> edges_;
    std::vector<Box> boxes_;
    std::vector<int> heads_, seen_;
    std::vector<Link> links_;
};

class Cloth {
public:
    static constexpr float frameTime = 1.0f / 60.0f;
    static constexpr float thickness = 3.4f;

    Cloth(Vec2 area, Vec2 size, int columns = 33, int rows = 0);
    void reset(Vec2 center, float angle = 0, float lift = 16);
    bool resize(Vec2 dimensions, Vec2 pivot, float angle = 0);
    void rotate(float radians);
    void refineSpacing();
    void step();
    void setGround(std::span<const Bump> bumps) { ground_.set(bumps); }
    void beginGrab(std::uint16_t particle, Vec3 target);
    void moveGrab(Vec3 target);
    void release();

    bool grabbed() const { return grab_ >= 0; }
    float speed() const { return speed_; }
    Vec2 center() const;
    Vec2 area() const { return area_; }
    Vec2 size() const { return size_; }
    float stretch() const;
    float floor(Vec2 at) const { return ground_.height(at); }
    std::span<const Particle> particles() const { return particles_; }
    std::span<const Triangle> triangles() const { return triangles_; }
    MeshView mesh() const { return {particles_, triangles_}; }

private:
    struct Constraint {
        std::uint16_t a{}, b{};
        float rest{}, compliance{}, lambda{};
    };

    void substep(float dt);
    void solve(float dt, bool reverse);
    void transformPose(Vec2 pivot, Vec2 basisX, Vec2 basisY);
    Vec3 bounded(Vec3 at) const;

    Vec2 area_, size_;
    Ground ground_;
    int columns_{}, rows_{};
    std::vector<Particle> particles_;
    std::vector<Vec3> velocity_, previous_, rest_;
    std::vector<Constraint> constraints_;
    std::vector<Triangle> triangles_;
    SelfCollision contact_;
    Vec3 grabTarget_;
    float speed_{};
    int grab_{-1};
};

} // namespace rug
