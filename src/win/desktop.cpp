#include "win/desktop.hpp"

#include <commctrl.h>
#include <objbase.h>
#include <oleauto.h>
#include <exdisp.h>
#include <servprov.h>
#include <shlobj.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <mutex>

namespace rug::win {
namespace {

using Microsoft::WRL::ComPtr;

ComPtr<IShellView> desktopView(IconScanFailure& failure) {
    ComPtr<IShellWindows> windows;
    failure = {"create ShellWindows", CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL,
        IID_PPV_ARGS(windows.GetAddressOf()))};
    if (FAILED(failure.error)) return {};
    VARIANT location{};
    location.vt = VT_I4;
    location.lVal = CSIDL_DESKTOP;
    VARIANT root{};
    long hwnd{};
    ComPtr<IDispatch> desktop;
    failure = {"find desktop", windows->FindWindowSW(&location, &root, SWC_DESKTOP, &hwnd,
        SWFO_NEEDDISPATCH, desktop.GetAddressOf())};
    if (failure.error != S_OK || !desktop) return {};
    ComPtr<IServiceProvider> services;
    failure = {"get desktop services", desktop.As(&services)};
    if (FAILED(failure.error)) return {};
    ComPtr<IShellBrowser> browser;
    failure = {"get shell browser", services->QueryService(SID_STopLevelBrowser,
        IID_PPV_ARGS(browser.GetAddressOf()))};
    if (FAILED(failure.error)) return {};
    ComPtr<IShellView> view;
    failure = {"get active shell view", browser->QueryActiveShellView(view.GetAddressOf())};
    if (FAILED(failure.error)) return {};
    return view;
}

} // namespace

HWND nativeIconWindow(HWND anchor) {
    if (!anchor) return nullptr;
    const HWND view = FindWindowExW(anchor, nullptr, L"SHELLDLL_DefView", nullptr);
    return view ? FindWindowExW(view, nullptr, WC_LISTVIEWW, nullptr) : nullptr;
}

std::optional<DWORD> nativeIconFlags() {
    IconScanFailure failure;
    const auto view = desktopView(failure);
    ComPtr<IFolderView2> folder;
    DWORD flags{};
    if (view && SUCCEEDED(view.As(&folder)) && SUCCEEDED(folder->GetCurrentFolderFlags(&flags))) return flags;
    return std::nullopt;
}

std::optional<IconScan> scanDesktopIcons(HWND anchor, IconScanFailure* diagnostic, bool readIdentities) {
    IconScanFailure local;
    auto& failure = diagnostic ? *diagnostic : local;
    if (!anchor || !IsWindow(anchor)) {
        failure = {"validate desktop window", E_HANDLE};
        return std::nullopt;
    }
    const auto view = desktopView(failure);
    if (!view) return std::nullopt;
    // The remote IShellView can reject GetWindow while its Explorer apartment
    // dispatches input-synchronous calls. Use the already-resolved HWND tree
    // for coordinate mapping and the documented folder interfaces for items.
    const HWND hwnd = FindWindowExW(anchor, nullptr, L"SHELLDLL_DefView", nullptr);
    const HWND list = nativeIconWindow(anchor);
    if (list && !IsWindowVisible(list)) return IconScan{anchor, {}};
    ComPtr<IFolderView> folder;
    failure = {"get folder view", view.As(&folder)};
    if (FAILED(failure.error)) return std::nullopt;
    ComPtr<IFolderView2> folder2;
    FOLDERVIEWMODE mode{};
    int iconSize{};
    if (FAILED(folder.As(&folder2)) || FAILED(folder2->GetViewModeAndIconSize(&mode, &iconSize))) {
        iconSize = 32;
    }
    iconSize = std::clamp(iconSize, 16, 256);
    int count{};
    failure = {"count desktop items", folder->ItemCount(SVGIO_ALLVIEW, &count)};
    if (FAILED(failure.error)) return std::nullopt;
    count = std::clamp(count, 0, 4096);
    IconScan scan{anchor, {}};
    scan.icons.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        PITEMID_CHILD item{};
        const HRESULT itemResult = folder->Item(i, &item);
        const std::unique_ptr<void, decltype(&CoTaskMemFree)> owned(static_cast<void*>(item), CoTaskMemFree);
        POINT position{};
        if (FAILED(itemResult) || !item ||
            FAILED(folder->GetItemPosition(reinterpret_cast<PCUITEMID_CHILD>(item), &position))) continue;
        position.x += iconSize / 2;
        position.y += iconSize / 2;
        if (ClientToScreen(list ? list : (hwnd ? hwnd : anchor), &position)) {
            std::wstring identity;
            PWSTR name{};
            if (readIdentities && SUCCEEDED(SHGetNameFromIDList(
                reinterpret_cast<PCIDLIST_ABSOLUTE>(item), SIGDN_DESKTOPABSOLUTEPARSING, &name)) && name) {
                const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> ownedName(name, CoTaskMemFree);
                identity = name;
            }
            scan.icons.push_back({position, iconSize, std::move(identity)});
        }
    }
    if (count > 0 && scan.icons.empty()) {
        failure = {"read item positions", E_FAIL};
        return std::nullopt;
    }
    return scan;
}

std::vector<Bump> monitorBumps(const Monitor& monitor, std::span<const Icon> icons) {
    std::vector<Bump> result;
    const float scale = 96.0f / static_cast<float>(monitor.dpi);
    for (const auto& icon : icons) {
        if (!PtInRect(&monitor.work, icon.center)) continue;
        const float size = static_cast<float>(icon.size) * scale;
        result.push_back({{static_cast<float>(icon.center.x - monitor.work.left) * scale,
            static_cast<float>(icon.center.y - monitor.work.top) * scale},
            std::clamp(size * 0.61f + 11.0f, 22.0f, 56.0f),
            std::clamp(size * 0.53f, 13.0f, 31.0f) + 4.0f * static_cast<float>(std::clamp(icon.stack, 1u, 4u) - 1)});
    }
    std::ranges::sort(result, [](const Bump& a, const Bump& b) {
        if (a.center.x != b.center.x) return a.center.x < b.center.x;
        if (a.center.y != b.center.y) return a.center.y < b.center.y;
        return a.radius < b.radius;
    });
    return result;
}

Vec2 rugPlacement(Vec2 area, Vec2 size, std::span<const Bump> bumps) {
    const Vec2 half = size * 0.5f;
    const auto bounded = [area, half](Vec2 p) {
        return Vec2{std::clamp(p.x, half.x, area.x - half.x),
            std::clamp(p.y, half.y, area.y - half.y)};
    };
    const Vec2 home = area * 0.5f;
    Vec2 best = home;
    double bestScore = -1.0;
    const auto consider = [&](Vec2 point) {
        point = bounded(point);
        double score = 0.0;
        for (const auto& bump : bumps) {
            const auto d = bump.center - point;
            if (std::abs(d.x) <= half.x && std::abs(d.y) <= half.y) {
                // Prefer leaving some fabric between an icon center and the edge.
                const float inset = std::min(half.x - std::abs(d.x), half.y - std::abs(d.y));
                score += 1.0 + 0.1 * std::min(inset / 35.0f, 1.0f);
            }
        }
        if (score > bestScore) {
            best = point;
            bestScore = score;
        }
    };
    consider(home);
    const std::size_t stride = std::max<std::size_t>(1, (bumps.size() + 127) / 128);
    for (std::size_t i = 0; i < bumps.size(); i += stride) {
        const auto center = bumps[i].center;
        consider(center);
        consider(center + half * 0.7f);
        consider(center - half * 0.7f);
        consider(center + Vec2{half.x, -half.y} * 0.7f);
        consider(center + Vec2{-half.x, half.y} * 0.7f);
    }
    return best;
}

struct IconScanner::State {
    std::mutex mutex;
    std::condition_variable_any work;
    HWND requested{};
    std::optional<IconScan> result;
};

IconScanner::IconScanner() : state_(std::make_shared<State>()),
    worker_([state = state_](std::stop_token stop) {
        const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (FAILED(initialized)) return;
        const bool cancellable = SUCCEEDED(CoEnableCallCancellation(nullptr));
        while (!stop.stop_requested()) {
            std::unique_lock lock(state->mutex);
            if (!state->work.wait(lock, stop, [&] { return state->requested != nullptr; })) break;
            const HWND anchor = state->requested;
            state->requested = nullptr;
            lock.unlock();
            try {
                if (auto scan = scanDesktopIcons(anchor)) {
                    lock.lock();
                    state->result = std::move(scan);
                }
            } catch (const std::bad_alloc&) {
                OutputDebugStringW(L"Under the Rug: desktop icon scan ran out of memory.\n");
            }
        }
        if (cancellable && FAILED(CoDisableCallCancellation(nullptr))) {
            OutputDebugStringW(L"Road Rug: unable to disable Shell call cancellation.\n");
        }
        CoUninitialize();
    }) {}

IconScanner::~IconScanner() {
    worker_.request_stop();
    // Allow an in-flight call to return. A wedged Explorer RPC must not hold
    // up shutdown. The worker's shared state is independent of the window.
    const HANDLE thread = worker_.native_handle();
    if (WaitForSingleObject(thread, 50) == WAIT_TIMEOUT) {
        if (FAILED(CoCancelCall(GetThreadId(thread), 0))) {
            OutputDebugStringW(L"Road Rug: Explorer scan cancellation was unavailable.\n");
        }
        if (WaitForSingleObject(thread, 100) != WAIT_OBJECT_0) worker_.detach();
    }
}

void IconScanner::request(HWND anchor) {
    if (!anchor) return;
    {
        const std::lock_guard lock(state_->mutex);
        state_->requested = anchor;
    }
    state_->work.notify_one();
}

std::optional<IconScan> IconScanner::take() {
    const std::lock_guard lock(state_->mutex);
    auto result = std::move(state_->result);
    state_->result.reset();
    return result;
}

} // namespace rug::win
