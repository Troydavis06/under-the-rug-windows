#include "win/configuration.hpp"
#include "win/local_files.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <array>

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
    const auto stage = uniqueTemporaryPath(fixture.path);
    write(stage, torn);
    require(recovered.log("Test event") && recovered.exportDiagnostics(), "create bounded diagnostics");
    require(ConfigurationStore::removeSavedFiles(fixture.path) && std::filesystem::exists(unrelated) &&
        !std::filesystem::exists(live) && !std::filesystem::exists(backup) && !std::filesystem::exists(stage) &&
        std::filesystem::exists(fixture.path / L"interrupted.tmp"), "purge only app-owned files");
    const auto outside = fixture.path / L"hardlink.dat";
    write(outside, torn);
    require(CreateHardLinkW(live.c_str(), outside.c_str(), nullptr) != 0, "create hardlink fixture");
    ConfigurationStore hardlink(fixture.path, false);
    hardlink.setSettings(first);
    require(hardlink.source() == ConfigSource::unavailable && !hardlink.flush(true) &&
        !ConfigurationStore::removeSavedFiles(fixture.path) && std::filesystem::exists(outside),
        "decline multiply linked configuration files");
}

void displays() {
    Fixture fixture;
    ConfigurationStore store(fixture.path, false);
    Monitor laptop{nullptr, {0, 0, 1920, 1040}, 120, true, L"DISPLAY1", L"monitor-laptop"};
    Monitor external{nullptr, {-2560, -100, 0, 1280}, 96, false, L"DISPLAY2", L"monitor-external"};
    store.setPose({L"DISPLAY1", rug::Vec2{0.26f, 0.54f}, {390, 280}, 0.3f});
    store.setPose({L"monitor-external", rug::Vec2{0.55f, 0.4f}, {840, 440}, -0.6f});
    auto connected = std::array{laptop, external};
    const auto saved = store.restore(external, connected, false);
    require(saved.pose && saved.pose->display == external.identity && !saved.fallback, "stable external placement");
    require(store.restore(laptop, connected, true).pose->display == laptop.device, "legacy display fallback");
    auto undocked = std::span(connected).first(1);
    const auto temporary = store.restore(laptop, undocked, true);
    require(temporary.fallback && temporary.pose == saved.pose, "missing display falls back to primary");
    const auto original = store.state();
    connected[1].dpi = 192;
    connected[1].work = {1920, -1100, 3000, 820};
    connected[1].device = L"DISPLAY5";
    connected[1].primary = true;
    connected[0].primary = false;
    require(store.restore(connected[1], connected, true).pose == saved.pose &&
        !store.restore(connected[0], connected, false).fallback && store.state() == original,
        "DPI, orientation, display number and primary changes preserve saved identities");
    const auto area = displayPoint(connected[1], {connected[1].work.right, connected[1].work.bottom});
    const auto restored = restoreRugCenter(area, *saved.pose->center);
    require(restored.x == 0.55f * area.x && restored.y == 0.4f * area.y,
        "changed monitor uses relative work-area coordinates");
    const auto reachable = restoreRugCenter({80, 70}, {1, 0});
    require(reachable == rug::Vec2{56, 24}, "clamp an edge placement into a small work area");
    const IconPose icon{L"Desktop.lnk", external.identity, {2500, 1400}};
    require(matchesMonitor(connected[1], icon.display) &&
        keepIconReachable(connected[1], icon.center) != icon.center &&
        icon.display == external.identity, "icon fallback clamps display coordinates without editing saved data");
}

} // namespace

int main() {
    codec();
    snapshots();
    displays();
    return 0;
}
