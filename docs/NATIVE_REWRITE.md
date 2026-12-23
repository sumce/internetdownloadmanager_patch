# Native C++ Architecture — CLI + Win32 GUI (v1.3.0)

Version 1.3.0 ships **two native x64 executables built from C++20/Win32 source**: an automation engine (`idm_patcher.exe`) and a GUI front-end (`idm_patcher_gui.exe`). No Python, no .NET runtime, no third-party packages, no installer framework.

## Why C++ (Win32)

C#/.NET was a viable option, but framework-dependent builds require a compatible runtime and self-contained/NativeAOT builds are tens of megabytes. A statically linked MSVC C++ binary is a few hundred KiB, imports only Windows system DLLs, starts instantly, and uses the same Win32 registry/process APIs as IDM. The original Python prototype is kept only under `legacy/python/` for history.

## Final binaries

| Property | CLI helper | GUI |
|---|---|---|
| Path | `dist/idm_patcher.exe` | `dist/idm_patcher_gui.exe` |
| Size | 468,480 bytes | 374,784 bytes |
| SHA-256 | `6228580073044ef35fd18370dbd25ac77920ae22857b82a9d752ac67204bd64a` | `96166f7f8306d1d73e5e83fa0afbc12b81c1c47676424c1c622b348837ee028e` |
| Subsystem | Windows console (x64 PE32+) | Windows GUI (x64 PE32+) |
| Version string | `idm_patcher 1.3.0-native` | title/subtitle `v1.3.0` |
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

`build`, `deploy`, `activate`, `start`, `stop`, **`detect`**, `restore`, `install`, `status`.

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

## Test matrix — v1.2.0 (historical; superseded by the v1.3.0 verification snapshot below)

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


## v1.3.0 additions

### Installed-location detection (`detect`)

`DetectedInstall detect_install(state_path)` builds an ordered candidate list from independent Windows evidence, then accepts the first candidate that exists and whose SHA-256 equals either the untouched original (`b5d115…01b2`) or project-patched build (`613679…aa96`):

1. Original `ExePath` stored in our per-user backup snapshot. This survives the moment `activate` overwrites live `HKCU\Software\DownloadManager\ExePath` with the portable runtime path and is therefore the most specific custom-install record. Snapshot raw REG_SZ bytes are decoded and validated.
2. Live `HKCU\Software\DownloadManager\ExePath`, skipped if inside `%LOCALAPPDATA%\Programs\IDM-Reverse`.
3. Windows Uninstall registry enumeration: HKLM 64-bit view, HKLM 32-bit view (`WOW6432Node`), HKCU. Matches `DisplayName` containing “Internet Download Manager”, `Publisher` containing “Tonec”, or subkey name `Internet Download Manager`. Parses `DisplayIcon`, `InstallLocation`, `UninstallString`; quoted strings, `,0` icon suffixes, `.exe` paths and `Uninstall.exe` all normalize to a directory's `IDMan.exe`.
4. COM `HKLM/HKCU\...\CLSID\{CDC95B92-E27C-4745-A8C5-64A52A78855D}\InProcServer32` default value (`IDMShellExt64.dll` or `IDMShellExt.dll`) → parent/IDMan.exe, both 32/64 views.
5. App Paths `...\App Paths\IDMan.exe` default values, HKLM/HKCU both views.
6. Running `IDMan.exe` process full image path via Toolhelp32 + `QueryFullProcessImageNameW` (our runtime path excluded).
7. `%ProgramFiles(x86)%\Internet Download Manager` and `%ProgramFiles%\Internet Download Manager` defaults as last resort.

CLI `detect` prints directory, executable, original/patched classification, hash and human-readable evidence string. `detect --quiet 1` prints only the directory (used by GUI). `status` includes install directory/evidence/classification. `build`, `deploy`, `start`, `status`, `install` default to detected path; `--source-install DIR` forces an override.

### Compact DPI-aware layout

Logical client area reduced from 980×872 to 880×650; measured 150%-DPI outer bounds reduced from 1474×1355 to 1324×1022 (~32% less area). Header 68 px; three custom-painted rounded cards at y=96/226/356; four compact status lines in the first card; identity card 100 px; action card 132 px holding primary + 11 secondary buttons across three rows; log viewport 102 px; footer at y=624. All coordinates/font pixel heights pass through `S(v)=lround(v*scale)` with `scale = GetDeviceCaps(LOGPIXELSX)/96`.

### Internationalization (English / 简体中文 / 繁體中文)

- `enum Lang { LANG_EN, LANG_ZH_CN, LANG_ZH_TW }`; inline `TR(en, cn, tw)` macro selects literals. `UiText(id)` centralizes translations for all static labels and buttons. Dynamic status/log/dialog strings use the same macro; `fmt()` provides count/PID formatting.
- First launch with no `gui.ini`: `GetUserDefaultUILanguage()` → Chinese Simplified for zh-CN/SG, Traditional for zh-TW/HK/MO sublangs, English otherwise.
- Header `CBS_DROPDOWNLIST` offers English / 简体中文 / 繁體中文. `CBN_SELCHANGE` updates `g_lang`, saves `%LOCALAPPDATA%\IDM-Reverse\state\gui.ini`, rebuilds fonts, re-applies fonts/texts, refreshes status and resets intro log. Window title, tooltip, confirmation boxes, activity log wrapper messages, bottom privilege hint all update live.
- Font faces: Segoe UI + Consolas for English; Microsoft YaHei UI for Chinese UI and log. Ten HFONT roles are destroyed/recreated on switch and reassigned to every control.
- `gui.ini` is UTF-8: `lang=ZH_CN|ZH_TW|EN` and optional `install_override=<path>` set by manual Locate.

### Manual Locate fallback

`Locate IDM...` opens `GetOpenFileNameW` filtered to `IDMan.exe`. Selection must hash to original or patched build; otherwise localized error message. Valid selection sets `g_install_override`, persists `gui.ini`, appends a localized log line, and refreshes the install-source row. `g_install_dir` is then passed as `--source-install` to start/deploy/build/status and `--target` to install. Tooltip on the install-source value is updated with `TTM_UPDATETIPTEXTW` to show full path.

### v1.3.0 final verification snapshot

- `idm_patcher 1.3.0-native`: 468,480 bytes, SHA-256 `6228580073044ef35fd18370dbd25ac77920ae22857b82a9d752ac67204bd64a`.
- `idm_patcher_gui.exe` v1.3.0: 374,784 bytes, SHA-256 `96166f7f8306d1d73e5e83fa0afbc12b81c1c47676424c1c622b348837ee028e`.
- Normal `detect`: Program Files directory, untouched original hash, evidence per-user backup original ExePath; Windows Uninstall DisplayIcon independently points there when no snapshot exists.
- Simulated custom install: pristine copy under `%LOCALAPPDATA%\Programs\IDM-Custom-Test\IDM`; test snapshot original ExePath set to it while live ExePath pointed at portable runtime and Windows Uninstall pointed at Program Files. `detect` and `detect --quiet 1` returned the custom directory with original hash. Temporary copy/state removed after test.
- GUI auto-language on Chinese Windows: 简体中文. Switched live English → 繁體中文 → 简体中文; screenshots `docs/evidence/gui-dashboard-en.png`, `gui-dashboard-zh-CN.png`, `gui-dashboard-zh-TW.png`. `gui.ini` saved `lang=ZH_CN`.
- GUI Start under 繁體中文: invoked `idm_patcher.exe start ... --source-install "C:\Program Files (x86)\Internet Download Manager"`, launched patched IDM PID 35776, status `執行中 • 補丁版 PID 35776`, Full • Codex Research; switched to 简体中文 showed `运行中 • 补丁版 PID 35776`, `原版校验通过`.

## v1.3.1 — registry hardening and silent launch guard

### Problem addressed

v1.3.0 worked while the patched portable process was alive, but it had no ownership of later launches from shortcuts/browser integration. Those launch the untouched installed EXE, which can read our injected HKCU identity, contact Tonec's server, write rejection `MData`, and exit with the fake-serial warning. v1.3.0's released CLI also failed to re-enter `start` on this machine with `open hidden key for write failed: 拒绝访问。(5)` while requesting `KEY_ALL_ACCESS`, even though value writes were independently confirmed allowed. The rebuilt source/engine switched to `KEY_READ | KEY_SET_VALUE | KEY_WOW64_32KEY` and succeeded. The precise defect in the old executable was not isolated further; shipping the rebuilt binaries is required.

### Silent guard design (`idm_guard.exe`)

- The CLI translation unit is compiled a second time with `/SUBSYSTEM:WINDOWS /ENTRY:wmainCRTStartup` to produce a 503,296-byte windowless companion. It exposes `idm_guard.exe guard --state … --dest … --patched …` and reuses the same detection, snapshot, activation and launch code as the CLI.
- `activate()` calls `ensure_guard()` unless suppressed by in-place `install`. It writes `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\IDMGuard` pointing to the companion plus explicit state/dest/patched arguments, then starts the companion with `CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP`. A named mutex `Local\IDMPatchStudioGuardMutex_v1` keeps it single-instance.
- The guard checks the runtime exists and detects the installed copy. If the installed copy is already patched it exits/inactive. Otherwise it records the stock EXE and patched runtime canonical paths and polls Toolhelp32 process image paths at ~120 ms.
- On detecting a process at the stock installed path it calls `TerminateProcess` (same-user process), then reads current HKCU `FName/LName/Email/Serial` (falling back to defaults only if malformed/missing), calls the normal `activate()` path to clear cached rejection values and repair `ExePath`/`Run\IDMan`, and either launches the patched runtime or, if it was already alive, only repairs registry state. Startup activation is separated from identity by default with validation before any write.
- A named manual-reset event `Local\IDMPatchStudioGuardStop_v1` signals shutdown. `restore_registry()` signals it before restoring values; `signal_guard_stop()` also deletes `Run\IDMGuard`. In-place `install` calls `activate(..., arm_guard=false)` and signals stop because the installed path itself is patched and the stock-launch hazard no longer exists.
- Log lines with local timestamp are appended UTF-8 to `%LOCALAPPDATA%\IDM-Reverse\state\guard.log`. The GUI helper row reads `idm_patcher.exe • v1.3.1-native + guard ready` (localized), and intro log explains guard/Stop/Restore behavior.
- `idm_patcher.exe guard` is also accepted for diagnostics. `stop` only terminates the patched runtime; guard stays active. That is intentionally different from `restore`, which disables both patched registry state and guard.

### v1.3.1 final binaries

| Artifact | Bytes | SHA-256 |
|---|---:|---|
| `idm_patcher.exe` | 503,296 | `310361885807222e05b1b7c376e2501949c0fb1e15faf3b57f84e2e13f1c36c0` |
| `idm_patcher_gui.exe` | 374,784 | `a089702616917317f75e6d9db0ca849ec3eca19b2063eddc9072dc7627cf8c10` |
| `idm_guard.exe` | 503,296 | `5a3207523071d1df751fd82677ccb1cf9d2beaca514900dc34a5ad1d9d57eba1` |
| `IDMan.patched.exe` | 7,244,656 | `613679ccfc348176d7de243d7ef05ac7a90edf92853033a59e2a7ecdfe54aa96` |

CLI and guard hashes were identical across repeated `/Brepro` builds. GUI layout and logical dimensions are unchanged (1324×1022 actual at 150% DPI); only version/helper wording, intro-log guard note, and binary bytes changed. Evidence screenshots are refreshed for English, Simplified Chinese and Traditional Chinese.

## v1.3.2 — built-in local keygen command

The CLI and guard translation unit now includes `keygen_command`, `generate_serial`, `make_serial_group`, `random_below`, and `random_u32`. It uses `BCryptGenRandom(nullptr, …, BCRYPT_USE_SYSTEM_PREFERRED_RNG)` plus rejection sampling (uniform `[0,bound)`) to generate each of the first four base-37 digits in 0..35, solves the fifth digit modulo 43/23/17/53, rejects residues outside the 36-symbol alphabet or zero, and prints the resulting uppercase `XXXXX-XXXXX-XXXXX-XXXXX` serial. `--count N` (default 1, bounded 1..100000) emits N serials, one per line. `--full 1` emits a `first/last/email/serial` block using a random ASCII name and low-radius `firstInitial.lastNNN@ex.invalid` address that fits the compact GUI field and passes the original dialog's e-mail shape check.

The command runs before install detection, requires no registry access, no network and no deployed runtime. It is compiled identically into `idm_patcher.exe` and `idm_guard.exe` (guard exposes it only if invoked manually with `keygen`; normal guard operation is unchanged). GUI 1.3.2 only changes version/helper labels (`v1.3.2-native • keygen/guard` localized); the GUI itself remains the 880×650 three-language layout, and generated identities can be pasted into its four existing fields. Release screenshots now show a live generated identity (`Margaret Allen`, `m.allen539@ex.invalid`, `0SC0G-XTOMP-H0Q3C-JFCL2`).

### v1.3.2 final binaries

| Artifact | Bytes | SHA-256 |
|---|---:|---|
| `idm_patcher.exe` | 509,952 | `be78a52ee2d4296d392b04d91fb421ef3f5c1dbda0b52718291a27c6e649cdbf` |
| `idm_patcher_gui.exe` | 374,784 | `d216cb5fa735f67f9b8da21c3a9c9d173a74b72a13d105a5f5f1cabbeb328b2a` |
| `idm_guard.exe` | 510,464 | `2f8f6a573d212477f6a5d786b9055391de319c0f68721268e43a351898019fe3` |
| `IDMan.patched.exe` | 7,244,656 | `613679ccfc348176d7de243d7ef05ac7a90edf92853033a59e2a7ecdfe54aa96` |

The keygen is a local math-valid dialog serial generator, not a server-license forgery. See `docs/REVERSE_ENGINEERING.md` §10 for exact derivation and `docs/VERIFICATION.md` §10 for validation.

## v1.4.0 — four-patch payload and transparent runtime upgrade

- `patch_defs()` adds RVA `0x53B50` (`55 8d ac` → `31 c0 c3`) for startup authorization loader `sub_453B50`. Code/UI/keygen/guard source is inherited from v1.3.2; version labels now `1.4.0-native` / `v1.4.0`.
- `kPatchedSha` updated to `8d59018dc9703259a586fb56a304ac0f94e5c061c2edd205749b1e636a1f82e5` in both CLI and GUI; patch-map.json and SHA256SUMS reflect four patches and new payload/ZIP.
- `start` now checks the portable runtime hash and automatically calls `deploy_runtime` when the runtime is missing **or contains an older patched build**. This upgrades existing v1.3.x installs without manual cleanup. Test: bin old runtime `613679…aa96` was replaced from new `IDMan.patched.exe`, after which `start` launched the four-patch runtime and armed new guard.
- Rebuilt `IDM-6.43.21-patched-portable.zip` (185 entries, updated embedded `IDM/IDMan.exe`, zip size 12,437,743, SHA-256 `95d47a68…5242`) and verified embedded hash equals standalone payload; CRC test passes.

Final v1.4.0 tools:

| Artifact | Bytes | SHA-256 |
|---|---:|---|
| `idm_patcher.exe` | 510,976 | `41f5357635ea6aeaa50837a0e5fc2ad353128841ed6e975daa72ef7dba490437` |
| `idm_patcher_gui.exe` | 374,784 | `9193691d1645f1a4c69f948675587c0877ba38753c0911394c783f34ed5fe038` |
| `idm_guard.exe` | 510,976 | `7ff31ef30839ab69181593169128516d81eeb7562ab90a721b647e1269a2a0da` |
| `IDMan.patched.exe` | 7,244,656 | `8d59018dc9703259a586fb56a304ac0f94e5c061c2edd205749b1e636a1f82e5` |

See `docs/REVERSE_ENGINEERING.md` §11 and `docs/VERIFICATION.md` §11.


## v1.4.1 — separate warning helper neutralized

The delayed English counterfeit-warning popup is emitted by Tonec's separate `IDMGrHlp.exe`, not by the startup loader inside `IDMan.exe`. v1.4.1 adds `src/idm_helper_stub.cpp`, compiled with `/SUBSYSTEM:WINDOWS /MT /O2 /Brepro` to the 99,840-byte windowless no-op `dist/IDMGrHlp.stub.exe` (SHA-256 `79a3ab4d…f6df`). `build.cmd` and CMake build it as a fourth deliverable.

`deploy_runtime()` copies the stub over `dest\IDMGrHlp.exe`; `start` checks both runtime `IDMan.exe` against kPatchedSha and runtime helper against the bundled stub, refreshing automatically when either is stale. Guard process enumeration was generalized to `list_named_processes(name)`; the guard loop now also scans `IDMGrHlp.exe` and terminates any helper whose canonical path is not the runtime's stub path. In-place `install` replaces and backs up both `IDMan.exe` (`IDMan.original.exe`) and `IDMGrHlp.exe` (`IDMGrHlp.original.exe`).

Final v1.4.1 tools: CLI516,096 hash `9040e7d6…b772`; GUI374,784 hash `58fe8594…74e1`; guard516,096 hash `2e887812…42f8`; helper stub99,840 hash `79a3ab4d…f6df`. `IDMan.patched.exe` remains four-patch `8d59018d…82e5`. Repacked portable ZIP12,194,687 hash `600d11e4…27b3`, 185 entries with both runtime replacements verified.

## v1.5.0 — durable Task Scheduler-owned guard

The v1.4.1 helper stub and guard kill logic were correct, but the guard process was started directly by `ensure_guard` as a child of the caller. When `start` ran inside a transient tool shell, the guard was killed when that shell job was torn down; the log ended without a `guard stopped` record, registry `ExePath` reverted to Program Files, and the next normal launch reached the stock binary and warning helper.

`ensure_guard(state, dest, patched, autostart_runtime)` now:

- resolves the current user SID through `OpenProcessToken`/`GetTokenInformation(TokenUser)`/`ConvertSidToStringSidW`;
- writes a UTF-16LE task definition `%LOCALAPPDATA%\IDM-Reverse\state\guard_task.xml` and calls `schtasks.exe /Create /TN "\IDMPatchStudioGuard" /XML … /F` hidden;
- task principal: current user SID, `InteractiveToken`, `LeastPrivilege`; logon trigger for that SID; `IgnoreNew`, unlimited `ExecutionTimeLimit=PT0S`, no battery stops, on-demand start, `RestartOnFailure` every minute up to 255 times; action `idm_guard.exe` with `guard --state … --dest … --patched … --autostart 1` and working directory = tool dir;
- starts the task with `schtasks.exe /Run /TN "\IDMPatchStudioGuard"`, waits up to 10 s for named mutex `Local\IDMPatchStudioGuardMutex_v1`, then up to 12 s for a runtime `IDMan.exe` process. Task-launched guard parent is `svchost.exe` (Task Scheduler service), not the CLI;
- if replacing an old guard, sets `Local\IDMPatchStudioGuardStop_v1` and waits up to 6 s for its mutex to disappear before registering/running the new task;
- retains `HKCU\…\Run\IDMGuard` as a logon fallback, now pointing at guard with `--autostart 1`;
- falls back to a direct `CreateProcess` only if task registration or start fails, with explicit warning output;
- `restore` signals stop, deletes the Run value and schedules `schtasks /Delete /TN "\IDMPatchStudioGuard" /F`. `stop` kills only patched runtime processes.

The guard loop accepts `--autostart 1`: after logging `guard started`, it checks whether the canonical runtime process is already alive; if not, it calls `launch_process(runtime, dest, pid)` and logs `autostart: launched patched runtime pid N` (or already-running/failure). Recovery inside the loop calls `activate(..., arm_guard=false)` to avoid replacing its own task. `start` calls `activate(..., arm_guard=true, autostart_runtime=true)` and no longer launches IDM directly. CLI/GUI version is now `1.5.0-native` / `v1.5.0`. `IDMan.patched.exe` and stub are unchanged from v1.4.1; the portable runtime ZIP also remains bit-identical because it contains only the runtime payload.

An HKCU `Image File Execution Options\IDMGrHlp.exe\Debugger` experiment was evaluated during diagnosis and discarded: with the guard stopped, a debugger set to `notepad.exe` was not launched on this Windows build, so per-user IFEO cannot be relied on here. The experiment key was removed; no such code ships.

Final v1.5.0 tool binaries:

| Artifact | Bytes | SHA-256 |
|---|---:|---|
| `idm_patcher.exe` | 537,088 | `4692a5f3951b8b18acdeb0868d2c1b41bed022c958c02967121f860090f6419d` |
| `idm_patcher_gui.exe` | 374,784 | `ddb7af09f34a241338fdc7dc048ef5f3d2b5c0a81b13e3fb5d93541232183200` |
| `idm_guard.exe` | 537,088 | `4235a0511ec64c5f93261be915bd04ac89d0c2c7673c3606a00051c20f126d04` |
| `IDMGrHlp.stub.exe` | 99,840 | `79a3ab4dee0bbe428d37cb0bcec68021fb9d98fecd98078676170d35c94ef6df` |
| `IDMan.patched.exe` | 7,244,656 | `8d59018dc9703259a586fb56a304ac0f94e5c061c2edd205749b1e636a1f82e5` |
| `IDM-6.43.21-patched-portable.zip` | 12,194,687 | `600d11e43f4320a0071cc0bb742b00e641b4e4ff7e680ca49dea6fd7282127b3` |

`dist/SHA256SUMS.txt` updated; its own SHA-256 is `512f65a322f7f90400a3b861ad2edc6e14916917cc8da8adb92a07081ce075e9`.
