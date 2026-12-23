# Research scripts

These are the small, dependency-light helpers used while reverse-engineering the exact IDM 6.43.21.8 x86 build. They are not required to build or run the patch (use the native `dist/idm_patcher.exe` for that; the original Python prototype is only in `legacy/python/`), and are published for reproducibility under the MIT License.

| Script | Purpose |
|---|---|
| `dbg2.py` | Minimal ctypes WOW64 debugger (`CreateProcess` DEBUG_ONLY_THIS_PROCESS, int3 at OEP, EBP backtraces, IAT breakpoints for `ExitProcess`). Launch as `python research/dbg2.py C:\path\IDMan.exe [extra_RVA_hex ...]`. |
| `mem_read2.py` | Read selected runtime globals/strings from an already-running IDM PID (needs `VM_READ`). Usage `python research/mem_read2.py PID`. Was used to confirm `Full` runtime key name `{79873CC5-...}` and `MData`. |
| `reg_views.py` | Enumerate IDM's hidden CLSID keys under 32-bit, 64-bit and Wow6432Node registry views using `winreg`. |
| `win_inspect_arg.py` | Enumerate top-level windows of a PID, post `WM_COMMAND 32786` to open About and print child texts. Used for About evidence without screenshot automation. |
| `pe_recon.py` | Dump PE headers, sections, entropy, imports of a sample. |
| `strings_scan.py` | Extract ASCII/UTF-16LE strings with file offsets and RVA mapping. |
| `find_names.py` | Filter extracted strings for registration/trial related names. |

Notes:
- Some scripts are snapshots from the working lab and contain author-specific absolute paths such as `D:\workspace\BTX1\idm-reverse\...`. Adjust paths or pass arguments when reusing elsewhere.
- Python packages `pefile`, `capstone`, `keystone-engine` were used only for analysis scripts. The shipped `dist/idm_patcher.exe` is native C++ with no Python or third-party runtime dependency.
- Runtime memory reading/debugging was performed on our own lab processes; no third-party machines or accounts are involved.
