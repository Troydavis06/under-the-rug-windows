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

## Next phase

Implement and verify the XPBD solver on `phase/cloth-physics`. Desktop integration, visual polish, testing and optimization, and release packaging follow.
