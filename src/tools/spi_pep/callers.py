import pefile, sys, struct
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM

path = sys.argv[1]
target = int(sys.argv[2], 16)
pe = pefile.PE(path, fast_load=True)
pe.parse_data_directories(directories=[
    pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_IMPORT']])
IB = pe.OPTIONAL_HEADER.ImageBase

def sect(name):
    for s in pe.sections:
        if s.Name.rstrip(b"\x00") == name.encode():
            return s
    return None

pdata = sect(".pdata").get_data()
text = sect(".text")
tbytes = text.get_data()
tbase = text.VirtualAddress

funcs = []
for off in range(0, len(pdata) - 7, 8):
    b, u = struct.unpack("<II", pdata[off:off+8])
    if b:
        funcs.append(b)
funcs.sort()
def fend(b):
    i = funcs.index(b)
    return funcs[i+1] if i+1 < len(funcs) else tbase + len(tbytes)

md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
print("callers of 0x%X:" % target)
for b in funcs:
    e = fend(b)
    code = tbytes[b-tbase:e-tbase]
    for ins in md.disasm(code, b):
        if ins.mnemonic in ("bl", "b") and ins.op_str.startswith("#"):
            try:
                tgt = int(ins.op_str[1:], 16)
            except ValueError:
                continue
            if tgt == target:
                print("  0x%X  (%s, func 0x%X-0x%X)" % (ins.address, ins.mnemonic, b, e))
