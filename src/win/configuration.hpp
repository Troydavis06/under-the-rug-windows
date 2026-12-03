#pragma once

#include "win/icon_layout.hpp"
#include "win/settings.hpp"

#include <chrono>
#include <filesystem>

namespace rug::win {

struct RugPose {
    std::wstring display;
    std::optional<Vec2> center;
    Vec2 dimensions;
    float angle{};
    bool operator==(const RugPose&) const = default;
};

struct Configuration {
    Settings settings;
    std::vector<RugPose> rugs;
    std::wstring lastDisplay;
    IconLayout icons;
    bool operator==(const Configuration&) const = default;
};

enum class ConfigSource { disabled, defaults, migrated, primary, backup, damaged, unavailable, newer };

std::vector<std::uint32_t> encodeConfiguration(const Configuration& data);
std::optional<Configuration> decodeConfiguration(std::span<const std::uint32_t> words);
std::filesystem::path configurationFolder();
Vec2 restoreRugCenter(Vec2 area, Vec2 fraction);

struct RugRestoration {
    const RugPose* pose{};
    bool fallback{};
};

class ConfigurationStore {
public:
    explicit ConfigurationStore(bool enabled);
    ConfigurationStore(std::filesystem::path folder, bool migrate);
    const Configuration& state() const { return state_; }
    ConfigSource source() const { return source_; }
    bool pending() const { return dirty_; }
    const std::filesystem::path& folder() const { return folder_; }
    const RugPose* pose(std::wstring_view display) const;
    RugRestoration restore(const Monitor& display, std::span<const Monitor> connected, bool fallbackHere) const;
    void setSettings(Settings settings);
    void setPose(RugPose pose);
    void setIcons(const IconLayout& icons);
    void reset();
    bool flush(bool force = false);
    bool log(const char* event) const;
    bool exportDiagnostics() const;
    static bool removeSavedFiles(const std::filesystem::path& folder);

private:
    using Clock = std::chrono::steady_clock;
    void changed();
    std::filesystem::path folder_;
    Configuration state_;
    ConfigSource source_{ConfigSource::disabled};
    Clock::time_point due_{};
    bool dirty_{}, resetBackup_{};
};

} // namespace rug::win
