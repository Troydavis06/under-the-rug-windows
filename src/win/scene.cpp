#include "win/scene.hpp"

#include <windowsx.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace rug::win {
namespace {

Vec2 clothSize(Vec2 area, int size) {
    constexpr std::array fractions{0.35f, 0.55f, 0.73f};
    constexpr std::array limits{580.0f, 850.0f, 1060.0f};
    const float width = std::min({area.x * fractions[size], area.y * fractions[size] / 0.65f,
        limits[size]});
    return {width, width * 0.65f};
}

} // namespace

Scene::Scene(Monitor monitor, Settings settings, HWND controller)
    : monitor_(monitor), controller_(controller), scale_(static_cast<float>(monitor.dpi) / 96.0f),
      area_{static_cast<float>(monitor.work.right - monitor.work.left) / scale_,
          static_cast<float>(monitor.work.bottom - monitor.work.top) / scale_},
      size_(clothSize(area_, settings.size)), cloth_(area_, size_),
      material_(static_cast<Material>(settings.texture)), shadows_(settings.shadows) {}

Scene::~Scene() { endGrab(); }

bool Scene::start(HINSTANCE instance) {
    return layer_.create(instance, false, this) && shadowLayer_.create(instance, true) && draw();
}

void Scene::setIcons(std::span<const Icon> icons) {
    auto bumps = monitorBumps(monitor_, icons);
    if (bumps == bumps_) return;
    cloth_.setGround(bumps);
    bumps_ = std::move(bumps);
    if (!placed_ && !bumps_.empty()) {
        cloth_.reset(rugPlacement(area_, size_, bumps_), angle_, 28.0f);
        placed_ = true;
    }
    wake();
}

void Scene::reset() {
    endGrab();
    angle_ = 0.0f;
    cloth_.reset(rugPlacement(area_, size_, bumps_), angle_, 28.0f);
    wake();
}

void Scene::setStyle(Settings settings) {
    material_ = static_cast<Material>(settings.texture);
    shadows_ = settings.shadows;
    if (!draw()) wake();
}

void Scene::hide() {
    endGrab();
    layer_.hide();
    shadowLayer_.hide();
}

LRESULT Scene::message(HWND hwnd, UINT id, WPARAM wparam, LPARAM lparam) {
    switch (id) {
    case WM_CONTEXTMENU:
        PostMessageW(controller_, sceneMenu, 0, lparam);
        return 0;
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONDOWN: {
        POINT mouse{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        if (!ClientToScreen(hwnd, &mouse)) return 0;
        const auto at = local(mouse);
        const auto hit = pick(cloth_, at);
        if (!hit) return 0;
        placed_ = true;
        grabHeight_ = std::max(94.0f, hit->height + 48.0f);
        grabOffset_ = project(cloth_.particles()[hit->particle].position) - at;
        cloth_.beginGrab(hit->particle, unproject(at + grabOffset_, grabHeight_));
        grabButton_ = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
        SetCapture(hwnd);
        wake();
        return 0;
    }
    case WM_LBUTTONUP:
    case WM_CANCELMODE:
    case WM_CAPTURECHANGED:
        endGrab();
        return 0;
    case WM_MOUSEWHEEL:
        if (!cloth_.grabbed()) {
            placed_ = true;
            angle_ = std::remainder(angle_ + static_cast<float>(GET_WHEEL_DELTA_WPARAM(wparam)) *
                (std::numbers::pi_v<float> / (WHEEL_DELTA * 12.0f)), 2 * std::numbers::pi_v<float>);
            cloth_.reset(cloth_.center(), angle_, 24.0f);
            wake();
        }
        return 0;
    default:
        return DefWindowProcW(hwnd, id, wparam, lparam);
    }
}

Vec2 Scene::local(POINT at) const {
    return {static_cast<float>(at.x - monitor_.work.left) / scale_,
        static_cast<float>(at.y - monitor_.work.top) / scale_};
}

void Scene::endGrab() {
    if (!cloth_.grabbed()) return;
    cloth_.release();
    if (GetCapture() == layer_.handle()) ReleaseCapture();
}

void Scene::wake() {
    quietFrames_ = 0;
    PostMessageW(controller_, wakeAnimation, 0, 0);
}

bool Scene::tick(int steps) {
    if (cloth_.grabbed()) {
        POINT cursor{};
        if (!(GetAsyncKeyState(grabButton_) & 0x8000) || !GetCursorPos(&cursor)) endGrab();
        else cloth_.moveGrab(unproject(local(cursor) + grabOffset_, grabHeight_));
    }
    if (!active() || steps <= 0) return true;
    for (int step = 0; step < steps; ++step) {
        cloth_.step();
        quietFrames_ = cloth_.grabbed() || cloth_.speed() >= 2.0f ? 0 : quietFrames_ + 1;
    }
    if (draw()) return true;
    quietFrames_ = 0;
    return false;
}

bool Scene::draw() {
    const auto work = monitor_.work;
    renderer_.draw(cloth_, {0, 0, work.right - work.left, work.bottom - work.top}, scale_,
        material_, shadows_, active() ? RenderQuality::interactive : RenderQuality::full);
    const auto upload = [work](LayeredWindow& window, const Image& image) {
        const auto b = image.bounds;
        return !b.empty() && window.present({work.left + b.left, work.top + b.top,
            work.left + b.right, work.top + b.bottom}, image.pixels);
    };
    ready_ = upload(layer_, renderer_.fabric());
    if (!ready_) layer_.hide();
    shadowReady_ = ready_ && upload(shadowLayer_, renderer_.shadow());
    if (!shadowReady_) shadowLayer_.hide();
    return (renderer_.fabric().bounds.empty() || ready_) &&
        (renderer_.shadow().bounds.empty() || shadowReady_);
}

} // namespace rug::win
