#pragma once

#include "win/configuration.hpp"
#include "win/startup.hpp"

namespace rug::win {

struct Preferences {
    Settings settings;
    ShortcutStatus startup;
    ConfigurationStore& store;
    HWND window{};
    bool registerStartup{}, resetPosition{}, resetDimensions{}, resetAll{};
};

bool editPreferences(HINSTANCE instance, HWND parent, Preferences& data);

} // namespace rug::win
