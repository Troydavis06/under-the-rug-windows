#include "win/overlay.hpp"
#include "render.hpp"

#include <windowsx.h>

#include <algorithm>
#include <array>

namespace {

class Scene final : public rug::win::OverlayEvents {
public:
    explicit Scene(rug::win::Monitor monitor)
        : work_(monitor.work), scale_(static_cast<float>(monitor.dpi) / 96.0f),
          area_{static_cast<float>(work_.right - work_.left) / scale_,
              static_cast<float>(work_.bottom - work_.top) / scale_},
          cloth_(area_, clothSize(area_)) {}

    bool start(HINSTANCE instance) {
        if (!layer_.create(instance, false, this) || !draw()) return false;
        tick(layer_.handle());
        return SetTimer(layer_.handle(), 1, 16, nullptr) != 0;
    }

    LRESULT message(HWND hwnd, UINT id, WPARAM wparam, LPARAM lparam) override {
        switch (id) {
        case WM_RBUTTONUP:
        case WM_CLOSE:
            PostQuitMessage(0);
            return 0;
        case WM_TIMER:
            tick(hwnd);
            return 0;
        case WM_LBUTTONDOWN: {
            POINT mouse{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            if (!ClientToScreen(hwnd, &mouse)) return 0;
            const auto at = local(mouse);
            const auto hit = rug::pick(cloth_, at);
            if (!hit) return 0;
            grabHeight_ = std::max(94.0f, hit->height + 48.0f);
            grabOffset_ = rug::project(cloth_.particles()[hit->particle].position) - at;
            cloth_.beginGrab(hit->particle, rug::unproject(at + grabOffset_, grabHeight_));
            SetCapture(hwnd);
            quietFrames_ = 0;
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_CANCELMODE:
        case WM_CAPTURECHANGED:
            endGrab(hwnd);
            return 0;
        default:
            return DefWindowProcW(hwnd, id, wparam, lparam);
        }
    }

private:
    static rug::Vec2 clothSize(rug::Vec2 area) {
        const float width = std::min({area.x * 0.53f, area.y * 1.06f, 780.0f});
        return {width, width * 0.65f};
    }

    rug::Vec2 local(POINT at) const {
        return {static_cast<float>(at.x - work_.left) / scale_,
            static_cast<float>(at.y - work_.top) / scale_};
    }

    void endGrab(HWND hwnd) {
        if (!cloth_.grabbed()) return;
        cloth_.release();
        if (GetCapture() == hwnd) ReleaseCapture();
    }

    void tick(HWND hwnd) {
        if (cloth_.grabbed()) {
            POINT cursor{};
            if (!(GetAsyncKeyState(VK_LBUTTON) & 0x8000) || !GetCursorPos(&cursor)) endGrab(hwnd);
            else cloth_.moveGrab(rug::unproject(local(cursor) + grabOffset_, grabHeight_));
        }
        if (quietFrames_ < 40) {
            cloth_.step();
            quietFrames_ = cloth_.grabbed() || cloth_.speed() >= 2.0f ? 0 : quietFrames_ + 1;
            if (!draw()) {
                PostQuitMessage(1);
                return;
            }
        }
        if (++anchorTicks_ >= 15 || !IsWindowVisible(hwnd)) {
            anchorTicks_ = 0;
            const std::array windows{hwnd};
            if (const auto anchor = rug::win::desktopAnchor(); !rug::win::placeAbove(anchor, windows)) {
                layer_.hide();
            }
        }
    }

    bool draw() {
        renderer_.draw(cloth_, {0, 0, work_.right - work_.left, work_.bottom - work_.top}, scale_);
        const auto& image = renderer_.fabric();
        const auto b = image.bounds;
        return !b.empty() && layer_.present({work_.left + b.left, work_.top + b.top,
            work_.left + b.right, work_.top + b.bottom}, image.pixels);
    }

    RECT work_;
    float scale_;
    rug::Vec2 area_;
    rug::Cloth cloth_;
    rug::Renderer renderer_;
    rug::Vec2 grabOffset_;
    float grabHeight_{};
    int quietFrames_{}, anchorTicks_{};
    rug::win::LayeredWindow layer_;
};

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    const auto displays = rug::win::monitors();
    if (displays.empty()) return 1;
    const auto primary = std::ranges::find(displays, true, &rug::win::Monitor::primary);
    Scene scene(primary == displays.end() ? displays.front() : *primary);
    if (!scene.start(instance)) return 1;
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}
