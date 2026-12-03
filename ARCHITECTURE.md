# Architecture

Road Rug is a C++20 Win32 application. CMake builds a portable simulation and rendering library, a Windows host, and CTest executables.

The Win32 controller owns the message pump, tray icon, display layouts, and animation clock. Each scene uses device-independent simulation units and clips its physical-pixel output to the monitor's work area. Explorer's visible desktop root anchors the scene below ordinary applications. The host verifies relative ordering, hides the layers if Explorer goes away, and retries when the shell becomes available. The fabric window uses alpha hit testing, and the separate shadow layer is always click-through.

The simulation uses an indexed cloth grid, structural, shear and bending constraints, positional self-contact, floor and icon height collisions, and a temporary mouse constraint. It advances at a fixed 60 Hz with four XPBD substeps. The renderer uses the same projected triangle mesh for rasterization and picking. It writes premultiplied BGRA fabric and a filtered shadow into cropped surfaces. The host submits the bitmaps with `UpdateLayeredWindow`. High-DPI moving frames use a lower sampling rate, and the final settled frame is drawn at native pixel resolution. Sleeping scenes retain that presentation and stop simulating.

Shell icon discovery runs on a COM worker and exchanges geometry snapshots with the UI thread. The solver turns icon geometry into a local height field. The worker handles shutdown independently of Explorer's response time. Shutting down checkpoints pending placements, flushes configuration, restores the native icon view, removes the tray icon, and releases the windows and GDI surfaces.

## Road Rug improvements

The contact solver indexes swept triangle and edge bounds in a uniform grid. Vertex–face and edge–edge constraints preserve the previous layer side through crossings and apply thickness, finite grab weight, and friction. The renderer and material-aware picking compare interpolated depth at the same projected point.

The optional desktop icon controller enumerates Shell item IDs, renders a DPI-aware sprite for each item, and positions them in a saved back-to-front order. Visual dragging updates the layout only. Windows Shell handlers supply default actions, context menus, rename, and external drag-and-drop. An independent watcher restores the native icon view on disable or unexpected app exit. Custom icon layers sit below the rug and its shadow.

Resizing moves the live mesh and motion with its rest dimensions. The UI paces large changes between simulation steps and uses topology-preserving subdivision or flat resampling when spacing requires it. The resize handles are an alpha layer that appears only in resize mode.

## Startup, state and distribution

The controller keeps one instance per Windows session and accepts typed requests to reveal the rug, open Settings, or close. A quiet launch through the current user's Startup shortcut waits for Explorer through the ordinary desktop attachment loop. The app checks the actual shortcut when displaying startup registration in Settings.

The configuration store migrates legacy registry values when it creates the first snapshot in `%LOCALAPPDATA%\UnderTheRug`. It persists rug centers in relative work-area coordinates and rug dimensions in DIPs. Monitor device interfaces identify the saved placements. The primary work area temporarily displays the last active rug when its monitor disappears. Icon positions and stacking use stable Shell parsing names and stay linked to their saved monitor.

The CMake ZIP bundles the x64 executable with a static C++ runtime, the README, the preview and the license. Inno Setup installs the application and license per user, creates the Start Menu shortcut, and offers startup and desktop shortcuts. The configuration folder is shared by the installed and portable copies. [Installer and configuration design](SECURITY_INSTALL_DESIGN.md) · [Security audit](SECURITY_AUDIT.md)
