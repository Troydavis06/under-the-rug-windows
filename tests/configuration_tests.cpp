#include "win/configuration.hpp"
#include "win/local_files.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>

using namespace rug::win;

namespace {

void require(bool condition, const char* description) {
    if (condition) return;
    std::cerr << description << '\n';
    std::exit(1);
}

void write(const std::filesystem::path& file, std::span<const std::uint32_t> words) {
    const auto bytes = std::as_bytes(words);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    require(static_cast<bool>(out), "fixture write");
}

struct Fixture {
    std::filesystem::path path{uniqueTemporaryPath(std::filesystem::temp_directory_path())};
    Fixture() { require(!path.empty() && std::filesystem::create_directory(path), "isolated settings fixture"); }
    ~Fixture() {
        for (const auto name : {L"state.dat", L"state.backup", L"state.lock", L"Road Rug.log",
            L"Road Rug Diagnostics.txt", L"unrelated.dat", L"interrupted.tmp", L"hardlink.dat"}) {
            std::error_code error;
            std::filesystem::remove(path / name, error);
        }
        std::error_code error;
        std::filesystem::remove(path, error);
    }
};

void codec() {
    Configuration state;
    state.settings.restorePosition = false;
    state.settings.textureScale = 2;
    state.settings.resizeHandles = true;
    state.settings.launchQuiet = false;
    state.settings.persistIcons = false;
    state.rugs.push_back({L"Display \u2603", rug::Vec2{0.37f, 0.72f}, {320, 450}, -1.2f});
    state.rugs.push_back({L"Display legacy", {}, {500, 320}, 0});
    state.lastDisplay = state.rugs[0].display;
    state.icons.push_back({L"C:\\Example\\100% & \u6587\u4ef6.lnk", state.lastDisplay, {44, 21}});
    state.icons.push_back({L"::{example-item}", state.lastDisplay, {44, 21}});
    auto words = encodeConfiguration(state);
    require(!words.empty() && decodeConfiguration(words) == state, "configuration round trip and overlapping icons");
    for (std::size_t size = 0; size < words.size(); ++size) {
        require(!decodeConfiguration(std::span(words).first(size)), "every truncated configuration fails decoding");
    }
    words.back() ^= 1;
    require(!decodeConfiguration(words), "payload checksum catches corruption");
    state.rugs[0].angle = std::numeric_limits<float>::infinity();
    require(encodeConfiguration(state).empty(), "reject non-finite rotation");
    state.rugs[0].angle = 0;
    state.rugs[0].center->x = -1;
    require(encodeConfiguration(state).empty(), "reject external position range");
    state.rugs[0].center->x = 0;
    state.rugs[1].display = state.lastDisplay;
    require(encodeConfiguration(state).empty(), "reject duplicate monitor identifiers");
    require(!decodeConfiguration(std::vector<std::uint32_t>(600'001)), "cap untrusted configuration size");
}

void snapshots() {
    Fixture fixture;
    const auto live = fixture.path / L"state.dat";
    const auto backup = fixture.path / L"state.backup";
    const auto unrelated = fixture.path / L"unrelated.dat";
    ConfigurationStore store(fixture.path, false);
    require(store.source() == ConfigSource::defaults, "clean install uses defaults");
    Settings first;
    first.texture = 1;
    first.launchQuiet = false;
    store.setSettings(first);
    require(store.pending() && store.flush() && !std::filesystem::exists(live), "debounced write");
    store.setPose({L"Monitor", rug::Vec2{0.5f, 0.2f}, {567, 345}, 0.14f});
    store.setIcons({{L"legitimate.lnk", L"Monitor", {17, 31}}});
    require(store.flush(true), "first configuration commit");
    require(ConfigurationStore(fixture.path, false).state() == store.state(), "fresh store restores full configuration");
    Settings second = first;
    second.texture = 2;
    store.setSettings(second);
    require(store.flush(true) && std::filesystem::exists(backup), "persist previous validated snapshot");
    const std::vector<std::uint32_t> torn{1234, 4321};
    write(fixture.path / L"interrupted.tmp", torn);
    require(ConfigurationStore(fixture.path, false).state().settings == second, "orphan stage has no effect");
    write(live, torn);
    ConfigurationStore recovered(fixture.path, false);
    require(recovered.source() == ConfigSource::backup && recovered.state().settings == first &&
        recovered.flush(true), "fall back to last valid snapshot and repair primary");
    {
        auto locked = kernelHandle(CreateFileW(live.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, nullptr));
        require(static_cast<bool>(locked), "deny sharing to simulate a blocked write");
        recovered.setSettings(second);
        require(!recovered.flush(true) && recovered.pending(), "fail safely during loss of file access");
    }
    require(ConfigurationStore(fixture.path, false).state().settings == first && recovered.flush(true),
        "committed state survives failure and save can be retried");
    auto future = encodeConfiguration(recovered.state());
    future[1] += 1;
    write(live, future);
    ConfigurationStore older(fixture.path, false);
    older.setSettings(first);
    require(older.source() == ConfigSource::newer && older.flush(true) &&
        ConfigurationStore(fixture.path, false).source() == ConfigSource::newer,
        "older application preserves upcoming schema");
    write(unrelated, torn);
    require(recovered.log("Test event") && recovered.exportDiagnostics(), "create bounded diagnostics");
    require(ConfigurationStore::removeSavedFiles(fixture.path) && std::filesystem::exists(unrelated) &&
        !std::filesystem::exists(live) && !std::filesystem::exists(backup), "purge only app-owned files");
    const auto outside = fixture.path / L"hardlink.dat";
    write(outside, torn);
    require(CreateHardLinkW(live.c_str(), outside.c_str(), nullptr) != 0, "create hardlink fixture");
    ConfigurationStore hardlink(fixture.path, false);
    hardlink.setSettings(first);
    require(hardlink.source() == ConfigSource::unavailable && !hardlink.flush(true) &&
        !ConfigurationStore::removeSavedFiles(fixture.path) && std::filesystem::exists(outside),
        "decline multiply linked configuration files");
}

} // namespace

int main() {
    codec();
    snapshots();
    return 0;
}
