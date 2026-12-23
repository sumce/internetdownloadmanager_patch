# IDM Patch Studio v1.3.0 — Compact Multilingual Native GUI + CLI

![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)
![Platform: Windows x64](https://img.shields.io/badge/platform-Windows%20x64-lightgrey.svg)
![Tool: native C++20](https://img.shields.io/badge/tool-C%2B%2B20%20Win32-blue.svg)
![GUI: native Win32](https://img.shields.io/badge/GUI-native%20Win32-0f766e.svg)
![Runtime: none](https://img.shields.io/badge/runtime-none%20needed-brightgreen.svg)
![Languages: EN 简体 繁體](https://img.shields.io/badge/languages-EN%20%7C%20%E7%AE%80%E4%BD%93%20%7C%20%E7%B9%81%E9%AB%94-blueviolet.svg)
![Tested build: 6.43.21.8](https://img.shields.io/badge/IDM-6.43.21.8-green.svg)

A reverse-engineered local registration-bypass patch for **Internet Download Manager 6.43 Build 21 (file version 6.43.21.8, 12/19/2026)**, with a compact **native Win32 GUI**, a **multilingual interface**, accurate **installed-location detection**, and a scriptable **native CLI**. No Python. No .NET runtime. No third-party packages.

![IDM Patch Studio English dashboard](docs/evidence/gui-dashboard-en.png)

Localized screenshots: [简体中文](docs/evidence/gui-dashboard-zh-CN.png) · [繁體中文](docs/evidence/gui-dashboard-zh-TW.png) · [English](docs/evidence/gui-dashboard-en.png)

> **Scope:** binary-patch registration bypass for research and interoperability. It is **not** a keygen and does not forge a server-signed license. Verified only against the exact x86 build above; other builds are rejected by SHA-256. Internet Download Manager is proprietary software by Tonec FZE; this project is not affiliated with or endorsed by Tonec.

## What's new in v1.3.0

### 1. Multilingual UI (English / 简体中文 / 繁體中文)

- **Auto-detects Windows display language** on first launch: Chinese Simplified → 简体中文, Chinese Traditional/Hong Kong/Macau → 繁體中文, everything else → English.
- **Live language switcher** in the header (`English` / `简体中文` / `繁體中文`). The entire UI retranslates immediately: section headings, captions, status values, identity labels/hint, all buttons, confirmation/error dialogs, activity log header/footer, intro help, tooltip, and window title.
- Fonts switch automatically: Segoe UI/Consolas for English, Microsoft YaHei UI for Chinese, with ClearType and DPI scaling.
- Selection is persisted per-user in `%LOCALAPPDATA%\IDM-Reverse\state\gui.ini` (`lang=ZH_CN` etc.); delete that file to return to auto-detection.
- CLI output remains in English for scripting stability.

### 2. Much more compact layout

- Logical client area reduced from **980×872 → 880×650** pixels. At the tested 150% DPI scaling, the actual window shrank from **1474×1355 → 1324×1022**, about **32% less window area**.
- Tighter header (68 px), denser 4-row status card, slimmer identity fields, action buttons packed into three rows, shorter log panel and footer.
- No functionality was removed. Install-source path now occupies a full-width row and the manual **Locate IDM...** button lives inside the status card.

### 3. Accurate installed-location detection

The engine no longer assumes `C:\Program Files (x86)\Internet Download Manager`. `detect` gathers candidates from multiple independent Windows sources, validates each candidate by SHA-256, and selects the real installation:

| Priority | Evidence source | Notes |
|---|---|---|
| 1 | Original `ExePath` in our per-user backup snapshot | Most specific after our tool has redirected `ExePath` to the portable runtime; preserves the real pre-activation install path, including custom drives/folders |
| 2 | `HKCU\Software\DownloadManager\ExePath` | IDM's own record; ignored if it currently points inside our `%LOCALAPPDATA%\Programs\IDM-Reverse` runtime |
| 3 | Windows Uninstall registry | Enumerates `DisplayName`, `Publisher`, `DisplayIcon`, `InstallLocation`, `UninstallString` across HKLM 64-bit, HKLM 32-bit (`WOW6432Node`) and HKCU; parses quoted/comma-suffixed icon paths |
| 4 | COM `InProcServer32` for `{CDC95B92-E27C-4745-A8C5-64A52A78855D}` | IDM shell extension DLL parent → `IDMan.exe` (HKLM/HKCU, 32/64 views) |
| 5 | App Paths `IDMan.exe` | HKLM/HKCU both views |
| 6 | Running `IDMan.exe` process | Full image path via Toolhelp32 + `QueryFullProcessImageNameW`, excluding our runtime |
| 7 | Default Program Files directories | Last resort only |

Every candidate must exist and hash to either the untouched original (`b5d115…01b2`) or this project's patched build (`613679…aa96`). The chosen path and the evidence source are reported by `idm_patcher.exe detect`; `status` displays install directory, evidence, hash and original/patched classification. All commands (`start`, `deploy`, `build`, `status`, `install`) automatically use the detected directory. `--source-install DIR` still overrides explicitly.

**GUI:** the `Install source` row shows the full detected path and verification state; hover the row for a tooltip containing the complete path. If detection ever fails, click **Locate IDM...**, select the installed `IDMan.exe` (must be the supported original or patched build), and the override is persisted in `gui.ini`.

**Validated custom-location test:** copied the untouched installation to `%LOCALAPPDATA%\Programs\IDM-Custom-Test\IDM`, wrote that path as the original `ExePath` in a test backup snapshot while HKCU `ExePath` still pointed to the portable runtime and Windows Uninstall metadata still pointed to Program Files. `detect` chose the custom directory, hash `b5d115…01b2`, evidence “original ExePath saved in per-user backup snapshot”. No hard-coded default was used. Normal detection on this machine independently reports the Program Files installation from the backup snapshot; before any snapshot exists it resolves the same install through Windows Uninstall `DisplayIcon`.

## How to use (GUI)

Requirements: Windows 10/11 x64 and IDM 6.43 Build 21 installed (default or custom location).

1. Download/clone the repo or the Release v1.3.0 assets; keep `dist\idm_patcher_gui.exe` and `dist\idm_patcher.exe` together.
2. If IDM is not installed, run `dist\idman643build21.exe` (unmodified official trial installer). Skip if already installed.
3. Double-click `IDMPatchStudio.cmd` or run `dist\idm_patcher_gui.exe`.
4. Check **Install source**: it should show your actual path + `original verified` (or `already patched`). Theme/language can be changed at top right at any time.
5. Optionally edit First name / Last name / E-mail / Serial. Default: `Codex Research <codex@example.invalid>`, serial `Q7MRT-4VXKP-9HZND-2WCFJ`.
6. Press **▶ Start Patched IDM**. The GUI invokes the native engine to deploy the private portable runtime if needed, snapshot original registry values on first run, clear stale trial caches, write the registration fields, and launch patched IDM. Status changes to `Running • patched PID xxxx` and `v6.43b21 Full`.

Localized button names:

| English | 简体中文 | 繁體中文 | Action |
|---|---|---|---|
| ▶ Start Patched IDM | ▶ 启动补丁版 IDM | ▶ 啟動補丁版 IDM | Full one-click workflow |
| Stop Patched IDM | 停止补丁版 IDM | 停止補丁版 IDM | Kill only patched runtime processes |
| Activate Registration | 写入注册状态 | 寫入註冊狀態 | Write identity/clear cache without launching |
| Deploy Portable Runtime | 部署便携运行目录 | 部署可攜式執行目錄 | Copy install dir (185 files) + patched EXE to private runtime |
| Rebuild Patched EXE | 重新生成补丁 EXE | 重新產生補丁 EXE | Deterministic rebuild from verified original |
| Install In-Place (Admin) | 就地安装（管理员） | 就地安裝（管理員） | Confirm → backup original → atomic replace real installed EXE |
| Restore Original Trial | 恢复原版试用 | 還原原版試用 | Confirm → restore per-user registry snapshot |
| Verify && Diagnose | 验证与诊断 | 驗證與診斷 | Run native `status` |
| Locate IDM... | 定位 IDM... | 定位 IDM... | Manually select installed `IDMan.exe`; validated + persisted |
| Open Runtime Folder | 打开运行目录 | 開啟執行目錄 | Open portable runtime in Explorer |
| Open Project Folder | 打开项目目录 | 開啟專案目錄 | Open repo/extracted project directory |
| Save Log... | 保存日志... | 儲存日誌... | Save activity log UTF-8 |
| Copy Log | 复制日志 | 複製日誌 | Copy log to clipboard |

Status rows: **Install source**, **Patched runtime**, **IDM process**, **License registry**, **Backup snapshot**, **Native helper CLI**. Values are color-coded green/amber/red/muted. Bottom bar shows Ready + Administrator/Standard-user state. Busy actions disable controls and veto closing until completion.

### Restore

Click **Stop Patched IDM**, then **Restore Original Trial** and confirm. Fake `FName/LName/Email/Serial` are removed; `idmvers`, `ExePath`, `radxcnt`, `Run\IDMan` are restored from `%LOCALAPPDATA%\IDM-Reverse\state\original_state.ini`; all four hidden cache keys are restored byte-exact. Original installed binary is untouched unless `Install In-Place` was used; that command saves `%LOCALAPPDATA%\IDM-Reverse\state\IDMan.original.exe`.

## CLI (automation)

```bat
dist\idm_patcher.exe detect
dist\idm_patcher.exe detect --quiet 1
dist\idm_patcher.exe status
dist\idm_patcher.exe start
dist\idm_patcher.exe start --first Ada --last Lovelace --email ada@example.invalid --serial Q7MRT-4VXKP-9HZND-2WCFJ
dist\idm_patcher.exe stop
dist\idm_patcher.exe activate
dist\idm_patcher.exe deploy
dist\idm_patcher.exe build
dist\idm_patcher.exe restore
dist\idm_patcher.exe install
```

- `detect` prints path, executable, build classification, SHA-256 and evidence. `--quiet 1` prints only the directory (used by the GUI).
- `--source-install DIR` explicitly overrides detection for `detect/status/start/deploy/build`; `--target DIR` overrides `install` destination.
- Other global options: `--state PATH`, `--patched EXE`, `--dest DIR`, `--help`, `--version`.

Native versions: `idm_patcher 1.3.0-native` and GUI `v1.3.0`.

## Binaries (no Python / .NET)

| Property | CLI engine | GUI |
|---|---|---|
| File | `dist/idm_patcher.exe` | `dist/idm_patcher_gui.exe` |
| Size | **468,480 bytes** | **374,784 bytes** |
| SHA-256 | `6228580073044ef35fd18370dbd25ac77920ae22857b82a9d752ac67204bd64a` | `96166f7f8306d1d73e5e83fa0afbc12b81c1c47676424c1c622b348837ee028e` |
| Architecture | x64 PE32+ console | x64 PE32+ GUI |
| Runtime deps | None; static MSVC CRT | None; static MSVC CRT |
| DLL imports | `KERNEL32`, `ADVAPI32`, `bcrypt` | `KERNEL32`, `USER32`, `GDI32`, `ADVAPI32`, `SHELL32`, `COMCTL32`, `COMDLG32`, `bcrypt` |
| Manifest | — | embedded Common Controls 6.0 + `asInvoker` |

Both built with MSVC 19.52 C++20, `/O2 /MT /EHsc /DUNICODE /D_UNICODE /W3 /utf-8 /Brepro`. No third-party runtime or downloaded dependency.

## Contents

| Path | Description |
|---|---|
| [`dist/idm_patcher_gui.exe`](dist/idm_patcher_gui.exe) | Compact multilingual GUI |
| [`dist/idm_patcher.exe`](dist/idm_patcher.exe) | Native engine/CLI with `detect`, `stop`, etc. |
| [`src/idm_patcher.cpp`](src/idm_patcher.cpp), [`src/idm_patcher_gui.cpp`](src/idm_patcher_gui.cpp) | Complete C++20 sources |
| [`src/build.cmd`](src/build.cmd), [`CMakeLists.txt`](CMakeLists.txt) | Build both executables |
| [`dist/IDMan.patched.exe`](dist/IDMan.patched.exe) | Patched target binary, PE checksum fixed |
| [`dist/IDM-6.43.21-patched-portable.zip`](dist/IDM-6.43.21-patched-portable.zip) | Ready-to-run portable patched runtime (185 files) |
| [`dist/idman643build21.exe`](dist/idman643build21.exe) | Unmodified official Tonec installer for matched build |
| [`dist/patch-map.json`](dist/patch-map.json), [`dist/SHA256SUMS.txt`](dist/SHA256SUMS.txt) | Patch manifest + all-binary checksums |
| [`docs/REVERSE_ENGINEERING.md`](docs/REVERSE_ENGINEERING.md) | Authorization/trial/online-validation analysis |
| [`docs/NATIVE_REWRITE.md`](docs/NATIVE_REWRITE.md) | Native architecture, i18n, layout, detection, backup format |
| [`docs/VERIFICATION.md`](docs/VERIFICATION.md) | Baseline/control/soak/CLI/GUI/multilingual/custom-location tests |
| [`docs/UPSTREAM_INSTALLER.md`](docs/UPSTREAM_INSTALLER.md) | Installer signature/hash/provenance |

Prebuilt assets: [GitHub Releases v1.3.0](https://github.com/sumce/internetdownloadmanager_patch/releases/tag/v1.3.0). Assets: GUI, CLI, standalone patched EXE, portable ZIP, official installer, SHA256SUMS.

## Why registry-only activation fails (reverse-engineering summary)

Original IDM uses three cooperating layers:

1. **Registration flag** `dword_86EDB4` (RVA `0x46EDB4`): `1=Trial`, `0=Full`. `sub_453B50` clears it when registry `Serial` has 23-char shape with dashes at 5/11/17.
2. **Trial clock / offline dead-end**: `dword_86EDB8 = Trial ? 30 : 15`; days accumulate in `Therad` inside hidden CLSID keys. At limit without complete registration fields, IDM encrypts a rejection marker into `MData` and calls `ExitProcess(0)`.
3. **Delayed online adjudication**: about 60 s after launch, timer 6 → `sub_489EE0 → sub_45A020 → sub_525170 → AfxBeginThread(sub_5249A0) → sub_523910`. Server verdict is final; rejected serial writes encrypted `MData` and terminates IDM. Reproduced on stock binary: fake registry identity displayed Full for ~60–75 s, then exited and left a 256-byte `MData` rejection blob.

Registration dialog adds local modulus checks (43/23/17/53) before saving fields, but startup trusts registry shape — the basis for this local patch.

## Three patches

| # | RVA | File offset | Original | Replacement | Effect |
|---|---|---|---|---|---|
| 1 | `0x0046EDB4` | `0x0046D3B4` | `01 00 00 00` | `00 00 00 00` | Initial `dword_86EDB4 = 0` → Full from start |
| 2 | `0x0004FF47` | `0x0004F347` | `a1 b4 ed 86 00 f7 d8 1b c0 83 e0 0f 83 c0 0f` | `b8 ff ff ff 7f` + 10×`90` | `sub_44FF00` limit becomes `mov eax,0x7FFFFFFF`; counter never expires |
| 3 | `0x00125170` | `0x00124570` | `55 8b ec` | `31 c0 c3` | `sub_525170` → `xor eax,eax; ret`; online validation thread never spawned → no server verdict/`MData`/server exit |

Each build asserts original bytes, verifies final SHA-256 and recomputes PE checksum.

### Checksums

| Artifact | SHA-256 |
|---|---|
| Original `IDMan.exe` 6.43.21.8 | `b5d1156cf5c2503bc87fc8a43a9ba9d87adb21fe7e00d4fd0839fed14f0601b2` |
| `idm_patcher.exe` v1.3.0 | `6228580073044ef35fd18370dbd25ac77920ae22857b82a9d752ac67204bd64a` |
| `idm_patcher_gui.exe` v1.3.0 | `96166f7f8306d1d73e5e83fa0afbc12b81c1c47676424c1c622b348837ee028e` |
| `IDMan.patched.exe` | `613679ccfc348176d7de243d7ef05ac7a90edf92853033a59e2a7ecdfe54aa96` |
| `IDM-6.43.21-patched-portable.zip` | `c9e1719d15526e7a93b3e5bafd237deff7f644f17042d4ff93e36a8b96ca4af8` |
| `idman643build21.exe` | `8be8f81888e387ab4a801e9012339e1e254295fd6377197ce56afa1ef374131c` |

Patched PE checksum `0x006F465A` verified. Patched Authenticode signature invalid after modification as expected; original installed binary/backup remains signed.

## Verification highlights (v1.3.0)

- **Detection default:** `idm_patcher.exe detect` → `C:\Program Files (x86)\Internet Download Manager`, original hash `b5d115…01b2`, evidence “original ExePath saved in per-user backup snapshot”; Windows Uninstall fallback also points to same installed copy when no snapshot exists.
- **Detection custom path:** cloned pristine install to `%LOCALAPPDATA%\Programs\IDM-Custom-Test\IDM`; test snapshot original ExePath = custom path; HKCU `ExePath` pointed to portable runtime, Windows Uninstall pointed to Program Files. `detect` selected the custom directory with original hash and backup-snapshot evidence; `detect --quiet 1` returned exact custom directory. Test artifacts removed afterward.
- **Multilingual GUI:** fresh launch with no `gui.ini` auto-selected 简体中文 on Chinese Windows. Live switch to English, 繁體中文 and back to 简体中文 retranslated all headings, labels, buttons, statuses, log intro, title; fonts switched correctly; `gui.ini` saved `lang=ZH_CN`. Screenshots saved for all three languages.
- **Compact layout:** at 150% DPI actual window bounds `1324×1022` vs previous `1474×1355`; all controls fit, no clipping/overlap in screenshots.
- **GUI Start with v1.3 engine:** in 繁體中文, pressing 啟動補丁版 IDM logged `--source-install "C:\Program Files (x86)\Internet Download Manager"`, cleared 3 stale values, registered identity, launched patched IDM **PID 35776**, status `執行中 • 補丁版 PID 35776`, `v6.43b21 Full • Codex Research`; switching to 简体中文 showed `运行中 • 补丁版 PID 35776`, `原版校验通过`.
- Earlier soak: native-launched patched IDM reached 338.4 s alive/responding, Full, no `MData/Version`, no active TCP before deliberate stop. Stop/restore/rebuild/deploy tests remain as documented in `docs/VERIFICATION.md`.

Not exhaustively tested: every registered-only feature (scheduler/site grabber/batch download) end-to-end; server-dependent services/update entitlements not emulated.

## Build from source

```bat
src\build.cmd
```

Uses `vswhere.exe` → `vcvars64.bat`, builds both `.cpp` files with MSVC C++20 `/O2 /MT /EHsc /DUNICODE /D_UNICODE /W3 /utf-8 /Brepro`; GUI links `/SUBSYSTEM:WINDOWS /MANIFEST:EMBED`. CMake 3.20+ equivalent in `CMakeLists.txt`. MSVC 14.52 / Visual Studio 18 workload used for release binaries. No network downloads during build.

## Layout

```
.
├── LICENSE
├── README.md
├── IDMPatchStudio.cmd
├── Start-IDM-Patched.cmd / Restore-IDM.cmd
├── CMakeLists.txt
├── src/idm_patcher.cpp, src/idm_patcher_gui.cpp, src/build.cmd
├── dist/idm_patcher_gui.exe, idm_patcher.exe, IDMan.patched.exe,
│      IDM-6.43.21-patched-portable.zip, idman643build21.exe,
│      patch-map.json, SHA256SUMS.txt
├── docs/REVERSE_ENGINEERING.md, NATIVE_REWRITE.md, VERIFICATION.md,
│      UPSTREAM_INSTALLER.md, evidence/*
├── legacy/python/        original prototype (reference only)
├── backup/               legacy JSON baseline for prototype
└── research/             optional RE helpers
```

## License and third-party notice

Project source (`src/*.cpp`), docs and scripts: MIT, Copyright (c) 2026 sumce. `IDMan.patched.exe` and `IDM-6.43.21-patched-portable.zip` contain/derive from Tonec proprietary files; `idman643build21.exe` is Tonec's unmodified official installer. Those binaries are **not** MIT-licensed. Published as reproducible research/patch artifacts and upstream installer mirror for use with a lawfully obtained copy; remove if you do not have redistribution rights. No warranty; use at own risk.
