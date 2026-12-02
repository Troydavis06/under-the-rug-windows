#pragma once

#include <cstdint>

namespace rug::win {

struct Settings {
    int size{1};
    int texture{0};
    bool icons{true};
    bool allDisplays{true};
    bool visible{true};
    bool shadows{true};
    bool customIcons{};
    bool operator==(const Settings&) const = default;
};

std::uint32_t encode(Settings settings);
Settings decode(std::uint32_t value);
Settings loadSettings();
bool saveSettings(Settings settings);

} // namespace rug::win
