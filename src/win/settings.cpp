#include "win/settings.hpp"

#include <windows.h>

#include <cmath>
#include <array>
#include <memory>
#include <string>
#include <vector>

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
        (s.customIcons ? 1u << 8 : 0) | (!s.lockAspect ? 1u << 9 : 0) |
        (!s.launchQuiet ? 1u << 10 : 0) | (!s.restorePosition ? 1u << 11 : 0) |
        (!s.restoreDimensions ? 1u << 12 : 0) | (!s.persistIcons ? 1u << 13 : 0) |
        (s.resizeHandles ? 1u << 14 : 0) |
        (static_cast<std::uint32_t>((s.textureScale + 2) % 3) << 15);
}

Settings decode(std::uint32_t value) {
    if ((value & 0xfffe0000u) != version) return {};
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
    result.lockAspect = (value & (1u << 9)) == 0;
    result.launchQuiet = (value & (1u << 10)) == 0;
    result.restorePosition = (value & (1u << 11)) == 0;
    result.restoreDimensions = (value & (1u << 12)) == 0;
    result.persistIcons = (value & (1u << 13)) == 0;
    result.resizeHandles = (value & (1u << 14)) != 0;
    result.textureScale = (static_cast<int>((value >> 15) & 3u) + 1) % 3;
    return result;
}

Settings loadSettings() {
    DWORD value{}, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, key, valueName, RRF_RT_REG_DWORD, nullptr, &value, &size) ==
        ERROR_SUCCESS) return decode(value);
    return {};
}

std::optional<Vec2> loadRugDimensions(std::wstring_view display) {
    const std::wstring name = L"RugDimensionsV1 " + std::wstring(display);
    Vec2 dimensions{};
    DWORD bytes = sizeof(dimensions);
    if (RegGetValueW(HKEY_CURRENT_USER, key, name.c_str(), RRF_RT_REG_BINARY, nullptr, &dimensions, &bytes) !=
        ERROR_SUCCESS || bytes != sizeof(dimensions) || !std::isfinite(dimensions.x) ||
        !std::isfinite(dimensions.y) || dimensions.x <= 0 || dimensions.y <= 0) return std::nullopt;
    return dimensions;
}

bool removeLegacySettings(LPCWSTR section) {
    HKEY handle{};
    const auto open = RegOpenKeyExW(HKEY_CURRENT_USER, section, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &handle);
    if (open == ERROR_FILE_NOT_FOUND) return true;
    if (open != ERROR_SUCCESS) return false;
    const std::unique_ptr<std::remove_pointer_t<HKEY>, decltype(&RegCloseKey)> owned(handle, RegCloseKey);
    std::vector<std::wstring> names{valueName, L"IconLayoutV1"};
    for (DWORD index = 0; index < 2048; ++index) {
        std::array<wchar_t, 1100> name{};
        DWORD length = static_cast<DWORD>(name.size()), type{};
        const auto result = RegEnumValueW(handle, index, name.data(), &length, nullptr, &type, nullptr, nullptr);
        if (result == ERROR_NO_MORE_ITEMS) break;
        if (result != ERROR_SUCCESS || type != REG_BINARY) continue;
        const std::wstring_view value(name.data(), length);
        if (value.starts_with(L"RugDimensionsV1 ")) names.emplace_back(value);
    }
    bool ok = true;
    for (const auto& name : names) {
        const auto result = RegDeleteValueW(handle, name.c_str());
        if (result != ERROR_SUCCESS && result != ERROR_FILE_NOT_FOUND) ok = false;
    }
    return ok;
}

} // namespace rug::win
