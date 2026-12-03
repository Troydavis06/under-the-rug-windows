#include "win/local_files.hpp"
#include <objbase.h>
#include <shlobj.h>
#include <array>

namespace rug::win {
std::filesystem::path knownFolder(const GUID& folder) {
    PWSTR result{};
    const HRESULT status = SHGetKnownFolderPath(folder, KF_FLAG_DEFAULT, nullptr, &result);
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> owned(result, CoTaskMemFree);
    return SUCCEEDED(status) && result ? std::filesystem::path(result) : std::filesystem::path{};
}

KernelHandle openOrdinaryDirectory(const std::filesystem::path& path) {
    if (path.empty() || !path.is_absolute()) return {};
    auto directory = kernelHandle(CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    FILE_ATTRIBUTE_TAG_INFO info{};
    if (!directory || !GetFileInformationByHandleEx(directory.get(), FileAttributeTagInfo, &info, sizeof(info)) ||
        !(info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) return {};
    return directory;
}

bool ordinaryFile(HANDLE file) {
    BY_HANDLE_FILE_INFORMATION info{};
    return file && GetFileInformationByHandle(file, &info) && info.nNumberOfLinks == 1 &&
        !(info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY));
}

std::filesystem::path uniqueTemporaryPath(const std::filesystem::path& folder) {
    GUID value{};
    std::array<wchar_t, 40> text{};
    if (FAILED(CoCreateGuid(&value)) || !StringFromGUID2(value, text.data(), static_cast<int>(text.size()))) return {};
    return folder / (L"RoadRug-" + std::wstring(text.data()) + L".tmp");
}
}
