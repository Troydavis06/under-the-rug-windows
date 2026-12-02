#pragma once

#include "cloth.hpp"

#include <cstdint>
#include <optional>
#include <string_view>

namespace rug::win {

struct Settings {
    int size{1};
    int texture{0};
    bool icons{true};
    bool allDisplays{true};
    bool visible{true};
    bool shadows{true};
    bool customIcons{};
    bool lockAspect{true};
    bool operator==(const Settings&) const = default;
};

std::uint32_t encode(Settings settings);
Settings decode(std::uint32_t value);
Settings loadSettings();
bool saveSettings(Settings settings);
std::optional<Vec2> loadRugDimensions(std::wstring_view display);
bool saveRugDimensions(std::wstring_view display, Vec2 dimensions);

} // namespace rug::win
