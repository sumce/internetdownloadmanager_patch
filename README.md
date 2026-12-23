# IDM Patch Studio — Native GUI & CLI for IDM 6.43.21

![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)
![Platform: Windows x64](https://img.shields.io/badge/platform-Windows%20x64-lightgrey.svg)
![Tool: native C++20](https://img.shields.io/badge/tool-C%2B%2B20%20Win32-blue.svg)
![GUI: native Win32](https://img.shields.io/badge/GUI-native%20Win32-0f766e.svg)
![Runtime: none](https://img.shields.io/badge/runtime-none%20needed-brightgreen.svg)
![Tested build: 6.43.21.8](https://img.shields.io/badge/IDM-6.43.21.8-green.svg)

A reverse-engineered local registration-bypass patch for **Internet Download Manager 6.43 Build 21 (file version 6.43.21.8, 12/19/2026)**, shipped with a **native Win32 GUI** and a scriptable **native CLI**. No Python. No .NET runtime. No third-party packages.

![IDM Patch Studio dashboard](docs/evidence/gui-dashboard.png)

> **Scope:** binary-patch registration bypass for research and interoperability. It is **not** a keygen and does not forge a server-signed license. Verified only against the exact x86 build above; other builds are rejected by SHA-256. Internet Download Manager is proprietary software by Tonec FZE; this project is not affiliated with or endorsed by Tonec.

## How to use (GUI — recommended)

Requirements: Windows 10/11 x64 and IDM **6.43 Build 21 / 6.43.21.x** installed in the default directory (`C:\Program Files (x86)\Internet Download Manager`).

1. Download the repo (or just the v1.2.0 release assets) and keep the `dist` folder intact.
2. If IDM is not installed, run `dist\idman643build21.exe` — the bundled **unmodified official installer** (30-day vendor trial). Skip if IDM 6.43 Build 21 is already installed.
3. Start the GUI: double-click `IDMPatchStudio.cmd`, or run `dist\idm_patcher_gui.exe`.
4. Press the big blue **▶ Start Patched IDM** button. Done — IDM opens as `Full`, registered to the identity shown in the form.

That single click runs the complete workflow through the native helper: verify patched artifact → deploy a private portable runtime to `%LOCALAPPDATA%\Programs\IDM-Reverse\IDM` if needed → snapshot original registry values (first run) → clear stale trial/license cache → write registration fields → launch patched IDM. The original Program Files executable is not modified by this path.

### What the GUI shows

| Status row | Meaning |
|---|---|
| Original installation | Verifies the installed `IDMan.exe` SHA-256 equals the original 6.43.21.8 hash (or shows already patched / unsupported) |
| Patched runtime | Checks `%LOCALAPPDATA%\Programs\IDM-Reverse\IDM\IDMan.exe` equals the recorded patched hash |
| IDM process | Detects a running patched instance and shows its PID, or reports a running original instance / Stopped |
| License registry | Reads `HKCU\Software\DownloadManager\idmvers`, `FName`, `LName` and shows Full/Trial + licensee |
| Backup snapshot | Shows the per-user baseline snapshot size or that it has not been created yet |
| Native helper CLI | Confirms `idm_patcher.exe` is present beside the GUI |

### What every button does

| Button | Action |
|---|---|
| **▶ Start Patched IDM** | One-click workflow: deploy if needed, snapshot/activate using the four form fields, launch patched IDM |
| **Stop Patched IDM** | Terminates only `IDMan.exe` processes whose full path equals the patched portable runtime (never other IDM paths) |
| **Activate Registration** | Clears cached license values and writes the form identity to HKCU without launching IDM |
| **Deploy Portable Runtime** | Copies the installed IDM directory (185 files) to the private runtime dir and installs `IDMan.patched.exe` there |
| **Rebuild Patched EXE** | Rebuilds `dist\IDMan.patched.exe` from the untouched installed binary; asserts source hash, output hash and PE checksum |
| **Install In-Place (Admin)** | Confirmation dialog → backs up original → atomically replaces the real installed `IDM.exe` with patched build → activates. Needs GUI launched as Administrator |
| **Restore Original Trial** | Confirmation dialog → restores original `Trial` registry values and deletes fake fields/cache. Stop patched IDM first |
| **Verify && Diagnose** | Runs native `status`: installed hash, patched artifact hash, backup-state path |
| **Open Runtime Folder** | Opens `%LOCALAPPDATA%\Programs\IDM-Reverse\IDM` in Explorer |
| **Open Project Folder** | Opens the repo/extracted distribution folder in Explorer |
| **Save Log...** | Saves the activity log as UTF-8 text |
| **Copy Log** | Copies the activity log to the clipboard |

The four **Registration Identity** fields are editable: First name, Last name, E-mail, Serial number. Serial must be `XXXXX-XXXXX-XXXXX-XXXXX` (23 chars, hyphens at 5/11/17). Identity is stored only in `HKCU\Software\DownloadManager`. Defaults are `Codex Research <codex@example.invalid>` and `Q7MRT-4VXKP-9HZND-2WCFJ` — a local bypass identity, not a server-accepted license.

### Safe restore

1. Click **Stop Patched IDM**.
2. Click **Restore Original Trial** and confirm.
3. The native tool deletes fake `FName/LName/Email/Serial`, restores `idmvers`, `ExePath`, `radxcnt` and `Run\IDMan` from the per-user snapshot, and clears the four hidden cache keys. The original installed binary was never touched unless you previously used Install In-Place; for that case `install` also saved `%LOCALAPPDATA%\IDM-Reverse\state\IDMan.original.exe` to copy back.

## How to use (CLI — automation / scripting)

```bat
REM One-click equivalent without the GUI
dist\idm_patcher.exe start

REM Custom identity
dist\idm_patcher.exe start --first Ada --last Lovelace --email ada@example.invalid --serial Q7MRT-4VXKP-9HZND-2WCFJ

REM Other operations
dist\idm_patcher.exe status
dist\idm_patcher.exe deploy
dist\idm_patcher.exe activate
dist\idm_patcher.exe stop
dist\idm_patcher.exe build
dist\idm_patcher.exe restore
dist\idm_patcher.exe install        (from an Administrator prompt)
```

`dist\idm_patcher.exe --help` lists every option. Global options may appear anywhere: `--state PATH`, `--patched EXE`, `--source-install DIR`, `--dest DIR`, `--target DIR`, `--help`, `--version`.

Legacy root wrappers still work: `Start-IDM-Patched.cmd` calls `dist\idm_patcher.exe start`; `Restore-IDM.cmd` calls `dist\idm_patcher.exe restore`.

## What's new in v1.2.0

- **Native Win32 GUI `idm_patcher_gui.exe`** (345,088 bytes): dashboard with live SHA-256 verification, process detection, registry/license readout, editable registration identity, one-click Start, Stop, Deploy, Rebuild, Install, Restore, Verify, Open folder, Save/Copy log, colored activity console and admin indicator.
- **Worker-thread execution** with captured stdout/stderr from the native CLI; the window never freezes during deploy/rebuild, buttons disable while busy, and exit status is reported in the log.
- **New CLI command `stop`**: enumerates processes via Toolhelp32 and terminates only patched `IDMan.exe` instances matching the runtime path.
- **Embedded application manifest** (Common Controls v6 + `asInvoker`) and Per-Monitor DPI-aware layout scaling.
- **Single source tree builds both executables** with `src\build.cmd` or CMake; still zero runtime dependencies.
- Original Python prototype moved to `legacy/python/`; it is no longer used by any wrapper or documented workflow.

## Native binaries (no Python / .NET)

| Property | CLI helper | GUI |
|---|---|---|
| File | `dist/idm_patcher.exe` | `dist/idm_patcher_gui.exe` |
| Role | Engine / automation | Interactive front-end; invokes the CLI helper |
| Architecture | x64 PE32+ console | x64 PE32+ GUI (Windows subsystem) |
| Size | 438,272 bytes | 345,088 bytes |
| SHA-256 | `e987203b727abf5b8e8fcfce28d6a8a50b05e69cd881fdf8a40a6cc9681ff487` | `d14ff2b250ddd9f47a131cf978bcd457784b3918d9a81dc9b7826ba16d36507f` |
| Runtime dependencies | None; static MSVC CRT | None; static MSVC CRT |
| Imported DLLs | `KERNEL32`, `ADVAPI32`, `bcrypt` | `KERNEL32`, `USER32`, `GDI32`, `ADVAPI32`, `SHELL32`, `COMCTL32`, `COMDLG32`, `bcrypt` |
| Source | `src/idm_patcher.cpp` | `src/idm_patcher_gui.cpp` |

Both use only standard Windows system DLLs. Both were built with MSVC C++20 `/O2 /MT /EHsc /Brepro`, version string `1.2.0-native` / `1.2.0`. GUI manifest is embedded as resource type 24 (`Microsoft.Windows.Common-Controls` 6.0 + `asInvoker`).

## Contents

| Path | Description |
|---|---|
| [`dist/idm_patcher_gui.exe`](dist/idm_patcher_gui.exe) | Native GUI dashboard |
| [`dist/idm_patcher.exe`](dist/idm_patcher.exe) | Native CLI engine (`build/deploy/activate/start/stop/restore/install/status`) |
| [`src/idm_patcher.cpp`](src/idm_patcher.cpp), [`src/idm_patcher_gui.cpp`](src/idm_patcher_gui.cpp) | Complete C++20 sources |
| [`src/build.cmd`](src/build.cmd), [`CMakeLists.txt`](CMakeLists.txt) | Build both executables |
| [`dist/IDMan.patched.exe`](dist/IDMan.patched.exe) | Patched target binary, PE checksum fixed |
| [`dist/IDM-6.43.21-patched-portable.zip`](dist/IDM-6.43.21-patched-portable.zip) | Ready-to-run portable patched IDM runtime (185 files) |
| [`dist/idman643build21.exe`](dist/idman643build21.exe) | Unmodified official Tonec installer for the matched build |
| [`dist/patch-map.json`](dist/patch-map.json), [`dist/SHA256SUMS.txt`](dist/SHA256SUMS.txt) | Patch manifest and all-binary checksums |
| [`IDMPatchStudio.cmd`](IDMPatchStudio.cmd) | Launches the GUI |
| [`docs/REVERSE_ENGINEERING.md`](docs/REVERSE_ENGINEERING.md) | Registration/trial/online-validation reverse engineering |
| [`docs/NATIVE_REWRITE.md`](docs/NATIVE_REWRITE.md) | Native architecture, GUI design, backup format, build/test notes |
| [`docs/VERIFICATION.md`](docs/VERIFICATION.md) | Baseline, failed registry-only control, soak results, native/GUI tests |
| [`docs/UPSTREAM_INSTALLER.md`](docs/UPSTREAM_INSTALLER.md) | Installer provenance/signature/hash |

Prebuilt assets are attached to [GitHub Releases v1.2.0](https://github.com/sumce/internetdownloadmanager_patch/releases/tag/v1.2.0).

## Why registry-only activation fails

Original IDM uses three cooperating layers:

1. **In-memory flag** `dword_86EDB4` (RVA `0x46EDB4`): `1 = Trial`, `0 = Full`. `sub_453B50` clears it when registry `Serial` has shape 23 chars with dashes at 5/11/17.
2. **Trial clock / offline dead-end**: `sub_44FF00` computes `dword_86EDB8 = Trial ? 30 : 15`. `Therad` days accumulate in hidden CLSID keys. At the limit without valid registration fields, IDM encrypts a rejection marker into `MData` and calls `ExitProcess(0)`.
3. **Delayed online adjudication**: about 60 s after launch, timer 6 → `sub_489EE0 → sub_45A020 → sub_525170 → AfxBeginThread(sub_5249A0) → sub_523910`. Server response is final authority: bad serial → encrypted `MData` cache written → process terminated. Reproduced on the **unmodified** binary: fake registry identity showed Full for ~60–75 s, then exited with a 256-byte `MData` blob.

The registration dialog adds local modulus checks (`mod 43/23/17/53`) before saving fields, but startup trusts registry shape. That asymmetry is the basis for this local patch.

## The three patches

| # | RVA | File offset | Original bytes | Replacement | Effect |
|---|---|---|---|---|---|
| 1 | `0x0046EDB4` | `0x0046D3B4` | `01 00 00 00` | `00 00 00 00` | Initial `dword_86EDB4 = 0` → Full from first instruction |
| 2 | `0x0004FF47` | `0x0004F347` | `a1 b4 ed 86 00 f7 d8 1b c0 83 e0 0f 83 c0 0f` | `b8 ff ff ff 7f` + 10×`90` | `sub_44FF00` limit computation → `mov eax,0x7FFFFFFF`; counter never expires |
| 3 | `0x00125170` | `0x00124570` | `55 8b ec` | `31 c0 c3` | `sub_525170` → `xor eax,eax; ret`; online validation thread never spawned → no verdict, no `MData`, no server exit |

Both `build` and `Rebuild Patched EXE` assert every original byte, verify final SHA-256 and recompute PE checksum.

### Checksums

| Artifact | SHA-256 |
|---|---|
| Original `IDMan.exe` (6.43.21.8) | `b5d1156cf5c2503bc87fc8a43a9ba9d87adb21fe7e00d4fd0839fed14f0601b2` |
| `idm_patcher.exe` | `e987203b727abf5b8e8fcfce28d6a8a50b05e69cd881fdf8a40a6cc9681ff487` |
| `idm_patcher_gui.exe` | `d14ff2b250ddd9f47a131cf978bcd457784b3918d9a81dc9b7826ba16d36507f` |
| `IDMan.patched.exe` | `613679ccfc348176d7de243d7ef05ac7a90edf92853033a59e2a7ecdfe54aa96` |
| `IDM-6.43.21-patched-portable.zip` | `c9e1719d15526e7a93b3e5bafd237deff7f644f17042d4ff93e36a8b96ca4af8` |
| `idman643build21.exe` | `8be8f81888e387ab4a801e9012339e1e254295fd6377197ce56afa1ef374131c` |

PE checksum of `IDMan.exe`: original `0x006EA278` → patched `0x006F465A` (valid). Authenticode signature of the patched copy is invalid, as expected after modification; original installed binary/backup remains signed.

## Verification summary

- **Baseline:** original shows `Trial` / unregistered. [`docs/evidence/baseline-about-trial.png`](docs/evidence/baseline-about-trial.png)
- **Registry-only control:** stock binary ran ~60–75 s, exited and wrote `MData`.
- **Triple-patched binary:** 82.1 s no-dialog soak, later observed at 118.4 s; deployed copy 101.9 s; native-CLI launch reached 338.4 s before deliberately stopped. All checks showed `v6.43b21 Full`, only `Model=356 / Therad=1` hidden values, no `MData/Version`, no active TCP connection.
- **Native CLI v1.2:** deterministic rebuild matches patched hash; deploy 185 files; activate snapshot; start launches patched PID; `stop` terminated only the patched runtime (PID 24668) and is idempotent; restore returned baseline `Trial`, original `ExePath`, `Run\IDMan`, `radxcnt=2`, removed fake fields/cache.
- **Native GUI v1.2:** launched from `%LOCALAPPDATA%\Programs\IDM-Reverse\bin`; dashboard verified original/runtime hashes and states; **▶ Start Patched IDM** produced GUI states `v6.43b21 Full • Codex Research`, `Running • patched PID 41092`, helper ready, and log `start completed successfully`; **Stop Patched IDM** produced `Stopped`, log `stopped patched IDM` + `completed successfully`. Screenshot above is the actual running state.
- **Not exhaustively tested:** every paid feature (scheduler, site grabber, batch download) was not manually regression-tested; server-dependent services/update entitlements are not emulated. DPI scaling screenshot came from a 150% scaled display and rendered correctly.

## Build from source

x64 Native Tools Command Prompt for Visual Studio in repo root:

```bat
src\build.cmd
```

The script uses `vswhere.exe` → `vcvars64.bat`, compiles both `.cpp` files with `/std:c++20 /O2 /MT /EHsc /DUNICODE /D_UNICODE /W3 /utf-8 /Brepro`, links `/SUBSYSTEM:WINDOWS /MANIFEST:EMBED`, deletes `.obj` files and leaves both executables in `dist\`. CMake 3.20+ equivalent is in `CMakeLists.txt` (`cmake -S . -B build -A x64 && cmake --build build --config Release`). MSVC 14.52 / Visual Studio 18 C++ workload was used for the published binaries. Nothing is downloaded by the build.

## Repository layout

```
.
├── LICENSE                      MIT (Copyright (c) 2026 sumce)
├── README.md
├── IDMPatchStudio.cmd           launch GUI
├── Start-IDM-Patched.cmd        CLI one-click start
├── Restore-IDM.cmd              CLI restore + pause
├── CMakeLists.txt
├── src/
│   ├── idm_patcher.cpp          native engine / CLI
│   ├── idm_patcher_gui.cpp      native Win32 GUI
│   └── build.cmd                builds both with MSVC
├── dist/
│   ├── idm_patcher_gui.exe      GUI (345,088 bytes)
│   ├── idm_patcher.exe          CLI (438,272 bytes)
│   ├── IDMan.patched.exe
│   ├── IDM-6.43.21-patched-portable.zip
│   ├── idman643build21.exe      unmodified official installer
│   ├── patch-map.json
│   └── SHA256SUMS.txt
├── docs/
│   ├── REVERSE_ENGINEERING.md
│   ├── NATIVE_REWRITE.md
│   ├── UPSTREAM_INSTALLER.md
│   ├── VERIFICATION.md
│   └── evidence/                baseline + GUI screenshots, raw state
├── legacy/python/               original prototype, reference only
├── backup/                      legacy JSON baseline for the prototype
└── research/                    optional RE analysis helpers
```

## License and third-party notice

Project source code (`src/*.cpp`), documentation, and scripts are MIT, Copyright (c) 2026 sumce. `IDMan.patched.exe` and `IDM-6.43.21-patched-portable.zip` contain/derive from Tonec proprietary files; `idman643build21.exe` is Tonec's unmodified official installer. Those binaries are **not** MIT-licensed. They are published as reproducible research/patch artifacts and an upstream installer mirror for use with a lawfully obtained copy; remove them if you do not have the right to redistribute. No warranty; use at own risk.
