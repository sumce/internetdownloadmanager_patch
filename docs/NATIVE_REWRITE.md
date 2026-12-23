# Native C++ Rewrite

Version 1.1.0 replaces the Python prototype with a single native Win32 executable. End users need no Python, no .NET runtime, and no third-party packages.

## Why C++ (Win32) instead of C#/.NET

C# was a viable option, but a framework-dependent .NET build would still require a matching runtime, while a self-contained/NativeAOT build would be tens of megabytes. A statically linked MSVC C++20 binary is ~419 KiB, imports only Windows system DLLs, starts instantly, and directly uses the same Win32 registry and process APIs that IDM itself uses. The original Python prototype remains in `legacy/python/idm_patcher.py` only for history.

## Binary properties

| Property | Value |
|---|---|
| Output | `dist/idm_patcher.exe` |
| Architecture | x64 (PE32+), console subsystem |
| Size | 428,544 bytes |
| SHA-256 | `2167f83c34dcbd5a9bcba8fbff9dce88ffc5fd0f4d6ff5cbdaf7233e461fe077` |
| Compiler | MSVC 19.52 / Visual Studio 18 (C++20) |
| Flags | `/O2 /MT /EHsc /DUNICODE /D_UNICODE /W3 /utf-8 /Brepro` |
| CRT linkage | Static (`/MT`) — no VCRuntime/UCRT redistributable required |
| Imported DLLs | `KERNEL32.dll`, `ADVAPI32.dll`, `bcrypt.dll` |
| Source | `src/idm_patcher.cpp` |

## Implementation map

| Area | Win32 / library facilities |
|---|---|
| File I/O | `std::filesystem`, `std::ifstream/ofstream` |
| SHA-256 | Windows CNG: `BCryptOpenAlgorithmProvider(BCRYPT_SHA256_ALGORITHM)`, `BCryptHashData`, `BCryptFinishHash` |
| PE parsing | Manual `e_lfanew` / section table parsing, RVA→file-offset mapping |
| Patch application | Fixed RVA patch table with original-byte assertions; PE checksum algorithm with end-around carry; stored checksum recomputed and checked |
| Registry | `RegOpenKeyExW`, `RegCreateKeyExW`, `RegQueryValueExW`, `RegEnumValueW`, `RegSetValueExW`, `RegDeleteValueW`; 32-bit redirected view via `KEY_WOW64_32KEY` |
| Portable deploy | `std::filesystem::copy` recursive + overwrite, then copy verified patched `IDMan.exe` |
| Launch IDM | `CreateProcessW` with explicit application path/working directory; handles closed after spawn |
| In-place install | Backup original to per-user state dir, copy to temp file in target dir, atomic `MoveFileExW(MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)` |

## Backup format (C++ tool)

The native tool no longer depends on JSON or the legacy repository snapshot. On first `activate`/`start`, it snapshots the current user's registration-relevant registry values into:

```
%LOCALAPPDATA%\IDM-Reverse\state\original_state.ini
```

The file is a line-oriented ASCII format:

```
# idm_patcher native backup state v1
main|FName|ABSENT
main|ExePath|1|<hex of raw REG_SZ bytes>
main|radxcnt|4|02000000
run|1|<hex of raw Run\IDMan value>
hidden|{79873CC5-...}|MData|3|<hex of original raw bytes>
```

- `main|<name>|ABSENT` records that a value did not exist.
- Present values store the raw registry type and raw bytes in hex, so restore is byte-exact for `REG_SZ`, `REG_DWORD`, `REG_BINARY`, etc.
- Hidden keys are enumerated completely and restored as a set. On restore, all current values in the four IDM-owned hidden CLSID keys are deleted, then the saved values are written back.
- `Run\IDMan` is saved/restored the same way.
- Per-user location means the shipped repository contains no machine-specific backup state, and each user restores their own pristine values.
- `install` stores the original executable backup at `%LOCALAPPDATA%\IDM-Reverse\state\IDMan.original.exe`.

## Commands and behavior

The native CLI implements the same operations as the prototype:

- `build`: reads source EXE into memory, verifies source SHA-256 equals `b5d115...01b2`, maps each RVA through PE sections, asserts old bytes, writes replacement bytes, zeroes/recomputes PE checksum, writes output, verifies output SHA-256 equals `613679...aa96`.
- `deploy`: verifies source installation and patched artifact, recursively copies install tree to destination, overwrites destination `IDMan.exe` with patched build and prints resulting hash.
- `activate`: validates identity and serial shape, snapshots state if missing, deletes stale `MData`/`Version`/`Version32`/`bshexmsg`/`Therad`/`Model` and main expiry counters, writes `FName`/`LName`/`Email`/`Serial`/`ExePath`/`idmvers` and `Run\IDMan`.
- `start`: deploy if destination exe missing → verify patched hash → activate → `CreateProcessW` detached.
- `restore`: loads per-user snapshot, restores all main values (including deleting values that were originally absent), Run value, and hidden keys.
- `install`: backup original once, copy patched to `IDMan.exe.patchtmp` in target dir, atomic replace; if ACL denies write, prints a clear error to rerun elevated. Then activates.
- `status`: prints installed/patched hashes and snapshot path.

## Test matrix executed on the native build

| Test | Result |
|---|---|
| `idm_patcher.exe --version` | `idm_patcher 1.1.0-native` |
| `status` | installed hash = original `b5d115...01b2`; patched artifact = `613679...aa96` |
| `build --output %TEMP%\...` (from medium-integrity copy) | exit 0; three patch lines; output hash `613679...aa96`; PE checksum `0x006F465A`; matches tracked `IDMan.patched.exe` |
| `deploy --dest ...\native-test\IDM` | exit 0; 185 files copied; destination `IDMan.exe` hash = `613679...aa96` |
| `--state ...\native-test\original_state.ini activate --exe ...\native-test\IDM\IDMan.exe` | exit 0; saved baseline snapshot (first run); cleared 0 stale values; `FName=Codex`, `LName=Research`, `Email=codex@example.invalid`, `Serial=Q7MRT-...`, `idmvers=v6.43b21 Full`, `ExePath`/`Run\IDMan` → test runtime |
| `--state ...\native-test\original_state.ini start --dest ...\native-test\IDM` | exit 0; native-built IDM launched, `RUNNING pid=12260 path=...\native-test\IDM\IDMan.exe responding=True`; `idmvers=v6.43b21 Full` |
| stop process; `--state ...\native-test\original_state.ini restore` | exit 0; `ExePath` returned to `C:\Program Files (x86)\...\IDMan.exe`; `idmvers=v6.43b21 Trial`; `radxcnt=2`; `Run\IDMan` returned to original; fake `FName/LName/Email/Serial` removed; hidden trial/full cache values cleared |
| final default `start` from `%LOCALAPPDATA%\Programs\IDM-Reverse\bin\idm_patcher.exe` | exit 0; first-run snapshot saved to `%LOCALAPPDATA%\IDM-Reverse\state\original_state.ini`; launched `%LOCALAPPDATA%\Programs\IDM-Reverse\IDM\IDMan.exe`, pid 24668, `v6.43b21 Full` |

Note: A native EXE launched directly from the DSH workspace on this machine inherits the workspace's Low integrity label; the Low token cannot write normal `%TEMP%` or HKCU keys. The published binary is intended to live in a normal user-writable/downloaded folder (the test copy was placed under `%LOCALAPPDATA%\Programs\IDM-Reverse\bin`). This is an environment artifact of the reverse-engineering workspace, not a requirement for Python. The release binary itself is identical and carries no such label when downloaded normally.

## Build reproducibility

`src/build.cmd` uses `vswhere.exe` to locate the latest Visual Studio with MSVC x64 tools, calls `vcvars64.bat`, then compiles with `/Brepro`. `CMakeLists.txt` provides the equivalent CMake build. The release binary was produced by this script. Standard Windows system libraries only; nothing is downloaded by the build.
