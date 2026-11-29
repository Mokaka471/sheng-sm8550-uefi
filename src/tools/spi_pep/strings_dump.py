import pefile, sys, re, os, struct

path = sys.argv[1]
pe = pefile.PE(path, fast_load=True)
base = pe.OPTIONAL_HEADER.ImageBase

def rva2off(rva):
    for s in pe.sections:
        if s.VirtualAddress <= rva < s.VirtualAddress + max(s.Misc_VirtualSize, s.SizeOfRawData):
            return s.get_PointerToRawData_adj() + (rva - s.VirtualAddress)
    return None

# ---------- strings ----------
data = open(path, "rb").read()

print("=" * 78)
print("ASCII STRINGS (len>=5)")
seen = set()
for m in re.finditer(rb"[\x20-\x7e]{5,}", data):
    s = m.group().decode("latin1")
    if s in seen:
        continue
    seen.add(s)
    print("  %08X  %s" % (m.start(), s))

print()
print("=" * 78)
print("UTF-16LE STRINGS (len>=4)")
seen = set()
for m in re.finditer(rb"(?:[\x20-\x7e]\x00){4,}", data):
    s = m.group().decode("utf-16-le", "ignore")
    if s in seen:
        continue
    seen.add(s)
    print("  %08X  %s" % (m.start(), s))
