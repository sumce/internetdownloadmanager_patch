import sys, re, os, json, collections
sys.path.insert(0, r"D:\workspace\BTX1\idm-reverse\tools\pylibs")
import pefile
pe = pefile.PE(r"D:\workspace\BTX1\idm-reverse\samples\IDMan.exe", fast_load=True)
data = open(r"D:\workspace\BTX1\idm-reverse\samples\IDMan.exe","rb").read()
out = r"D:\workspace\BTX1\idm-reverse\logs\strings.txt"
def va_of(off):
    rva = pe.get_rva_from_offset(off)
    return pe.OPTIONAL_HEADER.ImageBase + rva if rva is not None else None
rows=[]
# ASCII
for m in re.finditer(rb"[\x20-\x7e]{4,}", data):
    rows.append((m.start(), va_of(m.start()), 'a', m.group().decode('latin1')))
# UTF-16LE
for m in re.finditer(rb"(?:[\x20-\x7e]\x00){4,}", data):
    rows.append((m.start(), va_of(m.start()), 'w', m.group().decode('utf-16le')))
rows.sort(key=lambda x:x[0])
with open(out,"w",encoding="utf-8") as f:
    for off,va,k,s in rows:
        f.write(f"{off:08x} {('0x%08x'%va) if va else '--------'} {k} {s}\n")
print("total strings", len(rows))
kw = re.compile(r"trial|serial|regist|activat|licen[cs]e|expired|crack|keygen|purchase|upgrade|pay|unreg|days left|remain", re.I)
hits=[r for r in rows if kw.search(r[3]) and len(r[3])<400]
print("hits", len(hits))
for off,va,k,s in hits[:260]:
    print(f"{('0x%08x'%va) if va else '--------'} {k} {s[:200]}")
