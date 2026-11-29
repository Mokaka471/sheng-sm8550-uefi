"""Dump a linear instruction range from an ARM64 PE (no .pdata dependency).

Usage:  python range.py <pe> <start_rva> <length_bytes> [--data]
Annotates IAT loads and 16-byte GUID candidates.
"""
import sys, struct, uuid
import pefile
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM

path = sys.argv[1]
start = int(sys.argv[2], 16)
length = int(sys.argv[3], 0) if len(sys.argv) > 3 else 0x200

pe = pefile.PE(path, fast_load=True)
pe.parse_data_directories(directories=[
    pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_IMPORT']])
IB = pe.OPTIONAL_HEADER.ImageBase


def find_sec(rva):
    for s in pe.sections:
        if s.VirtualAddress <= rva < s.VirtualAddress + max(s.Misc_VirtualSize, s.SizeOfRawData):
            return s
    return None


def read_rva(rva, n):
    s = find_sec(rva)
    if not s:
        return b""
    off = s.get_PointerToRawData_adj() + (rva - s.VirtualAddress)
    return open(path, "rb").read()[off:off + n]


imports = {}
for e in getattr(pe, "DIRECTORY_ENTRY_IMPORT", []):
    dll = e.dll.decode("latin1")
    for imp in e.imports:
        nm = imp.name.decode("latin1") if imp.name else ("ord_%d" % imp.ordinal)
        imports[imp.address - IB] = "%s!%s" % (dll, nm)

data = read_rva(start, length)
md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
md.detail = True

adrp = None
for i in md.disasm(data, start):
    note = ""
    if i.mnemonic == "adrp":
        try:
            adrp = (i.address, (i.address & ~0xfff) + i.operands[1].imm)
        except Exception:
            adrp = None
    elif i.mnemonic in ("ldr", "add") and adrp and i.address == adrp[0] + 4:
        try:
            imm = i.operands[-1].mem.disp if i.mnemonic == "ldr" else i.operands[-1].imm
            tgt = adrp[1] + imm
        except Exception:
            tgt = None
        if tgt is not None:
            if tgt in imports:
                note = "  ; [%s]" % imports[tgt]
            else:
                raw = read_rva(tgt, 16)
                if len(raw) == 16:
                    try:
                        g = uuid.UUID(bytes_le=raw)
                        if raw[:4] != b"\x00\x00\x00\x00":
                            note = "  ; {%s}" % str(g).upper()
                    except Exception:
                        pass
        adrp = None
    elif i.mnemonic not in ("nop",):
        adrp = None
    print("0x%08X  %-8s %-34s%s" % (i.address, i.mnemonic, i.op_str, note))
