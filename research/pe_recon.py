import sys, os, math, hashlib, time, datetime
sys.path.insert(0, r"D:\workspace\BTX1\idm-reverse\tools\pylibs")
import pefile
p = r"D:\workspace\BTX1\idm-reverse\samples\IDMan.exe"
pe = pefile.PE(p, fast_load=False)
print("Machine", hex(pe.FILE_HEADER.Machine), "TimeDateStamp", datetime.datetime.utcfromtimestamp(pe.FILE_HEADER.TimeDateStamp), "Characteristics", hex(pe.FILE_HEADER.Characteristics))
print("ImageBase", hex(pe.OPTIONAL_HEADER.ImageBase), "EntryPoint RVA", hex(pe.OPTIONAL_HEADER.AddressOfEntryPoint), "Entry VA", hex(pe.OPTIONAL_HEADER.ImageBase + pe.OPTIONAL_HEADER.AddressOfEntryPoint))
print("SizeOfImage", hex(pe.OPTIONAL_HEADER.SizeOfImage), "Subsystem", pe.OPTIONAL_HEADER.Subsystem, "DllChar", hex(pe.OPTIONAL_HEADER.DllCharacteristics), "Checksum", hex(pe.OPTIONAL_HEADER.CheckSum), "computed", hex(pe.generate_checksum()))
print("Sections:")
for s in pe.sections:
    name = s.Name.rstrip(b"\0").decode("latin1")
    data = s.get_data()
    ent = 0
    if data:
        cnt = [0]*256
        for b in data: cnt[b]+=1
        n=len(data)
        ent = -sum((c/n)*math.log2(c/n) for c in cnt if c)
    print(f"  {name:8} VA={hex(s.VirtualAddress):>10} VSize={hex(s.Misc_VirtualSize):>10} Raw={hex(s.PointerToRawData):>10} RawSize={hex(s.SizeOfRawData):>10} Char={hex(s.Characteristics):>12} Entropy={ent:.3f}")
print("Data directories:")
for i,d in enumerate(pe.OPTIONAL_HEADER.DATA_DIRECTORY):
    if d.VirtualAddress: print(" ", i, d.name, hex(d.VirtualAddress), hex(d.Size))
print("Imports:")
try:
    for e in pe.DIRECTORY_ENTRY_IMPORT:
        print("  ", e.dll.decode(), len(e.imports), "functions")
except Exception as ex: print("no imports?", ex)
print("Delay imports:")
try:
    for e in pe.DIRECTORY_ENTRY_DELAY_IMPORT:
        print("  ", e.dll.decode(), len(e.imports))
except Exception as ex: print(" none", ex)
print("Exports:", getattr(pe, "DIRECTORY_ENTRY_EXPORT", None))
if hasattr(pe, "DIRECTORY_ENTRY_EXPORT"):
    for s in pe.DIRECTORY_ENTRY_EXPORT.symbols[:50]: print("  ", s.ordinal, s.name, hex(s.address))
try:
    sec = pe.verify_checksum(); print("verify_checksum", sec)
except Exception as ex: print("cksum err", ex)
print("Overlay offset", pe.get_overlay_data_start_offset())
