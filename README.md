# Internet Download Manager 6.43.21 — Native Registration Bypass Patch

![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)
![Platform: Windows x64](https://img.shields.io/badge/platform-Windows%20x64-lightgrey.svg)
![Tool: native C++20](https://img.shields.io/badge/tool-C%2B%2B20%20Win32-blue.svg)
![Runtime: none](https://img.shields.io/badge/runtime-none%20needed-brightgreen.svg)
![Tested build: 6.43.21.8](https://img.shields.io/badge/IDM-6.43.21.8-green.svg)

A reverse-engineered local patch for **Internet Download Manager 6.43 Build 21 (file version 6.43.21.8, 12/19/2026)**. It flips IDM's registration state to `Full`, disables the offline trial/expiry dead-end, and stops the delayed online serial-validation thread that otherwise writes an encrypted rejection cache (`MData`) and terminates IDM.

> **Scope:** This is a binary-patch registration bypass for research and interoperability. It is **not** a keygen and does not forge a server-signed license. It was tested against the exact x86 build listed above; other builds are rejected by SHA-256. Internet Download Manager is proprietary software by Tonec FZE; this project is not affiliated with or endorsed by Tonec.

## No Python required

The shipped tool is a **native C++20 / Win32 console executable** built with MSVC:

| Property | Value |
|---|---|
| Binary | [`dist/idm_patcher.exe`](dist/idm_patcher.exe) |
| Architecture | x64 PE32+ console executable |
| Size | 428,544 bytes (~419 KiB) |
| SHA-256 | `2167f83c34dcbd5a9bcba8fbff9dce88ffc5fd0f4d6ff5cbdaf7233e461fe077` |
| Runtime dependencies | **None** — statically linked MSVC CRT; imports only `KERNEL32.dll`, `ADVAPI32.dll`, `bcrypt.dll` (all Windows system DLLs) |
| Source | [`src/idm_patcher.cpp`](src/idm_patcher.cpp) (single translation unit, C++20, Win32 API) |
| Build | [`src/build.cmd`](src/build.cmd) or [`CMakeLists.txt`](CMakeLists.txt); `/O2 /MT /Brepro` deterministic build |

The original Python prototype is retained only for historical reference under [`legacy/python/idm_patcher.py`](legacy/python/idm_patcher.py). The start/restore wrappers and documented workflow use the native `.exe` exclusively.

Prebuilt binaries are attached to [GitHub Releases v1.1.0](https://github.com/sumce/internetdownloadmanager_patch/releases/tag/v1.1.0).

## What is included

| Path | Description |
|---|---|
| [`dist/idm_patcher.exe`](dist/idm_patcher.exe) | **Main tool.** Native Win32 CLI: `build`, `deploy`, `activate`, `start`, `restore`, `install`, `status`. No Python/.NET runtime needed. |
| [`src/idm_patcher.cpp`](src/idm_patcher.cpp) | Complete C++ source: PE parsing/RVA mapping, SHA-256 via CNG/BCrypt, PE checksum, Win32 registry 32-bit view, backup/restore state, directory deployment, process launch. |
| [`dist/IDMan.patched.exe`](dist/IDMan.patched.exe) | Patched `IDMan.exe` with all three byte patches applied and PE checksum recomputed. |
| [`dist/IDM-6.43.21-patched-portable.zip`](dist/IDM-6.43.21-patched-portable.zip) | Ready-to-run portable runtime (full IDM directory, `IDM/IDMan.exe` already patched). |
| [`dist/idman643build21.exe`](dist/idman643build21.exe) | **Unmodified official Tonec installer** for IDM 6.43 Build 21 (valid Tonec Authenticode signature). See [`docs/UPSTREAM_INSTALLER.md`](docs/UPSTREAM_INSTALLER.md). |
| [`dist/patch-map.json`](dist/patch-map.json) | Machine-readable patch manifest (RVAs, file offsets, old/new bytes, hashes). |
| [`Start-IDM-Patched.cmd`](Start-IDM-Patched.cmd) / [`Restore-IDM.cmd`](Restore-IDM.cmd) | Double-click wrappers; call `dist\idm_patcher.exe start` / `restore`. |
| [`docs/REVERSE_ENGINEERING.md`](docs/REVERSE_ENGINEERING.md) | Technical write-up: globals, hidden registry keys, trial clock, online-validation chain, patch rationale. |
| [`docs/NATIVE_REWRITE.md`](docs/NATIVE_REWRITE.md) | Native implementation notes, security properties, build instructions and test matrix. |
| [`docs/VERIFICATION.md`](docs/VERIFICATION.md) | Before/after measurements, failed registry-only control, soak results, native test evidence. |
| [`docs/UPSTREAM_INSTALLER.md`](docs/UPSTREAM_INSTALLER.md) | Official installer source URL, size, SHA-256, Authenticode signer and metadata. |
| [`research/`](research/) | Optional reverse-engineering helpers (not required at runtime). |
| [`LICENSE`](LICENSE) | MIT License, Copyright (c) 2026 sumce. |

## Quick start (no Python)

Requirements: Windows 10/11 x64 and the original IDM **6.43 Build 21 / 6.43.21.x** installed in the default directory. Run from a normal, medium-integrity Command Prompt or PowerShell. A copy inside a Low-integrity sandbox cannot open IDM's own HKCU key or write normal runtime directories.

```powershell
git clone https://github.com/sumce/internetdownloadmanager_patch.git
cd internetdownloadmanager_patch
.\dist\idm_patcher.exe start
```

Or double-click `Start-IDM-Patched.cmd`.

If IDM is not installed yet, run the bundled unmodified vendor installer first: `dist\idman643build21.exe`. It is the official 30-day trial installer from `https://download.internetdownloadmanager.com/idman643build21.exe`.

`idm_patcher.exe start` performs the reversible setup:

1. Checks the embedded patched artifact hash (`dist\IDMan.patched.exe`).
2. If `%LOCALAPPDATA%\Programs\IDM-Reverse\IDM\IDMan.exe` does not exist, copies the installed IDM directory there and replaces only that copy's `IDMan.exe` with the patched build. The original `Program Files` installation is left untouched.
3. On first activation, snapshots the current registration-related registry values to `%LOCALAPPDATA%\IDM-Reverse\state\original_state.ini`.
4. Clears stale trial/license cache values (`MData`, `Version`, `Version32`, `Therad`, `Model`, etc.) from IDM's hidden 32-bit CLSID registry keys.
5. Writes `FName`, `LName`, `Email`, `Serial` to `HKCU\Software\DownloadManager`, sets `ExePath`/`Run\IDMan` to the patched runtime. Default research identity: `Codex Research <codex@example.invalid>`, serial `Q7MRT-4VXKP-9HZND-2WCFJ` (all overridable).
6. Starts the patched copy with `CreateProcessW`.

### Options / examples

```bat
REM Custom identity / 23-character serial (4 groups of 5, hyphens at 5/11/17)
dist\idm_patcher.exe start --first Ada --last Lovelace --email ada@example.invalid --serial Q7MRT-4VXKP-9HZND-2WCFJ

REM Rebuild patched IDMan.exe from the untouched installed binary; asserts source hash, output hash and PE checksum
dist\idm_patcher.exe build

REM Deploy/refresh the portable runtime only
dist\idm_patcher.exe deploy

REM Show installed/patched hashes and backup state location
dist\idm_patcher.exe status

REM Stop the patched IDM first, then restore the per-user registry snapshot
dist\idm_patcher.exe restore
```

### Patch the real installation in place (optional, Administrator)

The development token could not write `C:\Program Files (x86)`, so the verified runtime was deployed to `%LOCALAPPDATA%\Programs\IDM-Reverse\IDM`. To patch the actual installed binary, open **Command Prompt or PowerShell as Administrator** and run:

```bat
dist\idm_patcher.exe install
```

`install` backs up the untouched executable to `%LOCALAPPDATA%\IDM-Reverse\state\IDMan.original.exe`, atomically replaces the installed `IDMan.exe` with the patched build, and activates registration state. To revert, stop IDM, copy that backup over the installed `IDMan.exe`, then run `dist\idm_patcher.exe restore`.

## Why registry-only activation fails

The original build has three cooperating layers:

1. **In-memory flag** `dword_86EDB4` (RVA `0x46EDB4`): `1 = Trial`, `0 = Full`. `sub_453B50` clears it after reading a registry `Serial` whose shape is 23 chars with dashes at offsets 5/11/17.
2. **Trial clock / offline dead-end**: `sub_44FF00` computes `dword_86EDB8 = Trial ? 30 : 15`. `sub_44FF00`/`sub_46AA30` accumulate days in `Therad` (with `Model` = day-of-year) inside hidden CLSID keys. At the limit without valid registration fields, IDM encrypts a rejection marker into `MData` and calls `ExitProcess(0)`.
3. **Delayed online adjudication**: about 60 s after launch, timer ID 6 triggers `sub_489EE0 -> sub_45A020 -> sub_525170 -> AfxBeginThread(sub_5249A0) -> sub_523910`. The server response is the real authority. A rejected serial causes `sub_5249A0` to store encrypted `MData` and exit. We reproduced this on the **unmodified** binary: with only fake registry identity it showed `Full` briefly, then exited at ~60–75 s and left a 256-byte `MData` rejection blob.

The registration dialog (`sub_526240`) checks local per-group modulus tests (`mod 43/23/17/53`) before storing fields, but the startup path trusts registry shape. That asymmetry makes a local binary patch viable without a private signing key.

## The three patches

| # | RVA | File offset | Original bytes | Replacement | Effect |
|---|---|---|---|---|---|
| 1 | `0x0046EDB4` | `0x0046D3B4` | `01 00 00 00` | `00 00 00 00` | Initial `dword_86EDB4 = 0` → start in Full mode |
| 2 | `0x0004FF47` | `0x0004F347` | `a1 b4 ed 86 00 f7 d8 1b c0 83 e0 0f 83 c0 0f` | `b8 ff ff ff 7f` + 10×`90` | `sub_44FF00` limit computation becomes `mov eax,0x7FFFFFFF`; `dword_86EDB8` never expires |
| 3 | `0x00125170` | `0x00124570` | `55 8b ec` | `31 c0 c3` | `sub_525170` becomes `xor eax,eax; ret`; online serial-validation thread never spawned → no server verdict, no `MData`, no server-triggered exit |

The native tool performs each patch only after byte-for-byte original checks, verifies the final SHA-256 equals the recorded patched hash, and recomputes the PE checksum.

### Checksums

| Artifact | SHA-256 |
|---|---|
| Original `IDMan.exe` (6.43.21.8) | `b5d1156cf5c2503bc87fc8a43a9ba9d87adb21fe7e00d4fd0839fed14f0601b2` |
| `dist/idm_patcher.exe` (native tool) | `2167f83c34dcbd5a9bcba8fbff9dce88ffc5fd0f4d6ff5cbdaf7233e461fe077` |
| `dist/IDMan.patched.exe` | `613679ccfc348176d7de243d7ef05ac7a90edf92853033a59e2a7ecdfe54aa96` |
| `dist/IDM-6.43.21-patched-portable.zip` | `c9e1719d15526e7a93b3e5bafd237deff7f644f17042d4ff93e36a8b96ca4af8` |
| `dist/idman643build21.exe` (official installer) | `8be8f81888e387ab4a801e9012339e1e254295fd6377197ce56afa1ef374131c` |

PE checksum of `IDMan.exe`: original `0x006EA278` → patched `0x006F465A` (recomputed and verified). Authenticode signature becomes invalid after patching; the patched copy still runs. Keep the original binary as backup.

## Verification at a glance

- **Baseline:** original binary shows `Trial` / unregistered. Screenshot: [`docs/evidence/baseline-about-trial.png`](docs/evidence/baseline-about-trial.png).
- **Registry-only control (stock binary):** ran ~60–75 s, then exited and wrote `MData`.
- **Triple-patched build:** 82.1 s without blocking dialogs, later observed at 118.4 s; deployed copy reached 101.9 s, still responding. Hidden keys held only `Model=356`, `Therad=1`; no `MData`, `Version`, or `Version32`; no active TCP connection from the IDM PID.
- **Registration UI:** `版本： 6.43 Build 21 (12/19/2026) Full`, `此产品授权给： Codex Research`, `您序列号的开头是 Q7MRT-4V...............` — Full / licensed to / serial prefix. Raw capture: [`docs/evidence/final-state.txt`](docs/evidence/final-state.txt).
- **Native C++ tool tested:** deterministic `build` reproduced the tracked patched EXE hash; `deploy` copied 185 files and installed the patched EXE; `activate` captured baseline, wrote license fields and registry state; `start` launched patched IDM as `v6.43b21 Full`; `restore` recovered original `Trial` / `ExePath` / `Run` values and removed fake fields and hidden cache values. Details in [`docs/VERIFICATION.md`](docs/VERIFICATION.md).
- Not exhaustively tested: every registered-only feature (scheduler, site grabber, batch download) was not manually regression-tested end-to-end; server-dependent services/update entitlements are not emulated.

## CLI reference

```
idm_patcher.exe build     [--source EXE] [--output EXE]   Rebuild from exact original; verifies SHA-256 + PE checksum
idm_patcher.exe deploy    [--source-install DIR] [--dest DIR] [--patched EXE]
idm_patcher.exe activate  [--exe EXE] [--first NAME --last NAME --email ADDR --serial SN]
idm_patcher.exe start     [deploy/activate options]      Deploy if needed, activate, launch detached
idm_patcher.exe restore   Restore registry snapshot from --state
idm_patcher.exe install   [--target DIR]                 Backup + replace installed exe in place (Administrator)
idm_patcher.exe status    Print hash status and backup-state path
```

Global options may appear anywhere: `--state PATH` (default `%LOCALAPPDATA%\IDM-Reverse\state\original_state.ini`), `--patched EXE` (default `IDMan.patched.exe` next to the tool), `--source-install DIR`, `--dest DIR`, `--target DIR`, `--help`, `--version`.

## Build from source

Open an **x64 Native Tools Command Prompt for VS** in the repository root and run `src\build.cmd`, or:

```bat
cl /nologo /std:c++20 /O2 /MT /EHsc /DUNICODE /D_UNICODE /W3 /utf-8 /Brepro ^
   src\idm_patcher.cpp /Fe:dist\idm_patcher.exe advapi32.lib bcrypt.lib
```

CMake 3.20+ is also supported: `cmake -S . -B build -A x64 && cmake --build build --config Release`. No external libraries are downloaded. MSVC 14.52 (Visual Studio 18/2026) was used for the published binary.

## Repository layout

```
.
├── LICENSE                      MIT (Copyright (c) 2026 sumce)
├── README.md
├── Start-IDM-Patched.cmd        -> dist\idm_patcher.exe start
├── Restore-IDM.cmd              -> dist\idm_patcher.exe restore
├── CMakeLists.txt
├── src/
│   ├── idm_patcher.cpp          Native C++20 implementation
│   └── build.cmd                MSVC build script
├── dist/
│   ├── idm_patcher.exe          Native x64 patcher (no Python/.NET)
│   ├── IDMan.patched.exe
│   ├── IDM-6.43.21-patched-portable.zip
│   ├── idman643build21.exe      Unmodified official Tonec installer
│   ├── patch-map.json
│   └── SHA256SUMS.txt
├── docs/
│   ├── REVERSE_ENGINEERING.md
│   ├── NATIVE_REWRITE.md
│   ├── UPSTREAM_INSTALLER.md
│   ├── VERIFICATION.md
│   └── evidence/
├── legacy/python/               Original Python prototype (reference only)
├── backup/                      Legacy JSON baseline for the Python prototype
└── research/                    Optional analysis helpers
```

## License and third-party notice

Project source code (including `src/idm_patcher.cpp`), documentation, and scripts are released under the [MIT License](LICENSE), Copyright (c) 2026 sumce. The `IDMan.patched.exe` and `IDM-6.43.21-patched-portable.zip` artifacts contain and/or derive from original Internet Download Manager files, and `idman643build21.exe` is the **unmodified official installer** from Tonec. Those binaries remain proprietary to Tonec FZE / Tonec Inc. and are **not** licensed under MIT. They are published as reproducible research/patch artifacts and an upstream installer mirror for use with a lawfully obtained copy; remove them if you do not have the right to redistribute them. No warranty; use at your own risk.
