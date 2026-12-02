#include "cloth.hpp"
#include "render.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {

using namespace rug;

void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

void vertexThroughFace() {
    SelfCollision solver({160, 160}, 0);
    const std::array<Triangle, 1> faces{Triangle{0, 1, 2}};
    solver.setTopology(faces);
    const std::array old{Vec3{30, 20, 40}, Vec3{130, 20, 40}, Vec3{30, 130, 40}, Vec3{55, 55, 46}};
    std::array<Particle, old.size()> mesh{};
    for (std::size_t i = 0; i < old.size(); ++i) mesh[i].position = old[i];
    mesh[3].position.z = 36;
    solver.solve(mesh, old);
    const auto base = mesh[0].position * (1 - 25.0f / 100 - 35.0f / 110) +
        mesh[1].position * (25.0f / 100) + mesh[2].position * (35.0f / 110);
    require(mesh[3].position.z - base.z > Cloth::thickness - 0.05f, "vertex crossed a wide face");
}

void crossingEdges() {
    SelfCollision solver({160, 160}, 0);
    const std::array faces{Triangle{0, 1, 2}, Triangle{3, 4, 5}};
    solver.setTopology(faces);
    const std::array old{Vec3{30, 60, 25}, Vec3{110, 60, 25}, Vec3{31, 59, 25},
        Vec3{70, 22, 20}, Vec3{70, 98, 20}, Vec3{71, 97, 20}};
    std::array<Particle, old.size()> mesh{};
    for (std::size_t i = 0; i < old.size(); ++i) mesh[i].position = old[i];
    for (int i = 0; i < 3; ++i) mesh[i].position.z = 18;
    solver.solve(mesh, old);
    const float gap = (mesh[0].position.z + mesh[1].position.z -
        mesh[3].position.z - mesh[4].position.z) * 0.5f;
    require(gap > 2.8f, "crossing non-adjacent edges changed sides");
}

void overlappingLayers() {
    SelfCollision solver({120, 120}, 0);
    const std::array faces{Triangle{0, 1, 2}, Triangle{3, 5, 4}, Triangle{6, 7, 8}};
    solver.setTopology(faces);
    std::array<Vec3, 9> old{};
    std::array<Particle, 9> mesh{};
    for (int level = 0; level < 3; ++level) {
        const float z = 20 + static_cast<float>(level) * 7;
        const auto base = static_cast<std::size_t>(level * 3);
        const std::array pts{Vec2{30, 25}, Vec2{90, 25}, Vec2{30, 90}};
        for (std::size_t i = 0; i < pts.size(); ++i) {
            old[base + i] = unproject(pts[i], z);
            mesh[base + i] = {unproject(pts[i], 20.0f + static_cast<float>(level)),
                Vec2{0.5f + static_cast<float>(level) * 0.07f, 0.5f}};
        }
    }
    for (int i = 0; i < 6; ++i) solver.solve(mesh, old);
    const auto mid = [&mesh](int layer) {
        const auto at = layer * 3;
        return (mesh[at].position.z + mesh[at + 1].position.z + mesh[at + 2].position.z) / 3;
    };
    require(mid(0) + 2.4f < mid(1) && mid(1) + 2.4f < mid(2), "three layers did not retain order");
    const auto over = pick(MeshView{mesh, faces}, {49, 44});
    auto reversed = faces;
    std::ranges::reverse(reversed);
    const auto under = pick(MeshView{mesh, reversed}, {49, 44});
    require(over && under && over->particle >= 6 && under->particle == over->particle,
        "picking depended on triangle submission order");
    Renderer renderer;
    renderer.draw(MeshView{mesh, faces}, {0, 0, 120, 120}, 1, Material::garnet, false);
    const auto frontFirst = renderer.fabric().pixels;
    renderer.draw(MeshView{mesh, reversed}, {0, 0, 120, 120}, 1, Material::garnet, false);
    require(frontFirst == renderer.fabric().pixels, "rendering depended on triangle submission order");
}

void transparentFringe() {
    const std::array points{Vec2{12, 12}, Vec2{65, 12}, Vec2{12, 65}};
    const std::array faces{Triangle{0, 1, 2}, Triangle{3, 4, 5}};
    std::array<Particle, 6> mesh{};
    for (std::size_t i = 0; i < points.size(); ++i) {
        mesh[i] = {unproject(points[i], 8), {0.5f, 0.5f}};
        mesh[i + 3] = {unproject(points[i], 20), {0, 0}};
    }
    const auto geometric = pick(MeshView{mesh, faces}, {20.5f, 20.5f});
    const auto visible = pick(MeshView{mesh, faces}, {20.5f, 20.5f}, Material::garnet);
    require(geometric && geometric->particle >= 3 && visible && visible->particle < 3,
        "visible picking selected the transparent upper fringe");
    Renderer mixed, base;
    mixed.draw(MeshView{mesh, faces}, {0, 0, 80, 80}, 1, Material::garnet, false);
    base.draw(MeshView{std::span(mesh).first(3), std::span(faces).first(1)}, {0, 0, 80, 80}, 1,
        Material::garnet, false);
    const auto pixel = [](const Image& image) {
        return image.pixels[static_cast<std::size_t>(20 - image.bounds.top) * image.bounds.width() +
            20 - image.bounds.left];
    };
    require(pixel(mixed.fabric()) == pixel(base.fabric()) && pixel(base.fabric()) >> 24,
        "rasterizer and visible layer picking disagree at an open fringe");
}

void foldingGesture() {
    Cloth cloth({880, 630}, {450, 310}, 25);
    for (int i = 0; i < 38; ++i) cloth.step();
    float peak{};
    const auto checkedStep = [&] {
        cloth.step();
        for (const auto& p : cloth.particles()) {
            require(std::isfinite(p.position.z) && p.position.z >= Cloth::thickness / 2 - 0.01f &&
                p.position.z <= 280.01f, "folding produced unstable positions");
            peak = std::max(peak, p.position.z);
        }
        require(cloth.stretch() < 1.6f, "folding exceeded stretch budget");
    };
    for (int gesture = 0; gesture < 3; ++gesture) {
        const auto index = gesture == 1 ? static_cast<std::uint16_t>(12)
            : static_cast<std::uint16_t>(gesture == 2 ? cloth.particles().size() - 1 : 0);
        const auto start = cloth.particles()[index].position;
        cloth.beginGrab(index, {start.x, start.y, 138});
        for (int frame = 0; frame < 26; ++frame) checkedStep();
        cloth.moveGrab({gesture == 2 ? 255.0f : 636.0f, gesture == 2 ? 265.0f : 420.0f, 70});
        for (int frame = 0; frame < 66; ++frame) checkedStep();
        cloth.moveGrab({gesture == 2 ? 579.0f : 298.0f, 326, 94});
        for (int frame = 0; frame < 35; ++frame) checkedStep();
        cloth.release();
        for (int frame = 0; frame < 84; ++frame) checkedStep();
    }
    for (int frame = 0; frame < 120; ++frame) checkedStep();
    require(peak > 105 && cloth.speed() < 5, "fold failed to lift or settle");
}

} // namespace

int main() {
    try {
        vertexThroughFace();
        crossingEdges();
        overlappingLayers();
        transparentFringe();
        foldingGesture();
        std::cout << "Swept face and edge contacts, three-layer depth and repeated gestures passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
