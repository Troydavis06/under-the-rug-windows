# Architecture

Under the Rug is a C++20 Win32 application. CMake builds a portable simulation and rendering library, a Windows host, and CTest executables.

The Windows thread owns each monitor's scene and mouse capture. Every scene uses device-independent simulation units with a physical-pixel output transform, a fixed simulation step, and a work-area clip. Transparent fabric pixels pass through to the desktop. The shadow is presented in its own mouse-transparent layer. Explorer anchors both surfaces beneath ordinary application windows. The host refreshes the anchor and receives taskbar and display change notifications.

The simulation uses an indexed cloth grid, structural, shear and bending constraints, positional self-contact, floor and icon height collisions, and a temporary mouse constraint. The renderer uses the same projected triangle mesh for rasterization and picking. It writes premultiplied BGRA fabric and a filtered shadow into cropped surfaces, then the host submits the bitmaps to Win32. Sleeping scenes retain their committed presentation and stop simulating.

The tray hosts settings and shutdown. Per-user settings persist across launches. Shell icon discovery reads geometry only. A portable ZIP contains a statically linked x64 executable and the accompanying documentation.
