# Development progress

## Research and architecture

* Inspected upstream commit `69af7610163ee8548fa775940c8b8c3676686d79`, including the license, desktop window and icon scanner, simulation, and Metal shaders.
* Selected C++20, native Win32 layered windows, a cropped BGRA software renderer, and XPBD. Recorded the rationale in [RESEARCH.md](RESEARCH.md) and [ARCHITECTURE.md](ARCHITECTURE.md).
* The configured remote initially had no refs. Bootstrapped an empty `main` to establish the requested phase history.
* CMake configured and built the baseline with Visual Studio 2022 x64, MSVC 19.42, and Windows SDK 10.0.22621.0. `git diff --check` passed. Application and runtime tests begin in the overlay phase.

## Next phase

Implement and verify the native overlay and its Win32 smoke test on `phase/windows-overlay`. Cloth physics, desktop integration, visual polish, testing and optimization, and release packaging follow in that order.
