#include "win/startup.hpp"
#include "win/instance.hpp"
#include "win/local_files.hpp"

#include <objbase.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <array>
#include <vector>

namespace rug::win {
namespace {
using Microsoft::WRL::ComPtr;
const wchar_t* marker(ShortcutFolder location) {
    return location == ShortcutFolder::startup ? L"Road Rug automatic startup" : L"Road Rug desktop shortcut";
}

const wchar_t* arguments(ShortcutFolder location) {
    return location == ShortcutFolder::startup ? L"--startup" : L"";
}

bool equalPath(const wchar_t* a, const wchar_t* b) {
    return CompareStringOrdinal(a, -1, b, -1, TRUE) == CSTR_EQUAL;
}

ShortcutStatus inspect(const std::filesystem::path& link, const std::filesystem::path& current,
    ShortcutFolder location) {
    const auto file = kernelHandle(CreateFileW(link.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!file) return GetLastError() == ERROR_FILE_NOT_FOUND ? ShortcutStatus::disabled : ShortcutStatus::unavailable;
    if (!ordinaryFile(file.get())) return ShortcutStatus::conflict;
    LARGE_INTEGER bytes{};
    if (!GetFileSizeEx(file.get(), &bytes) || bytes.QuadPart <= 0 || bytes.QuadPart > 256 * 1024) {
        return ShortcutStatus::conflict;
    }
    ComPtr<IShellLinkW> shell;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(shell.GetAddressOf())))) {
        return ShortcutStatus::unavailable;
    }
    ComPtr<IPersistFile> persistence;
    std::vector<wchar_t> target(32768);
    std::array<wchar_t, 128> command{}, description{};
    if (FAILED(shell.As(&persistence)) || FAILED(persistence->Load(link.c_str(), STGM_READ)) ||
        shell->GetPath(target.data(), static_cast<int>(target.size()), nullptr, 0) != S_OK ||
        FAILED(shell->GetArguments(command.data(), static_cast<int>(command.size()))) ||
        FAILED(shell->GetDescription(description.data(), static_cast<int>(description.size()))) ||
        !equalPath(command.data(), arguments(location)) || !equalPath(description.data(), marker(location))) {
        return ShortcutStatus::conflict;
    }
    const std::filesystem::path destination(target.data());
    if (!destination.is_absolute() || !equalPath(destination.filename().c_str(), L"UnderTheRug.exe")) {
        return ShortcutStatus::conflict;
    }
    return equalPath(destination.c_str(), current.c_str()) ? ShortcutStatus::enabled : ShortcutStatus::otherCopy;
}
}

ShortcutRegistration::ShortcutRegistration(ShortcutFolder location)
    : ShortcutRegistration(knownFolder(location == ShortcutFolder::startup ? FOLDERID_Startup : FOLDERID_Desktop),
        executablePath(), location) {}
ShortcutRegistration::ShortcutRegistration(std::filesystem::path folder, std::filesystem::path executable,
    ShortcutFolder location)
    : folder_(std::move(folder)), executable_(std::move(executable)), location_(location) {}

ShortcutStatus ShortcutRegistration::status() const {
    const auto directory = openOrdinaryDirectory(folder_);
    return directory ? inspect(folder_ / roadRugShortcutName, executable_, location_) : ShortcutStatus::unavailable;
}

bool ShortcutRegistration::setEnabled(bool enabled, bool onlyThisCopy) const {
    const auto directory = openOrdinaryDirectory(folder_);
    if (!directory || !executable_.is_absolute()) return false;
    const auto link = folder_ / roadRugShortcutName;
    const auto current = inspect(link, executable_, location_);
    if (current == ShortcutStatus::unavailable) return false;
    if (current == ShortcutStatus::conflict) return !enabled && onlyThisCopy;
    if (!enabled) {
        if (current == ShortcutStatus::disabled || (onlyThisCopy && current == ShortcutStatus::otherCopy)) return true;
        return DeleteFileW(link.c_str()) != FALSE;
    }
    if (current == ShortcutStatus::enabled) return true;
    if (!equalPath(executable_.filename().c_str(), L"UnderTheRug.exe") ||
        executable_.native().starts_with(L"\\\\")) return false;
    const auto target = kernelHandle(CreateFileW(executable_.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!ordinaryFile(target.get())) return false;

    ComPtr<IShellLinkW> shell;
    ComPtr<IPersistFile> persistence;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(shell.GetAddressOf()))) ||
        FAILED(shell.As(&persistence)) || FAILED(shell->SetPath(executable_.c_str())) ||
        FAILED(shell->SetWorkingDirectory(executable_.parent_path().c_str())) ||
        FAILED(shell->SetArguments(arguments(location_))) || FAILED(shell->SetDescription(marker(location_)))) return false;
    const auto temporary = uniqueTemporaryPath(folder_);
    if (temporary.empty()) return false;
    auto reserved = kernelHandle(CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!reserved) return false;
    reserved.reset();
    const bool prepared = SUCCEEDED(persistence->Save(temporary.c_str(), FALSE)) &&
        inspect(temporary, executable_, location_) == ShortcutStatus::enabled;
    const bool unchanged = inspect(link, executable_, location_) == current;
    const bool success = prepared && unchanged && MoveFileExW(temporary.c_str(), link.c_str(),
        MOVEFILE_WRITE_THROUGH | (current == ShortcutStatus::otherCopy ? MOVEFILE_REPLACE_EXISTING : 0)) != FALSE;
    if (!success) DeleteFileW(temporary.c_str());
    return success;
}

const wchar_t* startupStatusText(ShortcutStatus state) {
    switch (state) {
    case ShortcutStatus::enabled: return L"Registered for this copy of Road Rug.";
    case ShortcutStatus::disabled: return L"No Road Rug startup shortcut is registered.";
    case ShortcutStatus::otherCopy: return L"A different copy of Road Rug is registered.";
    case ShortcutStatus::conflict: return L"The Startup folder contains a conflicting shortcut.";
    default: return L"Windows did not give Road Rug access to the Startup folder.";
    }
}
}
