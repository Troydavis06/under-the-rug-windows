#pragma once

#include "render.hpp"
#include "win/desktop.hpp"
#include "win/settings.hpp"

namespace rug::win {

inline constexpr UINT sceneMenu = WM_APP + 2;
inline constexpr UINT wakeAnimation = WM_APP + 3;

class Scene final : public OverlayEvents {
public:
    Scene(Monitor monitor, Settings settings, HWND controller);
    ~Scene() override;
    bool start(HINSTANCE instance);
    bool tick(int steps);
    bool active() const { return quietFrames_ < 40; }
    HWND window() const { return ready_ ? layer_.handle() : nullptr; }
    HWND shadow() const { return shadowReady_ ? shadowLayer_.handle() : nullptr; }
    const Monitor& monitor() const { return monitor_; }
    void setIcons(std::span<const Icon> icons);
    void setStyle(Settings settings);
    void reset();
    void hide();
    LRESULT message(HWND hwnd, UINT id, WPARAM wparam, LPARAM lparam) override;

private:
    Vec2 local(POINT at) const;
    void endGrab();
    void wake();
    bool draw();

    Monitor monitor_;
    HWND controller_;
    float scale_;
    Vec2 area_, size_;
    Cloth cloth_;
    Renderer renderer_;
    std::vector<Bump> bumps_;
    Vec2 grabOffset_;
    float grabHeight_{}, angle_{};
    int quietFrames_{}, grabButton_{VK_LBUTTON};
    Material material_;
    bool shadows_, placed_{}, ready_{}, shadowReady_{};
    LayeredWindow layer_, shadowLayer_;
};

} // namespace rug::win
