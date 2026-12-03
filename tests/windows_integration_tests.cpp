#include "win/icon_guard.hpp"
#include "win/icon_layout.hpp"
#include "win/instance.hpp"
#include "win/startup.hpp"
#include "win/settings.hpp"
#include "win/shell_item.hpp"

#include <commctrl.h>
#include <ole2.h>
#include <shlobj.h>
#include <wrl/client.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {

using namespace rug::win;
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
constexpr wchar_t fixtureTitle[] = L"Road Rug disposable icon view";

void require(bool result, const char* failure) {
    if (!result) throw std::runtime_error(failure);
}

struct HandleCloser { void operator()(void* p) const { if (p) CloseHandle(p); } };
using Handle = std::unique_ptr<void, HandleCloser>;

struct TestWindow {
    HWND hwnd{};
    explicit TestWindow(bool visible) : hwnd(CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, WC_LISTVIEWW,
        fixtureTitle, WS_POPUP | LVS_ICON | (visible ? WS_VISIBLE : 0),
        64, 64, 2, 2, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr)) {}
    ~TestWindow() { if (hwnd) DestroyWindow(hwnd); }
};

bool waitUntil(const auto& condition) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!condition()) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 12, QS_ALLINPUT);
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    return true;
}

std::wstring executable() {
    std::array<wchar_t, 32768> path{};
    const auto size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!size || size == path.size()) throw std::runtime_error("could not resolve test executable");
    return {path.data(), size};
}

Handle startHolder(HWND fixture) {
    const auto path = executable();
    auto command = L"\"" + path + L"\" --holder " + std::to_wstring(reinterpret_cast<UINT_PTR>(fixture));
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION result{};
    require(CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
        nullptr, nullptr, &startup, &result) != FALSE, "could not start disposable guard owner");
    const Handle thread(result.hThread);
    return Handle(result.hProcess);
}

void guardRecovery() {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES};
    require(InitCommonControlsEx(&controls) != FALSE, "ListView class failed to initialize");
    TestWindow original(true), prehidden(false);
    require(original.hwnd && prehidden.hwnd, "could not create disposable icon views");
    NativeIconGuard guard(true);
    NativeIconGuard productionGuard;
    require(!productionGuard.cover(original.hwnd) && !productionGuard.cover(nullptr),
        "production guard accepted a non-Explorer fixture");
    require(!isProductPeer(original.hwnd) && !isProductPeer(nullptr), "IPC accepted an unrelated process or invalid HWND");
    const DWORD good = static_cast<DWORD>(InstanceAction::settings), bad = 64;
    require(decodeInstanceAction(protocolId, std::as_bytes(std::span{&good, 1})) == InstanceAction::settings &&
        !decodeInstanceAction(protocolId, std::as_bytes(std::span{&bad, 1})) &&
        !decodeInstanceAction(protocolId, {}) && !decodeInstanceAction(0, std::as_bytes(std::span{&good, 1})),
        "IPC protocol accepted a malformed packet");
    require(guard.cover(prehidden.hwnd), "pre-hidden state rejected");
    guard.restore();
    require(!IsWindowVisible(prehidden.hwnd), "guard revealed a user-hidden view");
    require(guard.cover(original.hwnd) && !IsWindowVisible(original.hwnd), "guard did not cover the view");
    DestroyWindow(original.hwnd);
    original.hwnd = nullptr;
    TestWindow replacement(true);
    require(replacement.hwnd && guard.cover(replacement.hwnd) && !IsWindowVisible(replacement.hwnd),
        "guard did not reattach to the replacement view");
    guard.restore();
    require(IsWindowVisible(replacement.hwnd) && !IsWindowVisible(prehidden.hwnd),
        "normal restoration did not preserve the original visibility");

    const auto owner = startHolder(replacement.hwnd);
    const bool covered = waitUntil([&] {
        return !IsWindowVisible(replacement.hwnd) || WaitForSingleObject(owner.get(), 0) == WAIT_OBJECT_0;
    }) && !IsWindowVisible(replacement.hwnd);
    const bool stopped = TerminateProcess(owner.get(), 73) != FALSE;
    require(covered && stopped, "disposable owner did not cover the tested view");
    require(waitUntil([&] { return IsWindowVisible(replacement.hwnd) != FALSE; }),
        "separate watchdog did not restore the view after a process crash");
    std::cout << "Pre-hidden state, shell replacement, explicit restoration and crashed-owner restoration passed\n";
}

struct Workspace {
    fs::path folder;
    Workspace() : folder(fs::current_path() /
        ("road-rug-fixture-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()))) {
        require(fs::create_directory(folder), "could not create disposable Shell fixture");
    }
    ~Workspace() {
        std::error_code ignored;
        fs::remove(folder / "Drop Target" / "Drag Source.txt", ignored);
        fs::remove(folder / "Drop Target", ignored);
        fs::remove(folder / "Drag Source.txt", ignored);
        fs::remove(folder / "Road Rug.lnk", ignored);
        fs::remove(folder / "UnderTheRug.exe", ignored);
        fs::remove(folder / "Other" / "UnderTheRug.exe", ignored);
        fs::remove(folder / "Other", ignored);
        for (const auto name : {"Open me.lnk", "opened", "Before", "After"}) fs::remove(folder / name, ignored);
        fs::remove(folder, ignored);
    }
};

void fileOperations() {
    Workspace temporary;
    const auto path = executable();
    const auto link = temporary.folder / L"Open me.lnk";
    const auto marker = temporary.folder / L"opened";
    ComPtr<IShellLinkW> shortcut;
    require(SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(shortcut.GetAddressOf()))), "could not create Shell link");
    const std::wstring args = L"--opened \"" + marker.native() + L"\"";
    require(SUCCEEDED(shortcut->SetPath(path.c_str())) && SUCCEEDED(shortcut->SetArguments(args.c_str())),
        "could not target the disposable link");
    ComPtr<IPersistFile> persistence;
    require(SUCCEEDED(shortcut.As(&persistence)) && SUCCEEDED(persistence->Save(link.c_str(), TRUE)),
        "could not write the disposable link");
    PIDLIST_ABSOLUTE raw{};
    require(SUCCEEDED(SHParseDisplayName(link.c_str(), nullptr, &raw, 0, nullptr)), "link could not be parsed");
    const std::unique_ptr<void, decltype(&CoTaskMemFree)> linkPidl(static_cast<void*>(raw), CoTaskMemFree);
    require(openShellItem(nullptr, reinterpret_cast<PCIDLIST_ABSOLUTE>(linkPidl.get()), true) &&
        waitUntil([&] { return fs::exists(marker); }), "Shell did not open the disposable shortcut");

    const auto before = temporary.folder / L"Before";
    require(fs::create_directory(before), "could not create rename fixture");
    raw = nullptr;
    require(SUCCEEDED(SHParseDisplayName(before.c_str(), nullptr, &raw, 0, nullptr)), "folder could not be parsed");
    const std::unique_ptr<void, decltype(&CoTaskMemFree)> folderPidl(static_cast<void*>(raw), CoTaskMemFree);
    ComPtr<IShellFolder> parent;
    PCUITEMID_CHILD child{};
    require(SUCCEEDED(SHBindToParent(reinterpret_cast<PCIDLIST_ABSOLUTE>(folderPidl.get()),
        IID_PPV_ARGS(parent.GetAddressOf()), &child)), "Shell parent folder unavailable");
    PITEMID_CHILD renamed{};
    require(renameShellItem(*parent.Get(), nullptr, child, LR"(..\Not a name)", &renamed) == E_INVALIDARG &&
        !renamed && fs::is_directory(before), "Shell rename accepted an invalid name component");
    const auto status = renameShellItem(*parent.Get(), nullptr, child, L"After", &renamed);
    const std::unique_ptr<void, decltype(&CoTaskMemFree)> result(static_cast<void*>(renamed), CoTaskMemFree);
    require(SUCCEEDED(status) && !fs::exists(before) && fs::is_directory(temporary.folder / L"After"),
        "Shell rename did not rename the disposable folder");
    std::cout << "Shell default action and native rename passed against disposable workspace items\n";
}

template<class Interface>
ComPtr<Interface> shellObject(const fs::path& path) {
    PIDLIST_ABSOLUTE raw{};
    if (FAILED(SHParseDisplayName(path.c_str(), nullptr, &raw, 0, nullptr))) return {};
    const std::unique_ptr<void, decltype(&CoTaskMemFree)> pidl(static_cast<void*>(raw), CoTaskMemFree);
    ComPtr<IShellFolder> parent;
    PCUITEMID_CHILD child{};
    if (FAILED(SHBindToParent(reinterpret_cast<PCIDLIST_ABSOLUTE>(pidl.get()),
        IID_PPV_ARGS(parent.GetAddressOf()), &child))) return {};
    ComPtr<Interface> result;
    parent->GetUIObjectOf(nullptr, 1, &child, __uuidof(Interface), nullptr,
        reinterpret_cast<void**>(result.GetAddressOf()));
    return result;
}

void dropOperations() {
    Workspace temporary;
    const auto src = temporary.folder / L"Drag Source.txt";
    const auto dest = temporary.folder / L"Drop Target";
    std::ofstream(src) << "Disposable drag and drop test\n";
    require(fs::exists(src) && fs::create_directory(dest), "could not create drag/drop fixtures");
    const auto data = shellObject<IDataObject>(src);
    const auto target = shellObject<IDropTarget>(dest);
    require(data && target, "Shell did not expose the drag object and drop target");
    constexpr POINTL at{};
    DWORD effect = DROPEFFECT_COPY;
    require(SUCCEEDED(target->DragEnter(data.Get(), MK_CONTROL | MK_LBUTTON, at, &effect)) &&
        (effect & DROPEFFECT_COPY), "Shell rejected the disposable drag");
    require(SUCCEEDED(target->Drop(data.Get(), MK_CONTROL, at, &effect)) &&
        waitUntil([&] { return fs::exists(dest / src.filename()); }) && fs::exists(src),
        "Shell did not copy the disposable item into the drop target");
    std::cout << "Shell IDataObject drag, IDropTarget acceptance and file copy passed\n";
}

void registryPersistence() {
    const std::wstring key = L"Software\\UnderTheRug.LayoutTest." + std::to_wstring(GetCurrentProcessId()) +
        L"." + std::to_wstring(GetTickCount64());
    HKEY local{};
    DWORD disposition{};
    require(RegCreateKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, nullptr, REG_OPTION_VOLATILE,
        KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &local, &disposition) == ERROR_SUCCESS,
        "could not create volatile layout fixture");
    RegCloseKey(local);
    require(disposition == REG_CREATED_NEW_KEY, "volatile layout fixture already existed");
    struct RemoveKey {
        const std::wstring& name;
        ~RemoveKey() { RegDeleteKeyW(HKEY_CURRENT_USER, name.c_str()); }
    } remove{key};
    IconLayout layout{{L"Item B", L"Display 1", {44.25f, 91}}, {L"Item A", L"Display 1", {44.25f, 91}}};
    require(saveIconLayout(layout, HKEY_CURRENT_USER, key.c_str()) && loadIconLayout(HKEY_CURRENT_USER, key.c_str()) ==
        layout, "overlap order did not survive a registry reopen");
    const DWORD unrelated = 803;
    require(RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), L"Unrelated", REG_DWORD, &unrelated,
        sizeof(unrelated)) == ERROR_SUCCESS && removeLegacySettings(key.c_str()) &&
        loadIconLayout(HKEY_CURRENT_USER, key.c_str()).empty(), "purge did not remove legacy icon preferences");
    DWORD retained{}, bytes = sizeof(retained);
    require(RegGetValueW(HKEY_CURRENT_USER, key.c_str(), L"Unrelated", RRF_RT_REG_DWORD, nullptr, &retained,
        &bytes) == ERROR_SUCCESS && retained == unrelated, "purge modified unrelated registry data");
    std::cout << "Volatile registry coordinate and stacking persistence passed\n";
}

void startupRegistration() {
    Workspace fixture;
    const auto exe = fixture.folder / L"UnderTheRug.exe";
    const auto other = fixture.folder / L"Other";
    fs::create_directory(other);
    std::ofstream(exe) << "fixture";
    std::ofstream(other / exe.filename()) << "other fixture";
    const ShortcutRegistration startup(fixture.folder, exe), another(fixture.folder, other / exe.filename());
    require(startup.status() == ShortcutStatus::disabled && startup.setEnabled(true) &&
        startup.status() == ShortcutStatus::enabled, "startup was not registered or verified");
    require(another.status() == ShortcutStatus::otherCopy && another.setEnabled(false, true) &&
        startup.status() == ShortcutStatus::enabled, "uninstall removed another copy's startup shortcut");
    require(another.setEnabled(true) && another.status() == ShortcutStatus::enabled &&
        startup.status() == ShortcutStatus::otherCopy && another.setEnabled(false),
        "startup did not switch or disable");
    const auto path = fixture.folder / roadRugShortcutName;
    std::ofstream(path) << "foreign file";
    require(startup.status() == ShortcutStatus::conflict && !startup.setEnabled(true) &&
        !startup.setEnabled(false) && startup.setEnabled(false, true) && fs::file_size(path) == 12,
        "startup touched an unrelated or malformed shortcut");
    const ShortcutRegistration unavailable(fixture.folder / L"missing", exe);
    require(unavailable.status() == ShortcutStatus::unavailable && !unavailable.setEnabled(true),
        "startup accepted a missing folder");
    require(fs::remove(path), "could not remove disposable malformed link");
    const ShortcutRegistration desktop(fixture.folder, exe, ShortcutFolder::desktop);
    require(desktop.setEnabled(true) && desktop.status() == ShortcutStatus::enabled &&
        startup.status() == ShortcutStatus::conflict && startup.setEnabled(false, true) &&
        desktop.status() == ShortcutStatus::enabled && desktop.setEnabled(false, true),
        "desktop shortcut is isolated from startup and safely removed");
    std::cout << "Owned Startup link creation, target validation, migration, disable and conflict handling passed\n";
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        const std::wstring_view mode = argc > 1 ? argv[1] : L"";
        if (mode == L"--watch-icons" && argc == 7) {
            std::wstring arguments;
            for (int i = 2; i < argc; ++i) {
                if (i != 2) arguments += L' ';
                arguments += argv[i];
            }
            return watchNativeIcons(arguments, true);
        }
        if (mode == L"--holder" && argc == 3) {
            const auto fixture = reinterpret_cast<HWND>(static_cast<UINT_PTR>(std::stoull(argv[2])));
            wchar_t title[64]{};
            if (!GetWindowTextW(fixture, title, static_cast<int>(std::size(title))) ||
                std::wstring_view(title) != fixtureTitle) return 1;
            NativeIconGuard owner(true);
            if (!owner.cover(fixture)) return 1;
            Sleep(10000);
            return 1;
        }
        if (mode == L"--opened" && argc == 3) {
            std::ofstream marker{fs::path(argv[2])};
            marker << "Shell opened the test shortcut.\n";
            return marker ? 0 : 1;
        }
        if (mode == L"--guard") guardRecovery();
        else if (mode == L"--operations" || mode == L"--startup") {
            const HRESULT ole = OleInitialize(nullptr);
            require(SUCCEEDED(ole), "could not initialize OLE");
            struct OleScope { ~OleScope() { OleUninitialize(); } } scope;
            if (mode == L"--startup") startupRegistration();
            else {
                fileOperations();
                dropOperations();
                registryPersistence();
            }
        } else {
            return 1;
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
