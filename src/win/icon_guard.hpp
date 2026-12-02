#pragma once

#include <windows.h>
#include <string_view>

namespace rug::win {

class NativeIconGuard {
public:
    NativeIconGuard() = default;
    ~NativeIconGuard();
    NativeIconGuard(const NativeIconGuard&) = delete;
    NativeIconGuard& operator=(const NativeIconGuard&) = delete;
    bool cover(HWND view);
    void restore();
    HWND view() const { return view_; }

private:
    HWND view_{};
    DWORD owner_{};
    HANDLE restoreEvent_{}, process_{};
};

int watchNativeIcons(std::wstring_view arguments);

} // namespace rug::win
