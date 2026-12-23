# Native C++ Architecture — CLI + Win32 GUI (v1.2.0)

Version 1.2.0 ships **two native x64 executables built from C++20/Win32 source**: an automation engine (`idm_patcher.exe`) and a GUI front-end (`idm_patcher_gui.exe`). No Python, no .NET runtime, no third-party packages, no installer framework.

## Why C++ (Win32)

C#/.NET was a viable option, but framework-dependent builds require a compatible runtime and self-contained/NativeAOT builds are tens of megabytes. A statically linked MSVC C++ binary is a few hundred KiB, imports only Windows system DLLs, starts instantly, and uses the same Win32 registry/process APIs as IDM. The original Python prototype is kept only under `legacy/python/` for history.

## Final binaries

| Property | CLI helper | GUI |
|---|---|---|
| Path | `dist/idm_patcher.exe` | `dist/idm_patcher_gui.exe` |
| Size | 438,272 bytes | 345,088 bytes |
| SHA-256 | `e987203b727abf5b8e8fcfce28d6a8a50b05e69cd881fdf8a40a6cc9681ff487` | `d14ff2b250ddd9f47a131cf978bcd457784b3918d9a81dc9b7826ba16d36507f` |
| Subsystem | Windows console (x64 PE32+) | Windows GUI (x64 PE32+) |
| Version string | `idm_patcher 1.2.0-native` | title/subtitle `v1.2.0` |
| Compiler | MSVC 19.52, C++20 | MSVC 19.52, C++20 |
| Flags | `/O2 /MT /EHsc /DUNICODE /D_UNICODE /W3 /utf-8 /Brepro` | same + `/link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED` |
| CRT | static `/MT` | static `/MT` |
| Imported DLLs | `KERNEL32.dll`, `ADVAPI32.dll`, `bcrypt.dll` | `KERNEL32`, `USER32`, `GDI32`, `ADVAPI32`, `SHELL32`, `COMCTL32`, `COMDLG32`, `bcrypt` |
| Embedded manifest | n/a | Common Controls 6.0 + `asInvoker`, resource type 24 |

No runtime redistributable is needed. The GUI's manifest is embedded (no side-by-side `.manifest` file is required).

## CLI engine (`src/idm_patcher.cpp`)

| Area | Facilities |
|---|---|
| File I/O | `std::filesystem`, `std::ifstream/ofstream` |
| SHA-256 | Windows CNG/BCrypt (`BCryptOpenAlgorithmProvider`, `BCryptHashData`, `BCryptFinishHash`) |
| PE parsing | manual `e_lfanew`/section table walk, RVA→file offset |
| Patch application | fixed RVA patch table, original-byte assertions, output SHA-256 check, end-around-carry PE checksum recompute |
| Registry | `RegOpenKeyExW`, `RegCreateKeyExW`, `RegQueryValueExW`, `RegEnumValueW`, `RegSetValueExW`, `RegDeleteValueW`; hidden keys via `KEY_WOW64_32KEY` |
| Deploy | recursive `std::filesystem::copy` + overwrite with verified patched EXE |
| Start | `CreateProcessW` detached with explicit cwd; closes handles |
| Stop (new in 1.2) | `CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS)`, `Process32First/NextW`, `OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION)`, `QueryFullProcessImageNameW`, compare canonical path to patched runtime, `TerminateProcess` only on exact match |
| In-place install | backup original to per-user state dir, copy patched to `IDMan.exe.patchtmp`, `MoveFileExW(MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)` |

### Commands

`build`, `deploy`, `activate`, `start`, **`stop`**, `restore`, `install`, `status`.

`stop` is intentionally narrow: it only kills `IDMan.exe` whose full image path equals `%LOCALAPPDATA%\Programs\IDM-Reverse\IDM\IDMan.exe` (or `--dest` runtime). It never touches an original installation or unrelated process.

## GUI front-end (`src/idm_patcher_gui.cpp`)

The GUI is a single-file raw Win32 application (no MFC/Qt/WinUI). The engine stays in `idm_patcher.exe`; the GUI is a dashboard and safe orchestrator.

### Visual design

- 980×872 logical-pixel fixed layout, scaled by system DPI (`GetDeviceCaps(LOGPIXELSX) / 96.0`, `SetProcessDPIAware`), verified on a 150% scaled display.
- Custom-painted navy header (`#0F172A`), accent line, light body (`#F4F7FB`), rounded white cards with border pen, Segoe UI regular/semibold/bold at multiple sizes, Consolas log.
- Owner-drawn primary **▶ Start Patched IDM** button with hover/pressed default state; other buttons use Common Controls v6 visual styles.
- Dark terminal-style read-only activity log (`#0F172A` background, `#E6E8EB` text) with auto-scroll.
- Color-coded status values: green = verified/good, amber = attention/trial, red = mismatch/error, muted = inactive.

### Controls and wiring

| Area | Details |
|---|---|
| SYSTEM STATUS (6 rows) | Original installation hash vs known source hash / patched / unsupported; patched runtime hash; running IDM process PID via Toolhelp32 + `QueryFullProcessImageNameW`; `idmvers`/`FName`/`LName` from HKCU; backup snapshot size; helper CLI presence/version |
| REGISTRATION IDENTITY | Editable First name, Last name, E-mail, Serial. Prefilled from current HKCU values or documented defaults. Passed to helper as quoted arguments (`--first/--last/--email/--serial`) |
| ACTIONS (12 buttons) | Start Patched IDM; Stop Patched IDM; Activate Registration; Deploy Portable Runtime; Rebuild Patched EXE; Install In-Place (Admin) with confirmation; Restore Original Trial with confirmation; Verify && Diagnose; Open Runtime Folder; Open Project Folder; Save Log…; Copy Log |
| ACTIVITY LOG | Read-only multiline EDIT; receives a header line for each invoked command, captured helper stdout/stderr, and `[action] completed successfully` / failed exit code |
| Bottom status bar | Ready + privilege indicator (Administrator / Standard user); changes to `Working: <action> ...` while busy |

### Asynchronous execution

- Clicking an action disables all action buttons, sets `g_busy`, and spawns a `std::thread` worker.
- Worker creates an inheritable pipe; launches `idm_patcher.exe` with `CreateProcessW(CREATE_NO_WINDOW)`, `STARTF_USESTDHANDLES`, stdout+stderr redirected to the pipe, `NUL` stdin; closes its write end; reads until EOF; waits; gets exit code.
- Output bytes are converted UTF-8→UTF-16 (fallback ACP) and posted to the UI thread as `WM_APP_LOG` with an owned `std::wstring*`; completion is posted as `WM_APP_DONE` with exit code + action id.
- UI re-enables buttons, refreshes status, appends success/failure. `WM_CLOSE` is vetoed while an operation is in progress.
- Restore success reloads identity fields from the restored registry (or defaults if absent).

### Other GUI features

- Save Log uses `GetSaveFileNameW` (comdlg32) and writes UTF-8 with BOM.
- Copy Log uses CF_UNICODETEXT clipboard.
- Open folders use `ShellExecuteW("open", path)`. Open Project Folder selects repo root when `README.md` sits one level above `dist`, else the tool directory.
- No network access; all operations local.

## Per-user backup format

The native tool no longer uses JSON or the legacy repository snapshot. First `activate`/`start` snapshots the current user's registration-related values into:

```
%LOCALAPPDATA%\IDM-Reverse\state\original_state.ini
```

Line-oriented ASCII:

```
# idm_patcher native backup state v1
main|FName|ABSENT
main|ExePath|1|<hex of raw REG_SZ bytes>
main|radxcnt|4|02000000
run|1|<hex of raw Run\IDMan value>
hidden|{79873CC5-...}|MData|3|<hex of original raw bytes>
```

- `main|<name>|ABSENT` records non-existence.
- Present values store raw registry type + raw bytes hex → byte-exact restore for `REG_SZ`, `REG_DWORD`, `REG_BINARY`.
- Four IDM-owned hidden CLSID keys are enumerated fully. Restore deletes every current value in them then writes saved values back.
- `Run\IDMan` saved/restored identically.
- Per-user location keeps machine-specific state out of the git repo; each user restores their own pristine values.
- `install` stores the original executable at `%LOCALAPPDATA%\IDM-Reverse\state\IDMan.original.exe`.

## Test matrix — final v1.2.0 build

Executed from medium-integrity copies under `%LOCALAPPDATA%\Programs\IDM-Reverse\bin` and the real patched runtime under `...\Programs\IDM-Reverse\IDM`.

| Test | Observed result |
|---|---|
| `idm_patcher.exe --version` | `idm_patcher 1.2.0-native` |
| `status` | installed hash original `b5d115…01b2`, patched artifact `613679…aa96`, native backup path |
| CLI `build --output %TEMP%\…` | exit 0, output hash `613679…aa96`, PE checksum `0x006F465A`, byte-identical to tracked `IDMan.patched.exe` |
| GUI launch | window `IDM Patch Studio v1.2.0 - Native IDM 6.43.21 Patch`, responding; screenshot `docs/evidence/gui-dashboard.png` |
| GUI initial dashboard | original “Present • untouched original verified”; runtime “Deployed • patched build verified”; license `v6.43b21 Full • Codex Research`; backup `Saved • 818 bytes`; helper `idm_patcher.exe • v1.2.0-native ready`; process Stopped |
| GUI **Start Patched IDM** | worker ran `idm_patcher.exe start --first Codex --last Research --email codex@example.invalid --serial Q7MRT-…`; log showed registered + `[+] started patched IDM, pid 41092` + `[start] completed successfully`; dashboard changed to `Running • patched PID 41092`, responding, Full |
| GUI **Stop Patched IDM** (tested on prior launch pid 24932) | log `[+] stopped patched IDM pid 24932`, `[stop] completed successfully`; dashboard changed to `Stopped`; no IDM process remained |
| CLI `stop` (pid 24668) | `[+] stopped patched IDM pid 24668`; second invocation prints `no running patched IDM process found`; exit 0 idempotent |
| native `restore --state …` | restored byte-exact baseline: `idmvers=v6.43b21 Trial`, original `ExePath`/`Run\IDMan`, `radxcnt=2`, fake fields absent, hidden cache cleared |
| final GUI start | running patched IDM PID 41092, dashboard Full/Running, live process uptime checked previously to 338.4 s on native CLI launch with no `MData` regenerated |

The first native build test ran from `%LOCALAPPDATA%…\bin` because an executable inside the DSH workspace on this machine inherits the workspace Low integrity label and cannot write normal `%TEMP%`/HKCU. Published binaries downloaded or cloned into a normal folder are not affected. This is not a Python or runtime requirement.

## Build

`src/build.cmd` uses `vswhere.exe` to find the latest Visual Studio with MSVC x64 tools, calls `vcvars64.bat`, compiles and links both executables with `/Brepro`, and removes intermediate `.obj` files. CMakeLists.txt provides equivalent targets. Final artifacts: `dist/idm_patcher.exe`, `dist/idm_patcher_gui.exe`.
