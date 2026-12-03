# Road Rug for Windows

**Give your Windows desktop a woven rug.** Peel back a corner to find the icons underneath, fold it over itself, or drag it across the desktop and watch it settle.

[**Download the Windows x64 installer**](https://github.com/Troydavis06/under-the-rug-windows/releases/download/v1.2.0/RoadRug-Setup-1.2.0-x64.exe) · [Portable ZIP](https://github.com/Troydavis06/under-the-rug-windows/releases/download/v1.2.0/UnderTheRug-Windows-1.2.0-x64.zip) · [Release notes and SHA-256](https://github.com/Troydavis06/under-the-rug-windows/releases/tag/v1.2.0)

![Three rugs rendered by the app. Garnet Kilim has one corner folded back, alongside Indigo Loom and Oat Herringbone.](docs/images/road-rug-preview.png)

*Garnet Kilim, Indigo Loom, and Oat Herringbone. Rendered by the app.*

## Quick start

1. Run the installer. It installs for your Windows account and offers sign-in launch and a desktop shortcut.
2. Launch **Road Rug** from the Start Menu and press <kbd>Win</kbd> + <kbd>D</kbd> to see your desktop.
3. Drag any visible part of the rug. Right-click the rug or open its notification-area icon to change the fabric, resize it, hide it, or quit.

For a portable copy, extract the ZIP to a folder you want to keep and run `UnderTheRug.exe`.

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

### Make your setup stick

Open **Settings** from the tray or Start Menu. Turn on **Launch Road Rug at Windows startup** for quiet sign-in launch. Choose which rug placements, dimensions, and custom icon layouts to restore, and adjust the fabric pattern scale.

Each display remembers its own placement, size, and rotation. If you unplug the display with the last active rug, it appears on the primary display until the original display returns. Road Rug restores the rug in its saved placement and lets the fabric settle again.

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

Run CTest in an interactive Explorer session to include the live Shell checks. The icon-mode test temporarily replaces the icon layer and verifies that native visibility and positions return. [Validation record](PROGRESS.md) · [Security audit](SECURITY_AUDIT.md)

<details>
<summary>Build the installer, make a portable ZIP, or regenerate the preview</summary>

Pass the path to the Inno Setup 7 compiler when building the installer.

```powershell
.\installer\build.ps1 -Compiler 'C:\Program Files\Inno Setup 7\ISCC.exe'
cpack --config build/CPackConfig.cmake -C Release -B dist
.\build\Release\render_tests.exe --preview build\render-preview.bmp
```

Both packagers write their artifacts and SHA-256 files to `dist`. [Inno Setup download and licensing](https://jrsoftware.org/isdl.php)

</details>

## Updates, uninstall, and diagnostics

Run a newer installer over your installation to upgrade. To remove Road Rug, use **Settings → Apps → Installed apps** in Windows. The uninstaller offers to remove saved settings and layouts. Keeping them makes them available on reinstall.

The installed and portable copies share `%LOCALAPPDATA%\UnderTheRug`. Use **Settings → Maintenance** to open that folder, view the log, export diagnostics, or reset preferences. The app keeps a previous valid snapshot for configuration recovery.

## Compatibility and limits

- The installer and ZIP are unsigned. The x64 release targets Windows 10 and 11 with an Explorer desktop. Live testing used Windows 11 x64.
- Each display has its own rug. Movement stops at the display's work-area edge. Icon bumps approximate the shape of desktop items.
- The optional icon layer depends on Explorer's desktop icon view. Installed Shell handlers determine item commands and drop targets.
- Explorer recovery was tested with replacement windows and a terminated test process. Real sign-in, a full Explorer restart, and physical display hot-plug remain unverified.
- Extreme compression or rapid movement can still cause brief intersections in the cloth.

To quit, use **Quit Road Rug** in the tray menu or run `UnderTheRug.exe --quit`.

## Project notes and credits

The Windows edition uses C++20, Win32 layered windows, a software renderer, and an XPBD cloth solver. [Architecture](https://github.com/Troydavis06/under-the-rug-windows/blob/main/ARCHITECTURE.md) · [Upstream research](https://github.com/Troydavis06/under-the-rug-windows/blob/main/RESEARCH.md) · [Improvement research](https://github.com/Troydavis06/under-the-rug-windows/blob/main/RESEARCH_IMPROVEMENTS.md) · [Technical design](https://github.com/Troydavis06/under-the-rug-windows/blob/main/TECHNICAL_DESIGN.md)

This independent Windows adaptation was inspired by **siliconbag (Artem)**, creator of the original macOS project. The original is MIT-licensed, copyright (c) 2026 siliconbag. The Windows implementation and woven patterns are original to this edition. [Original project](https://github.com/siliconbag/under-the-rug) · [Original MIT notice](https://github.com/siliconbag/under-the-rug/blob/69af7610163ee8548fa775940c8b8c3676686d79/LICENSE) · [Windows edition license](LICENSE)
