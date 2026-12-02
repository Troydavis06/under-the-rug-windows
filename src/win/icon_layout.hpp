#pragma once

#include "win/desktop.hpp"

#include <string_view>

namespace rug::win {

struct IconPose {
    std::wstring identity, display;
    Vec2 center;
    bool operator==(const IconPose&) const = default;
};

// The vector runs from back to front. Moving an item has no Shell side effects.
using IconLayout = std::vector<IconPose>;

std::vector<std::uint32_t> encodeIconLayout(std::span<const IconPose> poses);
std::optional<IconLayout> decodeIconLayout(std::span<const std::uint32_t> data);
IconLayout loadIconLayout(HKEY root = HKEY_CURRENT_USER, LPCWSTR key = L"Software\\UnderTheRug");
bool saveIconLayout(std::span<const IconPose> layout, HKEY root = HKEY_CURRENT_USER,
    LPCWSTR key = L"Software\\UnderTheRug");

Vec2 displayPoint(const Monitor& display, POINT screen);
POINT screenPoint(const Monitor& display, Vec2 local);
Vec2 keepIconReachable(const Monitor& display, Vec2 position);
void raiseIcons(IconLayout& layout, std::span<const std::wstring> identities);

} // namespace rug::win
