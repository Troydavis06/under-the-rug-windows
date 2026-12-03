#include "render.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {

void require(bool test, const char* reason) {
    if (!test) throw std::runtime_error(reason);
}

std::uint32_t at(const rug::Image& image, int x, int y) {
    const auto b = image.bounds;
    if (x < b.left || y < b.top || x >= b.right || y >= b.bottom) return 0;
    return image.pixels[static_cast<std::size_t>(y - b.top) * b.width() + x - b.left];
}

void checkMaterials() {
    rug::Cloth cloth({900, 600}, {620, 403});
    const std::array materials{rug::Material::garnet, rug::Material::indigo, rug::Material::oat};
    std::array<std::uint32_t, materials.size()> colors{};
    rug::Renderer renderer;
    for (std::size_t i = 0; i < materials.size(); ++i) {
        renderer.draw(cloth, {0, 0, 1350, 900}, 1.5f, materials[i]);
        const auto& fabric = renderer.fabric();
        const auto& shadow = renderer.shadow();
        require(fabric.bounds.width() >= 930 && fabric.bounds.width() <= 932,
            "fabric extent at 150 percent DPI");
        require(fabric.pixels.size() > 560000, "fabric image size");
        const auto transparent = std::ranges::count(fabric.pixels, 0u);
        require(transparent > 2000 && transparent < 35000, "fringe coverage");
        const auto midX = (fabric.bounds.left + fabric.bounds.right) / 2;
        const auto midY = (fabric.bounds.top + fabric.bounds.bottom) / 2;
        colors[i] = at(fabric, midX, midY);
        require(colors[i] >> 24 == 255, "fabric center is not opaque");
        const auto opacity = at(shadow, midX, shadow.bounds.bottom - 9) >> 24;
        require(opacity > 0 && opacity < 100, "shadow penumbra is missing");
        require((at(shadow, midX, midY) >> 24) > opacity, "shadow center is weaker than its edge");
        require(at(fabric, midX, shadow.bounds.bottom - 9) == 0, "shadow covered fabric hit area");
    }
    require(colors[0] != colors[1] && colors[0] != colors[2] && colors[1] != colors[2],
        "material selection did not change the render");
    renderer.draw(cloth, {400, 300, 500, 350}, 1, rug::Material::oat, false);
    require(renderer.fabric().pixels.size() == 50 * 100, "cropped surface size");
    require(renderer.shadow().pixels.empty(), "disable shadows did not clear the shadow layer");
    const auto& regular = rug::texture(rug::Material::garnet);
    const auto& fine = rug::texture(rug::Material::garnet, 0);
    const auto& broad = rug::texture(rug::Material::garnet, 2);
    int changed{};
    for (int y = 0; y < 100; ++y) {
        for (int x = 0; x < 100; ++x) {
            const rug::Vec2 uv{static_cast<float>(x) / 100.0f, static_cast<float>(y) / 100.0f};
            const auto original = regular.sample(uv);
            const auto detailed = fine.sample(uv);
            const auto coarse = broad.sample(uv);
            require((original >> 24) == (detailed >> 24) && (original >> 24) == (coarse >> 24),
                "pattern scale preserves the silhouette and click-through fringe");
            if (detailed != coarse) ++changed;
        }
    }
    require(changed > 500, "pattern scale changes the visible fabric");
}

void benchmark() {
    using Clock = std::chrono::steady_clock;
    rug::Cloth cloth({1580, 910}, {950, 617});
    const std::array bumps{rug::Bump{{700, 440}, 55, 28}, rug::Bump{{810, 550}, 45, 19}};
    cloth.setGround(bumps);
    cloth.beginGrab(0, {590, 300, 112});
    rug::Renderer renderer;
    // Warm the material cache and scratch buffers before timing active frames.
    constexpr auto quality = rug::RenderQuality::interactive;
    renderer.draw(cloth, {0, 0, 3160, 1820}, 2.0f, rug::Material::garnet, true, quality);
    double physics{}, rendering{};
    constexpr int frames = 36;
    for (int frame = 0; frame < frames; ++frame) {
        const float phase = static_cast<float>(frame) / frames;
        cloth.moveGrab({590.0f + phase * 320.0f, 300.0f + phase * 85.0f, 112.0f + phase * 30.0f});
        const auto start = Clock::now();
        cloth.step();
        const auto drewAt = Clock::now();
        renderer.draw(cloth, {0, 0, 3160, 1820}, 2.0f, rug::Material::garnet, true, quality);
        const auto end = Clock::now();
        physics += std::chrono::duration<double, std::milli>(drewAt - start).count();
        rendering += std::chrono::duration<double, std::milli>(end - drewAt).count();
        require(!renderer.fabric().pixels.empty() && cloth.stretch() < 1.5f,
            "high-DPI moving cloth became invalid");
    }
    std::cout << "200% DPI, moving 950 DIP rug, " << frames << " frames: "
        << physics / frames << " ms physics, " << rendering / frames << " ms render per frame\n";
    require(physics / frames < 100 && rendering / frames < 220, "active frame performance regression");
}

void writePreview(const char* path) {
    constexpr int width = 1280, height = 850;
    std::vector<std::uint32_t> pixels(width * height);
    for (int y = 0; y < height; ++y) {
        const auto light = static_cast<std::uint32_t>(33 * y / height);
        std::fill_n(pixels.begin() + width * y, width,
            0xff000000u | ((187u - light) << 16) | ((189u - light) << 8) | (182u - light));
    }
    const auto composite = [&](const rug::Image& image, int sx, int sy) {
        const auto b = image.bounds;
        for (int y = b.top; y < b.bottom; ++y) {
            for (int x = b.left; x < b.right; ++x) {
                const auto src = at(image, x, y);
                if (src == 0) continue;
                auto& dst = pixels[static_cast<std::size_t>(y + sy) * width + x + sx];
                const auto inv = 255u - (src >> 24);
                if (inv == 0) dst = src;
                else {
                    const auto blend = [dst, inv](int shift) {
                        return ((dst >> shift & 255u) * inv / 255u) << shift;
                    };
                    dst = 0xff000000u | blend(16) | blend(8) | blend(0);
                }
            }
        }
    };
    rug::Renderer renderer;
    const auto render = [&](const rug::Cloth& cloth, rug::Material material, int x, int y) {
        const auto area = cloth.area();
        renderer.draw(cloth, {0, 0, static_cast<int>(area.x), static_cast<int>(area.y)}, 1, material);
        composite(renderer.shadow(), x, y);
        composite(renderer.fabric(), x, y);
    };
    rug::Cloth fold({780, 510}, {600, 390});
    const std::array bump{rug::Bump{{352, 255}, 44, 24}, rug::Bump{{430, 350}, 42, 22}};
    fold.setGround(bump);
    fold.reset({350, 273}, -0.09f, 9);
    for (int i = 0; i < 65; ++i) fold.step();
    fold.beginGrab(0, {315, 164, 128});
    for (int i = 0; i < 52; ++i) fold.step();
    render(fold, rug::Material::garnet, 30, 24);
    rug::Cloth blue({495, 378}, {390, 253});
    blue.reset({247, 184}, 0.12f, 2);
    render(blue, rug::Material::indigo, 747, 92);
    rug::Cloth neutral({495, 370}, {422, 274});
    neutral.reset({242, 182}, -0.05f, 2);
    render(neutral, rug::Material::oat, 648, 460);

    // Write a top-down, uncompressed 32-bit BMP for visual inspection.
    const std::uint32_t bytes = width * height * 4;
    std::array<unsigned char, 54> header{};
    const auto set = [&header](int at, std::uint32_t n) {
        for (int i = 0; i < 4; ++i) header[at + i] = static_cast<unsigned char>(n >> (i * 8));
    };
    header[0] = 'B';
    header[1] = 'M';
    set(2, static_cast<std::uint32_t>(header.size()) + bytes);
    set(10, static_cast<std::uint32_t>(header.size()));
    set(14, 40);
    set(18, width);
    set(22, static_cast<std::uint32_t>(-height));
    set(26, 1 | (32u << 16));
    set(34, bytes);
    std::ofstream output(path, std::ios::binary);
    output.write(reinterpret_cast<const char*>(header.data()), header.size());
    output.write(reinterpret_cast<const char*>(pixels.data()), bytes);
    require(static_cast<bool>(output), "unable to write preview");
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--benchmark") {
            benchmark();
            return 0;
        }
        checkMaterials();
        if (argc == 3 && std::string_view(argv[1]) == "--preview") writePreview(argv[2]);
        std::cout << "Fabric materials, fringe, shadow softness, DPI and crop checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
