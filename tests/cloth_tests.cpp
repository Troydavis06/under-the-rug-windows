#include "cloth.hpp"
#include "render.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

void checkContact(const rug::Cloth& cloth) {
    for (const auto& particle : cloth.particles()) {
        const auto p = particle.position;
        require(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z), "nonfinite particle");
        require(p.x >= 0 && p.x <= cloth.area().x && p.y >= 0 && p.y <= cloth.area().y,
            "particle escaped the work area");
        require(p.z >= cloth.floor({p.x, p.y}) + rug::Cloth::thickness * 0.5f - 0.01f,
            "particle penetrated floor");
    }
}

void simulate() {
    rug::Cloth cloth({950, 600}, {470, 306});
    require(!cloth.triangles().empty() && cloth.stretch() < 1.001f, "invalid flat mesh");
    const std::array bumps{rug::Bump{{480, 304}, 59, 33}, rug::Bump{{370, 288}, 40, 21}};
    cloth.setGround(bumps);
    for (int frame = 0; frame < 210; ++frame) cloth.step();
    checkContact(cloth);
    require(cloth.floor({480, 304}) > 30 && cloth.floor({850, 560}) == 0, "bad icon height field");
    require(cloth.stretch() < 1.09f && cloth.speed() < 5.0f, "rug failed to settle on icons");

    const auto hit = rug::pick(cloth, rug::project(cloth.particles().front().position) +
        rug::Vec2{0.1f, 0.1f});
    require(hit.has_value(), "could not pick cloth");
    require(!rug::pick(cloth, {30, 30}), "hit transparent background");
    cloth.beginGrab(hit->particle, {590, 351, 135});
    bool lifted = false;
    for (int frame = 0; frame < 180; ++frame) {
        cloth.step();
        checkContact(cloth);
        const auto p = cloth.particles()[hit->particle].position;
        lifted |= p.z >= 100;
        require(cloth.stretch() < 1.44f, "drag stretched cloth beyond tolerance");
    }
    require(lifted, "grabbing did not lift cloth");
    const auto& corner = cloth.particles()[hit->particle].position;
    require(corner.x > 560 && corner.y > 320, "corner did not follow pointer into fold");
    cloth.release();
    cloth.setGround({});
    for (int frame = 0; frame < 600; ++frame) cloth.step();
    checkContact(cloth);
    require(!cloth.grabbed() && cloth.speed() < 5.0f, "released rug did not settle");
    require(cloth.stretch() < 1.13f, "released rug remained stretched");
}

void render() {
    rug::Cloth cloth({640, 480}, {264, 168}, 17);
    rug::Renderer renderer;
    renderer.draw(cloth, {0, 0, 640, 480}, 1.0f);
    const auto& image = renderer.fabric();
    require(image.bounds.width() >= 260 && image.bounds.width() < 270, "uncropped image");
    require(std::ranges::count_if(image.pixels, [](auto pixel) { return pixel >> 24; }) > 40500,
        "rasterizer failed to fill the cloth");
    renderer.draw(cloth, {0, 0, 10, 10}, 1.0f);
    require(renderer.fabric().pixels.empty(), "rasterizer failed to clip");
}

} // namespace

int main() {
    try {
        simulate();
        render();
        std::cout << "XPBD constraints, settling, ground contact, grabbing, fold, picking and clipping passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
