# Road Rug security audit

## Scope and method

The review began at `446c65c`. It covers the application entry point and single-instance behavior, Win32 overlays and callbacks, the cloth and renderer, Explorer discovery and recovery, Shell item operations, the icon visibility watcher, registry data, distribution inputs and PE dependencies. The application previously shipped as a ZIP. There was no installer, updater, startup registration, or file-based configuration.

Review inputs include source call sites, compiler diagnostics, PE imports and mitigations, native Windows integration tests, disposable fixtures, and the vendor's release and security documentation. Local processes running as the same Windows user, Windows administrators, and installed Shell extensions share or exceed the app's trust level. The app must avoid confusing a stale or unrelated object with its own or Explorer's objects even within that boundary. No offensive reproduction or testing against unrelated software is part of the audit.

## Initial findings

| ID | Severity | Evidence | Planned treatment |
| --- | --- | --- | --- |
| RR-01 | Medium | `icon_guard.cpp` accepts a class name and PID, then acts on an HWND in another process. The watcher retains no Explorer process handle and does not bind the target to the current Shell desktop. | Anchor checks to the current native Explorer list, hold a process handle, verify identity before restoration, and preserve the initially hidden state. |
| RR-02 | Medium | `wWinMain` locates the controller by window class alone before sending duplicate-launch or shutdown messages. | Validate the receiver's Windows process identity and the exact executable or trusted product identity, and use bounded, typed IPC for new versions. |
| RR-03 | Medium | The build has no explicit Control Flow Guard configuration or hardened delayed DLL search policy. The app uses Windows Shell COM extensions. | Enable compiler and linker protections and restrict DLL probing early. Registered Shell extensions remain governed by Windows and the user's installed software. |
| RR-04 | Medium | Settings, dimensions, and icon layout are separate registry values. There is no checked configuration generation or previous valid copy. | Migrate once to a bounded, checksummed user-local snapshot with atomic replacement and a backup. Retain legacy data for downgrade and migration recovery. |
| RR-05 | Low | Rendering and overlay sizing accept coordinates derived from display enumeration. Windows may report very large virtual work areas. An allocation failure in a window callback can bypass orderly cleanup. | Bound pixel counts, contain callback failures, and keep cleanup and logging reliable. |
| RR-06 | Low | Shell operations accept PIDLs from the live desktop. Visual drag changes layout only, but command dispatch and rename entry points rely on provider validation. | Keep file actions explicitly initiated, reject invalid filesystem rename components where applicable, and validate against disposable fixtures. |
| RR-07 | Low | Runtime diagnostics use debug output and there is no recovery log. A future file logger could expose item names or grow without limit. | Use fixed event codes and counts, limit log size, and export a redacted diagnostic report. |
| RR-08 | Informational | Native Explorer placement and preferences are untouched. The app temporarily hides the icon list only while its custom view can replace it. | Retain the watcher and verify native visibility, native layout, and original hidden state around recovery. |
| RR-09 | Informational | No package-manager dependencies, downloads, shell command interpreter, elevated service, or automatic updater are present in the shipped app. | Record actual DLL imports, build tooling and installer-engine provenance. Publish checksums and document signing status. |

No Critical or High finding was established from this review. The findings and test evidence will be updated as each phase lands.

## Core remediation evidence

* The watcher requires the active Explorer desktop icon view, holds its owning process handle and revalidates it before restoring. Fixture mode exists only in the test executable. Close and activation requests use a bounded four-byte message and same-user/session peer checks. The same-account trust boundary remains.
* MSVC builds specify CFG, SDL checks, and explicit PE mitigations. The app restricts runtime DLL search to System32 before initializing COM. Assembly and Shell handlers still come from Windows registration.
* Added malformed IPC, invalid HWND, unrelated ListView, invalid rename component and bitmap budget checks. The 14 Release tests passed, including live Explorer restoration and the disposable owner crash.

## References

[Windows DLL loading security](https://learn.microsoft.com/en-us/windows/win32/dlls/dynamic-link-library-security) · [Control Flow Guard](https://learn.microsoft.com/en-us/windows/win32/secbp/control-flow-guard) · [Windows file replacement](https://learn.microsoft.com/en-us/windows/win32/fileio/moving-and-replacing-files) · [Inno Setup security measures](https://jrsoftware.org/inno-setup/documentation/topic_securitymeasures.htm)
