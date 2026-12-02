# Development progress

## Research and architecture

* Inspected upstream commit `69af7610163ee8548fa775940c8b8c3676686d79`, including the license, desktop window and icon scanner, simulation, and Metal shaders.
* Selected C++20, native Win32 layered windows, a cropped BGRA software renderer, and XPBD. Recorded the rationale in [RESEARCH.md](RESEARCH.md) and [ARCHITECTURE.md](ARCHITECTURE.md).
* The configured remote initially had no refs. Bootstrapped an empty `main` to establish the requested phase history.
* CMake configured and built the baseline with Visual Studio 2022 x64, MSVC 19.42, and Windows SDK 10.0.22621.0. `git diff --check` passed. Application and runtime tests begin in the overlay phase.

## Windows overlay

* Added per-monitor work-area discovery, a DPI-aware manifest, native layered bitmap presentation, nonactivating input handling, and shell-relative window placement.
* MSVC Release build passed after correcting the Windows SDK's writable pointer signatures. The synthetic Win32 overlay test passed creation, submission, Z-order, styles and hiding. The Explorer overlay check skipped because Explorer is unavailable on the sandbox desktop.
* The temporary preview uses a right-click to exit. The next phase replaces the preview with an interactive cloth mesh.

## Cloth physics

* Implemented XPBD stretch, shear and bend constraints, gravity, work-area bounds, friction, icon floor contact, spatial-grid self-contact, projected picking and a damped mouse grab.
* Replaced the overlay preview with a primary-monitor cloth scene that sleeps after settling. The depth-tested render and picker share the same camera projection.
* MSVC Release build and the cloth and synthetic overlay tests passed. The cloth regression steps through 990 frames and checks stretch, floor and icon penetration, folding, pointer lift, finite state and settling. The live Explorer check skipped.

## Desktop integration

* Added independent per-monitor scenes, negative-origin and DPI coordinate conversion, work-area clipping, and window repair on Explorer and display changes. The app restores its notification icon on `TaskbarCreated`.
* A cancelable worker queries Explorer through the Shell COM view. Icon geometry becomes a collision field and selects an initial rug position over a cluster where possible.
* Added tray controls, size presets, display scope, hide/show, reset, rotation, per-user settings, a single-instance guard, and graceful shutdown.
* MSVC Release build and four runnable tests passed, including starting the actual executable, rendering animated overlay frames against a controlled window, and closing it. Two Explorer checks skipped because this desktop has no Explorer shell.

## Visual polish

* Implemented three original woven patterns, cut-out fringe, directional fold lighting, a shaded reverse side, and a height-dependent soft shadow in a separate click-through window. Added a custom application icon and menu controls for materials and shadows.
* MSVC Release build passed. Five tests passed, including material selection, fringe alpha, shadow penumbra, clipping, 150% DPI rendering and application smoke. Two Explorer checks skipped.
* Generated and inspected an offscreen composite of all three materials, including a lifted Garnet fold. The preview is reproducible with `build\Release\render_tests.exe --preview build\render-preview.bmp`.

## Testing and optimization

* Verified native alpha hit-through, app window occlusion, and GDI resource cleanup across 50 window lifetimes and 200 bitmap submissions. The application test exercises losing its desktop anchor and receiving a simulated `TaskbarCreated` with a replacement anchor.
* Fixed desktop band placement when the shell anchor moves, and corrected a remote Explorer view call that returned `RPC_E_CANTCALLOUT_ININPUTSYNCCALL`. Shell item positions use `IFolderView` and the discovered desktop window hierarchy.
* The dedicated live Explorer run passed layer placement, icon lookup and application startup/shutdown on a Windows 11 desktop with two displays and 109 Explorer items. The managed sandbox exercised the six independent tests and skipped the three that require Explorer.
* Reduced active 200% DPI rendering from about 51 ms to about 8 ms per frame in a 36-frame benchmark. Physics took about 1 ms per step. The settled frame uses native-resolution rendering.
* AddressSanitizer passed the runnable checks with no reported memory errors. A live Explorer process restart and a physical display hot-plug were outside the test run. Reattachment and mixed-DPI coordinate conversion passed their automated checks.
* GitHub initially selected the first pushed phase as its default branch. Changed the default to `main`.

## Next phase

Build and verify the release archive on `phase/release-packaging`, then merge and publish the validated release from `main`.
