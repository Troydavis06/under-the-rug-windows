# Architecture

Under the Rug is a C++20 Win32 application. CMake builds a portable simulation and rendering library, a Windows host, and CTest executables.

The Win32 controller owns the message pump, tray icon, display layouts, and animation clock. Each scene uses device-independent simulation units and clips its physical-pixel output to the monitor's work area. Explorer's visible desktop root anchors the scene below ordinary applications. The host verifies relative ordering, hides the layers if Explorer goes away, and retries when the shell becomes available. The fabric window uses alpha hit testing, and the separate shadow layer is always click-through.

The simulation uses an indexed cloth grid, structural, shear and bending constraints, positional self-contact, floor and icon height collisions, and a temporary mouse constraint. It advances at a fixed 60 Hz with four XPBD substeps. The renderer uses the same projected triangle mesh for rasterization and picking. It writes premultiplied BGRA fabric and a filtered shadow into cropped surfaces. The host submits the bitmaps with `UpdateLayeredWindow`. High-DPI moving frames use a lower sampling rate, and the final settled frame is drawn at native pixel resolution. Sleeping scenes retain that presentation and stop simulating.

Shell icon discovery runs on a COM worker and exchanges geometry snapshots with the UI thread. The solver turns icon geometry into a local height field. The worker handles shutdown independently of Explorer's response time. Tray settings persist in one versioned value in the current user's registry. Shutting down removes the tray icon and destroys the windows and their GDI surfaces.

The portable ZIP contains the x64 executable with a static C++ runtime, the README and the license. Release smoke tests exercise both a controlled window environment and the interactive Explorer desktop.
