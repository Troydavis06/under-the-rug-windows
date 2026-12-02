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

## Next phase

Connect Shell icon positions, per-monitor scenes, notifications and tray settings on `phase/desktop-integration`. Visual polish, testing and optimization, and release packaging follow.
