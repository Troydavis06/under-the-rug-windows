#pragma once

#include <windows.h>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rug::win {

inline constexpr std::size_t maxLayerPixels = 32u * 1024 * 1024;
struct Monitor {
    HMONITOR handle{};
    RECT work{};
    UINT dpi{96};
    bool primary{};
    std::wstring device{};
    std::wstring identity{};
};

std::vector<Monitor> monitors();
std::wstring_view monitorKey(const Monitor& monitor);
bool matchesMonitor(const Monitor& monitor, std::wstring_view key);
HWND desktopAnchor();
bool orderedAbove(HWND anchor, std::span<const HWND> frontToBack);
bool placeAbove(HWND anchor, std::span<const HWND> frontToBack);

class OverlayEvents {
public:
    virtual ~OverlayEvents() = default;
    virtual LRESULT message(HWND window, UINT id, WPARAM wparam, LPARAM lparam) = 0;
};

class LayeredWindow {
public:
    LayeredWindow() = default;
    ~LayeredWindow();
    LayeredWindow(const LayeredWindow&) = delete;
    LayeredWindow& operator=(const LayeredWindow&) = delete;

    bool create(HINSTANCE instance, bool clickThrough, OverlayEvents* events = nullptr, bool focusable = false);
    bool present(RECT bounds, std::span<const std::uint32_t> pixels);
    void hide() const;
    HWND handle() const { return handle_; }

private:
    bool reserve(int width, int height);
    static LRESULT CALLBACK procedure(HWND hwnd, UINT id, WPARAM wparam, LPARAM lparam);

    HWND handle_{};
    HDC dc_{};
    HBITMAP dib_{};
    HGDIOBJ original_{};
    std::uint32_t* pixels_{};
    int stride_{};
    int rows_{};
};

} // namespace rug::win
