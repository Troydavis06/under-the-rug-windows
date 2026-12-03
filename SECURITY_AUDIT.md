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

Medium was the highest confirmed severity in the reviewed code.

## Core remediation evidence

* RR-01, RR-02 and RR-08. The watcher requires the active Explorer desktop icon view, holds its owning process handle and revalidates it before restoring. Fixture mode exists only in the test executable. Close and activation requests use a bounded four-byte message and same-user/session peer-window checks. Custom dragging only updates app-owned coordinates. Tests passed for invalid HWNDs, an unrelated ListView, a replacement window, a disposable owner crash, and exact preservation of live Explorer positions and visibility.
* RR-03 and RR-05. MSVC uses CFG and SDL checks. The inspected executable declares high-entropy ASLR, NX, CFG with instrumented targets, and CET compatibility. Runtime DLL probing is restricted to System32 before COM initialization. Window callbacks contain C++ failures and layer surfaces have a pixel budget.
* RR-04. Configuration writes serialize a bounded, versioned snapshot, hold an exclusive writer lock, reserve a unique staging file, flush the contents, and replace the destination in the same directory. A valid previous snapshot is kept. Tests cover malformed data, a future schema, unreadable files, an interrupted stage, multiply linked files, and explicit settings cleanup. The app treats permissions failures as save failures and retains prior valid data.
* RR-06 and RR-07. Explicit file actions use the live item's Windows Shell interfaces. Filesystem rename validates the name component before invoking the Shell. Logs contain fixed events and are capped at 64 KiB. The diagnostic report contains counts and fixed log messages. Tests verified Unicode identifiers, invalid rename input, file opening and copy on disposable items, and selective deletion of app-owned values.
* Installer. Inno Setup runs in per-user mode. The app uses an as-invoker manifest. A medium-integrity install wrote only a per-user registration. Optional shortcuts are inspected for their marker, command and target before replacement or removal. Upgrade and default uninstallation preserved user configuration. Selective purge targets known configuration files, interrupted stages with app-generated names, and legacy registry values, while preserving unrelated fixture data.

## Dependency inventory

| Component | Release inventory and evidence |
| --- | --- |
| Windows system APIs | The executable imports `USER32.dll`, `GDI32.dll`, `api-ms-win-shcore-scaling-l1-1-1.dll`, `SHELL32.dll`, `ADVAPI32.dll`, `ole32.dll` and `KERNEL32.dll`. These modules are serviced by Windows. |
| Application build | MSVC 19.42.34433, Windows SDK 10.0.22621.0 and CMake/CPack. The C++ runtime is linked statically. The project uses the C++ standard library, Windows SDK headers and libraries, and repository source. Package-manager manifests and redistributable DLLs are absent from the shipping app. |
| Installer | Inno Setup 7.1.1 x64, with its built-in LZMA2 compression. The installer bundles the app executable and MIT license, plus Inno's setup and uninstallation engine. The vendor bootstrap and `ISCC.exe` verified as signed by Pyrsys B.V. The bootstrap's SHA-256 matched the vendor release's published digest. [Vendor release](https://github.com/jrsoftware/issrc/releases/tag/is-7_1_1) |

The vendor repository's GitHub advisory endpoint returned an empty published list. The NIST NVD exact-phrase API search for Inno Setup returned two records. One applies to Inno 6.2.1 and earlier. The other applies to an unrelated mail server installer's elevated installation and directory permissions. Neither record identifies the Road Rug installer or its pinned Inno version as affected. That search covers records indexed under the query terms. [Inno record](https://nvd.nist.gov/vuln/detail/CVE-2025-15595) · [Mail server record](https://nvd.nist.gov/vuln/detail/CVE-2026-126625)

## Remaining risks

* The single-instance channel is cooperative within a Windows account. Same-user processes run with equivalent rights and can interfere with app windows or user-owned files. The snapshot checksum detects corruption. User profile ACLs provide the access boundary.
* Windows controls registered Shell extensions, file associations and Startup Apps policy. Explorer and third-party Shell providers can handle item verbs, including operations against network locations the user opens. Road Rug implements no application-level networking or updater.
* Installer and portable executables are unsigned. SHA-256 files are supplied alongside the release artifacts. The compiler bootstrap signature authenticates the vendor download.
* Real logout, reboot, physical display hot-plug, other Windows versions and an end-to-end Explorer process restart were outside the test session. Native recovery was exercised with replacement windows and forced termination of a disposable guard owner. The optional purge path was exercised against app-owned files and volatile registry fixtures.

## Verification results

| Check | Result |
| --- | --- |
| MSVC Release x64 and live Windows 11 Explorer, build 26300 | 16 of 16 CTest checks passed. The live overlay acceptance check also passed five consecutive runs. |
| MSVC AddressSanitizer, RelWithDebInfo | 16 of 16 CTest checks passed, including live desktop tests. |
| MSVC `/analyze /EHsc` | Clean application build completed without diagnostics after remediation. |
| Real app lifecycle | Quiet launch, single-instance Settings activation, and persisted texture and pattern choices passed across a complete exit and relaunch. |
| Real per-user installer lifecycle | Optional shortcuts, live installed launch, running-app upgrade, saved state and startup choice preservation, and uninstall passed under a medium-integrity token. Upgrade used an earlier installer version fixture with the current app binary. |

## References

[Windows DLL loading security](https://learn.microsoft.com/en-us/windows/win32/dlls/dynamic-link-library-security) · [Control Flow Guard](https://learn.microsoft.com/en-us/windows/win32/secbp/control-flow-guard) · [Windows file replacement](https://learn.microsoft.com/en-us/windows/win32/fileio/moving-and-replacing-files) · [Inno Setup security measures](https://jrsoftware.org/inno-setup/documentation/topic_securitymeasures.htm)
