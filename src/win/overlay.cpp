#include "win/overlay.hpp"

#include <shellscalingapi.h>

#include <algorithm>
#include <cstring>
#include <exception>

namespace rug::win {
namespace {

constexpr wchar_t overlayClass[] = L"UnderTheRug.Layer";

std::wstring monitorIdentity(LPCWSTR gdi) {
    for (DWORD index = 0; index < 32; ++index) {
        DISPLAY_DEVICEW device{};
        device.cb = sizeof(device);
        if (!EnumDisplayDevicesW(gdi, index, &device, EDD_GET_DEVICE_INTERFACE_NAME)) break;
        if ((device.StateFlags & DISPLAY_DEVICE_ACTIVE) && device.DeviceID[0]) return device.DeviceID;
    }
    return {};
}

BOOL CALLBACK collectMonitor(HMONITOR handle, HDC, LPRECT, LPARAM data) try {
    auto& output = *reinterpret_cast<std::vector<Monitor>*>(data);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(handle, &info) && !IsRectEmpty(&info.rcWork)) {
        UINT x{}, y{};
        const UINT dpi = SUCCEEDED(GetDpiForMonitor(handle, MDT_EFFECTIVE_DPI, &x, &y)) && x
            ? x : 96;
        output.push_back({handle, info.rcWork, dpi, (info.dwFlags & MONITORINFOF_PRIMARY) != 0, info.szDevice,
            monitorIdentity(info.szDevice)});
    }
    return TRUE;
} catch (const std::exception&) {
    return FALSE;
}

struct DesktopSearch {
    DWORD pid;
    HWND found{};
};

BOOL CALLBACK findDesktopView(HWND hwnd, LPARAM data) {
    auto& search = *reinterpret_cast<DesktopSearch*>(data);
    DWORD pid{};
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != search.pid) return TRUE;
    wchar_t name[32]{};
    GetClassNameW(hwnd, name, static_cast<int>(std::size(name)));
    if ((!lstrcmpW(name, L"WorkerW") || !lstrcmpW(name, L"Progman")) &&
        IsWindowVisible(hwnd) && FindWindowExW(hwnd, nullptr, L"SHELLDLL_DefView", nullptr)) {
        search.found = hwnd;
        return FALSE;
    }
    return TRUE;
}

HWND visibleAbove(HWND hwnd) {
    for (int visited = 0; hwnd && visited < 4096; ++visited) {
        hwnd = GetWindow(hwnd, GW_HWNDPREV);
        if (IsWindowVisible(hwnd)) return hwnd;
    }
    return nullptr;
}

} // namespace

bool orderedAbove(HWND anchor, std::span<const HWND> frontToBack) {
    for (auto it = frontToBack.rbegin(); it != frontToBack.rend(); ++it) {
        anchor = visibleAbove(anchor);
        if (anchor != *it) return false;
    }
    return true;
}

std::vector<Monitor> monitors() {
    std::vector<Monitor> result;
    if (!EnumDisplayMonitors(nullptr, nullptr, collectMonitor, reinterpret_cast<LPARAM>(&result))) result.clear();
    return result;
}

std::wstring_view monitorKey(const Monitor& monitor) {
    return monitor.identity.empty() ? monitor.device : monitor.identity;
}

bool matchesMonitor(const Monitor& monitor, std::wstring_view key) {
    return !key.empty() && (key == monitorKey(monitor) || key == monitor.device);
}

HWND desktopAnchor() {
    const HWND shell = GetShellWindow();
    DWORD shellPid{};
    if (!shell || !GetWindowThreadProcessId(shell, &shellPid) || !shellPid) return nullptr;
    DesktopSearch search{shellPid};
    EnumWindows(findDesktopView, reinterpret_cast<LPARAM>(&search));
    if (search.found) return search.found;
    return IsWindowVisible(shell) ? shell : nullptr;
}

bool placeAbove(HWND anchor, std::span<const HWND> frontToBack) {
    if (!IsWindowVisible(anchor)) return false;
    if (orderedAbove(anchor, frontToBack)) return true;
    HWND previous = visibleAbove(anchor);
    while (previous && std::ranges::find(frontToBack, previous) != frontToBack.end()) {
        previous = visibleAbove(previous);
    }
    if (!previous || (GetWindowLongPtrW(previous, GWL_EXSTYLE) & WS_EX_TOPMOST)) {
        // HWND_NOTOPMOST is a no-op for a window already in the normal band.
        // HWND_TOP moves a non-topmost window to the front of that band.
        previous = HWND_TOP;
    }
    constexpr UINT flags = SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOMOVE |
        SWP_NOOWNERZORDER | SWP_SHOWWINDOW;
    for (const HWND window : frontToBack) {
        if (!SetWindowPos(window, previous, 0, 0, 0, 0, flags)) return false;
        previous = window;
    }
    return IsWindowVisible(anchor) && orderedAbove(anchor, frontToBack);
}

LayeredWindow::~LayeredWindow() {
    if (handle_) DestroyWindow(handle_);
    if (dib_) {
        SelectObject(dc_, original_);
        DeleteObject(dib_);
    }
    if (dc_) DeleteDC(dc_);
}

bool LayeredWindow::create(HINSTANCE instance, bool clickThrough, OverlayEvents* events, bool focusable) {
    if (handle_ || dc_) return false;
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.lpszClassName = overlayClass;
    cls.lpfnWndProc = procedure;
    cls.style = CS_DBLCLKS;
    cls.hCursor = LoadCursorW(nullptr, IDC_HAND);
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    dc_ = CreateCompatibleDC(nullptr);
    if (!dc_) return false;
    const DWORD ex = WS_EX_TOOLWINDOW | WS_EX_LAYERED | (focusable ? 0 : WS_EX_NOACTIVATE) |
        (clickThrough ? WS_EX_TRANSPARENT : 0);
    handle_ = CreateWindowExW(ex, overlayClass, L"Under the Rug", WS_POPUP,
        0, 0, 1, 1, nullptr, nullptr, instance, events);
    return handle_ != nullptr;
}

bool LayeredWindow::reserve(int width, int height) {
    if (width <= stride_ && height <= rows_) return true;
    int stride = std::max(stride_, (width + 63) & ~63);
    int rows = std::max(rows_, (height + 63) & ~63);
    if (static_cast<std::size_t>(stride) * rows > maxLayerPixels) {
        stride = width;
        rows = height;
    }
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = stride;
    info.bmiHeader.biHeight = -rows;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits{};
    const HBITMAP dib = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib) return false;
    const HGDIOBJ replaced = SelectObject(dc_, dib);
    if (!replaced || replaced == HGDI_ERROR) {
        DeleteObject(dib);
        return false;
    }
    if (dib_) DeleteObject(dib_);
    else original_ = replaced;
    dib_ = dib;
    pixels_ = static_cast<std::uint32_t*>(bits);
    stride_ = stride;
    rows_ = rows;
    return true;
}

bool LayeredWindow::present(RECT bounds, std::span<const std::uint32_t> pixels) {
    const auto width = static_cast<std::int64_t>(bounds.right) - bounds.left;
    const auto height = static_cast<std::int64_t>(bounds.bottom) - bounds.top;
    if (!handle_ || width <= 0 || height <= 0 || width > 16384 || height > 16384 ||
        width * height > static_cast<std::int64_t>(maxLayerPixels) ||
        pixels.size() != static_cast<std::size_t>(width * height)) return false;
    // Flush submissions that may still reference this selected GDI bitmap.
    GdiFlush();
    if (!reserve(static_cast<int>(width), static_cast<int>(height))) return false;
    const auto rowBytes = static_cast<std::size_t>(width) * sizeof(pixels_[0]);
    for (std::int64_t y = 0; y < height; ++y) {
        std::memcpy(pixels_ + y * stride_, pixels.data() + y * width, rowBytes);
    }
    POINT dst{bounds.left, bounds.top};
    POINT src{};
    SIZE size{static_cast<LONG>(width), static_cast<LONG>(height)};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    return UpdateLayeredWindow(handle_, nullptr, &dst, &size, dc_, &src, 0, &blend, ULW_ALPHA) != FALSE;
}

void LayeredWindow::hide() const {
    if (handle_ && IsWindowVisible(handle_)) ShowWindow(handle_, SW_HIDE);
}

LRESULT CALLBACK LayeredWindow::procedure(HWND hwnd, UINT id, WPARAM wparam, LPARAM lparam) {
    if (id == WM_NCCREATE) {
        const auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    if (id == WM_MOUSEACTIVATE && (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE)) {
        return MA_NOACTIVATE;
    }
    if (id == WM_ERASEBKGND) return 1;
    if (auto* events = reinterpret_cast<OverlayEvents*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA))) {
        try {
            return events->message(hwnd, id, wparam, lparam);
        } catch (const std::exception&) {
            PostQuitMessage(1);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, id, wparam, lparam);
}

} // namespace rug::win
