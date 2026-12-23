import winreg, sys
guids=['79873CC5','07999AC3','E6871B76','84797876']
paths=[(winreg.HKEY_CURRENT_USER,'Software\\Classes\\CLSID',winreg.KEY_WOW64_32KEY),(winreg.HKEY_CURRENT_USER,'Software\\Classes\\CLSID',winreg.KEY_WOW64_64KEY),(winreg.HKEY_CURRENT_USER,'Software\\Classes\\Wow6432Node\\CLSID',0),(winreg.HKEY_LOCAL_MACHINE,'SOFTWARE\\Classes\\CLSID',winreg.KEY_WOW64_32KEY),(winreg.HKEY_LOCAL_MACHINE,'SOFTWARE\\Classes\\WOW6432Node\\CLSID',0),(winreg.HKEY_CURRENT_USER,'Software\\Wow6432Node\\Classes\\CLSID',0)]
def dump(k,indent=''):
    i=0
    while True:
        try: name,val,typ=winreg.EnumValue(k,i)
        except OSError: break
        if isinstance(val,bytes): val=val.hex(' ')
        print(indent,name,'=',repr(val)[:400]); i+=1
    i=0
    while True:
        try: sub=winreg.EnumKey(k,i)
        except OSError: break
        print(indent,'SUB',sub)
        try: kk=winreg.OpenKey(k,sub); dump(kk,indent+'  '); winreg.CloseKey(kk)
        except OSError as e: print(indent,' err',e)
        i+=1
for root,path,flag in paths:
    try:
        k=winreg.OpenKey(root,path,0,winreg.KEY_READ|winreg.KEY_WOW64_64KEY if 'Wow6432Node' in path else winreg.KEY_READ|(winreg.KEY_WOW64_32KEY if flag==winreg.KEY_WOW64_32KEY else winreg.KEY_WOW64_64KEY))
    except Exception as e:
        print('OPEN ERR',path,flag,e); continue
    i=0; hits=[]
    while True:
        try: sub=winreg.EnumKey(k,i)
        except OSError: break
        if any(g.lower() in sub.lower() for g in guids): hits.append(sub)
        i+=1
    print('VIEW',root,path,hex(flag),'subcount',i,'HITS',hits)
    for sub in hits:
        print(' KEY',sub)
        try: kk=winreg.OpenKey(k,sub); dump(kk,'   '); winreg.CloseKey(kk)
        except Exception as e: print('  err',e)
    winreg.CloseKey(k)
