#include "material.hpp"

#include <algorithm>
#include <cmath>

namespace rug {
namespace {

using Rgb = std::uint32_t;
constexpr float aspect = 1.54f;
constexpr float hem = 0.025f;

float repeat(float n) { return n - std::floor(n); }

float diamond(Vec2 p, Vec2 center, Vec2 half) {
    const float x = std::abs(p.x - center.x) / half.x;
    const float y = std::abs(p.y - center.y) / half.y;
    return (std::floor(x * 10.0f) + std::floor(y * 10.0f)) * 0.1f;
}

float border(Vec2 uv) {
    return std::min({uv.y, 1.0f - uv.y, (uv.x - hem) * aspect, (1.0f - hem - uv.x) * aspect});
}

float aroundEdge(Vec2 uv, float edge) {
    return std::abs(edge - std::min(uv.y, 1.0f - uv.y)) < 0.0001f ? uv.x * aspect : uv.y;
}

Rgb garnet(Vec2 uv, float edge) {
    constexpr Rgb espresso = 0x3b2825, ink = 0x382624, ivory = 0xdcc794;
    constexpr Rgb clay = 0xae5444, wine = 0x793b35, ochre = 0xd49758, green = 0x556557;
    if (edge < 0.009f) return espresso;
    if (edge < 0.018f) return ochre;
    if (edge < 0.027f) return wine;
    if (edge < 0.079f) {
        const float run = aroundEdge(uv, edge);
        const float shape = std::abs(repeat(run * 19.0f) - 0.5f) +
            std::abs((edge - 0.053f) / 0.058f);
        if (shape < 0.18f) return wine;
        if (shape < 0.46f) return ivory;
        if (shape < 0.55f) return ochre;
        return ink;
    }
    if (edge < 0.084f) return ochre;
    if (edge < 0.093f) return wine;
    if (edge < 0.100f) return ivory;
    const auto centerX = 0.29f + std::clamp(std::round((uv.x - 0.29f) / 0.21f), 0.0f, 2.0f) * 0.21f;
    const Vec2 center{centerX, 0.5f};
    const float medallion = diamond(uv, center, {0.100f, 0.295f});
    if (medallion < 0.17f) return ochre;
    if (medallion < 0.30f) return wine;
    if (medallion < 0.49f) return ivory;
    if (medallion < 0.61f) return ink;
    if (medallion < 0.79f) return green;
    if (medallion < 0.91f) return ochre;
    if (medallion < 1.03f) return ink;
    if (medallion < 1.11f) return ivory;
    const Vec2 mini{0.16f + std::round((uv.x - 0.16f) / 0.114f) * 0.114f,
        uv.y < 0.5f ? 0.207f : 0.793f};
    const float accent = diamond(uv, mini, {0.027f, 0.045f});
    if (accent < 0.32f) return ochre;
    if (accent < 0.60f) return wine;
    if (accent < 0.88f) return ivory;
    return clay;
}

Rgb indigo(Vec2 uv, float edge) {
    constexpr Rgb night = 0x202e3c, denim = 0x304b62, river = 0x436e77;
    constexpr Rgb sage = 0x829a91, flax = 0xbcb09b, rust = 0xae7858;
    if (edge < 0.008f) return night;
    if (edge < 0.015f) return sage;
    if (edge < 0.029f) return river;
    if (edge < 0.034f || (edge > 0.071f && edge < 0.077f)) return flax;
    if (edge < 0.071f) {
        const float dash = repeat(aroundEdge(uv, edge) * 25.0f);
        return std::abs(dash - 0.5f) + std::abs(edge - 0.052f) * 16.0f < 0.42f ? flax : night;
    }
    if (edge < 0.088f) return night;
    const float tier = std::floor((uv.y - 0.105f) * 5.0f);
    const Vec2 tile{repeat(uv.x * 7.5f + tier * 0.5f), repeat((uv.y - 0.105f) * 5.0f)};
    const float d = diamond(tile, {0.5f, 0.5f}, {0.48f, 0.48f});
    if (d < 0.19f) return rust;
    if (d < 0.40f) return denim;
    if (d < 0.48f) return flax;
    if (d < 0.66f) return river;
    if (d < 0.75f) return sage;
    if (d < 0.88f) return denim;
    if (d < 0.96f) return river;
    return night;
}

Rgb oat(Vec2 uv, float edge) {
    constexpr Rgb wheat = 0xb8a17e, oatmeal = 0xd2c1a0, mushroom = 0x8c785e;
    constexpr Rgb buckwheat = 0x9d8566, smoke = 0x6a6257, flax = 0xdfd0ae;
    if (edge < 0.009f) return mushroom;
    if (edge < 0.017f) return flax;
    if (edge < 0.047f) return std::abs(repeat(aroundEdge(uv, edge) * 47) - 0.5f) < 0.19f
        ? buckwheat : smoke;
    if (edge < 0.056f) return flax;
    if (edge < 0.064f) return mushroom;
    const float column = uv.x * 21.0f;
    const float offset = repeat(column) - 0.5f;
    const float slope = static_cast<int>(column) % 2 == 0 ? offset : -offset;
    const float chevron = repeat(uv.y * 52.0f + slope * 0.90f);
    if (chevron < 0.16f) return mushroom;
    if (chevron < 0.29f) return buckwheat;
    if (chevron < 0.67f) return oatmeal;
    if (chevron < 0.79f) return flax;
    return wheat;
}

std::uint32_t noise(std::uint32_t x, std::uint32_t y) {
    std::uint32_t h = (x + 0x9e3779b9u) ^ (y * 0x85ebca6bu);
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    return h ^ (h >> 16);
}

std::uint32_t weave(Rgb base, int x, int y) {
    constexpr int yarn[]{3, 7, 3, -2, -5, -3};
    const int nap = static_cast<int>(noise(x, y) % 13u) - 6;
    const int coarse = static_cast<int>(noise(x / 9, y / 5) % 13u) - 7;
    const int warp = yarn[(x + (y / 3) % 2 * 3) % 6];
    const int weft = yarn[(y + (x / 3) % 2 * 3) % 6];
    const int light = nap + coarse + (warp * 2 + weft) / 2;
    const auto channel = [base, light](int shift) {
        const int v = static_cast<int>(base >> shift & 255u);
        return static_cast<std::uint32_t>(std::clamp(v + light, 0, 255)) << shift;
    };
    return 0xff000000u | channel(16) | channel(8) | channel(0);
}

} // namespace

FabricTexture::FabricTexture(Material material, float patternScale) : texels_(width * height) {
    const auto pattern = material == Material::garnet ? garnet :
        (material == Material::indigo ? indigo : oat);
    for (int y = 0; y < height; ++y) {
        const int tassel = y / 5;
        const float fringeLength = 0.013f + static_cast<float>(noise(tassel, 97) % 20) * 0.00066f;
        for (int x = 0; x < width; ++x) {
            const Vec2 uv{(static_cast<float>(x) + 0.5f) / width,
                (static_cast<float>(y) + 0.5f) / height};
            const float edge = border(uv);
            const auto index = static_cast<std::size_t>(y) * width + x;
            const float end = std::min(uv.x, 1.0f - uv.x);
            if (end < hem) {
                const int strand = (y + static_cast<int>((hem - end) * 78.0f)) % 5;
                if (hem - end < fringeLength && strand != 0 && uv.y > 0.01f && uv.y < 0.99f) {
                    texels_[index] = weave(strand < 3 ? 0xb8a27c : 0xd8c4a0, x, y);
                }
            } else {
                const auto coordinate = [&](float original) {
                    const float scaled = (original - 0.5f) * patternScale + 0.5f;
                    return 0.10f + 0.80f * repeat((scaled - 0.10f) / 0.80f);
                };
                const auto patternUV = patternScale != 1.0f && edge > 0.11f ?
                    Vec2{coordinate(uv.x), coordinate(uv.y)} : uv;
                texels_[index] = weave(pattern(patternUV, edge), x, y);
            }
        }
    }
}

std::uint32_t FabricTexture::sample(Vec2 uv) const {
    const int x = std::clamp(static_cast<int>(uv.x * width), 0, width - 1);
    const int y = std::clamp(static_cast<int>(uv.y * height), 0, height - 1);
    return texels_[static_cast<std::size_t>(y) * width + x];
}

namespace {

template <Material material>
const FabricTexture& textureAt(int scale) {
    switch (scale) {
    case 0: {
        static const FabricTexture fine(material, 1.5f);
        return fine;
    }
    case 2: {
        static const FabricTexture broad(material, 0.72f);
        return broad;
    }
    default: {
        static const FabricTexture original(material);
        return original;
    }
    }
}

} // namespace

const FabricTexture& texture(Material material, int patternScale) {
    switch (material) {
    case Material::indigo: return textureAt<Material::indigo>(patternScale);
    case Material::oat: return textureAt<Material::oat>(patternScale);
    default: return textureAt<Material::garnet>(patternScale);
    }
}

} // namespace rug
