# Under the Rug for Windows

**Give your Windows desktop a woven rug.** Peel back a corner to find the icons underneath, fold it over itself, or drag it across the desktop and watch it settle.

[**Download for Windows (x64)**](https://github.com/Troydavis06/under-the-rug-windows/releases/download/v1.1.0/UnderTheRug-Windows-1.1.0-x64.zip) · [Release notes and SHA-256](https://github.com/Troydavis06/under-the-rug-windows/releases/tag/v1.1.0) · [Build from source](#build-from-source)

![Three rugs rendered by the app. Garnet Kilim has one corner folded back, alongside Indigo Loom and Oat Herringbone.](docs/images/road-rug-preview.png)

*Garnet Kilim, Indigo Loom, and Oat Herringbone. Rendered by the app.*

## Quick start

1. Download and extract the ZIP to a folder you want to keep.
2. Run `UnderTheRug.exe` and press <kbd>Win</kbd> + <kbd>D</kbd> to see your desktop.
3. Drag any visible part of the rug. Right-click the rug or open its notification-area icon to pick a fabric, change its size, hide it, or quit.

The app runs behind ordinary windows, above your desktop icons. Click anywhere outside the fabric to interact with the desktop. Choose **Hide rug** to reach icons under it or **Reset placement** to bring the rug back over an icon cluster.

## Make it yours

### Lift, fold, and turn

| Gesture | What it does |
| --- | --- |
| Drag the fabric | Lift a corner, fold the rug, or slide it across the desktop |
| <kbd>Shift</kbd> + drag | Lower the fold while you hold it |
| Scroll | Turn the rug in its current shape |
| <kbd>Ctrl</kbd> + scroll | Scale the rug up or down |

Choose a fabric in the menu, toggle soft shadows and icon bumps, or switch between one rug per display and a rug on the primary display only.

### Arrange desktop icons freely

Enable **Arrange icons freely** in the tray menu. Drag icons anywhere on the desktop, including on top of other icons. The app remembers their positions and stacking order, and you can still use the icon layer while the rug is hidden.

- <kbd>Ctrl</kbd> + click selects multiple items. <kbd>Tab</kbd> and the arrow keys move the selection.
- Double-click or press <kbd>Enter</kbd> to open an item. Right-click for its Windows Shell menu.
- <kbd>F2</kbd> renames an item. <kbd>Delete</kbd> invokes the Shell's delete action. <kbd>Alt</kbd> + drag starts a Windows file drag.

Ordinary dragging changes the visual layout only. Choose **Restore Explorer icons** to return to your original desktop arrangement. A separate watcher restores the native icon view if the app exits unexpectedly.

### Resize without clearing a fold

Turn on **Resize handles** and drag a corner or edge. Turn off **Lock aspect ratio** to adjust width and height separately. The **Rug size** menu includes presets, **Fit to display**, and exact width and height in device-independent pixels. Custom dimensions are saved per display.

## Build from source

Use Visual Studio 2022 with **Desktop development with C++**, a Windows 10 or 11 SDK, and CMake 3.21 or newer. Run the following in a Visual Studio Developer PowerShell from the repository.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\UnderTheRug.exe
```

Run CTest in an interactive Explorer session to include the live Shell checks. The icon-mode test temporarily replaces the icon layer and verifies that native visibility and positions return. The 1.1.0 release passed all 14 tests in Release and AddressSanitizer builds. [Validation record](https://github.com/Troydavis06/under-the-rug-windows/blob/main/PROGRESS.md)

<details>
<summary>Build a portable ZIP or regenerate the preview</summary>

```powershell
cpack --config build/CPackConfig.cmake -C Release -B dist
.\build\Release\render_tests.exe --preview build\render-preview.bmp
```

CPack writes the ZIP and its SHA-256 checksum to `dist`.

</details>

## Compatibility and limits

- The portable ZIP is unsigned and targets x64 Windows with an interactive Explorer desktop. Live testing used Windows 11. Windows 10 and ARM64 were outside that test matrix.
- Each display has its own rug. Movement stops at the display's work-area edge. Icon bumps approximate the shape of desktop items.
- The optional icon layer depends on Explorer's desktop icon view. Installed Shell handlers determine item commands and drop targets.
- Explorer recovery was tested with replacement windows and a terminated test process. A full Explorer restart and physical display hot-plug remain unverified.
- Extreme compression or rapid movement can still cause brief intersections in the cloth.

To quit, use **Quit Under the Rug** or run `UnderTheRug.exe --quit`. To uninstall, quit and delete the extracted folder. Per-user settings are stored under `HKCU\Software\UnderTheRug`.

## Project notes and credits

The Windows edition uses C++20, Win32 layered windows, a software renderer, and an XPBD cloth solver. [Architecture](https://github.com/Troydavis06/under-the-rug-windows/blob/main/ARCHITECTURE.md) · [Upstream research](https://github.com/Troydavis06/under-the-rug-windows/blob/main/RESEARCH.md) · [Improvement research](https://github.com/Troydavis06/under-the-rug-windows/blob/main/RESEARCH_IMPROVEMENTS.md) · [Technical design](https://github.com/Troydavis06/under-the-rug-windows/blob/main/TECHNICAL_DESIGN.md)

This independent Windows adaptation was inspired by **siliconbag (Artem)**, creator of the original macOS project. The original is MIT-licensed, copyright (c) 2026 siliconbag. The Windows implementation and woven patterns are original to this edition. [Original project](https://github.com/siliconbag/under-the-rug) · [Original MIT notice](https://github.com/siliconbag/under-the-rug/blob/69af7610163ee8548fa775940c8b8c3676686d79/LICENSE) · [Windows edition license](LICENSE)
