#include "win/overlay.hpp"

#include <array>
#include <iostream>
#include <string_view>
#include <vector>

namespace {

struct TestWindow {
    HWND handle{};
    ~TestWindow() { if (handle) DestroyWindow(handle); }
};

} // namespace

int main(int argc, char** argv) {
    using rug::win::LayeredWindow;
    const auto displays = rug::win::monitors();
    const bool useShell = argc > 1 && std::string_view(argv[1]) == "--shell";
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    const TestWindow fixture{useShell ? nullptr : CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        L"STATIC", L"Test desktop", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr)};
    const HWND anchor = useShell ? rug::win::desktopAnchor() : fixture.handle;
    if (displays.empty() || (useShell && !anchor)) {
        std::cout << "Required display or Explorer desktop unavailable\n";
        return 77;
    }
    if (!anchor) {
        std::cerr << "Could not create the test desktop window: " << GetLastError() << '\n';
        return 1;
    }
    LayeredWindow fabric;
    LayeredWindow shadow;
    if (!fabric.create(instance, false) || !shadow.create(instance, true)) {
        std::cerr << "Layer creation failed: " << GetLastError() << '\n';
        return 1;
    }
    const RECT bounds{displays.front().work.left, displays.front().work.top,
        displays.front().work.left + 16, displays.front().work.top + 8};
    const std::vector<std::uint32_t> pixels(16 * 8);
    if (fabric.present(bounds, std::span{pixels}.first(1)) ||
        !fabric.present(bounds, pixels) || !shadow.present(bounds, pixels)) {
        std::cerr << "Unexpected layered bitmap result: " << GetLastError() << '\n';
        return 1;
    }
    const std::array windows{fabric.handle(), shadow.handle()};
    if (!rug::win::placeAbove(anchor, windows) || !rug::win::placeAbove(anchor, windows) ||
        GetWindow(anchor, GW_HWNDPREV) != shadow.handle() ||
        GetWindow(shadow.handle(), GW_HWNDPREV) != fabric.handle()) {
        std::cerr << "Layers failed to stay directly above the desktop\n";
        return 1;
    }
    RECT actual{};
    const auto fabricStyle = GetWindowLongPtrW(fabric.handle(), GWL_EXSTYLE);
    const auto shadowStyle = GetWindowLongPtrW(shadow.handle(), GWL_EXSTYLE);
    if (!GetWindowRect(fabric.handle(), &actual) || !EqualRect(&bounds, &actual) ||
        (fabricStyle & (WS_EX_TOPMOST | WS_EX_TRANSPARENT)) || !(fabricStyle & WS_EX_NOACTIVATE) ||
        !(shadowStyle & WS_EX_TRANSPARENT) ||
        SendMessageW(fabric.handle(), WM_MOUSEACTIVATE, 0, 0) != MA_NOACTIVATE) {
        std::cerr << "Unexpected overlay geometry or input styles\n";
        return 1;
    }
    fabric.hide();
    shadow.hide();
    if (IsWindowVisible(fabric.handle()) || IsWindowVisible(shadow.handle())) return 1;
    std::cout << "Overlay creation, submission, hit-test styles, Z-order and hide passed\n";
}
