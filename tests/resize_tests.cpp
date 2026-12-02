#include "resize.hpp"
#include "render.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {

using namespace rug;

void require(bool pass, const char* cause) {
    if (!pass) throw std::runtime_error(cause);
}

void dimensions() {
    constexpr Vec2 area{1200, 800}, original{400, 260};
    require(resizeByDrag(original, {50, 90}, {1, 0}, false, area) == Vec2{450, 260},
        "horizontal edge changed height");
    require(resizeByDrag(original, {-50, -90}, {0, -1}, false, area) == Vec2{400, 350},
        "vertical edge changed width");
    require(resizeByDrag(original, {-60, -30}, {-1, -1}, false, area) == Vec2{460, 290},
        "corner resizing did not move both dimensions");
    const auto locked = resizeByDrag(original, {100, 30}, {1, 1}, true, area);
    require(std::abs(locked.x / locked.y - original.x / original.y) < 0.0001f,
        "aspect lock changed the ratio");
    require(constrainRugSize({100000, -55}, area) == Vec2{area.x * 0.97f, 52},
        "extreme dimensions escaped valid range");
    const auto fit = fitRugSize(original, area, true);
    require(fit.x > 1100 && fit.x < area.x && fit.y < area.y, "locked fit missed usable area");
    require(fitRugSize(original, area, false) == area * 0.97f, "free fit did not use both axes");
    require(nextRugSize(original, {900, 54}).x <= original.x * 1.12f, "large resize was not paced");
}

void poseAndRemesh() {
    Cloth cloth({1500, 1000}, {330, 220}, 15, 11);
    const auto size = cloth.size();
    const auto anchored = cloth.particles().front().position;
    require(cloth.resize({size.x * 1.30f, size.y * 1.10f}, {anchored.x, anchored.y}),
        "anchored resize was rejected");
    require(length(cloth.particles().front().position - anchored) < 0.001f,
        "opposite corner moved during resize");
    require(!cloth.resize({std::numeric_limits<float>::infinity(), 100}, {500, 400}),
        "non-finite dimension was accepted");
    require(cloth.stretch() < 1.001f, "rest lengths changed independently of a flat pose");

    const auto before = cloth.particles().size();
    for (int i = 0; i < 43; ++i) cloth.step();
    require(cloth.resize({940, 580}, cloth.center()), "large resize failed");
    cloth.refineSpacing();
    require(cloth.particles().size() > before && cloth.particles().front().uv == Vec2{0, 0} &&
        cloth.particles().back().uv == Vec2{1, 1}, "resizing did not restore spacing or preserve UVs");
    require(cloth.stretch() < 1.01f, "flat resampling introduced strain");
}

void foldedOverIcons() {
    Cloth cloth({1260, 840}, {560, 360}, 25);
    const std::array occupied{Bump{{575, 414}, 39, 25}, Bump{{575, 414}, 37, 31},
        Bump{{638, 459}, 32, 22}};
    cloth.setGround(occupied);
    for (int i = 0; i < 70; ++i) cloth.step();
    const auto start = cloth.particles().front().position;
    cloth.beginGrab(0, {start.x, start.y, 125});
    for (int i = 0; i < 32; ++i) cloth.step();
    cloth.moveGrab({670, 432, 88});
    for (int i = 0; i < 63; ++i) cloth.step();
    const auto folded = cloth.particles().front().position;
    require(folded.z > 65 && folded.x > start.x + 205, "test did not produce a lifted fold");
    const auto pivot = cloth.center();
    const Vec2 target{1010, 278};
    for (int i = 0; i < 16 && cloth.size() != target; ++i) {
        require(cloth.resize(nextRugSize(cloth.size(), target), pivot), "folded resize was rejected");
        cloth.step();
        require(cloth.stretch() < 1.47f, "folded resize destabilized constraints");
    }
    cloth.refineSpacing();
    require(cloth.grabbed() && cloth.size() == target && cloth.particles().front().position.z > 46,
        "resize cleared an active fold or grab");
    const float heightBeforeTurn = cloth.particles().front().position.z;
    cloth.rotate(0.25f);
    require(cloth.size() == target && cloth.grabbed() &&
        cloth.particles().front().position.z >= heightBeforeTurn - 0.001f,
        "turning flattened or resized the live fold");
    cloth.release();
    for (int i = 0; i < 160; ++i) cloth.step();
    for (const auto& p : cloth.particles()) {
        const auto v = p.position;
        require(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z), "non-finite resized particle");
        require(v.x >= 0 && v.x <= 1260 && v.y >= 0 && v.y <= 840, "resized position escaped work area");
        require(v.z >= cloth.floor({v.x, v.y}) + Cloth::thickness / 2 - 0.003f,
            "resized rug penetrated overlap bump or floor");
    }
    Renderer renderer;
    renderer.draw(cloth, {0, 0, 1890, 1260}, 1.5f);
    require(!renderer.fabric().pixels.empty() && !renderer.shadow().pixels.empty() &&
        cloth.stretch() < 1.24f, "resized fold failed rendering or relaxation");
}

} // namespace

int main() {
    try {
        dimensions();
        poseAndRemesh();
        foldedOverIcons();
        std::cout << "Corner and edge sizing, locked aspect, bounded fit, UV resampling and folded resize passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
