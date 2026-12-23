import ctypes,sys,struct
from ctypes import wintypes
k=ctypes.WinDLL('kernel32',use_last_error=True); k.OpenProcess.restype=wintypes.HANDLE; k.OpenProcess.argtypes=[wintypes.DWORD,wintypes.BOOL,wintypes.DWORD]
class MODULEENTRY32W(ctypes.Structure):
    _fields_=[('dwSize',wintypes.DWORD),('th32ModuleID',wintypes.DWORD),('th32ProcessID',wintypes.DWORD),('GlblcntUsage',wintypes.DWORD),('ProccntUsage',wintypes.DWORD),('modBaseAddr',ctypes.c_void_p),('modBaseSize',wintypes.DWORD),('hModule',wintypes.HANDLE),('szModule',wintypes.WCHAR*256),('szExePath',wintypes.WCHAR*260)]
pid=int(sys.argv[1]); k.CreateToolhelp32Snapshot.restype=wintypes.HANDLE; snap=k.CreateToolhelp32Snapshot(0x18,pid); me=MODULEENTRY32W(); me.dwSize=ctypes.sizeof(me); base=None; ok=k.Module32FirstW(snap,ctypes.byref(me))
while ok:
    if me.szModule.lower()=='idman.exe': base=me.modBaseAddr; break
    ok=k.Module32NextW(snap,ctypes.byref(me))
k.CloseHandle(snap); h=k.OpenProcess(0x438,False,pid)
def rpm(addr,n):
    buf=ctypes.create_string_buffer(n); got=ctypes.c_size_t(); ok=k.ReadProcessMemory(h,ctypes.c_void_p(addr),buf,n,ctypes.byref(got)); return buf.raw[:got.value] if ok else None
print('pid',pid,'base',hex(base))
def rstr(v): 
    s=rpm(v,160); return s.split(b'\x00')[0] if s else None
for name,rva in [('lpSubKey(ptr)',0x47DF10),('lpValueName(ptr)',0x47E2D0),('dword_87C86C',0x47C86C),('dword_87C89C',0x47C89C),('dword_87CA70(ptr)',0x47CA70),('dword_87CA94',0x47CA94),('dword_87C8A0',0x47C8A0),('dword_87C8F4',0x47C8F4),('dword_87C864',0x47C864),('dword_87C868',0x47C868)]:
    b=rpm(base+rva,4); v=struct.unpack('<I',b)[0] if b else None
    extra=''
    if ('ptr' in name) or (name=='dword_87C864') or (name=='dword_87C868'):
        extra=' -> '+repr(rstr(v))
    print(f'{name}: {hex(v) if v is not None else None}{extra}')
b=rpm(base+0x47C894,16); print('bytes at 0x87C894:',b.hex(' ') if b else None)
