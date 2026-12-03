#pragma once

#include "cloth.hpp"

#include <windows.h>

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
    bool launchQuiet{true};
    bool restorePosition{true};
    bool restoreDimensions{true};
    bool persistIcons{true};
    bool resizeHandles{};
    int textureScale{1};
    bool operator==(const Settings&) const = default;
};

std::uint32_t encode(Settings settings);
Settings decode(std::uint32_t value);
Settings loadSettings();
std::optional<Vec2> loadRugDimensions(std::wstring_view display);
bool removeLegacySettings(LPCWSTR section = L"Software\\UnderTheRug");

} // namespace rug::win
