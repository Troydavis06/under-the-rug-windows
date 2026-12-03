#pragma once
#include <filesystem>

namespace rug::win {
enum class StartupStatus { disabled, enabled, otherCopy, conflict, unavailable };
inline constexpr wchar_t startupLinkName[] = L"Road Rug.lnk";

class StartupRegistration {
public:
    StartupRegistration();
    StartupRegistration(std::filesystem::path folder, std::filesystem::path executable);
    StartupStatus status() const;
    bool setEnabled(bool enabled, bool onlyThisCopy = false) const;
private:
    std::filesystem::path folder_, executable_;
};
const wchar_t* startupStatusText(StartupStatus state);
}
