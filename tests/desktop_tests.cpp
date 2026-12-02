#include "win/desktop.hpp"
#include "win/icon_layout.hpp"
#include "win/settings.hpp"

#include <commctrl.h>
#include <objbase.h>
#include <shobjidl.h>

#include <algorithm>
#include <array>
#include <iostream>
#include <limits>
#include <string_view>

int main(int argc, char** argv) {
    using namespace rug;
    using namespace rug::win;
    if (argc > 1 && std::string_view(argv[1]) == "--shell") {
        const HWND host = desktopAnchor();
        if (!host) {
            std::cout << "Explorer desktop unavailable\n";
            return 77;
        }
        if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
        IconScanFailure failure;
        const auto scan = scanDesktopIcons(host, &failure, true);
        if (const auto flags = nativeIconFlags()) {
            std::cout << "Explorer auto-arrange=" << !!(*flags & FWF_AUTOARRANGE)
                << " snap-to-grid=" << !!(*flags & FWF_SNAPTOGRID) << '\n';
        }
        CoUninitialize();
        if (!scan || scan->anchor != host) {
            std::cerr << "Could not query Explorer: " << failure.operation << " (0x" <<
                std::hex << static_cast<unsigned long>(failure.error) << ")\n";
            return 1;
        }
        std::size_t placed{};
        for (const auto& display : monitors()) placed += monitorBumps(display, scan->icons).size();
        if (!scan->icons.empty() && placed == 0) {
            std::cerr << "Desktop item positions fell outside every display work area\n";
            return 1;
        }
        if (!scan->icons.empty() && std::ranges::none_of(scan->icons, [](const Icon& i) {
            return !i.identity.empty();
        })) return 1;
        std::cout << "Read Explorer icon geometry for " << scan->icons.size()
            << " desktop items, " << placed << " inside display work areas\n";
        return 0;
    }

    const Monitor left{nullptr, {-1920, -100, 0, 920}, 144, false};
    const Monitor right{nullptr, {0, 0, 2560, 1360}, 96, true};
    const std::array icons{Icon{{-1770, 50}, 48}, Icon{{30, 50}, 32}, Icon{{0, 1360}, 32}};
    const auto leftBumps = monitorBumps(left, icons);
    const auto rightBumps = monitorBumps(right, icons);
    if (leftBumps.size() != 1 || rightBumps.size() != 1 ||
        leftBumps.front().center != Vec2{100, 100} || rightBumps.front().center != Vec2{30, 50} ||
        leftBumps.front().radius != rightBumps.front().radius) {
        std::cerr << "Mixed-DPI icon coordinate conversion failed\n";
        return 1;
    }
    const std::array stack{Icon{{30, 50}, 32, {}, 3}};
    const auto stacked = monitorBumps(right, stack);
    if (stacked.size() != 1 || stacked.front().height <= rightBumps.front().height) return 1;
    const std::array leftCluster{Bump{{26, 81}, 29, 19}, Bump{{23, 150}, 29, 19},
        Bump{{101, 96}, 29, 19}};
    const auto place = rugPlacement({1000, 700}, {460, 300}, leftCluster);
    if (place.x < 230 || place.x > 248 || place.y < 150 || place.y > 230 ||
        rugPlacement({1000, 700}, {460, 300}, {}) != Vec2{500, 350}) {
        std::cerr << "Initial rug placement missed the icon cluster\n";
        return 1;
    }
    for (int size = 0; size < 3; ++size) {
        for (int texture = 0; texture < 3; ++texture) {
            const Settings s{size, texture, false, false, true, false};
            if (decode(encode(s)) != s) return 1;
        }
    }
    if (decode(0xffffffffu) != Settings{} || decode(encode(Settings{})) != Settings{}) return 1;

    IconLayout stored{{L"shell item one", L"display A", {33.25f, 117.5f}},
        {L"shell item two", L"display A", {33.25f, 117.5f}},
        {L"shell item three", L"display B", {50, 75}}};
    const std::array selected{std::wstring(L"shell item one")};
    raiseIcons(stored, selected);
    const auto encoded = encodeIconLayout(stored);
    if (stored.back().identity != selected.front() ||
        decodeIconLayout(encoded) != std::optional{stored} ||
        decodeIconLayout(std::span{encoded}.first(encoded.size() - 1))) return 1;
    stored.back().center.x = std::numeric_limits<float>::infinity();
    if (!encodeIconLayout(stored).empty()) return 1;
    const auto physical = screenPoint(left, {100, 100});
    if (physical.x != -1770 || physical.y != 50 || displayPoint(left, physical) != Vec2{100, 100} ||
        keepIconReachable(left, {-500, -500}) != Vec2{18, 18}) return 1;

    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES};
    if (!InitCommonControlsEx(&controls)) return 1;
    const HWND list = CreateWindowExW(0, WC_LISTVIEWW, nullptr, WS_POPUP | LVS_ICON,
        0, 0, 400, 300, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!list) return 1;
    for (int i = 0; i < 2; ++i) {
        LVITEMW entry{};
        entry.mask = LVIF_TEXT;
        entry.iItem = i;
        wchar_t label[] = L"Disposable test icon";
        entry.pszText = label;
        ListView_InsertItem(list, &entry);
    }
    ListView_SetItemPosition(list, 0, 71, 89);
    ListView_SetItemPosition32(list, 1, 71, 89);
    POINT first{}, second{};
    const bool overlaps = ListView_GetItemPosition(list, 0, &first) &&
        ListView_GetItemPosition(list, 1, &second) &&
        first.x == 71 && first.y == 89 && second.x == first.x && second.y == first.y;
    DestroyWindow(list);
    if (!overlaps) {
        std::cerr << "Standalone ListView did not retain the overlapping coordinates\n";
        return 1;
    }
    std::cout << "Standalone ListView accepts overlap with layout policies off. "
        "Mixed-DPI geometry, explicit stacking and persistence codec passed\n";
}
