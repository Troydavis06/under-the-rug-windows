#include "win/icon_guard.hpp"
#include "win/desktop.hpp"

#include <array>
#include <commctrl.h>
#include <memory>
#include <sstream>
#include <vector>

namespace rug::win {
namespace {

struct Close {
    void operator()(void* value) const { if (value) CloseHandle(value); }
};
using Handle = std::unique_ptr<void, Close>;

bool sameView(HWND view, DWORD owner, bool testFixture) {
    wchar_t type[40]{};
    DWORD actual{};
    return owner && GetWindowThreadProcessId(view, &actual) && actual == owner &&
        GetClassNameW(view, type, static_cast<int>(std::size(type))) && !lstrcmpW(type, WC_LISTVIEWW) &&
        (testFixture || nativeIconWindow(desktopAnchor()) == view);
}

bool setVisible(HWND view, bool visible) {
    if (!!IsWindowVisible(view) == visible) return true;
    const int operation = visible ? SW_SHOWNOACTIVATE : SW_HIDE;
    if (GetWindowThreadProcessId(view, nullptr) == GetCurrentThreadId()) {
        ShowWindow(view, operation);
        return !!IsWindowVisible(view) == visible;
    }
    if (!ShowWindowAsync(view, operation)) return false;
    for (int i = 0; i < 20; ++i) {
        if (!!IsWindowVisible(view) == visible) return true;
        Sleep(5);
    }
    return !!IsWindowVisible(view) == visible;
}

} // namespace

NativeIconGuard::~NativeIconGuard() { restore(); }

bool NativeIconGuard::cover(HWND view) {
    if (view_ == view && ownerProcess_ && WaitForSingleObject(ownerProcess_.get(), 0) == WAIT_TIMEOUT &&
        sameView(view_, owner_, testFixture_)) {
        if (!process_ && !IsWindowVisible(view)) return true;
        if (process_ && WaitForSingleObject(process_, 0) == WAIT_TIMEOUT) return setVisible(view, false);
    }
    restore();
    DWORD owner{};
    if (!GetWindowThreadProcessId(view, &owner) || !sameView(view, owner, testFixture_)) return false;
    auto ownerProcess = kernelHandle(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, TRUE, owner));
    if (!ownerProcess || WaitForSingleObject(ownerProcess.get(), 0) != WAIT_TIMEOUT) return false;
    if (!IsWindowVisible(view)) {
        view_ = view;
        owner_ = owner;
        ownerProcess_ = std::move(ownerProcess);
        return true;
    }

    SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
    const Handle parent(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, TRUE, GetCurrentProcessId()));
    Handle restoreEvent(CreateEventW(&security, TRUE, FALSE, nullptr));
    const Handle ready(CreateEventW(&security, TRUE, FALSE, nullptr));
    if (!parent || !restoreEvent || !ready) return false;
    std::array<wchar_t, 32768> exe{};
    const DWORD copied = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
    if (!copied || copied == exe.size()) return false;
    const auto value = [](const void* handle) { return std::to_wstring(reinterpret_cast<UINT_PTR>(handle)); };
    std::wstring command = L"\"" + std::wstring(exe.data(), copied) + L"\" --watch-icons " +
        value(parent.get()) + L" " + value(restoreEvent.get()) + L" " + value(ready.get()) + L" " +
        value(view) + L" " + value(ownerProcess.get());
    SIZE_T bytes{};
    InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
    if (!bytes) return false;
    std::vector<std::byte> attributes(bytes);
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
    startup.StartupInfo.wShowWindow = SW_HIDE;
    startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    if (!InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &bytes)) return false;
    auto handles = std::array{parent.get(), restoreEvent.get(), ready.get(), ownerProcess.get()};
    PROCESS_INFORMATION result{};
    const bool launched = UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
        handles.data(), sizeof(handles), nullptr, nullptr) && CreateProcessW(exe.data(), command.data(),
        nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, nullptr,
        &startup.StartupInfo, &result);
    DeleteProcThreadAttributeList(startup.lpAttributeList);
    if (!launched) return false;
    const Handle thread(result.hThread);
    Handle process(result.hProcess);
    if (WaitForSingleObject(ready.get(), 1200) != WAIT_OBJECT_0) {
        SetEvent(restoreEvent.get());
        return false;
    }
    view_ = view;
    owner_ = owner;
    ownerProcess_ = std::move(ownerProcess);
    process_ = process.release();
    restoreEvent_ = restoreEvent.release();
    if (setVisible(view, false)) return true;
    restore();
    return false;
}

void NativeIconGuard::restore() {
    if (restoreEvent_) {
        SetEvent(restoreEvent_);
        if (ownerProcess_ && WaitForSingleObject(ownerProcess_.get(), 0) == WAIT_TIMEOUT &&
            sameView(view_, owner_, testFixture_)) setVisible(view_, true);
        WaitForSingleObject(process_, 175);
        CloseHandle(restoreEvent_);
        CloseHandle(process_);
    }
    restoreEvent_ = nullptr;
    process_ = nullptr;
    view_ = nullptr;
    owner_ = 0;
    ownerProcess_.reset();
}

int watchNativeIcons(std::wstring_view arguments, bool testFixture) {
    std::wistringstream input{std::wstring(arguments)};
    UINT_PTR parent{}, restore{}, ready{}, window{}, ownerHandle{};
    if (!(input >> parent >> restore >> ready >> window >> ownerHandle) ||
        (input >> std::ws, !input.eof())) return 1;
    const Handle parentProcess(reinterpret_cast<HANDLE>(parent));
    const Handle restoreEvent(reinterpret_cast<HANDLE>(restore));
    const Handle readyEvent(reinterpret_cast<HANDLE>(ready));
    const Handle ownerProcess(reinterpret_cast<HANDLE>(ownerHandle));
    const HWND view = reinterpret_cast<HWND>(window);
    const DWORD owner = GetProcessId(ownerProcess.get());
    if (!GetProcessId(parentProcess.get()) || WaitForSingleObject(ownerProcess.get(), 0) != WAIT_TIMEOUT ||
        !sameView(view, owner, testFixture) || !SetEvent(readyEvent.get())) return 1;
    auto handles = std::vector{parentProcess.get(), restoreEvent.get()};
    if (GetProcessId(parentProcess.get()) != owner) handles.push_back(ownerProcess.get());
    const DWORD completed = WaitForMultipleObjects(static_cast<DWORD>(handles.size()), handles.data(), FALSE, INFINITE);
    if (completed == WAIT_OBJECT_0 + 2) return 0;
    if (completed != WAIT_OBJECT_0 && completed != WAIT_OBJECT_0 + 1) return 1;
    return WaitForSingleObject(ownerProcess.get(), 0) == WAIT_TIMEOUT &&
        sameView(view, owner, testFixture) && !setVisible(view, true) ? 1 : 0;
}

} // namespace rug::win
