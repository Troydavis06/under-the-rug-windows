#pragma once

#include "cloth.hpp"

namespace rug {

enum class Material { garnet, indigo, oat };

class FabricTexture {
public:
    explicit FabricTexture(Material material, float patternScale = 1.0f);
    std::uint32_t sample(Vec2 uv) const;

private:
    static constexpr int width = 768;
    static constexpr int height = 500;
    std::vector<std::uint32_t> texels_;
};

const FabricTexture& texture(Material material, int patternScale = 1);

} // namespace rug
