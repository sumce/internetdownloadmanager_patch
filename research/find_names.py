import re, sys
rows=[]
for line in open(r"D:\workspace\BTX1\idm-reverse\logs\strings.txt", encoding="utf-8"):
    m = re.match(r"([0-9a-f]+) 0x([0-9a-f]+) ([aw]) (.*)", line.rstrip("\n"))
    if m: rows.append((int(m.group(2),16), m.group(3), m.group(4)))
exact = re.compile(r"^(Serial|FName|LName|Email|EMail|eMail|Fname|Lname|RegName|RegKey|RegCode|Key|KeyCode|Registration|Registered|idmvers|vCOUFP|bRmGUCfEx|radxcnt|LstCheck|LastCheck|Trial|TrialInfo|Expire|Expired|trial|CheckForSerial|serial|IsRegistered|Unregistered|Activation|activations?|RegInfo|RegDate|InstallDate|SN|SN1|SN2|SerialNumber|serialnumber|regcode|idm|IDM|key|email|fname|lname|regname|Name|name|Phone|phone|Company|company|Password|password|Remote|remote|Host|host|Proxy|proxy|Date|date|Last|last|Count|count|First|first|Start|start)$")
print("exact hits:")
for va,k,s in rows:
    if exact.match(s): print(hex(va),k,repr(s))
print("\nregistration-like short strings:")
for va,k,s in rows:
    if len(s) < 110 and re.search(r"serial|registr|activat|trial|licen[cs]e|expired|expire|counterfeit|unregist|keygen|crack|idmvers|tonec|register\.cgi|serial_info|check_serial|checkreg|CheckReg|RegName", s, re.I):
        print(hex(va),k,repr(s))
