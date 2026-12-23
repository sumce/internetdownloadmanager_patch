import ctypes, sys, struct, time, os
from ctypes import wintypes
k32 = ctypes.WinDLL('kernel32', use_last_error=True)
ntdll = ctypes.WinDLL('ntdll', use_last_error=True)

class STARTUPINFOW(ctypes.Structure):
    _fields_ = [('cb',wintypes.DWORD),('lpReserved',wintypes.LPWSTR),('lpDesktop',wintypes.LPWSTR),('lpTitle',wintypes.LPWSTR),
                ('dwX',wintypes.DWORD),('dwY',wintypes.DWORD),('dwXSize',wintypes.DWORD),('dwYSize',wintypes.DWORD),
                ('dwXCountChars',wintypes.DWORD),('dwYCountChars',wintypes.DWORD),('dwFillAttribute',wintypes.DWORD),('dwFlags',wintypes.DWORD),
                ('wShowWindow',wintypes.WORD),('cbReserved2',wintypes.WORD),('lpReserved2',ctypes.c_void_p),('hStdInput',wintypes.HANDLE),('hStdOutput',wintypes.HANDLE),('hStdError',wintypes.HANDLE)]
class PROCESS_INFORMATION(ctypes.Structure):
    _fields_=[('hProcess',wintypes.HANDLE),('hThread',wintypes.HANDLE),('dwProcessId',wintypes.DWORD),('dwThreadId',wintypes.DWORD)]

class WOW64_FLOATING_SAVE_AREA(ctypes.Structure):
    _fields_=[('ControlWord',wintypes.DWORD),('StatusWord',wintypes.DWORD),('TagWord',wintypes.DWORD),('ErrorOffset',wintypes.DWORD),('ErrorSelector',wintypes.DWORD),('DataOffset',wintypes.DWORD),('DataSelector',wintypes.DWORD),('RegisterArea',ctypes.c_ubyte*80),('Cr0NpxState',wintypes.DWORD)]
class WOW64_CONTEXT(ctypes.Structure):
    _fields_=[('ContextFlags',wintypes.DWORD),('Dr0',wintypes.DWORD),('Dr1',wintypes.DWORD),('Dr2',wintypes.DWORD),('Dr3',wintypes.DWORD),('Dr6',wintypes.DWORD),('Dr7',wintypes.DWORD),
              ('FloatSave',WOW64_FLOATING_SAVE_AREA),('SegGs',wintypes.DWORD),('SegFs',wintypes.DWORD),('SegEs',wintypes.DWORD),('SegDs',wintypes.DWORD),
              ('Edi',wintypes.DWORD),('Esi',wintypes.DWORD),('Ebx',wintypes.DWORD),('Edx',wintypes.DWORD),('Ecx',wintypes.DWORD),('Eax',wintypes.DWORD),('Ebp',wintypes.DWORD),('Eip',wintypes.DWORD),('SegCs',wintypes.DWORD),('EFlags',wintypes.DWORD),('Esp',wintypes.DWORD),('SegSs',wintypes.DWORD),('ExtendedRegisters',ctypes.c_ubyte*512)]

k32.CreateProcessW.argtypes=[wintypes.LPCWSTR,wintypes.LPWSTR,ctypes.c_void_p,ctypes.c_void_p,wintypes.BOOL,wintypes.DWORD,ctypes.c_void_p,wintypes.LPCWSTR,ctypes.POINTER(STARTUPINFOW),ctypes.POINTER(PROCESS_INFORMATION)]
k32.CreateProcessW.restype=wintypes.BOOL
k32.ReadProcessMemory.argtypes=[wintypes.HANDLE,ctypes.c_void_p,ctypes.c_void_p,ctypes.c_size_t,ctypes.POINTER(ctypes.c_size_t)]; k32.ReadProcessMemory.restype=wintypes.BOOL
k32.WriteProcessMemory.argtypes=[wintypes.HANDLE,ctypes.c_void_p,ctypes.c_void_p,ctypes.c_size_t,ctypes.POINTER(ctypes.c_size_t)]; k32.WriteProcessMemory.restype=wintypes.BOOL
k32.FlushInstructionCache.argtypes=[wintypes.HANDLE,ctypes.c_void_p,ctypes.c_size_t];
try:
    k32.WaitForDebugEventEx.argtypes=[ctypes.c_void_p,wintypes.DWORD]; k32.WaitForDebugEventEx.restype=wintypes.BOOL; waitfn=k32.WaitForDebugEventEx
except Exception: k32.WaitForDebugEvent.argtypes=[ctypes.c_void_p,wintypes.DWORD]; waitfn=k32.WaitForDebugEvent
k32.ContinueDebugEvent.argtypes=[wintypes.DWORD,wintypes.DWORD,wintypes.DWORD]; k32.ContinueDebugEvent.restype=wintypes.BOOL
k32.Wow64GetThreadContext.argtypes=[wintypes.HANDLE,ctypes.c_void_p]; k32.Wow64GetThreadContext.restype=wintypes.BOOL
k32.Wow64SetThreadContext.argtypes=[wintypes.HANDLE,ctypes.c_void_p]; k32.Wow64SetThreadContext.restype=wintypes.BOOL
k32.OpenThread.argtypes=[wintypes.DWORD,wintypes.BOOL,wintypes.DWORD]; k32.OpenThread.restype=wintypes.HANDLE
k32.CloseHandle.argtypes=[wintypes.HANDLE]

exe = sys.argv[1] if len(sys.argv)>1 else r'C:\Program Files (x86)\Internet Download Manager\IDMan.exe'
extra = [int(x,16) for x in sys.argv[2:]]
DBG_CONTINUE=0x00010002; DBG_EXCEPTION_NOT_HANDLED=0x80010001
DEBUG_ONLY_THIS_PROCESS=0x2
si=STARTUPINFOW(); si.cb=ctypes.sizeof(si); pi=PROCESS_INFORMATION()
cmd=ctypes.create_unicode_buffer('"'+exe+'"')
ok=k32.CreateProcessW(exe, cmd, None, None, False, DEBUG_ONLY_THIS_PROCESS, None, os.path.dirname(exe), ctypes.byref(si), ctypes.byref(pi))
if not ok: print('CreateProcess failed', ctypes.get_last_error()); sys.exit(1)
print('debugger pid', os.getpid(), 'child pid', pi.dwProcessId, 'hProcess', pi.hProcess, 'hThread', pi.hThread)
hproc=pi.hProcess
base=None; threads={pi.dwThreadId:pi.hThread}
bps={}; iatbps={}; pending={'bp':None}; helpers={}

def rpm(addr,n):
    buf=ctypes.create_string_buffer(n); got=ctypes.c_size_t(0)
    if not k32.ReadProcessMemory(hproc, ctypes.c_void_p(addr), buf, n, ctypes.byref(got)): return None
    return buf.raw[:got.value]
def wpm(addr,data):
    wbuf=ctypes.create_string_buffer(data,len(data)); got=ctypes.c_size_t(0)
    ok=k32.WriteProcessMemory(hproc, ctypes.c_void_p(addr), wbuf, len(data), ctypes.byref(got))
    return ok
def add_bp(addr,label):
    if addr in bps: return
    b=rpm(addr,1)
    if b is None: print('cannot read bp addr',hex(addr)); return
    bps[addr]=[b,label,False]
    wpm(addr,b'\xcc'); k32.FlushInstructionCache(hproc,None,0)
    print('  BP',hex(addr),label,'orig',b.hex())
def getctx(tid):
    h=threads.get(tid)
    if h is None:
        h=k32.OpenThread(0x1FFFFF,False,tid); threads[tid]=h
    ctx=WOW64_CONTEXT(); ctx.ContextFlags=0x1003F
    ok=k32.Wow64GetThreadContext(h,ctypes.byref(ctx))
    if not ok: print('Wow64GetThreadContext fail',ctypes.get_last_error())
    return h,ctx
def setctx(h,ctx):
    ctx.ContextFlags=0x1003F
    ok=k32.Wow64SetThreadContext(h,ctypes.byref(ctx))
    if not ok: print('Wow64SetThreadContext fail',ctypes.get_last_error())
    return ok

buf=ctypes.create_string_buffer(512)
start=time.time(); steps=0
while True:
    steps+=1
    if steps>100000: print('too many events'); break
    ok=waitfn(buf,3000)
    if not ok:
        err=ctypes.get_last_error()
        if err==121: continue
        print('WaitForDebugEvent failed',err); break
    raw=buf.raw
    code,pid,tid=struct.unpack_from('<III',raw,0)
    if code==3: # CREATE_PROCESS
        hFile,hProcess,hThread,lpBase=struct.unpack_from('<QQQQ',raw,16)
        base=lpBase
        print(f'[{time.time()-start:.3f}] CREATE_PROCESS base={hex(base)} pid={pid} tid={tid}')
        delta=base-0x400000
        add_bp(base+0x311f41,'OEP')
        k32.ContinueDebugEvent(pid,tid,DBG_CONTINUE)
    elif code==1: # EXCEPTION
        excode,excflags=struct.unpack_from('<II',raw,16)
        excaddr=struct.unpack_from('<Q',raw,32)[0]
        first=struct.unpack_from('<I',raw,184)[0]
        if excode in (0x80000003,0x4000001F): # breakpoint (native or WOW64)
            if excaddr in bps and not bps[excaddr][2]:
                v=bps[excaddr]
                h,ctx=getctx(tid)
                esp=ctx.Esp; eip=ctx.Eip
                print(f'[{time.time()-start:.3f}] BP HIT {v[1]} at {hex(excaddr)} tid={tid} eip={hex(eip)} esp={hex(esp)} eax={hex(ctx.Eax)} ebx={hex(ctx.Ebx)} ecx={hex(ctx.Ecx)} edx={hex(ctx.Edx)} esi={hex(ctx.Esi)} edi={hex(ctx.Edi)} ebp={hex(ctx.Ebp)}')
                st=rpm(esp,64)
                if st:
                    dwords=struct.unpack('<16I',st[:64])
                    for i,d in enumerate(dwords[:14]):
                        tag=''
                        if d>=base and d<base+0x700000: tag=' IDM+'+hex(d-base)
                        print(f'    [esp+{i*4:02x}] {hex(d)}{tag}')
                wpm(excaddr,v[0]); k32.FlushInstructionCache(hproc,None,0); v[2]=True
                cur=ctx.Ebp
                print('  EBP chain:')
                for fi in range(16):
                    if cur<0x10000 or cur>0xff000000: break
                    fr=rpm(cur,8)
                    if not fr: break
                    prev,ret=struct.unpack('<II',fr)
                    tag=''
                    if base<=ret<base+0x700000: tag=' IDM+'+hex(ret-base)
                    print(f'    frame{fi}: ebp={hex(cur)} ret={hex(ret)}{tag}')
                    if prev<=cur: break
                    cur=prev
                pending['bp']=excaddr
                ctx.Eip=excaddr; ctx.EFlags|=0x100
                setctx(h,ctx)
                k32.ContinueDebugEvent(pid,tid,DBG_CONTINUE)
            else:
                # initial system breakpoint
                k32.ContinueDebugEvent(pid,tid,DBG_CONTINUE)
        elif excode in (0x80000004,0x4000001E): # single step
            was=pending.get('bp'); pending['bp']=None
            if was is not None:
                v=bps[was]
                if v[1]=='OEP':
                    v[2]=False
                    print('  at OEP: resolving IAT entries')
                    for rva,name in [(0x37152c,'ExitProcess'),(0x37140c,'TerminateProcess'),(0x37127c,'ExitThread')]:
                        pp=struct.unpack('<I',rpm(base+rva,4))[0]
                        print(f'  IAT {name} slot={hex(base+rva)} -> {hex(pp)}')
                        iatbps[name]=pp
                        add_bp(pp,'IAT:'+name)
                    for rva in extra:
                        add_bp(base+rva,'user:'+hex(rva))
                else:
                    wpm(was,b'\xcc'); k32.FlushInstructionCache(hproc,None,0); v[2]=False
                h,ctx=getctx(tid); ctx.EFlags&=~0x100; setctx(h,ctx)
                if False and not extra and v[1].startswith('IAT:'):
                    print(f'[{time.time()-start:.3f}] hit {v[1]} passed single-step; terminating for stack analysis')
                    k32.TerminateProcess(hproc,0)
            k32.ContinueDebugEvent(pid,tid,DBG_CONTINUE)
        elif excode==0x406D1388 or excode==0x4000001F: # MS_VC_EXCEPTION / wow64 breakpoint maybe
            k32.ContinueDebugEvent(pid,tid,DBG_EXCEPTION_NOT_HANDLED)
        else:
            if first:
                print(f'[{time.time()-start:.3f}] first-chance exception {hex(excode)} at {hex(excaddr)}')
                k32.ContinueDebugEvent(pid,tid,DBG_EXCEPTION_NOT_HANDLED)
            else:
                print(f'[{time.time()-start:.3f}] second-chance exception {hex(excode)} at {hex(excaddr)}')
                k32.ContinueDebugEvent(pid,tid,DBG_EXCEPTION_NOT_HANDLED)
    elif code==5:
        ec=struct.unpack_from('<I',raw,16)[0]
        print(f'[{time.time()-start:.3f}] EXIT_PROCESS code={ec} ({hex(ec)})'); break
    elif code==4:
        ec=struct.unpack_from('<I',raw,16)[0]
        k32.ContinueDebugEvent(pid,tid,DBG_CONTINUE)
    elif code==2:
        hThread,llb,startaddr=struct.unpack_from('<QQQ',raw,16); threads[tid]=hThread
        k32.ContinueDebugEvent(pid,tid,DBG_CONTINUE)
    elif code==6:
        k32.ContinueDebugEvent(pid,tid,DBG_CONTINUE)
    else:
        k32.ContinueDebugEvent(pid,tid,DBG_CONTINUE)
