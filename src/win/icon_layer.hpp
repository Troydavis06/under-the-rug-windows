#pragma once

#include "win/icon_layout.hpp"

namespace rug::win {

inline constexpr UINT iconLayoutChanged = WM_APP + 5;
inline constexpr UINT restoreExplorerIcons = WM_APP + 7;

class ConfigurationStore;

class IconLayer {
public:
    IconLayer(HINSTANCE instance, HWND controller, ConfigurationStore* store = nullptr);
    ~IconLayer();
    IconLayer(const IconLayer&) = delete;
    IconLayer& operator=(const IconLayer&) = delete;

    bool refresh(HWND anchor, bool rescan);
    void suspend();
    bool busy() const;
    std::vector<HWND> windows() const;
    std::vector<Icon> icons() const;
    bool exerciseOverlap();

private:
    class State;
    std::unique_ptr<State> state_;
};

} // namespace rug::win
