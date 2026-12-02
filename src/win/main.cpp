#include "win/overlay.hpp"

#include <array>
#include <vector>

namespace {

class Preview final : public rug::win::OverlayEvents {
public:
    LRESULT message(HWND hwnd, UINT id, WPARAM wparam, LPARAM lparam) override {
        if (id == WM_RBUTTONUP || id == WM_CLOSE) {
            PostQuitMessage(0);
            return 0;
        }
        if (id == WM_TIMER) {
            const std::array windows{hwnd};
            if (const auto anchor = rug::win::desktopAnchor(); !rug::win::placeAbove(anchor, windows)) {
                layer.hide();
            }
            return 0;
        }
        return DefWindowProcW(hwnd, id, wparam, lparam);
    }

    rug::win::LayeredWindow layer;
};

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    Preview preview;
    const auto monitors = rug::win::monitors();
    if (monitors.empty() || !preview.layer.create(instance, false, &preview)) return 1;
    const auto work = monitors.front().work;
    constexpr int width = 300;
    constexpr int height = 200;
    const LONG x = work.left + (work.right - work.left - width) / 2;
    const LONG y = work.top + (work.bottom - work.top - height) / 2;
    std::vector<std::uint32_t> pixels(width * height, 0xff6b4140);
    if (!preview.layer.present({x, y, x + width, y + height}, pixels)) return 1;
    const HWND window = preview.layer.handle();
    SendMessageW(window, WM_TIMER, 0, 0);
    if (!SetTimer(window, 1, 500, nullptr)) return 1;
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}
