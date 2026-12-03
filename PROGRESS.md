# Development progress

## Security, installation and configuration

* Reviewed the entry point, app and Shell windows, native icon watcher, file verbs, registry codecs, rendering allocations, packaging and runtime dependencies. Findings and decisions are in [SECURITY_AUDIT.md](SECURITY_AUDIT.md) and [SECURITY_INSTALL_DESIGN.md](SECURITY_INSTALL_DESIGN.md).
* Planned order is audit, remediation, startup, configuration, monitor restoration, installer, integration and release. The installer phase follows the application APIs it needs.
* Security hardening includes verified instance peers and typed messages, fail-closed Explorer ownership checks, DLL search restrictions, CFG, allocation limits and filename validation. All 14 Release checks passed.
* Startup uses an inspected current-user Shell link and a quiet `--startup` entry point. Link tests verified registration, switching copies, permission failure through an unavailable folder, and preservation of conflicting files.
* Configuration now migrates legacy HKCU values into a bounded, checksummed snapshot under Local AppData. Completed interactions checkpoint geometry after settling, and the application flushes pending changes during orderly shutdown. A validated previous snapshot survives corrupt or interrupted saves.
* All 16 MSVC Release checks passed. The new configuration tests exercise Unicode Shell identifiers, exact overlapping coordinates, truncated and corrupted payloads, an interrupted stage, denied sharing, future schemas, hard links, and selective settings removal.
* The next phase will bind rug and icon positions to monitor device interfaces, test layout fallback, and expose restore preferences in Settings.
* Rug placements use the active monitor's device-interface identifier and normalized work-area position. If a display disappears, the primary display temporarily shows its last active rug; reconnecting preserves both saved layouts. Icon placement also retains its original monitor while temporarily clamped to a reachable spot.
* Settings now exposes startup, quiet launch, placement restoration, dimensions, fabric and pattern scaling, Explorer icon restoration, and configuration maintenance. The Release suite again passed all 16 checks, including synthetic DPI, resolution, orientation, display renumbering, primary change, and disconnected-display recovery. Physical hot-plug is still pending verification.
* Inno Setup 7.1.1 built the 1.2.0 per-user installer. On a Windows 11 desktop under a medium-integrity token, the installer registered in HKCU, created and validated every shortcut, and ran the installed app's live Shell smoke check. A prior-version installer fixture upgraded in place, retained the actual startup preference and user state, and uninstalled cleanly. The fixture used previous installer metadata with the current app binary. Installation and application command-line parsing now accept standard Windows argument quoting.
* Next is final static analysis, full integration validation, and release packaging.
* The live application lifecycle test verified quiet startup, duplicate launches using the same controller, Settings opened through instance IPC, and fabric and pattern scale restored after a clean restart. The live installer test also closed a running installed copy during upgrade and uninstall and verified that the actual state snapshot survived both.
* MSVC analysis found missing checks around Shell cancellation and nullable window handles, plus oversized temporary stack buffers. The final analysis build emitted no diagnostics after remediation. An early live Explorer smoke failure led to a bounded readiness probe and stage-specific diagnostics. The test then passed five consecutive runs.
* All 16 tests passed in MSVC Release and again with AddressSanitizer. The real installer and application lifecycle checks also passed. Next is the final package rebuild, asset validation, tag, and release upload.
* The final Windows x64 installer and portable ZIP were built and their SHA-256 files matched. The installer passed a fresh per-user lifecycle test. The ZIP contained only the binary, README, preview, and license, and the extracted app passed the live Explorer smoke check. Both executables are unsigned. [Road Rug 1.2.0 release notes](docs/releases/1.2.0.md)
* The phase branches cover security audit, security remediation, startup integration, configuration persistence, multi-monitor restoration, Windows installer, install integration testing, and release. The older 1.1.0 integration branch remains in that release's history.
* Remaining verification requires an actual Windows reboot or logout, a full Explorer process restart, physical monitor hot-plug, or a separate Windows 10 or ARM64 machine. Opt-in purge was verified on isolated file and registry fixtures.

## Road Rug improvements

* Inspected the solver, rasterizer, Scene input and sizing, Explorer scanner, layer ownership, settings, and existing tests. Recorded alternatives and acceptance criteria in [RESEARCH_IMPROVEMENTS.md](RESEARCH_IMPROVEMENTS.md) and [TECHNICAL_DESIGN.md](TECHNICAL_DESIGN.md).
* Baseline benchmark at 200% DPI averaged 0.98 ms physics and 8.48 ms rendering per frame.
* The interactive baseline exposed two brittle test assertions that treated hidden intervening HWNDs as visible occluders. Aligned the tests with the production visible-window order check.
* Status is implementation and validation complete for 1.1.0. The phase history and results follow.

### Self-collision

* Added a swept uniform-grid broad phase with vertex–face and edge–edge contact. Previous-side projection, finite grab compliance and tangential friction keep typical folds coherent.
* Deterministic regressions exercised a vertex tunneling through an offset face, nonlocal edge crossing, three stacked layers, order-independent picking and rasterization, and repeated corner and edge drag/release sequences.
* The same 200% DPI workload measured 1.96 ms physics and 7.97 ms render per frame. Swept tests approximate impact for bounded substeps. They do not supply the mathematical guarantees of an implicit barrier solver.
* Next phase is `phase/icon-positioning`, starting with native layout observations and a persistent, explicit stacking model.

### Icon positioning

* A standalone ListView accepted two items at the same pixel with arrangement off. The live Explorer view reported auto-arrange off and snap-to-grid on. This confirms native control capability in isolation and separate Shell layout policy without changing the user's configuration or icon positions.
* Added DPI/display coordinate mapping and a versioned layout codec with explicit back-to-front order. Verified exact overlap survives serialization, malformed layouts are rejected, and stable identifiers are available from live Explorer.
* Next phase is `phase/desktop-icon-management`, which will render the separate surfaces and delegate item operations back to the Shell.

### Desktop icon management

* Added an opt-in alpha-composited icon layer with back-to-front hit testing, group selection and dragging, Shell item activation, native context actions, rename, keyboard navigation and Shell drag/drop delegation.
* Added a watcher that owns no layout data and restores the native ListView's temporary visibility change on disable or process exit. Explorer placement and user settings are left intact.
* The interactive smoke test verified overlap, topmost hits, Shell menu discovery, and native icon restoration after running independently of the rug. Next phase is `phase/rug-resizing`.

### Rug resizing

* Added eight mode-only perimeter handles, aspect lock, Ctrl+wheel scaling, fit, presets, and exact dimensions in DIPs. Dimensions persist independently per display.
* Size changes transform the live pose and update constraint rest lengths in bounded steps. The solver keeps UVs, velocity and fold height, and resamples the mesh outside its spacing budget. Nested refinement preserves the triangle surface of a folded pose.
* Corner and edge math, extreme dimensions, a stationary opposite corner, density changes, and an active folded resize above overlapping icon bumps passed. Win32 smoke validates the actual handle hit regions and resize path.
* Next phase is `phase/road-rug-visual-polish`. The original `phase/visual-polish` name is retained for the existing 1.0 history.

### Interaction polish

* Picking now skips transparent fabric fringe and follows the visible layer. Wheel rotation transforms the current cloth and its motion, and Shift lowers a grabbed fold. Exact icon stacks create a taller collision bump.
* Added regressions for transparent top-layer picking and rotation of a live lifted fold. Generated and inspected the folded-rug preview with all three materials. At 200% DPI the moving-rug benchmark averaged 1.94 ms physics and 8.14 ms rendering per frame.
* Next phase is `phase/integration-testing`.

### Integration and release

* Four live Windows 11 Explorer checks passed. The icon-mode test drags two real Shell sprites into overlap using the production layout path, resizes a folded rug over the stack, checks icon operation with the rug hidden, and compares native positions and visibility before and after.
* Controlled tests verified phase-independent shell reattachment, watchdog restoration after termination of a disposable owner process, Shell shortcut activation, rename, drag/drop file copying, and registry persistence for overlapping positions.
* A clean MSVC Release build passed all 14 CTest checks. The same 14 passed with MSVC AddressSanitizer in RelWithDebInfo. The x64 ZIP contains the verified executable, README, and license, and the extracted binary passed the live Explorer integration check.
* Known limits include the untested Windows 10 and ARM64 live paths, physical display hot-plug, and a full Explorer process restart. Simple swept contacts can leave brief intersections during extreme motion or compression. The ZIP is unsigned. [Windows 1.1.0 release](https://github.com/Troydavis06/under-the-rug-windows/releases/tag/v1.1.0)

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

## Release packaging

* Added native version metadata, MIT licensing, attribution, installation and build instructions, and CPack ZIP packaging.
* Built the final x64 Release from a clean build with MSVC 19.42 and Windows SDK 10.0.22621.0. All nine CTest checks passed across the managed sandbox and the interactive Windows 11 session. The six checks that run without Explorer also passed under AddressSanitizer.
* Verified archive membership, SHA-256, x64 PE headers, system DLL dependencies and version 1.0.0. The extracted executable matched the tested Release output byte-for-byte and passed startup and shutdown.
* Version 1.0.0 is cut from validated `main`. The portable ZIP and its checksum are the [GitHub release assets](https://github.com/Troydavis06/under-the-rug-windows/releases/tag/v1.0.0).

## 1.0 release validation limits

Live Windows 10, ARM64, a full Explorer process restart, and physical monitor hot-plug were outside the release test matrix. The x64 archive is unsigned. The README records the supported workflow and these limits.
