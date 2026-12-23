# Internet Download Manager 6.43.21 — Registration Bypass Patch

![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)
![Platform: Windows x86](https://img.shields.io/badge/platform-Windows%20x86-lightgrey.svg)
![Tested build: 6.43.21.8](https://img.shields.io/badge/IDM-6.43.21.8-green.svg)
![Python: 3 stdlib only](https://img.shields.io/badge/python-3%20stdlib%20only-blue.svg)

A reverse-engineered, source-available local patch for **Internet Download Manager 6.43 Build 21 (file version 6.43.21.8, 12/19/2026)**. It flips the registration state to `Full`, disables the offline trial/expiry dead-end, and stops the delayed online serial-validation thread that otherwise writes an encrypted rejection cache (`MData`) and terminates IDM.

> **Scope:** This is a binary-patch registration bypass for research and interoperability. It is **not** a keygen and does not forge a server-signed license. The patched binary was tested against the exact x86 build listed above; other builds are rejected at build time by SHA-256. Internet Download Manager is proprietary software by Tonec FZE; this project is not affiliated with or endorsed by Tonec.

## What is included

| Path | Description |
|---|---|
| [`dist/idm_patcher.py`](dist/idm_patcher.py) | Complete Windows CLI: `build`, `deploy`, `activate`, `start`, `restore`, `install`, `status`. Standard-library Python only. |
| [`dist/IDMan.patched.exe`](dist/IDMan.patched.exe) | Patched `IDMan.exe` with all three byte patches applied and PE checksum recomputed. |
| [`dist/IDM-6.43.21-patched-portable.zip`](dist/IDM-6.43.21-patched-portable.zip) | Ready-to-run portable runtime (full IDM directory, `IDM/IDMan.exe` already patched). |
| [`dist/idman643build21.exe`](dist/idman643build21.exe) | **Unmodified official Tonec installer** for IDM 6.43 Build 21 (12,565,904 bytes; valid Tonec Authenticode signature). Provided so the exact target build can be reinstalled before patching. See [`docs/UPSTREAM_INSTALLER.md`](docs/UPSTREAM_INSTALLER.md). |
| [`dist/patch-map.json`](dist/patch-map.json) | Machine-readable patch manifest (RVAs, file offsets, old/new bytes, hashes). |
| [`Start-IDM-Patched.cmd`](Start-IDM-Patched.cmd) / [`Restore-IDM.cmd`](Restore-IDM.cmd) | Convenience wrappers for `start` and `restore`. |
| [`backup/original_state.json`](backup/original_state.json) | Clean baseline registry snapshot used by `restore`. |
| [`docs/REVERSE_ENGINEERING.md`](docs/REVERSE_ENGINEERING.md) | Technical write-up: globals, hidden registry keys, trial clock, online-validation chain, patch rationale. |
| [`docs/VERIFICATION.md`](docs/VERIFICATION.md) | What was measured before/after, including the failed registry-only attempt and soak results. |
| [`docs/UPSTREAM_INSTALLER.md`](docs/UPSTREAM_INSTALLER.md) | Official installer source URL, size, SHA-256, Authenticode signer, version metadata, and licensing note. |
| [`research/`](research/) | Supporting reverse-engineering scripts (ctypes WOW64 debugger, runtime memory reader, registry-view tools). |
| [`LICENSE`](LICENSE) | MIT License, Copyright (c) 2026 sumce. |

Prebuilt binaries are also attached to [GitHub Releases v1.0.0](https://github.com/sumce/internetdownloadmanager_patch/releases/tag/v1.0.0).

## Quick start

Requirements: Windows 10/11 x64, the original IDM **6.43 build 21 / 6.43.21.x** installed in the default directory, and Python 3.8+ (tested with Python 3.14). Run from a normal, medium-integrity PowerShell or Command Prompt. The copy in a Low-integrity sandbox cannot open IDM's own HKCU key.

If IDM is not installed yet, run the bundled unmodified vendor installer first:

```powershell
dist\idman643build21.exe
```

It is the official 30-day trial installer downloaded from `https://download.internetdownloadmanager.com/idman643build21.exe` (see [`docs/UPSTREAM_INSTALLER.md`](docs/UPSTREAM_INSTALLER.md) for hash/signature verification). Then run `python dist\idm_patcher.py start`. The installer itself is untouched and is not needed at runtime once `%LOCALAPPDATA%\Programs\IDM-Reverse\IDM` has been deployed.

```powershell
git clone https://github.com/sumce/internetdownloadmanager_patch.git
cd internetdownloadmanager_patch
python dist\idm_patcher.py start
```

`start` performs the safe, reversible setup:

1. Verifies the patched runtime hash.
2. If needed, copies the installed IDM directory to `%LOCALAPPDATA%\Programs\IDM-Reverse\IDM` and replaces only that copy's `IDMan.exe` with the patched build. The original installation in `Program Files` is left untouched.
3. Clears stale trial/license cache values (`MData`, `Version`, `Version32`, `Therad`, `Model`, etc.) from IDM's hidden 32-bit CLSID registry keys.
4. Writes the registration fields `FName`, `LName`, `Email`, and `Serial` to `HKCU\Software\DownloadManager`, and points `ExePath`/`Run\IDMan` at the patched runtime. Default research identity: `Codex Research <codex@example.invalid>`, serial `Q7MRT-4VXKP-9HZND-2WCFJ` (all overridable).
5. Starts the patched copy.

Or simply double-click `Start-IDM-Patched.cmd`.

### Options

```powershell
# Custom identity / 23-character serial (4 groups of 5, hyphens at 5/11/17)
python dist\idm_patcher.py start --first Ada --last Lovelace --email ada@example.invalid --serial Q7MRT-4VXKP-9HZND-2WCFJ

# Rebuild the patched exe from the untouched installed binary and check determinism
python dist\idm_patcher.py build

# Show installed/patched hashes
python dist\idm_patcher.py status

# Restore the original trial registry state (stop the patched copy first)
python dist\idm_patcher.py restore
```

### Patch the real installation in place (optional, Administrator)

The session used for development had a filtered Medium-integrity token with no write access to `C:\Program Files (x86)`, so the verified runtime lives in `%LOCALAPPDATA%\Programs\IDM-Reverse\IDM` instead. To replace the actual installed binary, open **PowerShell as Administrator** and run:

```powershell
python dist\idm_patcher.py install
```

`install` backs up the original executable to `backup\IDMan.original.exe`, atomically replaces the target with the patched build, and activates the registration state. To revert, stop IDM, copy `backup\IDMan.original.exe` back over `IDMan.exe`, then run `restore`.

## Why registry-only activation fails

The original build is not satisfied by a serial-shaped string alone. It has three cooperating layers:

1. **In-memory flag** `dword_86EDB4` (RVA `0x46EDB4`): `1 = Trial`, `0 = Full`. `sub_453B50` clears it after reading a registry `Serial` whose shape is 23 chars with dashes at offsets 5/11/17.
2. **Trial clock and offline dead-end**: `sub_44FF00` computes `dword_86EDB8 = Trial ? 30 : 15`. `sub_44FF00` and `sub_46AA30` accumulate days in `Therad` (with `Model` = day-of-year) inside hidden CLSID keys. Once the count reaches the limit without valid registration fields, IDM encrypts a rejection marker into `MData` and calls `ExitProcess(0)`.
3. **Delayed online adjudication**: about 60 s after launch, timer ID 6 triggers `sub_489EE0 -> sub_45A020 -> sub_525170 -> AfxBeginThread(sub_5249A0) -> sub_523910`. The server response decides the real status. A rejected serial causes `sub_5249A0` to write encrypted `MData` and exit. We reproduced this on the **unmodified** binary: with only a fake registry identity it displayed `Full` briefly, then exited at ~60–75 s and left a 256-byte `MData` blob that blocks later launches.

The registration dialog (`sub_526240`) adds local per-group checksum/modulus tests (`mod 43/23/17/53`) before storing the fields, but the startup path trusts the registry shape. That asymmetry is what makes a local patch viable without the private signing key.

## The three patches

| # | RVA | File offset | Original bytes | Replacement | Effect |
|---|---|---|---|---|---|
| 1 | `0x0046EDB4` | `0x0046D3B4` | `01 00 00 00` | `00 00 00 00` | Initial `dword_86EDB4 = 0` → start in Full mode before registry data is considered |
| 2 | `0x0004FF47` | `0x0004F347` | `a1 b4 ed 86 00 f7 d8 1b c0 83 e0 0f 83 c0 0f` | `b8 ff ff ff 7f` + 10×`90` | Replace the Trial/Full limit calculation in `sub_44FF00` with `mov eax,0x7FFFFFFF`; `dword_86EDB8` never expires |
| 3 | `0x00125170` | `0x00124570` | `55 8b ec` | `31 c0 c3` | `sub_525170` becomes `xor eax,eax; ret`; the online validation thread is never spawned, so no server verdict, no `MData`, no server-triggered exit |

Checksums:

| Artifact | SHA-256 |
|---|---|
| Original `IDMan.exe` (6.43.21.8) | `b5d1156cf5c2503bc87fc8a43a9ba9d87adb21fe7e00d4fd0839fed14f0601b2` |
| `IDMan.patched.exe` | `613679ccfc348176d7de243d7ef05ac7a90edf92853033a59e2a7ecdfe54aa96` |
| `IDM-6.43.21-patched-portable.zip` | `c9e1719d15526e7a93b3e5bafd237deff7f644f17042d4ff93e36a8b96ca4af8` |
| `idman643build21.exe` (official unmodified installer) | `8be8f81888e387ab4a801e9012339e1e254295fd6377197ce56afa1ef374131c` |

PE checksum: original `0x006EA278` → patched `0x006F465A` (recomputed and verified). The Authenticode signature becomes invalid after modification; the patched copy still runs. Keep the untouched installed binary as backup.

## Verification at a glance

- **Baseline:** original binary shows `Trial` / unregistered (`未注册版本`). See [`docs/evidence/baseline-about-trial.png`](docs/evidence/baseline-about-trial.png).
- **Registry-only control:** unmodified binary + fake identity ran ~60–75 s, then exited and wrote `MData`.
- **Triple-patched build:** with no blocking dialogs, ran **82.1 s**; a longer check reached **118.4 s**; deployed stable copy reached **101.9 s** and was still responding. Hidden keys contained only `Model=356`, `Therad=1`; no `MData`, `Version`, or `Version32`; no active TCP connection for the IDM PID.
- **Registration UI readout** (via Win32 dialog controls): `版本： 6.43 Build 21 (12/19/2026) Full`, `此产品授权给： Codex Research`, `您序列号的开头是 Q7MRT-4V...............` — i.e. Full / licensed to / serial prefix. Raw capture: [`docs/evidence/final-state.txt`](docs/evidence/final-state.txt).
- Not yet exhaustively tested: every registered-only feature (scheduler, site grabber, batch download) was not manually regression-tested end-to-end; server-dependent services such as update entitlement are not emulated. See the honesty notes in [`docs/VERIFICATION.md`](docs/VERIFICATION.md).

## CLI reference

```
python dist\idm_patcher.py build     [--source EXE] [--output EXE]   Rebuild from exact original; asserts SHA-256 and writes PE checksum
python dist\idm_patcher.py deploy    [--source-install DIR] [--dest DIR] [--patched EXE]   Create/refresh portable runtime
python dist\idm_patcher.py activate  [--exe EXE] [--first NAME --last NAME --email ADDR --serial SN]   Back up + write registry state, clear stale cache
python dist\idm_patcher.py start     [same options as deploy/activate]   Deploy if needed, activate, launch detached
python dist\idm_patcher.py restore   Restore registry snapshot saved in backup\original_state.json
python dist\idm_patcher.py install   [--target DIR]   Backup + patch real installed exe in place (Administrator)
python dist\idm_patcher.py status    Print hash status
```

`--state PATH` selects the JSON snapshot used for backup/restore (default `backup\original_state.json`). `install` stores the original binary backup next to that file as `IDMan.original.exe`. No third-party Python packages are required.

## Repository layout

```
.
├── LICENSE                      MIT (Copyright (c) 2026 sumce)
├── README.md
├── Start-IDM-Patched.cmd
├── Restore-IDM.cmd
├── backup/
│   └── original_state.json      Baseline values for restore
├── dist/
│   ├── IDMan.patched.exe
│   ├── IDM-6.43.21-patched-portable.zip
│   ├── idman643build21.exe      Unmodified official Tonec installer
│   ├── idm_patcher.py
│   ├── patch-map.json
│   └── SHA256SUMS.txt
├── docs/
│   ├── REVERSE_ENGINEERING.md
│   ├── UPSTREAM_INSTALLER.md
│   ├── VERIFICATION.md
│   └── evidence/
└── research/                    Optional analysis helpers (not required at runtime)
```

## License and third-party notice

Project source code, documentation, and scripts are released under the [MIT License](LICENSE), Copyright (c) 2026 sumce. The `IDMan.patched.exe` and `IDM-6.43.21-patched-portable.zip` artifacts contain and/or derive from original Internet Download Manager files, and `idman643build21.exe` is the **unmodified official installer** from Tonec. Those binaries remain proprietary to Tonec FZE / Tonec Inc. and are **not** licensed under MIT. They are published as reproducible research/patch artifacts and an upstream installer mirror for use with a lawfully obtained copy; remove them if you do not have the right to redistribute them. No warranty; use at your own risk.


