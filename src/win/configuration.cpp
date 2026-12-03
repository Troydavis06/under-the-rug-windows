#include "win/configuration.hpp"
#include "win/local_files.hpp"

#include <objbase.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <unordered_set>

namespace rug::win {
namespace {

constexpr std::uint32_t magic = 0x47525255;
constexpr std::uint32_t schema = 1;
constexpr std::size_t header = 4, maxWords = 600'000, maxDisplays = 128, maxDisplayId = 1024;
constexpr wchar_t primary[] = L"state.dat", backup[] = L"state.backup", lockName[] = L"state.lock";
constexpr wchar_t logName[] = L"Road Rug.log", reportName[] = L"Road Rug Diagnostics.txt";
constexpr wchar_t legacyKey[] = L"Software\\UnderTheRug";
constexpr std::wstring_view dimensionPrefix = L"RugDimensionsV1 ";

std::uint32_t checksum(std::span<const std::uint32_t> words) {
    auto crc = 0xffffffffu;
    for (const auto byte : std::as_bytes(words)) {
        crc ^= std::to_integer<std::uint32_t>(byte);
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

bool inRange(float value, float low, float high) {
    return std::isfinite(value) && value >= low && value <= high;
}

bool validDisplay(std::wstring_view display) {
    return display.size() <= maxDisplayId && display.find(L'\0') == display.npos;
}

bool validPose(const RugPose& pose) {
    return !pose.display.empty() && validDisplay(pose.display) &&
        (!pose.center || (inRange(pose.center->x, 0, 1) && inRange(pose.center->y, 0, 1))) &&
        inRange(pose.dimensions.x, 1, 32768) && inRange(pose.dimensions.y, 1, 32768) &&
        inRange(pose.angle, -std::numbers::pi_v<float>, std::numbers::pi_v<float>);
}

bool validHeader(std::span<const std::uint32_t> words) {
    return words.size() >= header && words.size() <= maxWords && words[0] == magic &&
        words[2] == words.size() - header && words[3] == checksum(words.subspan(header));
}

class Reader {
public:
    explicit Reader(std::span<const std::uint32_t> input) : input_(input) {}
    std::uint32_t word() {
        if (input_.empty()) {
            failed_ = true;
            return 0;
        }
        const auto value = input_.front();
        input_ = input_.subspan(1);
        return value;
    }
    float real() { return std::bit_cast<float>(word()); }
    Vec2 point() { return {real(), real()}; }
    std::wstring display() {
        const auto length = word();
        if (length > maxDisplayId || length > input_.size()) {
            failed_ = true;
            return {};
        }
        std::wstring value;
        value.reserve(length);
        for (std::uint32_t i = 0; i < length; ++i) {
            const auto unit = word();
            if (!unit || unit > 65535) failed_ = true;
            value.push_back(static_cast<wchar_t>(unit));
        }
        return value;
    }
    bool good() const { return !failed_; }
    std::span<const std::uint32_t> remainder() const { return input_; }

private:
    std::span<const std::uint32_t> input_;
    bool failed_{};
};

enum class ReadStatus { missing, denied, invalid, valid, newer };

template <class T>
ReadStatus readFile(const std::filesystem::path& path, std::vector<T>& data, std::size_t maximum) {
    auto file = kernelHandle(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!file) return GetLastError() == ERROR_FILE_NOT_FOUND ? ReadStatus::missing : ReadStatus::denied;
    LARGE_INTEGER bytes{};
    if (!ordinaryFile(file.get()) || !GetFileSizeEx(file.get(), &bytes)) return ReadStatus::denied;
    if (bytes.QuadPart < 0 || static_cast<unsigned long long>(bytes.QuadPart) > maximum * sizeof(T) ||
        bytes.QuadPart % sizeof(T)) return ReadStatus::invalid;
    data.resize(static_cast<std::size_t>(bytes.QuadPart) / sizeof(T));
    if (data.empty()) return ReadStatus::valid;
    DWORD count{};
    const auto size = static_cast<DWORD>(bytes.QuadPart);
    return ReadFile(file.get(), data.data(), size, &count, nullptr) && count == size
        ? ReadStatus::valid : ReadStatus::denied;
}

struct Snapshot {
    ReadStatus status{ReadStatus::missing};
    std::vector<std::uint32_t> words;
    std::optional<Configuration> data;
};

Snapshot readSnapshot(const std::filesystem::path& path) {
    Snapshot result;
    result.status = readFile(path, result.words, maxWords);
    if (result.status == ReadStatus::valid) {
        if (validHeader(result.words) && result.words[1] > schema) result.status = ReadStatus::newer;
        else if (!(result.data = decodeConfiguration(result.words))) result.status = ReadStatus::invalid;
    }
    return result;
}

bool safeToReplace(ReadStatus status) {
    return status != ReadStatus::denied && status != ReadStatus::newer;
}

bool atomicWrite(const std::filesystem::path& path, std::span<const std::byte> bytes) {
    const auto stage = uniqueTemporaryPath(path.parent_path());
    if (stage.empty()) return false;
    auto file = kernelHandle(CreateFileW(stage.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!file) return false;
    DWORD count{};
    const auto size = static_cast<DWORD>(bytes.size());
    if (!WriteFile(file.get(), bytes.data(), size, &count, nullptr) || count != size ||
        !FlushFileBuffers(file.get())) {
        FILE_DISPOSITION_INFO remove{TRUE};
        SetFileInformationByHandle(file.get(), FileDispositionInfo, &remove, sizeof(remove));
        return false;
    }
    file.reset();
    if (MoveFileExW(stage.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(stage.c_str());
    return false;
}

KernelHandle openStore(const std::filesystem::path& folder, bool create) {
    if (folder.empty() || !folder.is_absolute()) return {};
    if (create && !CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return {};
    return openOrdinaryDirectory(folder);
}

KernelHandle writeLock(const std::filesystem::path& folder, DWORD access = GENERIC_READ | GENERIC_WRITE) {
    auto lock = kernelHandle(CreateFileW((folder / lockName).c_str(), access, 0, nullptr, OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (ordinaryFile(lock.get())) return lock;
    return {};
}

Configuration migrateRegistry() {
    Configuration result;
    result.settings = loadSettings();
    result.icons = loadIconLayout();
    HKEY key{};
    if (RegOpenKeyExW(HKEY_CURRENT_USER, legacyKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return result;
    const std::unique_ptr<std::remove_pointer_t<HKEY>, decltype(&RegCloseKey)> owned(key, RegCloseKey);
    for (DWORD index = 0; index < 2048 && result.rugs.size() < maxDisplays; ++index) {
        std::array<wchar_t, 1100> name{};
        DWORD length = static_cast<DWORD>(name.size());
        const auto status = RegEnumValueW(key, index, name.data(), &length, nullptr, nullptr, nullptr, nullptr);
        if (status == ERROR_NO_MORE_ITEMS) break;
        const std::wstring_view value(name.data(), std::min<std::size_t>(length, name.size()));
        if (status != ERROR_SUCCESS || !value.starts_with(dimensionPrefix)) continue;
        const auto display = value.substr(dimensionPrefix.size());
        if (const auto dimensions = loadRugDimensions(display)) {
            RugPose pose{std::wstring(display), {}, *dimensions};
            if (validPose(pose)) result.rugs.push_back(std::move(pose));
        }
    }
    return result;
}

bool removeOrdinaryFile(const std::filesystem::path& path) {
    auto file = kernelHandle(CreateFileW(path.c_str(), DELETE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!file) return GetLastError() == ERROR_FILE_NOT_FOUND;
    FILE_DISPOSITION_INFO remove{TRUE};
    return ordinaryFile(file.get()) &&
        SetFileInformationByHandle(file.get(), FileDispositionInfo, &remove, sizeof(remove)) != 0;
}

bool removeStagedFiles(const std::filesystem::path& folder) {
    WIN32_FIND_DATAW entry{};
    const auto pattern = folder / L"RoadRug-*.tmp";
    const HANDLE search = FindFirstFileW(pattern.c_str(), &entry);
    if (search == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    const std::unique_ptr<void, decltype(&FindClose)> owned(search, FindClose);
    bool removed = true;
    do {
        const std::wstring_view name(entry.cFileName);
        if (!name.starts_with(L"RoadRug-") || !name.ends_with(L".tmp") || name.size() != 50 || name[8] != L'{') {
            continue;
        }
        GUID id{};
        const std::wstring guid(name.substr(8, 38));
        if (SUCCEEDED(CLSIDFromString(guid.c_str(), &id)) && !removeOrdinaryFile(folder / name)) removed = false;
    } while (FindNextFileW(search, &entry));
    return GetLastError() == ERROR_NO_MORE_FILES && removed;
}

} // namespace

std::vector<std::uint32_t> encodeConfiguration(const Configuration& data) {
    if (data.rugs.size() > maxDisplays || !validDisplay(data.lastDisplay) ||
        data.settings.size < 0 || data.settings.size > 2 || data.settings.texture < 0 ||
        data.settings.texture > 2 || data.settings.textureScale < 0 || data.settings.textureScale > 2 ||
        decode(encode(data.settings)) != data.settings) return {};
    const auto icons = encodeIconLayout(data.icons);
    if (icons.empty()) return {};
    std::vector<std::uint32_t> words{magic, schema, 0, 0, encode(data.settings),
        static_cast<std::uint32_t>(data.rugs.size())};
    const auto display = [&](std::wstring_view name) {
        words.push_back(static_cast<std::uint32_t>(name.size()));
        words.insert(words.end(), name.begin(), name.end());
    };
    const auto real = [&](float value) { words.push_back(std::bit_cast<std::uint32_t>(value)); };
    display(data.lastDisplay);
    std::unordered_set<std::wstring_view> ids;
    for (const auto& pose : data.rugs) {
        if (!validPose(pose) || !ids.insert(pose.display).second) return {};
        display(pose.display);
        words.push_back(pose.center.has_value() ? 1u : 0u);
        if (pose.center) {
            real(pose.center->x);
            real(pose.center->y);
        }
        real(pose.dimensions.x);
        real(pose.dimensions.y);
        real(pose.angle);
    }
    if (words.size() + icons.size() > maxWords) return {};
    words.insert(words.end(), icons.begin(), icons.end());
    words[2] = static_cast<std::uint32_t>(words.size() - header);
    words[3] = checksum(std::span(words).subspan(header));
    return words;
}

std::optional<Configuration> decodeConfiguration(std::span<const std::uint32_t> words) {
    if (!validHeader(words) || words[1] != schema) return {};
    Reader read(words.subspan(header));
    Configuration result;
    const auto flags = read.word(), count = read.word();
    result.settings = decode(flags);
    if (count > maxDisplays || flags != encode(result.settings)) return {};
    result.lastDisplay = read.display();
    result.rugs.reserve(count);
    std::unordered_set<std::wstring_view> ids;
    for (std::uint32_t index = 0; index < count; ++index) {
        RugPose pose;
        pose.display = read.display();
        const auto positioned = read.word();
        if (positioned == 1) pose.center = read.point();
        pose.dimensions = read.point();
        pose.angle = read.real();
        if (!read.good() || positioned > 1 || !validPose(pose)) return {};
        result.rugs.push_back(std::move(pose));
        if (!ids.insert(result.rugs.back().display).second) return {};
    }
    if (!read.good()) return {};
    auto icons = decodeIconLayout(read.remainder());
    if (!icons) return {};
    result.icons = std::move(*icons);
    return result;
}

std::filesystem::path configurationFolder() {
    auto folder = knownFolder(FOLDERID_LocalAppData);
    return folder.empty() ? folder : folder / L"UnderTheRug";
}

Vec2 restoreRugCenter(Vec2 area, Vec2 fraction) {
    const Vec2 margin{std::min(area.x * 0.5f, 24.0f), std::min(area.y * 0.5f, 24.0f)};
    return {std::clamp(area.x * fraction.x, margin.x, area.x - margin.x),
        std::clamp(area.y * fraction.y, margin.y, area.y - margin.y)};
}

ConfigurationStore::ConfigurationStore(bool enabled) {
    if (enabled) *this = ConfigurationStore(configurationFolder(), true);
}

ConfigurationStore::ConfigurationStore(std::filesystem::path folder, bool migrate)
    : folder_(std::move(folder)), source_(ConfigSource::unavailable) {
    const auto directory = openStore(folder_, true);
    if (!directory) return;
    auto current = readSnapshot(folder_ / primary);
    if (current.data) {
        source_ = ConfigSource::primary;
        state_ = std::move(*current.data);
        return;
    }
    if (current.status == ReadStatus::newer) {
        source_ = ConfigSource::newer;
        return;
    }
    auto previous = readSnapshot(folder_ / backup);
    if (previous.data) {
        source_ = ConfigSource::backup;
        state_ = std::move(*previous.data);
        changed();
    } else if (current.status == ReadStatus::denied || previous.status == ReadStatus::denied) {
        source_ = ConfigSource::unavailable;
    } else if (previous.status == ReadStatus::newer) {
        source_ = ConfigSource::newer;
    } else if (current.status == ReadStatus::missing && previous.status == ReadStatus::missing) {
        source_ = migrate ? ConfigSource::migrated : ConfigSource::defaults;
        if (migrate) {
            state_ = migrateRegistry();
            changed();
        }
    } else {
        source_ = ConfigSource::damaged;
    }
}

const RugPose* ConfigurationStore::pose(std::wstring_view display) const {
    const auto it = std::ranges::find(state_.rugs, display, &RugPose::display);
    return it == state_.rugs.end() ? nullptr : &*it;
}

RugRestoration ConfigurationStore::restore(const Monitor& display, std::span<const Monitor> connected,
    bool fallbackHere) const {
    if (fallbackHere && !state_.lastDisplay.empty() &&
        (state_.settings.restorePosition || state_.settings.restoreDimensions) &&
        std::ranges::none_of(connected, [&](const auto& monitor) {
            return matchesMonitor(monitor, state_.lastDisplay);
        })) {
        if (const auto* misplaced = pose(state_.lastDisplay)) return {misplaced, true};
    }
    if (const auto* saved = pose(monitorKey(display))) return {saved};
    return {pose(display.device)};
}

void ConfigurationStore::changed() {
    if (source_ == ConfigSource::disabled || source_ == ConfigSource::newer) return;
    due_ = Clock::now() + std::chrono::milliseconds(700);
    dirty_ = true;
}

void ConfigurationStore::setSettings(Settings settings) {
    if (state_.settings == settings) return;
    state_.settings = settings;
    changed();
}

void ConfigurationStore::setPose(RugPose value) {
    if (!validPose(value)) return;
    const auto existing = std::ranges::find(state_.rugs, value.display, &RugPose::display);
    if (existing == state_.rugs.end() && state_.rugs.size() == maxDisplays) return;
    if (existing != state_.rugs.end() && *existing == value && state_.lastDisplay == value.display) return;
    state_.lastDisplay = value.display;
    if (existing != state_.rugs.end()) *existing = std::move(value);
    else state_.rugs.push_back(std::move(value));
    changed();
}

void ConfigurationStore::setIcons(const IconLayout& icons) {
    if (state_.icons == icons) return;
    state_.icons = icons;
    changed();
}

void ConfigurationStore::reset() {
    state_ = {};
    resetBackup_ = true;
    changed();
}

bool ConfigurationStore::flush(bool force) {
    if (!dirty_ || (!force && Clock::now() < due_)) return true;
    due_ = Clock::now() + std::chrono::seconds(15);
    const auto directory = openStore(folder_, true);
    if (!directory) return false;
    const auto lock = writeLock(folder_);
    if (!lock) return false;
    const auto current = readSnapshot(folder_ / primary);
    const auto previous = readSnapshot(folder_ / backup);
    if (!safeToReplace(current.status) || !safeToReplace(previous.status)) return false;
    const auto next = encodeConfiguration(state_);
    if (next.empty()) return false;
    if (current.data && !resetBackup_ &&
        !atomicWrite(folder_ / backup, std::as_bytes(std::span(current.words)))) return false;
    const auto bytes = std::as_bytes(std::span(next));
    if (!atomicWrite(folder_ / primary, bytes)) return false;
    if (resetBackup_ && !atomicWrite(folder_ / backup, bytes)) return false;
    resetBackup_ = dirty_ = false;
    return true;
}

bool ConfigurationStore::log(const char* event) const {
    const auto directory = openStore(folder_, false);
    if (!directory) return false;
    SYSTEMTIME time{};
    GetSystemTime(&time);
    std::array<char, 256> line{};
    const int count = std::snprintf(line.data(), line.size(), "%04u-%02u-%02u %02u:%02u:%02u UTC %s\r\n",
        static_cast<unsigned>(time.wYear), static_cast<unsigned>(time.wMonth),
        static_cast<unsigned>(time.wDay), static_cast<unsigned>(time.wHour),
        static_cast<unsigned>(time.wMinute), static_cast<unsigned>(time.wSecond), event);
    if (count <= 0 || static_cast<std::size_t>(count) >= line.size()) return false;
    std::vector<char> messages;
    const auto status = readFile(folder_ / logName, messages, 65536);
    if (!safeToReplace(status)) return false;
    const auto length = static_cast<std::size_t>(count);
    if (messages.size() + length > 65536) {
        const auto start = std::find(messages.begin() + messages.size() / 2, messages.end(), '\n');
        messages.erase(messages.begin(), start == messages.end() ? start : start + 1);
    }
    messages.insert(messages.end(), line.begin(), line.begin() + count);
    return atomicWrite(folder_ / logName, std::as_bytes(std::span(messages)));
}

bool ConfigurationStore::exportDiagnostics() const {
    const auto directory = openStore(folder_, false);
    if (!directory) return false;
    std::array<char, 256> report{};
    const int count = std::snprintf(report.data(), report.size(),
        "Road Rug diagnostics\r\nConfiguration schema: %u\r\nStored rug placements: %zu\r\n"
        "Stored icon placements: %zu\r\nUnsaved configuration: %s\r\n",
        schema, state_.rugs.size(), state_.icons.size(), dirty_ ? "yes" : "no");
    std::vector<char> messages;
    if (readFile(folder_ / logName, messages, 65536) != ReadStatus::valid) messages.clear();
    if (count <= 0 || static_cast<std::size_t>(count) >= report.size()) return false;
    std::vector<char> combined(report.begin(), report.begin() + count);
    combined.insert(combined.end(), messages.begin(), messages.end());
    std::vector<char> existing;
    if (!safeToReplace(readFile(folder_ / reportName, existing, 66000))) return false;
    return atomicWrite(folder_ / reportName, std::as_bytes(std::span(combined)));
}

bool ConfigurationStore::removeSavedFiles(const std::filesystem::path& folder) {
    const auto directory = openStore(folder, false);
    if (!directory) return !folder.empty() && GetFileAttributesW(folder.c_str()) == INVALID_FILE_ATTRIBUTES &&
        (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND);
    const auto lock = writeLock(folder, GENERIC_READ | GENERIC_WRITE | DELETE);
    if (!lock) return false;
    bool removed = removeStagedFiles(folder);
    for (const auto name : {primary, backup, logName, reportName}) {
        if (!removeOrdinaryFile(folder / name)) removed = false;
    }
    FILE_DISPOSITION_INFO disposition{TRUE};
    return SetFileInformationByHandle(lock.get(), FileDispositionInfo, &disposition, sizeof(disposition)) &&
        removed;
}

} // namespace rug::win
