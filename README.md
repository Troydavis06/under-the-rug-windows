# Under the Rug for Windows

A woven rug sits on your Windows desktop and drapes over the icons underneath. Grab a corner or the middle, pull it across the desktop, and let it settle.

## Install and use

1. Download `UnderTheRug-Windows-1.1.0-x64.zip` from the [latest release](https://github.com/Troydavis06/under-the-rug-windows/releases/latest) and extract it to a folder you keep.
2. Run `UnderTheRug.exe`. The portable build is unsigned and runs as your Windows user. It needs an interactive Explorer desktop.
3. Drag any visible part of the rug to lift, slide, or fold it. Release the mouse to drop it. Scroll over the rug to rotate it.
4. Right-click the rug or open its notification-area icon for the settings. Pick Garnet Kilim, Indigo Loom, or Oat Herringbone, change the size, toggle icon bumps or shadows, or switch to the primary display only.
5. Choose **Quit Under the Rug** from the tray menu, or run `UnderTheRug.exe --quit`. To uninstall, quit and remove the extracted folder. The optional setting value is under `HKCU\Software\UnderTheRug`.

The rug covers only the part of the desktop it occupies. Click outside its fabric, or use **Hide rug** to reach icons underneath. **Reset placement** returns it to the desktop icon cluster, when available. Size, material, visibility, shadows, icon bumps, and display scope are saved per user.

Choose **Arrange icons freely** from the tray menu to use the optional icon layer. Drag icons to place or overlap them. Ctrl-click to select multiple items, use Tab or the arrow keys to navigate, and double-click or press Enter to open an item. Right-click for Windows Shell actions. F2 renames the selected item, Delete invokes the Shell's delete command, and Alt-drag starts a Windows file drag. Ordinary dragging changes the layout only. The layer stays usable when the rug is hidden.

Choose **Restore Explorer icons** to return to your native desktop layout. Road Rug saves its own positions under `HKCU\Software\UnderTheRug` and temporarily hides the native icon list while its custom layer is active. A separate process restores native visibility if the app exits unexpectedly.

Turn on **Resize handles** and drag a corner or an edge. Turn off **Lock aspect ratio** to adjust width and height independently. Ctrl+wheel over the rug scales it without opening the menu. **Rug size** includes presets, **Fit to display**, and an exact width and height dialog. Custom dimensions are saved per display.

Hold Shift while dragging a fold to lower it. Scrolling over the rug rotates its current shape, including any folds.

## Build and test

Use Windows 10 or 11 x64, Visual Studio 2022 with **Desktop development with C++**, a Windows 10 or 11 SDK, and CMake 3.21 or newer. Run these commands from the repository in a Visual Studio Developer PowerShell.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\UnderTheRug.exe
```

Run CTest from an interactive Explorer desktop to include the four live Windows Shell checks. The icon-mode check temporarily replaces the visible icon layer and checks that the original positions and visibility return. The remaining checks use simulated input, disposable files, and controlled Win32 windows. To recreate the offscreen fabric preview, run `build\Release\render_tests.exe --preview build\render-preview.bmp`.

To produce the portable ZIP and SHA-256 checksum, run CPack from the same shell.

```powershell
cpack --config build/CPackConfig.cmake -C Release -B dist
Get-FileHash dist/UnderTheRug-Windows-1.1.0-x64.zip -Algorithm SHA256
```

## Current limits

* The release targets x64 and was exercised on Windows 11. Windows 10 and ARM64 were outside the live test matrix.
* Each display has an independent rug. Dragging stops at that display's work-area edge.
* Icon bump positions come from Explorer and represent approximate icon shapes. Explorer's desktop window hierarchy can vary with alternate shells and third-party desktop managers.
* The custom layer depends on Explorer's desktop icon list, and Shell extensions control which verbs and drop targets are available for each item.
* Explorer restart recovery was exercised with a replacement desktop window and a simulated notification. The watchdog was also checked with a terminated test owner. The live test verifies Explorer attachment, folded resizing over overlapping icons, tray registration, and restoration. A full Explorer restart and physical monitor hot-plug were outside the test matrix.
* The solver uses swept contact estimates and bounded stepping. Extreme compression or rapid motion can still create small transient intersections.

## Attribution

This independent Windows adaptation was inspired by **siliconbag (Artem)**, creator of the original macOS Under the Rug. The original project is MIT-licensed, copyright © 2026 siliconbag. The Windows implementation and woven patterns are original to this edition. [Original project](https://github.com/siliconbag/under-the-rug) · [Original MIT notice](https://github.com/siliconbag/under-the-rug/blob/69af7610163ee8548fa775940c8b8c3676686d79/LICENSE)

This edition is distributed under the [MIT License](LICENSE). See [Research](RESEARCH.md), [Architecture](ARCHITECTURE.md), and [Development progress](PROGRESS.md) for design decisions and validation results.
