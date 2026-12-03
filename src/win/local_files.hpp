#pragma once

#include "win/handles.hpp"
#include <filesystem>
#include <knownfolders.h>

namespace rug::win {
std::filesystem::path knownFolder(const GUID& folder);
KernelHandle openOrdinaryDirectory(const std::filesystem::path& path);
bool ordinaryFile(HANDLE file);
std::filesystem::path uniqueTemporaryPath(const std::filesystem::path& folder);
}
