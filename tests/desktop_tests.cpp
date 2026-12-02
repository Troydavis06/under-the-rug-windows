#include "win/desktop.hpp"
#include "win/settings.hpp"

#include <objbase.h>

#include <array>
#include <iostream>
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
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;
        const auto scan = scanDesktopIcons(host);
        CoUninitialize();
        if (!scan || scan->anchor != host) {
            std::cerr << "Could not query the Explorer desktop view\n";
            return 1;
        }
        std::cout << "Read Explorer icon geometry for " << scan->icons.size() << " desktop items\n";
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
    std::cout << "Mixed-DPI mapping, work-area filtering, cluster placement and settings passed\n";
}
