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

constexpr std::array handlesConfig{ResizeDirection{-1, -1}, ResizeDirection{0, -1}, ResizeDirection{1, -1},
    ResizeDirection{-1, 0}, ResizeDirection{1, 0}, ResizeDirection{-1, 1}, ResizeDirection{0, 1},
    ResizeDirection{1, 1}};

LPCWSTR resizeCursor(ResizeDirection direction) {
    if (!direction.x) return IDC_SIZENS;
    if (!direction.y) return IDC_SIZEWE;
    return direction.x == direction.y ? IDC_SIZENWSE : IDC_SIZENESW;
}

} // namespace

Scene::Scene(Monitor monitor, Settings settings, HWND controller, ConfigurationStore* store,
    RugRestoration restoration)
    : monitor_(monitor), controller_(controller), scale_(static_cast<float>(monitor.dpi) / 96.0f),
      area_{static_cast<float>(monitor.work.right - monitor.work.left) / scale_,
          static_cast<float>(monitor.work.bottom - monitor.work.top) / scale_},
      targetSize_(constrainRugSize(restoration.pose && settings.restoreDimensions ?
          restoration.pose->dimensions : clothSize(area_, settings.size), area_)),
      cloth_(area_, targetSize_, std::clamp(static_cast<int>(targetSize_.x / 30) + 1, 33, 65)),
      material_(static_cast<Material>(settings.texture)), textureScale_(settings.textureScale),
      store_(store), shadows_(settings.shadows), lockAspect_(settings.lockAspect) {
    const auto* pose = restoration.pose;
    if (restoration.fallback && pose) fallbackDisplay_ = pose->display;
    if (pose && pose->center && settings.restorePosition) {
        placed_ = true;
        angle_ = pose->angle;
        cloth_.reset(restoreRugCenter(area_, *pose->center), angle_, 0.0f);
    }
}

Scene::~Scene() {
    endResize(true);
    endGrab();
}

bool Scene::start(HINSTANCE instance) {
    return layer_.create(instance, false, this) && shadowLayer_.create(instance, true) &&
        handleLayer_.create(instance, false, this) && draw();
}

void Scene::setIcons(std::span<const Icon> icons) {
    auto bumps = monitorBumps(monitor_, icons);
    if (bumps == bumps_) return;
    cloth_.setGround(bumps);
    bumps_ = std::move(bumps);
    if (!placed_ && !bumps_.empty()) {
        cloth_.reset(rugPlacement(area_, cloth_.size(), bumps_), angle_, 28.0f);
        placed_ = true;
    }
    wake();
}

void Scene::reset() {
    endGrab();
    angle_ = 0.0f;
    cloth_.reset(rugPlacement(area_, cloth_.size(), bumps_), angle_, 28.0f);
    positionChanged();
    wake();
}

void Scene::setStyle(Settings settings) {
    material_ = static_cast<Material>(settings.texture);
    textureScale_ = settings.textureScale;
    shadows_ = settings.shadows;
    if (!draw()) wake();
}

void Scene::setResizeMode(bool enabled, bool locked) {
    lockAspect_ = locked;
    if (resizeMode_ == enabled) return;
    if (!enabled) endResize(true);
    resizeMode_ = enabled;
    drawHandles(renderer_.fabric().bounds);
    PostMessageW(controller_, sceneWindowsChanged, 0, 0);
}

void Scene::setPreset(int preset) { setDimensions(clothSize(area_, preset)); }
void Scene::fit() { setDimensions(fitRugSize(targetSize_, area_, lockAspect_)); }
void Scene::adjustSize(float ratio) {
    const float value = ratio - 1.0f;
    const auto desired = resizeByDrag(targetSize_, targetSize_ * value, {1, 1}, true, area_);
    setDimensions(desired);
}

void Scene::setDimensions(Vec2 dimensions) {
    requestSize(dimensions, cloth_.center(), true);
}

void Scene::requestSize(Vec2 desired, Vec2 pivot, bool finish) {
    targetSize_ = constrainRugSize(desired, area_);
    resizePivot_ = pivot;
    sizeCommit_ = finish;
    if (finish) positionChanged();
    wake();
}

void Scene::applySizeStep() {
    if (targetSize_ != cloth_.size()) {
        cloth_.resize(nextRugSize(cloth_.size(), targetSize_), resizePivot_, angle_);
    }
    if (sizeCommit_ && cloth_.size() == targetSize_) {
        sizeCommit_ = false;
        cloth_.refineSpacing();
    }
}

void Scene::hide() {
    endResize(true);
    endGrab();
    layer_.hide();
    shadowLayer_.hide();
    handleLayer_.hide();
}

LRESULT Scene::message(HWND hwnd, UINT id, WPARAM wparam, LPARAM lparam) {
    const bool handleWindow = hwnd == handleLayer_.handle();
    switch (id) {
    case WM_SETCURSOR:
        if (handleWindow) {
            POINT cursor{};
            if (GetCursorPos(&cursor)) {
                auto direction = resizeHandle_ ? resizeHandle_ : handleAt(cursor);
                if (direction) {
                    SetCursor(LoadCursorW(nullptr, resizeCursor(*direction)));
                    return TRUE;
                }
            }
        }
        break;
    case WM_CONTEXTMENU:
        PostMessageW(controller_, sceneMenu, 0, lparam);
        return 0;
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONDOWN: {
        POINT mouse{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        if (!ClientToScreen(hwnd, &mouse)) return 0;
        if (handleWindow) {
            if (const auto direction = handleAt(mouse)) beginResize(mouse, *direction);
            return 0;
        }
        const auto at = local(mouse);
        const auto hit = pick(cloth_, at, material_);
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
        if (resizeHandle_) {
            POINT mouse{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            if (ClientToScreen(hwnd, &mouse)) moveResize(mouse);
            endResize(true);
            return 0;
        }
        endGrab();
        return 0;
    case WM_CANCELMODE:
    case WM_CAPTURECHANGED:
        endResize(true);
        endGrab();
        return 0;
    case WM_MOUSEMOVE:
        if (resizeHandle_ && handleWindow) {
            POINT mouse{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            if (ClientToScreen(hwnd, &mouse)) moveResize(mouse);
            return 0;
        }
        break;
    case WM_MOUSEWHEEL:
        if (GET_KEYSTATE_WPARAM(wparam) & MK_CONTROL) {
            adjustSize(std::pow(1.13f, static_cast<float>(GET_WHEEL_DELTA_WPARAM(wparam)) / WHEEL_DELTA));
        } else if (!cloth_.grabbed() && !resizeHandle_) {
            placed_ = true;
            const float turn = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wparam)) *
                (std::numbers::pi_v<float> / (WHEEL_DELTA * 12.0f));
            cloth_.rotate(turn);
            angle_ = std::remainder(angle_ + turn, 2 * std::numbers::pi_v<float>);
            positionChanged();
            wake();
        }
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, id, wparam, lparam);
}

Vec2 Scene::local(POINT at) const {
    return {static_cast<float>(at.x - monitor_.work.left) / scale_,
        static_cast<float>(at.y - monitor_.work.top) / scale_};
}

void Scene::endGrab() {
    if (!cloth_.grabbed()) return;
    cloth_.release();
    positionChanged();
    if (GetCapture() == layer_.handle()) ReleaseCapture();
}

void Scene::positionChanged() {
    if (store_) checkpointSteps_ = 40;
}

void Scene::checkpoint() {
    if (!store_ || (!checkpointSteps_ && !cloth_.grabbed() && !resizeHandle_)) return;
    const auto center = cloth_.center();
    store_->setPose({std::wstring(monitorKey(monitor_)),
        Vec2{std::clamp(center.x / area_.x, 0.0f, 1.0f), std::clamp(center.y / area_.y, 0.0f, 1.0f)},
        targetSize_, angle_});
    checkpointSteps_ = 0;
    fallbackDisplay_.clear();
}

Vec2 Scene::handleCenter(ResizeDirection direction) const {
    const auto point = [](int low, int high, int sign) {
        if (sign < 0) return static_cast<float>(low);
        if (sign > 0) return static_cast<float>(high);
        return static_cast<float>(low + high) * 0.5f;
    };
    const float margin = 8.0f * scale_;
    const auto clamp = [margin](float value, float limit) {
        const float pad = std::min(margin, limit * 0.5f);
        return std::clamp(value, pad, limit - pad);
    };
    return {clamp(point(handleGuide_.left, handleGuide_.right, direction.x), area_.x * scale_),
        clamp(point(handleGuide_.top, handleGuide_.bottom, direction.y), area_.y * scale_)};
}

std::optional<ResizeDirection> Scene::handleAt(POINT screen) const {
    if (!handlesReady_) return {};
    const auto at = local(screen) * scale_;
    std::optional<ResizeDirection> nearest;
    float best = 2 * 7.0f * 7.0f * scale_ * scale_;
    for (const auto direction : handlesConfig) {
        const auto d = at - handleCenter(direction);
        const float squared = d.x * d.x + d.y * d.y;
        if (std::abs(d.x) <= 7.0f * scale_ && std::abs(d.y) <= 7.0f * scale_ && squared < best) {
            best = squared;
            nearest = direction;
        }
    }
    return nearest;
}

void Scene::beginResize(POINT screen, ResizeDirection direction) {
    endGrab();
    placed_ = true;
    resizeStart_ = local(screen);
    sizeAtStart_ = cloth_.size();
    resizePivot_ = handleCenter({-direction.x, -direction.y}) * (1.0f / scale_);
    resizeHandle_ = direction;
    SetCapture(handleLayer_.handle());
    grabButton_ = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
    wake();
}

void Scene::moveResize(POINT screen) {
    if (!resizeHandle_) return;
    const Vec2 desired = resizeByDrag(sizeAtStart_, local(screen) - resizeStart_, *resizeHandle_,
        lockAspect_, area_);
    if (desired != targetSize_) requestSize(desired, resizePivot_, false);
}

void Scene::endResize(bool save) {
    if (!resizeHandle_) return;
    resizeHandle_.reset();
    if (GetCapture() == handleLayer_.handle()) ReleaseCapture();
    requestSize(save ? targetSize_ : sizeAtStart_, resizePivot_, save);
}

void Scene::wake() {
    quietFrames_ = 0;
    PostMessageW(controller_, wakeAnimation, 0, 0);
}

bool Scene::tick(int steps) {
    if (resizeHandle_) {
        POINT cursor{};
        if (!(GetAsyncKeyState(grabButton_) & 0x8000) || !GetCursorPos(&cursor)) endResize(true);
        else moveResize(cursor);
    }
    if (cloth_.grabbed()) {
        POINT cursor{};
        if (!(GetAsyncKeyState(grabButton_) & 0x8000) || !GetCursorPos(&cursor)) endGrab();
        else {
            const float height = GetAsyncKeyState(VK_SHIFT) & 0x8000 ? grabHeight_ * 0.36f : grabHeight_;
            cloth_.moveGrab(unproject(local(cursor) + grabOffset_, height));
        }
    }
    if (!active() || steps <= 0) return true;
    for (int step = 0; step < steps; ++step) {
        applySizeStep();
        cloth_.step();
        quietFrames_ = cloth_.grabbed() || resizeHandle_ || cloth_.size() != targetSize_ ||
            cloth_.speed() >= 2.0f ? 0 : quietFrames_ + 1;
        if (checkpointSteps_ && !cloth_.grabbed() && !resizeHandle_) {
            if (checkpointSteps_ == 1 || quietFrames_ >= 15) checkpoint();
            else --checkpointSteps_;
        }
    }
    if (draw()) return true;
    quietFrames_ = 0;
    return false;
}

bool Scene::draw() {
    const auto work = monitor_.work;
    renderer_.draw(cloth_, {0, 0, work.right - work.left, work.bottom - work.top}, scale_,
        material_, shadows_, active() ? RenderQuality::interactive : RenderQuality::full, textureScale_);
    const auto upload = [work](LayeredWindow& window, const Image& image) {
        const auto b = image.bounds;
        return !b.empty() && window.present({work.left + b.left, work.top + b.top,
            work.left + b.right, work.top + b.bottom}, image.pixels);
    };
    ready_ = upload(layer_, renderer_.fabric());
    if (!ready_) layer_.hide();
    shadowReady_ = ready_ && upload(shadowLayer_, renderer_.shadow());
    if (!shadowReady_) shadowLayer_.hide();
    drawHandles(renderer_.fabric().bounds);
    return (renderer_.fabric().bounds.empty() || ready_) &&
        (renderer_.shadow().bounds.empty() || shadowReady_);
}

bool Scene::drawHandles(PixelRect fabric) {
    const bool previous = handlesReady_;
    handleGuide_ = fabric;
    handlesReady_ = false;
    if (resizeMode_ && !fabric.empty()) {
        const int radius = std::max(4, static_cast<int>(std::round(6 * scale_)));
        const auto work = monitor_.work;
        const auto width = work.right - work.left, height = work.bottom - work.top;
        const RECT crop{std::max(0L, static_cast<LONG>(fabric.left - radius - 1)),
            std::max(0L, static_cast<LONG>(fabric.top - radius - 1)),
            std::min(width, static_cast<LONG>(fabric.right + radius + 1)),
            std::min(height, static_cast<LONG>(fabric.bottom + radius + 1))};
        const auto pitch = crop.right - crop.left;
        handlePixels_.assign(static_cast<std::size_t>(pitch) * (crop.bottom - crop.top), 0);
        for (const auto direction : handlesConfig) {
            const auto center = handleCenter(direction);
            const LONG cx = std::lround(center.x), cy = std::lround(center.y);
            for (LONG y = std::max(crop.top, cy - radius); y < std::min(crop.bottom, cy + radius + 1); ++y) {
                for (LONG x = std::max(crop.left, cx - radius); x < std::min(crop.right, cx + radius + 1); ++x) {
                    const auto edge = std::max(std::abs(y - cy), std::abs(x - cx));
                    if (std::abs(y - cy) + std::abs(x - cx) >= 2 * radius) continue;
                    handlePixels_[static_cast<std::size_t>(y - crop.top) * pitch + x - crop.left] =
                        edge >= radius - 1 ? 0xea282420u : 0xfff1dec1u;
                }
            }
        }
        handlesReady_ = handleLayer_.present({crop.left + work.left, crop.top + work.top,
            crop.right + work.left, crop.bottom + work.top}, handlePixels_);
    }
    if (!handlesReady_) handleLayer_.hide();
    if (previous != handlesReady_) PostMessageW(controller_, sceneWindowsChanged, 0, 0);
    return handlesReady_;
}

bool Scene::exerciseResize(std::optional<POINT> above) {
    if (!resizeMode_) setResizeMode(true, false);
    if (above) {
        const auto point = local(*above);
        const std::array wanted{Bump{point, 30, 20}};
        if (cloth_.floor(point) < 12) return false;
        cloth_.reset(rugPlacement(area_, cloth_.size(), wanted), 0, 25);
    }
    const auto corner = cloth_.particles().front().position;
    const auto center = above ? local(*above) : cloth_.center();
    cloth_.beginGrab(0, {center.x, center.y, std::min(115.0f, corner.z + 90.0f)});
    for (int i = 0; i < 48; ++i) cloth_.step();
    const float lifted = cloth_.particles().front().position.z;
    const auto before = cloth_.size();
    if (!draw() || !handlesReady_) return false;
    const auto handlePoint = [&](ResizeDirection direction) {
        const auto point = handleCenter(direction);
        return POINT{monitor_.work.left + std::lround(point.x), monitor_.work.top + std::lround(point.y)};
    };
    for (const auto direction : handlesConfig) {
        const auto hit = handleAt(handlePoint(direction));
        if (!hit || hit->x != direction.x || hit->y != direction.y) return false;
    }
    const auto last = handlePoint({1, 1});
    beginResize(last, {1, 1});
    moveResize({last.x + std::lround(before.x * 0.19f * scale_), last.y - std::lround(before.y * 0.17f * scale_)});
    endResize(true);
    for (int i = 0; i < 8; ++i) {
        applySizeStep();
        cloth_.step();
    }
    cloth_.release();
    wake();
    return lifted > corner.z + 25 && cloth_.size() == targetSize_ && cloth_.size() != before &&
        cloth_.particles().front().position.z > 27 && cloth_.stretch() < 1.4f && draw() && handlesReady_;
}

} // namespace rug::win
