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

bool checkResourceLifetime(HINSTANCE instance, RECT work) {
    const auto process = GetCurrentProcess();
    const auto before = GetGuiResources(process, GR_GDIOBJECTS);
    for (int run = 0; run < 50; ++run) {
        rug::win::LayeredWindow layer;
        if (!layer.create(instance, (run % 2) == 0)) return false;
        for (int size : {8, 65, 130, 12}) {
            const RECT bounds{work.left, work.top, work.left + size, work.top + size};
            const std::vector<std::uint32_t> pixels(static_cast<std::size_t>(size) * size);
            if (!layer.present(bounds, pixels)) return false;
        }
    }
    return GetGuiResources(process, GR_GDIOBJECTS) <= before + 1;
}

} // namespace

int main(int argc, char** argv) {
    using rug::win::LayeredWindow;
    const auto displays = rug::win::monitors();
    const bool useShell = argc > 1 && std::string_view(argv[1]) == "--shell";
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    const TestWindow fixture{useShell ? nullptr : CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        L"STATIC", L"Test desktop", WS_POPUP | WS_VISIBLE | SS_NOTIFY,
        0, 0, 1, 1, nullptr, nullptr, instance, nullptr)};
    const HWND anchor = useShell ? rug::win::desktopAnchor() : fixture.handle;
    if (displays.empty() || (useShell && !anchor)) {
        std::cout << "Required display or Explorer desktop unavailable\n";
        return 77;
    }
    if (!anchor) {
        std::cerr << "Could not create the test desktop window: " << GetLastError() << '\n';
        return 1;
    }
    if (!useShell && !checkResourceLifetime(instance, displays.front().work)) {
        std::cerr << "GDI objects leaked or failed during bitmap replacement\n";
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
        !rug::win::orderedAbove(anchor, windows)) {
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
    if (!useShell) {
        SetWindowPos(anchor, HWND_TOP, bounds.left, bounds.top, 16, 8, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        std::vector<std::uint32_t> opaqueShadow(pixels.size(), 0xc0000000);
        auto partialFabric = pixels;
        partialFabric[5 * 16 + 5] = 0xffb09877;
        if (!fabric.present(bounds, partialFabric) || !shadow.present(bounds, opaqueShadow) ||
            !rug::win::placeAbove(anchor, windows)) return 1;
        constexpr UINT order = SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOMOVE;
        LayeredWindow receiver;
        const std::vector<std::uint32_t> opaqueReceiver(pixels.size(), 0xff282e33);
        if (!receiver.create(instance, false) || !receiver.present(bounds, opaqueReceiver)) return 1;
        // Isolate the two actual hit tests from unrelated always-on-top apps.
        for (HWND window : {receiver.handle(), shadow.handle(), fabric.handle()}) {
            if (!SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, order | SWP_SHOWWINDOW)) return 1;
        }
        const HWND visible = WindowFromPoint({bounds.left + 5, bounds.top + 5});
        const HWND transparent = WindowFromPoint({bounds.left + 6, bounds.top + 5});
        if (visible != fabric.handle() || transparent != receiver.handle()) {
            std::cerr << "Layered alpha or the shadow failed the native pointer hit test. "
                << "opaque=" << visible << " clear=" << transparent << " fabric=" << fabric.handle()
                << " shadow=" << shadow.handle() << " receiver=" << receiver.handle() << '\n';
            return 1;
        }
        receiver.hide();
        for (HWND window : {shadow.handle(), fabric.handle()}) {
            if (!SetWindowPos(window, HWND_NOTOPMOST, 0, 0, 0, 0, order)) return 1;
        }
        const TestWindow foreground{CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            L"STATIC", L"Test application", WS_POPUP | SS_NOTIFY, bounds.left, bounds.top,
            16, 8, nullptr, nullptr, instance, nullptr)};
        if (!foreground.handle || !SetWindowPos(foreground.handle, HWND_TOP, 0, 0, 0, 0,
            SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOMOVE | SWP_SHOWWINDOW) ||
            !rug::win::placeAbove(anchor, windows)) return 1;
        HWND above = GetWindow(fabric.handle(), GW_HWNDPREV);
        while (above && above != foreground.handle) above = GetWindow(above, GW_HWNDPREV);
        if (!above) {
            std::cerr << "Overlay occluded an ordinary application window\n";
            return 1;
        }
    }
    std::cout << "Overlay submission, alpha hit-through, app Z-order, hide and GDI cleanup passed\n";
}
