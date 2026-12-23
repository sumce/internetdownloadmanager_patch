import ctypes,time,sys
from ctypes import wintypes
user=ctypes.WinDLL('user32',use_last_error=True)
EnumProc=ctypes.WINFUNCTYPE(wintypes.BOOL,wintypes.HWND,wintypes.LPARAM)
def text(h):
    b=ctypes.create_unicode_buffer(2048); user.GetWindowTextW(h,b,2048); return b.value
def cls(h):
    b=ctypes.create_unicode_buffer(128); user.GetClassNameW(h,b,128); return b.value
def winlist(pid):
    out=[]
    def cb(h,lp):
        p=wintypes.DWORD(); user.GetWindowThreadProcessId(h,ctypes.byref(p))
        if p.value==pid: out.append(h)
        return True
    user.EnumWindows(EnumProc(cb),0); return out
def dump(h,indent=''):
    r=wintypes.RECT(); user.GetWindowRect(h,ctypes.byref(r))
    print(f"{indent}{hex(h)} class={cls(h)!r} id={user.GetDlgCtrlID(h)} vis={user.IsWindowVisible(h)} rect=({r.left},{r.top},{r.right},{r.bottom}) text={text(h)!r}")
pid=int(sys.argv[1])
ws=winlist(pid); print('before windows of pid',pid,len(ws))
for h in ws: dump(h)
main=[h for h in ws if cls(h)=='#32770' and user.IsWindowVisible(h) and 'Internet Download Manager' in text(h)]
print('main visible candidates',[hex(h) for h in main])
if main:
    m=main[0]
    print('PostMessage WM_COMMAND 32786 ->',user.PostMessageW(m,0x111,32786,0))
    time.sleep(1.2)
    ws2=winlist(pid); print('after windows',len(ws2))
    for h in ws2:
        t=text(h); c=cls(h)
        if user.IsWindowVisible(h) and c=='#32770':
            print('DIALOG',hex(h),repr(t))
            if '关于' in t or 'About' in t:
                def cb(ch,lp):
                    tt=text(ch)
                    if tt.strip(): print('    ',hex(ch),cls(ch),'id',user.GetDlgCtrlID(ch),repr(tt[:500]))
                    return True
                user.EnumChildWindows(h,EnumProc(cb),0)

