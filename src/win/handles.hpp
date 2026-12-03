#pragma once
#include <windows.h>
#include <memory>

namespace rug::win {
struct CloseKernelHandle {
    void operator()(void* handle) const { if (handle && handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
};
using KernelHandle = std::unique_ptr<void, CloseKernelHandle>;
inline KernelHandle kernelHandle(HANDLE handle) {
    return KernelHandle(handle == INVALID_HANDLE_VALUE ? nullptr : handle);
}
}
