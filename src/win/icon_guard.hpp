#pragma once

#include <windows.h>
#include <string_view>
#include "win/handles.hpp"

namespace rug::win {

class NativeIconGuard {
public:
    explicit NativeIconGuard(bool testFixture = false) : testFixture_(testFixture) {}
    ~NativeIconGuard();
    NativeIconGuard(const NativeIconGuard&) = delete;
    NativeIconGuard& operator=(const NativeIconGuard&) = delete;
    bool cover(HWND view);
    void restore();
    HWND view() const { return view_; }

private:
    HWND view_{};
    DWORD owner_{};
    KernelHandle ownerProcess_;
    HANDLE restoreEvent_{}, process_{};
    bool testFixture_{};
};

int watchNativeIcons(std::wstring_view arguments, bool testFixture = false);

} // namespace rug::win
