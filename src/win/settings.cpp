#include "win/settings.hpp"

#include <windows.h>

namespace rug::win {
namespace {

constexpr wchar_t key[] = L"Software\\UnderTheRug";
constexpr wchar_t valueName[] = L"Settings";
constexpr std::uint32_t version = 1u << 24;

} // namespace

std::uint32_t encode(Settings s) {
    return version | static_cast<std::uint32_t>(s.size) |
        (static_cast<std::uint32_t>(s.texture) << 2) |
        (s.icons ? 1u << 4 : 0) | (s.allDisplays ? 1u << 5 : 0) |
        (s.visible ? 1u << 6 : 0) | (s.shadows ? 1u << 7 : 0) |
        (s.customIcons ? 1u << 8 : 0);
}

Settings decode(std::uint32_t value) {
    if ((value & 0xfffffe00u) != version) return {};
    Settings result;
    const int size = static_cast<int>(value & 3u);
    const int texture = static_cast<int>((value >> 2) & 3u);
    if (size < 3) result.size = size;
    if (texture < 3) result.texture = texture;
    result.icons = (value & (1u << 4)) != 0;
    result.allDisplays = (value & (1u << 5)) != 0;
    result.visible = (value & (1u << 6)) != 0;
    result.shadows = (value & (1u << 7)) != 0;
    result.customIcons = (value & (1u << 8)) != 0;
    return result;
}

Settings loadSettings() {
    DWORD value{}, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, key, valueName, RRF_RT_REG_DWORD, nullptr, &value, &size) ==
        ERROR_SUCCESS) return decode(value);
    return {};
}

bool saveSettings(Settings settings) {
    const DWORD value = encode(settings);
    return RegSetKeyValueW(HKEY_CURRENT_USER, key, valueName, REG_DWORD, &value, sizeof(value)) ==
        ERROR_SUCCESS;
}

} // namespace rug::win
