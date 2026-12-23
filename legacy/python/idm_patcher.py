#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""LEGACY Python prototype of the IDM 6.43 Build 21 local registration-bypass tool.
The shipped implementation is now native C++ (dist/idm_patcher.exe); this file is kept for reference.
Offline lab artifact for the copy installed at the default path on this machine.
Usage: idm_patcher.py {build,deploy,activate,start,restore,status,install} ...
Standard library only. Run from a medium-integrity normal PowerShell/cmd.
"""
import argparse, base64, hashlib, json, os, shutil, struct, subprocess, sys, time
from pathlib import Path
import winreg

VERSION = "6.43.21.8"
SRC_SHA256 = "b5d1156cf5c2503bc87fc8a43a9ba9d87adb21fe7e00d4fd0839fed14f0601b2"
PATCHED_SHA256 = "613679ccfc348176d7de243d7ef05ac7a90edf92853033a59e2a7ecdfe54aa96"
DEFAULT_INSTALL = Path(r"C:\Program Files (x86)\Internet Download Manager")
LOCAL = Path(os.environ.get("LOCALAPPDATA", str(Path.home() / "AppData" / "Local")))
DEFAULT_DEST = LOCAL / "Programs" / "IDM-Reverse" / "IDM"
HERE = Path(__file__).resolve().parent
# Legacy prototype layout: this file lives in legacy/python/; artifacts remain in repo root.
DEFAULT_PATCHED = HERE.parent.parent / "dist" / "IDMan.patched.exe"
DEFAULT_STATE = HERE.parent.parent / "backup" / "original_state.json"
# RVA, original bytes, replacement bytes, explanation
PATCHES = [
    (0x46EDB4, bytes.fromhex("01000000"), bytes.fromhex("00000000"),
     "dword_86EDB4 initial value: 1(Trial) -> 0(Full)"),
    (0x4FF47, bytes.fromhex("a1b4ed8600f7d81bc083e00f83c00f"),
     bytes.fromhex("b8ffffff7f") + b"\x90" * 10,
     "sub_44FF00 trial counter limit dword_86EDB8 -> 0x7FFFFFFF"),
    (0x125170, bytes.fromhex("558bec"), bytes.fromhex("31c0c3"),
     "sub_525170 online serial-validation thread -> return 0"),
]
GUIDS = ["{79873CC5-3951-43ED-BDF9-D8759474B6FD}", "{07999AC3-058B-40BF-984F-69EB1E554CA7}",
         "{E6871B76-C3C8-44DD-B947-ABFFE144860D}", "{84797876-C678-1780-A556-0CD06786780F}"]
HIDDEN_VALUES = ["MData", "Version", "Version32", "bshexmsg", "Therad", "Model"]
MAIN = r"Software\DownloadManager"
MAIN_VALUES = ["FName", "LName", "Email", "Serial", "ExePath", "idmvers", "radxcnt", "nExpDt", "nLst", "bshexmsg", "CheckUpdtVM"]
RUN_KEY = r"Software\Microsoft\Windows\CurrentVersion\Run"

def sha256_file(p): return hashlib.sha256(Path(p).read_bytes()).hexdigest()

def rva_to_offset(data, rva):
    # minimal PE32 section mapper
    e = struct.unpack_from("<I", data, 0x3C)[0]
    n = struct.unpack_from("<H", data, e + 6)[0]
    optsz = struct.unpack_from("<H", data, e + 20)[0]
    so = e + 24 + optsz
    for i in range(n):
        s = so + 40 * i
        vsize, va, rsize, roff = struct.unpack_from("<IIII", data, s + 8)
        if va <= rva < va + max(vsize, rsize): return rva - va + roff
    raise ValueError("RVA not mapped")

def pe_checksum(data, ck_off):
    c = 0
    for i in range(0, len(data), 4):
        d = 0 if i == ck_off else int.from_bytes(data[i:i + 4].ljust(4, b"\0"), "little")
        c = (c + (d & 0xffff) + (d >> 16)) & 0xffffffff
        c = (c & 0xffff) + (c >> 16)
    c = (c & 0xffff) + (c >> 16)
    return (c + len(data)) & 0xffffffff

def build_patched(source, output):
    raw = bytearray(Path(source).read_bytes())
    h = hashlib.sha256(raw).hexdigest()
    if h != SRC_SHA256:
        raise SystemExit(f"unsupported source build: sha256={h}; expected {SRC_SHA256} (IDM {VERSION})")
    for rva, old, new, desc in PATCHES:
        off = rva_to_offset(raw, rva)
        if bytes(raw[off:off + len(old)]) != old:
            raise SystemExit(f"unexpected bytes at RVA 0x{rva:x} file 0x{off:x}: {raw[off:off+len(old)].hex()}")
        raw[off:off + len(old)] = new
        print(f"[+] RVA 0x{rva:08X} -> file 0x{off:08X}: {old.hex()} => {new.hex()}  ({desc})")
    e = struct.unpack_from("<I", raw, 0x3C)[0]
    ck_off = e + 24 + 64
    struct.pack_into("<I", raw, ck_off, 0)
    struct.pack_into("<I", raw, ck_off, pe_checksum(raw, ck_off))
    raw = bytes(raw)
    h2 = hashlib.sha256(raw).hexdigest()
    Path(output).parent.mkdir(parents=True, exist_ok=True)
    Path(output).write_bytes(raw)
    print(f"[+] wrote {output} ({len(raw)} bytes)\n    sha256 {h2}\n    PE checksum 0x{struct.unpack_from('<I', raw, ck_off)[0]:08X}")
    return h2

def _enc(v, t):
    if isinstance(v, bytes): return {"t": t, "b64": base64.b64encode(v).decode()}
    return {"t": t, "v": v}
def _dec(o):
    return (base64.b64decode(o["b64"]), o["t"]) if "b64" in o else (o["v"], o["t"])
def _get(key, name):
    try:
        v, t = winreg.QueryValueEx(key, name); return _enc(v, t)
    except FileNotFoundError: return None
def _set_or_del(key, name, saved):
    if saved is None:
        try: winreg.DeleteValue(key, name)
        except FileNotFoundError: pass
    else:
        v, t = _dec(saved); winreg.SetValueEx(key, name, 0, t, v)

def open_hidden(guid, write=False):
    return winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Classes\CLSID\\" + guid, 0,
                          (winreg.KEY_ALL_ACCESS if write else winreg.KEY_READ) | winreg.KEY_WOW64_32KEY)

def snapshot(state_path):
    st = {"timestamp": time.strftime("%Y-%m-%d %H:%M:%S"), "main": {}, "run_idman": None, "hidden": {}}
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, MAIN, 0, winreg.KEY_READ) as k:
        for n in MAIN_VALUES: st["main"][n] = _get(k, n)
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, RUN_KEY, 0, winreg.KEY_READ) as k: st["run_idman"] = _get(k, "IDMan")
    except FileNotFoundError: pass
    for g in GUIDS:
        d = {}
        try:
            with open_hidden(g) as k:
                i = 0
                while True:
                    try: n, _, _ = winreg.EnumValue(k, i); i += 1
                    except OSError: break
                    d[n] = _get(k, n)
        except FileNotFoundError: pass
        st["hidden"][g] = d
    state_path.parent.mkdir(parents=True, exist_ok=True)
    state_path.write_text(json.dumps(st, ensure_ascii=False, indent=2), encoding="utf-8")
    return st

def load_or_snapshot(state_path):
    if state_path.exists(): return json.loads(state_path.read_text(encoding="utf-8"))
    st = snapshot(state_path); print(f"[*] saved original registry state -> {state_path}"); return st

def clean_cache():
    removed = []
    for g in GUIDS:
        try: k = open_hidden(g, write=True)
        except FileNotFoundError: continue
        for n in HIDDEN_VALUES:
            try: winreg.DeleteValue(k, n); removed.append(g + "\\" + n)
            except FileNotFoundError: pass
        winreg.CloseKey(k)
    with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, MAIN, 0, winreg.KEY_SET_VALUE) as k:
        for n in ["nExpDt", "nLst", "bshexmsg", "CheckUpdtVM"]:
            try: winreg.DeleteValue(k, n); removed.append("DownloadManager\\" + n)
            except FileNotFoundError: pass
    return removed

def make_serial():
    alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
    rnd = os.urandom(20)
    s = "".join(alphabet[b % len(alphabet)] for b in rnd)
    return "-".join(s[i:i + 5] for i in range(0, 20, 5))

def activate(args):
    state = load_or_snapshot(Path(args.state))
    removed = clean_cache(); print(f"[*] cleared cached licence/trial values: {len(removed)}")
    first = args.first or "Codex"; last = args.last or "Research"; email = args.email or "codex@example.invalid"
    serial = args.serial or "Q7MRT-4VXKP-9HZND-2WCFJ"
    assert len(serial) == 23 and [i for i, c in enumerate(serial) if c == "-"] == [5, 11, 17], "serial must be XXXXX-XXXXX-XXXXX-XXXXX"
    with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, MAIN, 0, winreg.KEY_SET_VALUE) as k:
        for n, v in [("FName", first), ("LName", last), ("Email", email), ("Serial", serial)]:
            winreg.SetValueEx(k, n, 0, winreg.REG_SZ, v)
        exe = str(Path(args.exe).resolve()) if getattr(args, "exe", None) else (None if args.cmd == "restore" else str(DEFAULT_DEST / "IDMan.exe"))
        if exe:
            winreg.SetValueEx(k, "ExePath", 0, winreg.REG_SZ, exe)
            winreg.SetValueEx(k, "idmvers", 0, winreg.REG_SZ, "v6.43b21 Full")
    if getattr(args, "exe", None):
        with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, RUN_KEY, 0, winreg.KEY_SET_VALUE) as k:
            winreg.SetValueEx(k, "IDMan", 0, winreg.REG_SZ, f"{Path(args.exe).resolve()} /onboot")
    print(f"[+] registered: {first} {last} <{email}>  S/N {serial}")

def restore(args):
    state_path = Path(args.state); state = json.loads(state_path.read_text(encoding="utf-8"))
    with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, MAIN, 0, winreg.KEY_SET_VALUE) as k:
        for n, sv in state.get("main", {}).items(): _set_or_del(k, n, sv)
    try:
        with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, RUN_KEY, 0, winreg.KEY_SET_VALUE) as k: _set_or_del(k, "IDMan", state.get("run_idman"))
    except Exception as e: print("[!] Run restore:", e)
    for g in GUIDS:
        saved = state.get("hidden", {}).get(g, {})
        try: k = open_hidden(g, write=True)
        except FileNotFoundError:
            if saved:
                k = winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, r"Software\Classes\CLSID\\" + g, 0, winreg.KEY_ALL_ACCESS | winreg.KEY_WOW64_32KEY)
            else: continue
        # delete every current value in these IDM-owned cache keys, then restore original ones
        names = []; i = 0
        while True:
            try: n, _, _ = winreg.EnumValue(k, i); i += 1; names.append(n)
            except OSError: break
        for n in names:
            try: winreg.DeleteValue(k, n)
            except FileNotFoundError: pass
        for n, sv in saved.items(): _set_or_del(k, n, sv)
        winreg.CloseKey(k)
    print("[+] registry restored from", state_path)

def deploy(args):
    src, dest = Path(args.source_install), Path(args.dest)
    if not (src / "IDMan.exe").exists(): raise SystemExit("source install not found")
    if dest.exists():
        print(f"[*] refreshing {dest}")
    else: print(f"[*] copying {src} -> {dest}")
    shutil.copytree(src, dest, dirs_exist_ok=True)
    patched = Path(args.patched)
    if not patched.exists():
        print("[*] building patched exe"); build_patched(src / "IDMan.exe", patched)
    if sha256_file(patched) != PATCHED_SHA256: raise SystemExit("patched binary hash mismatch")
    shutil.copyfile(patched, dest / "IDMan.exe")
    print(f"[+] portable patched runtime ready: {dest / 'IDMan.exe'}\n    sha256 {sha256_file(dest / 'IDMan.exe')}")

def start(args):
    dest = Path(args.dest)
    if not (dest / "IDMan.exe").exists(): deploy(args)
    exe = dest / "IDMan.exe"
    if sha256_file(exe) != PATCHED_SHA256: raise SystemExit("runtime exe is not the patched build; run deploy first")
    a = argparse.Namespace(**vars(args)); a.exe = str(exe); a.cmd = "activate"
    activate(a)
    si = subprocess.STARTUPINFO(); si.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    p = subprocess.Popen([str(exe)], cwd=str(dest), close_fds=True, creationflags=0x00000008, startupinfo=si)
    print(f"[+] started patched IDM, pid {p.pid}")

def install(args):
    target = Path(args.target) / "IDMan.exe"
    if sha256_file(target) == PATCHED_SHA256: print("[*] already patched")
    else:
        try:
            backup = Path(args.state).parent / "IDMan.original.exe"; backup.parent.mkdir(parents=True, exist_ok=True)
            if not backup.exists(): shutil.copyfile(target, backup)
            tmp = target.with_suffix(".exe.patchtmp"); shutil.copyfile(args.patched, tmp); os.replace(tmp, target)
        except PermissionError:
            raise SystemExit("[!] cannot write the install directory. Re-run this command from an elevated (Administrator) prompt, or use: idm_patcher.py start")
        print(f"[+] replaced {target}; original backup: {backup}")
    a = argparse.Namespace(**vars(args)); a.exe = str(target); a.cmd = "activate"; activate(a)

def status(args):
    print("default install exe sha256:", sha256_file(DEFAULT_INSTALL / "IDMan.exe"))
    print("patched exe sha256         :", sha256_file(args.patched) if Path(args.patched).exists() else "missing")
    if Path(args.state).exists(): print("backup state:", args.state)

def main():
    ap = argparse.ArgumentParser(description="IDM 6.43.21 local bypass tool")
    ap.add_argument("--state", default=str(DEFAULT_STATE))
    sub = ap.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build"); b.add_argument("--source", default=str(DEFAULT_INSTALL / "IDMan.exe")); b.add_argument("--output", default=str(DEFAULT_PATCHED))
    d = sub.add_parser("deploy"); d.add_argument("--source-install", default=str(DEFAULT_INSTALL)); d.add_argument("--dest", default=str(DEFAULT_DEST)); d.add_argument("--patched", default=str(DEFAULT_PATCHED))
    a = sub.add_parser("activate"); a.add_argument("--exe"); a.add_argument("--first"); a.add_argument("--last"); a.add_argument("--email"); a.add_argument("--serial")
    s = sub.add_parser("start"); s.add_argument("--dest", default=str(DEFAULT_DEST)); s.add_argument("--source-install", default=str(DEFAULT_INSTALL)); s.add_argument("--patched", default=str(DEFAULT_PATCHED)); s.add_argument("--first"); s.add_argument("--last"); s.add_argument("--email"); s.add_argument("--serial")
    r = sub.add_parser("restore")
    i = sub.add_parser("install"); i.add_argument("--target", default=str(DEFAULT_INSTALL)); i.add_argument("--patched", default=str(DEFAULT_PATCHED)); i.add_argument("--first"); i.add_argument("--last"); i.add_argument("--email"); i.add_argument("--serial")
    st = sub.add_parser("status"); st.add_argument("--patched", default=str(DEFAULT_PATCHED))
    args = ap.parse_args()
    if args.cmd == "build":
        h = build_patched(args.source, args.output)
        if h != PATCHED_SHA256: raise SystemExit("build hash differs from recorded artifact")
    elif args.cmd == "deploy": deploy(args)
    elif args.cmd == "activate": activate(args)
    elif args.cmd == "start": start(args)
    elif args.cmd == "restore": restore(args)
    elif args.cmd == "install": install(args)
    elif args.cmd == "status": status(args)

if __name__ == "__main__":
    main()
