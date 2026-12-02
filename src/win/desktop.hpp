#pragma once

#include "cloth.hpp"
#include "win/overlay.hpp"

#include <memory>
#include <optional>
#include <thread>

namespace rug::win {

struct Icon {
    POINT center{};
    int size{};
    std::wstring identity{};
    unsigned stack{1};
};

struct IconScan {
    HWND anchor{};
    std::vector<Icon> icons;
};

struct IconScanFailure {
    const char* operation{"none"};
    HRESULT error{S_OK};
};

// A null result means Explorer failed to answer. An empty result means it replied
// and there are no visible icons.
HWND nativeIconWindow(HWND anchor);
std::optional<DWORD> nativeIconFlags();
std::optional<IconScan> scanDesktopIcons(HWND anchor, IconScanFailure* failure = nullptr,
    bool readIdentities = false);
std::vector<Bump> monitorBumps(const Monitor& monitor, std::span<const Icon> icons);
Vec2 rugPlacement(Vec2 area, Vec2 size, std::span<const Bump> bumps);

class IconScanner {
public:
    IconScanner();
    ~IconScanner();
    void request(HWND anchor);
    std::optional<IconScan> take();

private:
    struct State;
    std::shared_ptr<State> state_;
    std::jthread worker_;
};

} // namespace rug::win
