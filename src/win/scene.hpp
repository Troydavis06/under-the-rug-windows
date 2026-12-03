#pragma once

#include "render.hpp"
#include "resize.hpp"
#include "win/desktop.hpp"
#include "win/configuration.hpp"

namespace rug::win {

inline constexpr UINT sceneMenu = WM_APP + 2;
inline constexpr UINT wakeAnimation = WM_APP + 3;
inline constexpr UINT sceneWindowsChanged = WM_APP + 6;

class Scene final : public OverlayEvents {
public:
    Scene(Monitor monitor, Settings settings, HWND controller, ConfigurationStore* store,
        RugRestoration restoration = {});
    ~Scene() override;
    bool start(HINSTANCE instance);
    bool tick(int steps);
    bool active() const { return quietFrames_ < 40; }
    HWND window() const { return ready_ ? layer_.handle() : nullptr; }
    HWND shadow() const { return shadowReady_ ? shadowLayer_.handle() : nullptr; }
    HWND handles() const { return handlesReady_ ? handleLayer_.handle() : nullptr; }
    const Monitor& monitor() const { return monitor_; }
    std::wstring_view fallbackDisplay() const { return fallbackDisplay_; }
    void setIcons(std::span<const Icon> icons);
    void setStyle(Settings settings);
    void setResizeMode(bool enabled, bool locked);
    void setPreset(int preset);
    void fit();
    void adjustSize(float ratio);
    void setDimensions(Vec2 dimensions);
    Vec2 dimensions() const { return targetSize_; }
    Vec2 area() const { return area_; }
    bool exerciseResize(std::optional<POINT> above = {});
    void reset();
    void checkpoint();
    void hide();
    LRESULT message(HWND hwnd, UINT id, WPARAM wparam, LPARAM lparam) override;

private:
    Vec2 local(POINT at) const;
    void endGrab();
    void wake();
    bool draw();
    bool drawHandles(PixelRect fabric);
    void requestSize(Vec2 desired, Vec2 pivot, bool finish);
    void applySizeStep();
    std::optional<ResizeDirection> handleAt(POINT screen) const;
    void beginResize(POINT screen, ResizeDirection direction);
    void moveResize(POINT screen);
    void endResize(bool save);
    void positionChanged();
    Vec2 handleCenter(ResizeDirection direction) const;

    Monitor monitor_;
    HWND controller_;
    float scale_;
    Vec2 area_, targetSize_;
    Cloth cloth_;
    Renderer renderer_;
    std::vector<Bump> bumps_;
    std::vector<std::uint32_t> handlePixels_;
    PixelRect handleGuide_;
    Vec2 grabOffset_;
    Vec2 resizeStart_, sizeAtStart_, resizePivot_;
    std::optional<ResizeDirection> resizeHandle_;
    float grabHeight_{}, angle_{};
    int quietFrames_{}, grabButton_{VK_LBUTTON}, checkpointSteps_{};
    Material material_;
    int textureScale_;
    ConfigurationStore* store_;
    std::wstring fallbackDisplay_;
    bool shadows_, resizeMode_{}, lockAspect_, sizeCommit_{}, handlesReady_{},
        placed_{}, ready_{}, shadowReady_{};
    LayeredWindow layer_, shadowLayer_, handleLayer_;
};

} // namespace rug::win
