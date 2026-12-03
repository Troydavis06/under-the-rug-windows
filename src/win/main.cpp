#include "win/scene.hpp"
#include "win/icon_guard.hpp"
#include "win/icon_layer.hpp"
#include "win/instance.hpp"
#include "win/preferences.hpp"
#include "win/startup.hpp"

#include <ole2.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string_view>

namespace {

using namespace rug::win;
using Clock = std::chrono::steady_clock;

constexpr UINT trayMessage = WM_APP + 1;
constexpr UINT showRug = WM_APP + 4;
constexpr UINT showSettings = WM_APP + 8;
constexpr UINT_PTR animationTimer = 1;
constexpr UINT_PTR shellTimer = 2;
constexpr UINT_PTR smokeTimer = 3;
constexpr UINT_PTR recoveryTimer = 4;
constexpr UINT_PTR liveStartTimer = 5;
constexpr UINT trayId = 1;

enum Command : UINT {
    toggleRug = 100, resetRug, smallSize, mediumSize, largeSize, garnet, indigo, oat,
    toggleShadows, toggleIcons, toggleDisplays, customIcons, resizeMode, lockAspect, shrinkRug, growRug,
    fitRug, exactRug, defaultRugSize, toggleStartup, openSettings, quit
};

struct DimensionsDialog {
    rug::Vec2 current, area, result;
    bool locked;
};

INT_PTR CALLBACK dimensionsDialogProc(HWND hwnd, UINT id, WPARAM wparam, LPARAM lparam) {
    constexpr int widthId = 1201, heightId = 1202;
    auto* input = reinterpret_cast<DimensionsDialog*>(GetWindowLongPtrW(hwnd, DWLP_USER));
    if (id == WM_INITDIALOG) {
        input = reinterpret_cast<DimensionsDialog*>(lparam);
        SetWindowLongPtrW(hwnd, DWLP_USER, reinterpret_cast<LONG_PTR>(input));
        SetDlgItemInt(hwnd, widthId, static_cast<UINT>(std::lround(input->current.x)), FALSE);
        SetDlgItemInt(hwnd, heightId, static_cast<UINT>(std::lround(input->current.y)), FALSE);
        SendDlgItemMessageW(hwnd, widthId, EM_SETLIMITTEXT, 5, 0);
        SendDlgItemMessageW(hwnd, heightId, EM_SETLIMITTEXT, 5, 0);
        EnableWindow(GetDlgItem(hwnd, heightId), !input->locked);
        return TRUE;
    }
    if (id == WM_COMMAND && input) {
        const auto command = LOWORD(wparam);
        if (command == IDOK || (input->locked && command == widthId && HIWORD(wparam) == EN_CHANGE)) {
            BOOL widthOk{}, heightOk{};
            const auto width = GetDlgItemInt(hwnd, widthId, &widthOk, FALSE);
            const auto height = GetDlgItemInt(hwnd, heightId, &heightOk, FALSE);
            if (!widthOk || (!input->locked && !heightOk) || width == 0 || (!input->locked && height == 0)) {
                if (command == IDOK) MessageBeep(MB_ICONWARNING);
                return TRUE;
            }
            const auto w = static_cast<float>(width);
            input->result = input->locked ? rug::resizeByDrag(input->current,
                {w - input->current.x, 0}, {1, 0}, true, input->area)
                : rug::constrainRugSize({w, static_cast<float>(height)}, input->area);
            if (command == IDOK) EndDialog(hwnd, IDOK);
            else SetDlgItemInt(hwnd, heightId, static_cast<UINT>(std::lround(input->result.y)), FALSE);
            return TRUE;
        }
    }
    if (id == WM_CLOSE || (id == WM_COMMAND && LOWORD(wparam) == IDCANCEL)) {
        EndDialog(hwnd, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

bool sameDisplay(const Monitor& a, const Monitor& b) {
    return a.handle == b.handle && a.dpi == b.dpi && a.primary == b.primary &&
        monitorKey(a) == monitorKey(b) && EqualRect(&a.work, &b.work);
}

bool sameNativeLayout(std::vector<Icon> first, std::vector<Icon> second) {
    if (first.size() != second.size()) return false;
    std::ranges::sort(first, {}, &Icon::identity);
    std::ranges::sort(second, {}, &Icon::identity);
    return std::ranges::equal(first, second, [](const Icon& a, const Icon& b) {
        return a.identity == b.identity && a.center.x == b.center.x && a.center.y == b.center.y &&
            a.size == b.size;
    });
}

class Application {
public:
    Application(HINSTANCE instance, bool smoke, bool liveShell, bool iconSmoke, bool automatic, bool settingsRequested)
        : instance_(instance), smoke_(smoke), liveShell_(liveShell),
          iconSmoke_(iconSmoke), store_(!smoke), settings_(store_.state().settings) {
        resizeMode_ = settings_.resizeHandles;
        showSettingsOnLaunch_ = !smoke_ && !automatic && (settingsRequested || !settings_.launchQuiet);
        if (iconSmoke_) settings_.customIcons = true;
        if (!smoke_) {
            store_.log("Application started");
            switch (store_.source()) {
            case ConfigSource::primary: store_.log("Configuration loaded"); break;
            case ConfigSource::backup: store_.log("Configuration recovered from previous snapshot"); break;
            case ConfigSource::migrated: store_.log("Configuration initialized with legacy preferences"); break;
            case ConfigSource::damaged: store_.log("Configuration damaged, using defaults"); break;
            case ConfigSource::unavailable: store_.log("Configuration storage unavailable"); break;
            case ConfigSource::newer: store_.log("Newer configuration schema, saving disabled"); break;
            default: break;
            }
            store_.log(ShortcutRegistration().status() == ShortcutStatus::enabled ?
                "Startup shortcut enabled" : "Startup shortcut is not active for this copy");
        }
    }

    ~Application() {
        customLayer_.reset();
        if (trayAdded_) tray(NIM_DELETE);
        try {
            saveSession();
        } catch (const std::exception&) {
            OutputDebugStringW(L"Road Rug could not save its configuration.\n");
        }
        scenes_.clear();
        if (fixture_) DestroyWindow(fixture_);
        if (window_) DestroyWindow(window_);
    }

    int run() {
        if (liveShell_ && !desktopAnchor()) return 77;
        if (!create()) return smoke_ && monitors().empty() ? 77 : 1;
        MSG message{};
        BOOL result{};
        while ((result = GetMessageW(&message, nullptr, 0, 0)) > 0) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (result < 0) recordUnexpectedFailure();
        return result == 0 ? static_cast<int>(message.wParam) : 1;
    }

private:
    void recordUnexpectedFailure() noexcept {
        try {
            if (!smoke_) store_.log("Unexpected Windows controller failure");
        } catch (const std::exception&) {
            OutputDebugStringW(L"Road Rug could not record a controller failure.\n");
        }
    }

    static LRESULT CALLBACK procedure(HWND hwnd, UINT id, WPARAM wparam, LPARAM lparam) {
        if (id == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
            auto* app = static_cast<Application*>(create->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
            app->window_ = hwnd;
        }
        if (auto* app = reinterpret_cast<Application*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA))) {
            try {
                return app->message(hwnd, id, wparam, lparam);
            } catch (const std::exception&) {
                app->recordUnexpectedFailure();
                PostQuitMessage(1);
                return 0;
            }
        }
        return DefWindowProcW(hwnd, id, wparam, lparam);
    }

    bool create() {
        WNDCLASSW cls{};
        cls.hInstance = instance_;
        cls.lpfnWndProc = procedure;
        cls.lpszClassName = controllerClass;
        if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW, controllerClass, L"Under the Rug", WS_POPUP,
            0, 0, 0, 0, nullptr, nullptr, instance_, this);
        if (!window_) return false;
        if (!SetPropW(window_, protocolProperty, reinterpret_cast<HANDLE>(1))) return false;
        taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
        if (smoke_ && !liveShell_) {
            fixture_ = fixtureWindow();
            if (!fixture_ || !taskbarCreated_) return false;
        } else {
            if (!SetTimer(window_, shellTimer, 350, nullptr)) return false;
        }
        if (iconSmoke_) nativeLayoutBefore_ = scanDesktopIcons(desktopAnchor(), nullptr, true);
        refreshShell();
        if (!smoke_) return !showSettingsOnLaunch_ || PostMessageW(window_, showSettings, 0, 0);
        if (liveShell_) return SetTimer(window_, liveStartTimer, 100, nullptr) != 0;
        if (scenes_.empty() || !ordered_) return false;
        if (!scenes_.front()->exerciseResize()) return false;
        return SetTimer(window_, recoveryTimer, 150, nullptr) && SetTimer(window_, smokeTimer, 490, nullptr);
    }

    void startLiveSmoke() {
        ordered_ = orderScenes();
        const bool ready = !scenes_.empty() && ordered_ && (!iconSmoke_ || customReady_);
        if (!ready && ++liveStartAttempts_ < 20) return;
        KillTimer(window_, liveStartTimer);
        if (!ready) {
            std::fprintf(stderr, "Live shell startup: displays=%zu ordered=%d custom=%d\n",
                scenes_.size(), ordered_, customReady_);
            PostQuitMessage(1);
            return;
        }
        Scene* scene = scenes_.front().get();
        std::optional<POINT> above;
        if (iconSmoke_) {
            if (!customLayer_->exerciseOverlap()) {
                std::fprintf(stderr, "Live shell startup: custom overlap failed\n");
                PostQuitMessage(1);
                return;
            }
            useCustomBumps();
            const auto stack = std::ranges::find_if(icons_, [](const Icon& icon) { return icon.stack > 1; });
            if (stack != icons_.end()) above = stack->center;
            scene = above ? sceneAt(*above) : nullptr;
        }
        if (!scene || !scene->exerciseResize(above) || !SetTimer(window_, smokeTimer, 2230, nullptr)) {
            std::fprintf(stderr, "Live shell startup: interactive resize or timer failed\n");
            PostQuitMessage(1);
        }
    }

    HWND fixtureWindow() const {
        return CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"Test desktop",
            WS_POPUP | WS_VISIBLE, 0, 0, 1, 1, nullptr, nullptr, instance_, nullptr);
    }

    void simulateShellRestart() {
        KillTimer(window_, recoveryTimer);
        const HWND lost = fixture_;
        fixture_ = nullptr;
        DestroyWindow(lost);
        refreshShell();
        const bool hidden = !ordered_ && std::ranges::none_of(scenes_, [](const auto& scene) {
            return IsWindowVisible(scene->window()) || IsWindowVisible(scene->shadow());
        });
        fixture_ = fixtureWindow();
        if (fixture_) SendMessageW(window_, taskbarCreated_, 0, 0);
        recovered_ = hidden && ordered_ && !windows_.empty() &&
            orderedAbove(fixture_, windows_);
        if (!recovered_) {
            std::fprintf(stderr, "Desktop recovery: former layer hidden=%d new layer ordered=%d windows=%zu\n",
                hidden, ordered_, windows_.size());
            for (const HWND window : windows_) {
                std::fprintf(stderr, "  layer=%p predecessor=%p successor=%p\n",
                    static_cast<void*>(window), static_cast<void*>(GetWindow(window, GW_HWNDPREV)),
                    static_cast<void*>(GetWindow(window, GW_HWNDNEXT)));
            }
            if (fixture_) {
                std::fprintf(stderr, "  anchor=%p predecessor=%p successor=%p\n",
                    static_cast<void*>(fixture_), static_cast<void*>(GetWindow(fixture_, GW_HWNDPREV)),
                    static_cast<void*>(GetWindow(fixture_, GW_HWNDNEXT)));
            }
        }
    }

    LRESULT message(HWND hwnd, UINT id, WPARAM wparam, LPARAM lparam) {
        if (taskbarCreated_ && id == taskbarCreated_) {
            trayAdded_ = false;
            anchor_ = nullptr;
            refreshShell();
            return 0;
        }
        switch (id) {
        case WM_COPYDATA: {
            const auto* data = reinterpret_cast<const COPYDATASTRUCT*>(lparam);
            if (!data || data->cbData != sizeof(DWORD) || !data->lpData ||
                !isProductPeer(reinterpret_cast<HWND>(wparam))) return 0;
            const auto action = decodeInstanceAction(data->dwData,
                {static_cast<const std::byte*>(data->lpData), data->cbData});
            if (!action) return 0;
            return PostMessageW(hwnd, *action == InstanceAction::quit ? WM_CLOSE :
                (*action == InstanceAction::settings ? showSettings : showRug), 0, 0);
        }
        case WM_NCDESTROY:
            RemovePropW(hwnd, protocolProperty);
            return DefWindowProcW(hwnd, id, wparam, lparam);
        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED:
        case WM_SETTINGCHANGE:
            if (!smoke_ && !PostMessageW(hwnd, WM_TIMER, shellTimer, 0)) return 1;
            return 0;
        case WM_TIMER:
            if (wparam == animationTimer) animate();
            if (wparam == shellTimer) refreshShell();
            if (wparam == liveStartTimer && liveShell_) startLiveSmoke();
            if (wparam == recoveryTimer && smoke_) simulateShellRestart();
            if (wparam == smokeTimer) {
                ordered_ = orderScenes();
                bool integrated = liveShell_ ? scanReceived_ && trayAdded_ : recovered_;
                if (iconSmoke_) {
                    const HWND native = nativeIconWindow(anchor_);
                    const bool wasCovered = customReady_ && native && !IsWindowVisible(native);
                    settings_.visible = false;
                    const bool independent = orderScenes() && !windows_.empty() &&
                        std::ranges::none_of(scenes_, [](const auto& scene) { return IsWindowVisible(scene->window()); });
                    customLayer_.reset();
                    customReady_ = false;
                    const auto restoredLayout = scanDesktopIcons(anchor_, nullptr, true);
                    const bool preserved = nativeLayoutBefore_ && restoredLayout &&
                        sameNativeLayout(nativeLayoutBefore_->icons, restoredLayout->icons);
                    const bool restored = native && (!!IsWindowVisible(native) == nativeInitiallyVisible_);
                    integrated = wasCovered && independent && preserved && restored;
                    std::fprintf(stderr, "Icon mode: covered=%d independent=%d restored=%d positions preserved=%d\n",
                        wasCovered, independent, restored, preserved);
                }
                std::fprintf(stderr, "Application smoke: displays=%zu ordered=%d shell=%d frames=%u\n",
                    scenes_.size(), ordered_, integrated, animationFrames_);
                PostQuitMessage(!ordered_ || !integrated || animationFrames_ == 0 ? 1 : 0);
            }
            return 0;
        case sceneMenu:
            menu({GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
            return 0;
        case trayMessage:
            if (!trayVersion4_ && LOWORD(lparam) == WM_RBUTTONUP) {
                POINT cursor{};
                if (GetCursorPos(&cursor)) menu(cursor);
            } else if (LOWORD(lparam) == WM_CONTEXTMENU || LOWORD(lparam) == NIN_SELECT ||
                LOWORD(lparam) == NIN_KEYSELECT) {
                menu({GET_X_LPARAM(wparam), GET_Y_LPARAM(wparam)});
            }
            return 0;
        case wakeAnimation:
            return updateTimer() ? 0 : 1;
        case iconLayoutChanged:
            if (customReady_ && !customLayer_->busy()) useCustomBumps();
            ordered_ = orderScenes();
            return updateTimer() ? 0 : 1;
        case sceneWindowsChanged:
            ordered_ = orderScenes();
            return updateTimer() ? 0 : 1;
        case restoreExplorerIcons:
            if (settings_.customIcons) change(customIcons);
            return 0;
        case showRug:
            if (!settings_.visible) change(toggleRug);
            return 0;
        case showSettings:
            preferences();
            return 0;
        case WM_ENDSESSION:
            if (wparam) {
                saveSession();
                PostQuitMessage(0);
            }
            return 0;
        case WM_CLOSE:
            EndMenu();
            if (dialog_ && dialog_->window) EndDialog(dialog_->window, IDCANCEL);
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, id, wparam, lparam);
        }
    }

    void refreshShell() {
        if ((!smoke_ || liveShell_) && !trayAdded_) {
            trayAdded_ = tray(NIM_ADD);
            trayVersion4_ = trayAdded_ && tray(NIM_SETVERSION);
        }
        const HWND current = smoke_ && !liveShell_ ? fixture_ : desktopAnchor();
        if (current != anchor_) {
            if (!smoke_) store_.log(current ? "Explorer desktop attached" : "Explorer desktop unavailable");
            anchor_ = current;
            icons_.clear();
            for (auto& scene : scenes_) scene->setIcons({});
            scanTick_ = 0;
            const auto native = nativeIconWindow(current);
            nativeInitiallyVisible_ = native && IsWindowVisible(native);
        }
        const bool rescan = scanTick_++ % 5 == 0;
        if (settings_.customIcons && current) {
            if (!customLayer_) customLayer_ = std::make_unique<IconLayer>(instance_, window_, smoke_ ? nullptr : &store_);
            customReady_ = customLayer_->refresh(current, rescan);
            if (customReady_) {
                if (rescan || icons_.empty()) useCustomBumps();
            } else if (!customLayer_->busy()) {
                customLayer_->suspend();
            }
        } else if (customLayer_ && !customLayer_->busy()) {
            customLayer_.reset();
            customReady_ = false;
        }
        if ((!smoke_ || liveShell_) && settings_.icons && current && !customReady_) {
            if (auto scan = scanner_.take(); scan && scan->anchor == current) {
                scanReceived_ = true;
                icons_ = std::move(scan->icons);
                for (auto& scene : scenes_) scene->setIcons(icons_);
            }
            if (rescan) scanner_.request(current);
        }
        refreshDisplays();
        ordered_ = orderScenes();
        if (!ordered_ && customReady_ && !customLayer_->windows().empty() && !customLayer_->busy()) {
            customLayer_->suspend();
            customReady_ = false;
        }
        if (!updateTimer()) PostQuitMessage(1);
        flushConfiguration();
    }

    void flushConfiguration(bool force = false) {
        const bool pending = store_.pending();
        if (!store_.flush(force)) {
            store_.log("Configuration save failed, previous snapshots retained");
            if (!storageWarning_ && trayAdded_) {
                NOTIFYICONDATAW alert{};
                alert.cbSize = sizeof(alert);
                alert.hWnd = window_;
                alert.uID = trayId;
                alert.uFlags = NIF_INFO;
                alert.dwInfoFlags = NIIF_WARNING;
                wcscpy_s(alert.szInfoTitle, L"Road Rug settings");
                wcscpy_s(alert.szInfo, L"Settings could not be saved. Your previous configuration is still available when it can be read.");
                Shell_NotifyIconW(NIM_MODIFY, &alert);
                storageWarning_ = true;
            }
        } else if (pending && !store_.pending()) {
            store_.log("Configuration saved");
            storageWarning_ = false;
        }
    }

    void saveSession() {
        for (auto& scene : scenes_) scene->checkpoint();
        flushConfiguration(true);
    }

    void useCustomBumps() {
        icons_ = settings_.icons ? customLayer_->icons() : std::vector<Icon>{};
        for (auto& scene : scenes_) scene->setIcons(icons_);
    }

    void refreshDisplays() {
        const auto connected = monitors();
        auto displays = connected;
        if (!settings_.allDisplays) {
            std::erase_if(displays, [](const Monitor& m) { return !m.primary; });
            if (displays.empty() && !connected.empty()) displays.push_back(connected.front());
        }
        const bool hasPrimary = std::ranges::any_of(displays, &Monitor::primary);
        const auto restore = [&](const Monitor& monitor) {
            return store_.restore(monitor, connected, monitor.primary ||
                (!hasPrimary && !displays.empty() && &monitor == &displays.front()));
        };
        const auto current = [&](const auto& scene, const Monitor& monitor) {
            if (!scene || !sameDisplay(scene->monitor(), monitor)) return false;
            const auto saved = restore(monitor);
            return scene->fallbackDisplay() == (saved.fallback ? std::wstring_view(saved.pose->display) : L"");
        };
        const bool same = scenes_.size() == displays.size() &&
            std::ranges::equal(scenes_, displays, current);
        if (same) return;
        if (!smoke_) store_.log("Display configuration changed");
        for (auto& scene : scenes_) scene->checkpoint();
        std::vector<std::unique_ptr<Scene>> updated;
        for (const auto& display : displays) {
            const auto existing = std::ranges::find_if(scenes_, [&](const auto& scene) {
                return current(scene, display);
            });
            if (existing != scenes_.end()) {
                updated.push_back(std::move(*existing));
            } else {
                auto scene = std::make_unique<Scene>(display, settings_, window_, smoke_ ? nullptr : &store_,
                    restore(display));
                if (!scene->start(instance_)) continue;
                scene->setIcons(icons_);
                scene->setResizeMode(resizeMode_, settings_.lockAspect);
                updated.push_back(std::move(scene));
            }
        }
        scenes_ = std::move(updated);
    }

    bool orderScenes() {
        windows_.clear();
        if (anchor_) {
            for (const auto& scene : scenes_) {
                if (!settings_.visible) {
                    scene->hide();
                    continue;
                }
                if (const HWND hwnd = scene->window()) {
                    if (const HWND handles = scene->handles()) windows_.push_back(handles);
                    windows_.push_back(hwnd);
                    if (const HWND shadow = scene->shadow()) windows_.push_back(shadow);
                }
            }
            if (customReady_) {
                const auto icons = customLayer_->windows();
                windows_.insert(windows_.end(), icons.begin(), icons.end());
            }
            if (!windows_.empty() && placeAbove(anchor_, windows_)) return true;
        }
        for (auto& scene : scenes_) scene->hide();
        return false;
    }

    bool updateTimer() {
        const bool shouldRun = ordered_ && settings_.visible &&
            std::ranges::any_of(scenes_, [](const auto& scene) { return scene->active(); });
        if (shouldRun == animating_) return true;
        if (shouldRun) {
            lastFrame_ = Clock::now();
            remaining_ = {};
            animating_ = SetTimer(window_, animationTimer, 16, nullptr) != 0;
            return animating_;
        }
        KillTimer(window_, animationTimer);
        animating_ = false;
        return true;
    }

    void animate() {
        if (!animating_) return;
        const auto now = Clock::now();
        constexpr std::chrono::duration<double> step{rug::Cloth::frameTime};
        remaining_ = std::min(step * 3, remaining_ + std::chrono::duration<double>(now - lastFrame_));
        lastFrame_ = now;
        const int steps = static_cast<int>(remaining_ / step);
        if (steps == 0) return;
        remaining_ -= step * steps;
        for (auto& scene : scenes_) {
            if (!scene->tick(steps) && smoke_) {
                PostQuitMessage(1);
                return;
            }
        }
        animationFrames_ += static_cast<unsigned>(steps);
        if (!updateTimer()) PostQuitMessage(1);
    }

    bool tray(DWORD operation) const {
        NOTIFYICONDATAW data{};
        data.cbSize = sizeof(data);
        data.hWnd = window_;
        data.uID = trayId;
        data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
        data.uCallbackMessage = trayMessage;
        data.hIcon = static_cast<HICON>(LoadImageW(instance_, MAKEINTRESOURCEW(101), IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        if (!data.hIcon) data.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        lstrcpyW(data.szTip, L"Road Rug");
        data.uVersion = NOTIFYICON_VERSION_4;
        return Shell_NotifyIconW(operation, &data) != FALSE;
    }

    void menu(POINT at) {
        const HMENU popup = CreatePopupMenu();
        if (!popup) return;
        if (at.x == -1 && at.y == -1) GetCursorPos(&at);
        AppendMenuW(popup, MF_STRING, toggleRug, settings_.visible ? L"&Hide rug" : L"&Show rug");
        AppendMenuW(popup, MF_STRING, resetRug, L"&Reset placement");
        AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(popup, MF_STRING | (resizeMode_ ? MF_CHECKED : 0), resizeMode, L"Resize &handles");
        AppendMenuW(popup, MF_STRING | (settings_.lockAspect ? MF_CHECKED : 0), lockAspect, L"Loc&k aspect ratio");
        const HMENU dimensions = CreatePopupMenu();
        if (dimensions) {
            AppendMenuW(dimensions, MF_STRING, growRug, L"&Increase size");
            AppendMenuW(dimensions, MF_STRING, shrinkRug, L"&Decrease size");
            AppendMenuW(dimensions, MF_STRING, fitRug, L"&Fit to display");
            AppendMenuW(dimensions, MF_STRING, exactRug, L"&Width and height...");
            AppendMenuW(dimensions, MF_STRING, defaultRugSize, L"Reset to &default size");
            AppendMenuW(dimensions, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(dimensions, MF_STRING, smallSize, L"&Small rug");
            AppendMenuW(dimensions, MF_STRING, mediumSize, L"&Medium rug");
            AppendMenuW(dimensions, MF_STRING, largeSize, L"&Large rug");
            if (!AppendMenuW(popup, MF_POPUP, reinterpret_cast<UINT_PTR>(dimensions), L"Rug &size")) {
                DestroyMenu(dimensions);
            }
        }
        AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(popup, MF_STRING | (settings_.texture == 0 ? MF_CHECKED : 0), garnet, L"&Garnet Kilim");
        AppendMenuW(popup, MF_STRING | (settings_.texture == 1 ? MF_CHECKED : 0), indigo, L"&Indigo Loom");
        AppendMenuW(popup, MF_STRING | (settings_.texture == 2 ? MF_CHECKED : 0), oat, L"&Oat Herringbone");
        AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(popup, MF_STRING | (settings_.shadows ? MF_CHECKED : 0), toggleShadows, L"Sha&dows");
        AppendMenuW(popup, MF_STRING | (settings_.icons ? MF_CHECKED : 0), toggleIcons, L"&Icon bumps");
        AppendMenuW(popup, MF_STRING, customIcons, settings_.customIcons
            ? L"Restore &Explorer icons" : L"Arrange icons &freely");
        AppendMenuW(popup, MF_STRING | (settings_.allDisplays ? MF_CHECKED : 0),
            toggleDisplays, L"&All displays");
        AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(popup, MF_STRING | (ShortcutRegistration().status() == ShortcutStatus::enabled ? MF_CHECKED : 0),
            toggleStartup, L"Launch Road Rug at Windows startup");
        AppendMenuW(popup, MF_STRING, openSettings, L"&Settings...");
        AppendMenuW(popup, MF_STRING, quit, L"&Quit Road Rug");
        SetForegroundWindow(window_);
        const auto command = static_cast<UINT>(TrackPopupMenuEx(popup,
            TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, at.x, at.y, window_, nullptr));
        PostMessageW(window_, WM_NULL, 0, 0);
        DestroyMenu(popup);
        if (command) change(command, at);
        if (trayAdded_) tray(NIM_SETFOCUS);
    }

    Scene* sceneAt(POINT screen) const {
        if (scenes_.empty()) return nullptr;
        const auto display = MonitorFromPoint(screen, MONITOR_DEFAULTTONEAREST);
        const auto found = std::ranges::find_if(scenes_, [&](const auto& scene) {
            return scene->monitor().handle == display;
        });
        return (found == scenes_.end() ? scenes_.front() : *found).get();
    }

    void setStartup(bool enable) {
        const ShortcutRegistration startup;
        if (!startup.setEnabled(enable)) {
            store_.log("Startup shortcut update failed");
            MessageBoxW(window_, startupStatusText(startup.status()), L"Could not change Road Rug startup",
                MB_OK | MB_ICONWARNING);
        } else {
            store_.log(enable ? "Startup shortcut enabled" : "Startup shortcut disabled");
        }
    }

    void preferences() {
        if (dialog_) {
            if (dialog_->window) SetForegroundWindow(dialog_->window);
            return;
        }
        Preferences data{settings_, ShortcutRegistration().status(), store_};
        dialog_ = &data;
        const bool applied = editPreferences(instance_, window_, data);
        dialog_ = nullptr;
        if (!applied) return;
        if (data.resetAll) {
            if (customLayer_) customLayer_->suspend();
            customLayer_.reset();
            customReady_ = false;
            scenes_.clear();
            icons_.clear();
            store_.reset();
            settings_ = store_.state().settings;
            resizeMode_ = settings_.resizeHandles;
            scanTick_ = 0;
            refreshShell();
            flushConfiguration(true);
            return;
        }
        if (data.registerStartup != (data.startup == ShortcutStatus::enabled)) setStartup(data.registerStartup);
        if (data.settings.persistIcons != settings_.persistIcons && customLayer_ && !customLayer_->busy()) {
            customLayer_.reset();
            customReady_ = false;
        }
        if (data.settings.customIcons != settings_.customIcons || data.settings.icons != settings_.icons) {
            scanTick_ = 0;
            icons_.clear();
            for (auto& scene : scenes_) scene->setIcons({});
        }
        settings_ = data.settings;
        resizeMode_ = settings_.resizeHandles;
        if (resizeMode_) settings_.visible = true;
        store_.setSettings(settings_);
        refreshShell();
        for (auto& scene : scenes_) {
            if (data.resetDimensions) scene->setPreset(settings_.size);
            if (data.resetPosition) scene->reset();
            scene->setStyle(settings_);
            scene->setResizeMode(resizeMode_, settings_.lockAspect);
        }
        ordered_ = orderScenes();
        if (!updateTimer()) PostQuitMessage(1);
    }

    void change(UINT command, POINT at = {}) {
        switch (command) {
        case toggleStartup:
            setStartup(ShortcutRegistration().status() != ShortcutStatus::enabled);
            return;
        case openSettings: preferences(); return;
        case quit: PostQuitMessage(0); return;
        case resetRug:
            for (auto& scene : scenes_) scene->reset();
            return;
        case toggleRug: settings_.visible = !settings_.visible; break;
        case toggleDisplays: settings_.allDisplays = !settings_.allDisplays; break;
        case resizeMode:
            resizeMode_ = !resizeMode_;
            settings_.resizeHandles = resizeMode_;
            if (resizeMode_) settings_.visible = true;
            for (auto& scene : scenes_) scene->setResizeMode(resizeMode_, settings_.lockAspect);
            break;
        case lockAspect:
            settings_.lockAspect = !settings_.lockAspect;
            for (auto& scene : scenes_) scene->setResizeMode(resizeMode_, settings_.lockAspect);
            break;
        case shrinkRug:
        case growRug:
        case fitRug:
        case exactRug:
        case defaultRugSize:
            if (auto* scene = sceneAt(at)) {
                if (command == exactRug) {
                    DimensionsDialog input{scene->dimensions(), scene->area(), {}, settings_.lockAspect};
                    const auto monitor = scene->monitor().device;
                    if (DialogBoxParamW(instance_, MAKEINTRESOURCEW(202), window_, dimensionsDialogProc,
                        reinterpret_cast<LPARAM>(&input)) == IDOK) {
                        const auto current = std::ranges::find_if(scenes_, [&](const auto& candidate) {
                            return candidate->monitor().device == monitor;
                        });
                        if (current != scenes_.end()) (*current)->setDimensions(input.result);
                    }
                } else if (command == fitRug) scene->fit();
                else if (command == defaultRugSize) scene->setPreset(settings_.size);
                else scene->adjustSize(command == growRug ? 1.15f : 1.0f / 1.15f);
            }
            break;
        case toggleShadows:
            settings_.shadows = !settings_.shadows;
            for (auto& scene : scenes_) scene->setStyle(settings_);
            break;
        case garnet:
        case indigo:
        case oat:
            settings_.texture = static_cast<int>(command - garnet);
            for (auto& scene : scenes_) scene->setStyle(settings_);
            break;
        case toggleIcons:
            settings_.icons = !settings_.icons;
            icons_.clear();
            for (auto& scene : scenes_) scene->setIcons({});
            scanTick_ = 0;
            break;
        case customIcons:
            settings_.customIcons = !settings_.customIcons;
            scanTick_ = 0;
            icons_.clear();
            for (auto& scene : scenes_) scene->setIcons({});
            refreshShell();
            if (settings_.customIcons && !customReady_) {
                settings_.customIcons = false;
                refreshShell();
                MessageBoxW(window_, L"Windows did not make its desktop icon view available.",
                    L"Under the Rug", MB_OK | MB_ICONINFORMATION);
            }
            break;
        case smallSize:
        case mediumSize:
        case largeSize:
            settings_.size = static_cast<int>(command - smallSize);
            for (auto& scene : scenes_) scene->setPreset(settings_.size);
            break;
        default: return;
        }
        store_.setSettings(settings_);
        refreshShell();
    }

    HINSTANCE instance_;
    HWND window_{}, fixture_{}, anchor_{};
    bool smoke_, liveShell_, iconSmoke_, trayAdded_{}, trayVersion4_{}, ordered_{}, animating_{}, recovered_{},
        scanReceived_{}, customReady_{}, nativeInitiallyVisible_{}, resizeMode_{}, storageWarning_{},
        showSettingsOnLaunch_{};
    UINT taskbarCreated_{}, scanTick_{};
    unsigned animationFrames_{}, liveStartAttempts_{};
    ConfigurationStore store_;
    Settings settings_;
    Preferences* dialog_{};
    IconScanner scanner_;
    std::unique_ptr<IconLayer> customLayer_;
    std::vector<Icon> icons_;
    std::optional<IconScan> nativeLayoutBefore_;
    std::vector<std::unique_ptr<Scene>> scenes_;
    std::vector<HWND> windows_;
    Clock::time_point lastFrame_;
    std::chrono::duration<double> remaining_{};
};

struct InstanceLock {
    HANDLE handle;
    ~InstanceLock() { if (handle) CloseHandle(handle); }
};

} // namespace

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int) try {
    if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)) return 1;
    int count{};
    auto* values = CommandLineToArgvW(GetCommandLineW(), &count);
    const std::unique_ptr<void, decltype(&LocalFree)> arguments(values, LocalFree);
    if (!values || count < 1) return 1;
    const std::wstring_view command(count > 1 ? values[1] : L"");
    if (command == L"--watch-icons" && count == 7) {
        std::wstring watcher;
        for (int index = 2; index < count; ++index) {
            if (!watcher.empty()) watcher.push_back(L' ');
            watcher.append(values[index]);
        }
        return watchNativeIcons(watcher);
    }
    if (count > 2) return 2;
    const bool iconSmoke = command == L"--icon-mode-smoke-test";
    const bool liveShell = iconSmoke || command == L"--shell-smoke-test";
    const bool smoke = liveShell || command == L"--smoke-test";
    if (command == L"--quit" || command == L"--quit-installed") {
        const bool installed = command == L"--quit-installed";
        return requestExisting(InstanceAction::quit, installed, installed) == InstanceResult::rejected ? 1 : 0;
    }
    struct OleScope {
        HRESULT result{OleInitialize(nullptr)};
        ~OleScope() { if (SUCCEEDED(result)) OleUninitialize(); }
    } ole;
    if (FAILED(ole.result)) return 1;
    if (command == L"--enable-startup" || command == L"--disable-startup") {
        const bool enable = command == L"--enable-startup";
        return ShortcutRegistration().setEnabled(enable, !enable) ? 0 : 1;
    }
    if (command == L"--startup-state") {
        const auto state = ShortcutRegistration().status();
        return state == ShortcutStatus::enabled ? 0 : (state == ShortcutStatus::unavailable ? 1 : 2);
    }
    if (command == L"--enable-desktop-shortcut" || command == L"--disable-desktop-shortcut") {
        const bool enable = command == L"--enable-desktop-shortcut";
        return ShortcutRegistration(ShortcutFolder::desktop).setEnabled(enable, !enable) ? 0 : 1;
    }
    if (command == L"--remove-settings") {
        const InstanceLock lock{CreateMutexW(nullptr, FALSE, instanceMutex)};
        if (!lock.handle || GetLastError() == ERROR_ALREADY_EXISTS) return 1;
        if (!ConfigurationStore::removeSavedFiles(configurationFolder())) return 1;
        return removeLegacySettings() ? 0 : 1;
    }
    const bool automatic = command == L"--startup";
    const bool settings = command == L"--settings";
    if (!command.empty() && !automatic && !smoke && !settings) return 2;
    const InstanceLock lock{smoke ? nullptr : CreateMutexW(nullptr, FALSE, instanceMutex)};
    if (!smoke && lock.handle && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (automatic) return 0;
        for (int attempt = 0; attempt < 12; ++attempt) {
            const auto result = requestExisting(settings ? InstanceAction::settings : InstanceAction::show);
            if (result != InstanceResult::missing) return result == InstanceResult::accepted ? 0 : 1;
            Sleep(50);
        }
        return 1;
    }
    if (!smoke && !lock.handle) return 1;
    return Application(instance, smoke, liveShell, iconSmoke, automatic, settings).run();
} catch (const std::exception&) {
    return 1;
}
