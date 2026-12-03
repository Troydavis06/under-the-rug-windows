#include "win/startup.hpp"
#include "win/instance.hpp"
#include "win/local_files.hpp"

#include <objbase.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <array>

namespace rug::win {
namespace {
using Microsoft::WRL::ComPtr;
constexpr wchar_t marker[] = L"Road Rug automatic startup";
constexpr wchar_t arguments[] = L"--startup";

bool equalPath(const wchar_t* a, const wchar_t* b) {
    return CompareStringOrdinal(a, -1, b, -1, TRUE) == CSTR_EQUAL;
}

StartupStatus inspect(const std::filesystem::path& link, const std::filesystem::path& current) {
    const auto file = kernelHandle(CreateFileW(link.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!file) return GetLastError() == ERROR_FILE_NOT_FOUND ? StartupStatus::disabled : StartupStatus::unavailable;
    if (!ordinaryFile(file.get())) return StartupStatus::conflict;
    LARGE_INTEGER bytes{};
    if (!GetFileSizeEx(file.get(), &bytes) || bytes.QuadPart <= 0 || bytes.QuadPart > 256 * 1024) {
        return StartupStatus::conflict;
    }
    ComPtr<IShellLinkW> shell;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(shell.GetAddressOf())))) {
        return StartupStatus::unavailable;
    }
    ComPtr<IPersistFile> persistence;
    std::array<wchar_t, 32768> target{};
    std::array<wchar_t, 128> command{}, description{};
    if (FAILED(shell.As(&persistence)) || FAILED(persistence->Load(link.c_str(), STGM_READ)) ||
        shell->GetPath(target.data(), static_cast<int>(target.size()), nullptr, 0) != S_OK ||
        FAILED(shell->GetArguments(command.data(), static_cast<int>(command.size()))) ||
        FAILED(shell->GetDescription(description.data(), static_cast<int>(description.size()))) ||
        !equalPath(command.data(), arguments) || !equalPath(description.data(), marker)) {
        return StartupStatus::conflict;
    }
    const std::filesystem::path destination(target.data());
    if (!destination.is_absolute() || !equalPath(destination.filename().c_str(), L"UnderTheRug.exe")) {
        return StartupStatus::conflict;
    }
    return equalPath(destination.c_str(), current.c_str()) ? StartupStatus::enabled : StartupStatus::otherCopy;
}
}

StartupRegistration::StartupRegistration() : StartupRegistration(knownFolder(FOLDERID_Startup), executablePath()) {}
StartupRegistration::StartupRegistration(std::filesystem::path folder, std::filesystem::path executable)
    : folder_(std::move(folder)), executable_(std::move(executable)) {}

StartupStatus StartupRegistration::status() const {
    const auto directory = openOrdinaryDirectory(folder_);
    return directory ? inspect(folder_ / startupLinkName, executable_) : StartupStatus::unavailable;
}

bool StartupRegistration::setEnabled(bool enabled, bool onlyThisCopy) const {
    const auto directory = openOrdinaryDirectory(folder_);
    if (!directory || !executable_.is_absolute()) return false;
    const auto link = folder_ / startupLinkName;
    const auto current = inspect(link, executable_);
    if (current == StartupStatus::unavailable || current == StartupStatus::conflict) return false;
    if (!enabled) {
        if (current == StartupStatus::disabled || (onlyThisCopy && current == StartupStatus::otherCopy)) return true;
        return DeleteFileW(link.c_str()) != FALSE;
    }
    if (current == StartupStatus::enabled) return true;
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
        FAILED(shell->SetArguments(arguments)) || FAILED(shell->SetDescription(marker))) return false;
    const auto temporary = uniqueTemporaryPath(folder_);
    if (temporary.empty()) return false;
    auto reserved = kernelHandle(CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!reserved) return false;
    reserved.reset();
    const bool prepared = SUCCEEDED(persistence->Save(temporary.c_str(), FALSE)) &&
        inspect(temporary, executable_) == StartupStatus::enabled;
    const bool unchanged = inspect(link, executable_) == current;
    const bool success = prepared && unchanged && MoveFileExW(temporary.c_str(), link.c_str(),
        MOVEFILE_WRITE_THROUGH | (current == StartupStatus::otherCopy ? MOVEFILE_REPLACE_EXISTING : 0)) != FALSE;
    if (!success) DeleteFileW(temporary.c_str());
    return success;
}

const wchar_t* startupStatusText(StartupStatus state) {
    switch (state) {
    case StartupStatus::enabled: return L"Registered for this copy of Road Rug.";
    case StartupStatus::disabled: return L"No Road Rug startup shortcut is registered.";
    case StartupStatus::otherCopy: return L"A different copy of Road Rug is registered.";
    case StartupStatus::conflict: return L"The Startup folder contains a conflicting shortcut.";
    default: return L"Windows did not give Road Rug access to the Startup folder.";
    }
}
}
