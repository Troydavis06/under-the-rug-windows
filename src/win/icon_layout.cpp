#include "win/icon_layout.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <unordered_set>

namespace rug::win {
namespace {

constexpr wchar_t key[] = LR"(Software\UnderTheRug)";
constexpr wchar_t dataName[] = L"IconLayoutV1";
constexpr std::uint32_t magic = 0x314c4952;
constexpr std::size_t capacity = 512 * 1024;
constexpr std::size_t maxIcons = 4096;
constexpr std::size_t maxString = 32767;

bool validPosition(Vec2 point) {
    return std::isfinite(point.x) && std::isfinite(point.y) &&
        std::abs(point.x) <= 32768 && std::abs(point.y) <= 32768;
}

} // namespace

std::vector<std::uint32_t> encodeIconLayout(std::span<const IconPose> poses) {
    if (poses.size() > maxIcons) return {};
    std::vector<std::uint32_t> bytes{magic, static_cast<std::uint32_t>(poses.size())};
    const auto addString = [&](std::wstring_view value) {
        bytes.push_back(static_cast<std::uint32_t>(value.size()));
        for (const wchar_t c : value) bytes.push_back(static_cast<std::uint32_t>(c));
    };
    for (const auto& pose : poses) {
        if (pose.identity.empty() || pose.identity.size() > maxString || pose.display.size() > maxString ||
            !validPosition(pose.center) || bytes.size() + pose.identity.size() + pose.display.size() + 4 > capacity) {
            return {};
        }
        addString(pose.identity);
        addString(pose.display);
        bytes.push_back(std::bit_cast<std::uint32_t>(pose.center.x));
        bytes.push_back(std::bit_cast<std::uint32_t>(pose.center.y));
    }
    return bytes;
}

std::optional<IconLayout> decodeIconLayout(std::span<const std::uint32_t> data) {
    if (data.size() < 2 || data.size() > capacity || data[0] != magic || data[1] > maxIcons) {
        return std::nullopt;
    }
    const auto size = data[1];
    std::size_t cursor = 2;
    const auto readString = [&](std::wstring& output) {
        if (cursor == data.size()) return false;
        const auto units = data[cursor++];
        if (units > maxString || units > data.size() - cursor) return false;
        for (std::uint32_t i = 0; i < units; ++i) {
            const auto value = data[cursor++];
            if (value == 0 || value > 65535) return false;
            output.push_back(static_cast<wchar_t>(value));
        }
        return true;
    };
    IconLayout layout;
    layout.reserve(size);
    std::unordered_set<std::wstring_view> ids;
    for (std::uint32_t i = 0; i < size; ++i) {
        IconPose pose;
        if (!readString(pose.identity) || pose.identity.empty() || !readString(pose.display) ||
            data.size() - cursor < 2) return std::nullopt;
        pose.center = {std::bit_cast<float>(data[cursor]), std::bit_cast<float>(data[cursor + 1])};
        cursor += 2;
        if (!validPosition(pose.center)) return std::nullopt;
        layout.push_back(std::move(pose));
        if (!ids.insert(layout.back().identity).second) return std::nullopt;
    }
    if (cursor != data.size()) return std::nullopt;
    return layout;
}

IconLayout loadIconLayout() {
    DWORD size{};
    if (RegGetValueW(HKEY_CURRENT_USER, key, dataName, RRF_RT_REG_BINARY, nullptr, nullptr, &size) !=
        ERROR_SUCCESS || size > capacity * sizeof(std::uint32_t) || size % sizeof(std::uint32_t)) return {};
    std::vector<std::uint32_t> bytes(size / sizeof(std::uint32_t));
    if (RegGetValueW(HKEY_CURRENT_USER, key, dataName, RRF_RT_REG_BINARY, nullptr, bytes.data(), &size) !=
        ERROR_SUCCESS || size % sizeof(std::uint32_t)) return {};
    bytes.resize(size / sizeof(std::uint32_t));
    return decodeIconLayout(bytes).value_or(IconLayout{});
}

bool saveIconLayout(std::span<const IconPose> layout) {
    const auto bytes = encodeIconLayout(layout);
    return !bytes.empty() && RegSetKeyValueW(HKEY_CURRENT_USER, key, dataName, REG_BINARY, bytes.data(),
        static_cast<DWORD>(bytes.size() * sizeof(bytes[0]))) == ERROR_SUCCESS;
}

Vec2 displayPoint(const Monitor& display, POINT screen) {
    const float inverse = 96.0f / static_cast<float>(display.dpi);
    return {static_cast<float>(screen.x - display.work.left) * inverse,
        static_cast<float>(screen.y - display.work.top) * inverse};
}

POINT screenPoint(const Monitor& display, Vec2 local) {
    const float scale = static_cast<float>(display.dpi) / 96.0f;
    return {display.work.left + std::lround(local.x * scale), display.work.top + std::lround(local.y * scale)};
}

Vec2 keepIconReachable(const Monitor& display, Vec2 position) {
    const auto area = displayPoint(display, {display.work.right, display.work.bottom});
    const Vec2 margin{std::min(area.x * 0.5f, 18.0f), std::min(area.y * 0.5f, 18.0f)};
    return {std::clamp(position.x, margin.x, area.x - margin.x),
        std::clamp(position.y, margin.y, area.y - margin.y)};
}

void raiseIcons(IconLayout& layout, std::span<const std::wstring> identities) {
    std::stable_partition(layout.begin(), layout.end(), [&](const IconPose& pose) {
        return std::ranges::find(identities, pose.identity) == identities.end();
    });
}

} // namespace rug::win
