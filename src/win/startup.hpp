#pragma once
#include <filesystem>

namespace rug::win {
enum class ShortcutStatus { disabled, enabled, otherCopy, conflict, unavailable };
enum class ShortcutFolder { startup, desktop };
inline constexpr wchar_t roadRugShortcutName[] = L"Road Rug.lnk";

class ShortcutRegistration {
public:
    explicit ShortcutRegistration(ShortcutFolder location = ShortcutFolder::startup);
    ShortcutRegistration(std::filesystem::path folder, std::filesystem::path executable,
        ShortcutFolder location = ShortcutFolder::startup);
    ShortcutStatus status() const;
    bool setEnabled(bool enabled, bool onlyThisCopy = false) const;
private:
    std::filesystem::path folder_, executable_;
    ShortcutFolder location_;
};
const wchar_t* startupStatusText(ShortcutStatus state);
}
