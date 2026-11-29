import pefile, sys, struct, uuid
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
from capstone.arm64 import ARM64_OP_REG, ARM64_OP_IMM, ARM64_OP_MEM

path = sys.argv[1]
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
        return None
    off = s.get_PointerToRawData_adj() + (rva - s.VirtualAddress)
    return open(path, "rb").read()[off:off+n]

# ---- imports: IAT slot RVA -> name ----
imports = {}
if hasattr(pe, "DIRECTORY_ENTRY_IMPORT"):
    for e in pe.DIRECTORY_ENTRY_IMPORT:
        dll = e.dll.decode("latin1")
        for imp in e.imports:
            nm = imp.name.decode("latin1") if imp.name else ("ord_%d" % imp.ordinal)
            imports[imp.address - IB] = "%s!%s" % (dll, nm)

# ---- functions from .pdata ----
pdata = None
for s in pe.sections:
    if s.Name.rstrip(b"\x00") == b".pdata":
        pdata = s.get_data()
text = None
for s in pe.sections:
    if s.Name.rstrip(b"\x00") == b".text":
        text = s
tbytes = text.get_data()
tbase = text.VirtualAddress

funcs = []
for off in range(0, len(pdata) - 7, 8):
    begin, unwind = struct.unpack("<II", pdata[off:off+8])
    if begin == 0:
        continue
    funcs.append((begin, unwind))
funcs.sort()

fstart = [f[0] for f in funcs]
def func_end(begin):
    i = fstart.index(begin)
    return fstart[i+1] if i+1 < len(fstart) else tbase + len(tbytes)

md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
md.detail = True

def analyse(begin, end):
    start_off = begin - tbase
    code = tbytes[start_off:end - tbase]
    regs = {}
    hits = []      # (insn_addr, import name)
    data_refs = [] # (insn_addr, target_rva)
    lines = []
    for ins in md.disasm(code, begin):
        ann = ""
        try:
            if ins.id == 0:
                pass
        except Exception:
            pass
        m = ins.mnemonic
        ops = ins.operands
        if m == "adrp" and len(ops) == 2 and ops[0].type == ARM64_OP_REG and ops[1].type == ARM64_OP_IMM:
            regs[ins.reg_name(ops[0].reg)] = ops[1].imm
            ann = "  ; =0x%X" % ops[1].imm
        elif m in ("add", "ldr", "str", "ldrb", "strb", "ldrh", "strh", "ldrsw") and len(ops) >= 2:
            if ops[1].type == ARM64_OP_MEM:
                base = ins.reg_name(ops[1].mem.base) if ops[1].mem.base else ""
                idx = ins.reg_name(ops[1].mem.index) if ops[1].mem.index else ""
                disp = ops[1].mem.disp
                if base in regs and not idx:
                    addr = regs[base] + disp
                    if m == "add" and ops[0].type == ARM64_OP_REG:
                        regs[ins.reg_name(ops[0].reg)] = addr
                        ann = "  ; =0x%X" % addr
                    else:
                        if addr in imports:
                            hits.append((ins.address, imports[addr]))
                            ann = "  ; [%s]" % imports[addr]
                        else:
                            data_refs.append((ins.address, addr))
                            ann = "  ; data 0x%X" % addr
            elif (m == "add" and len(ops) == 3 and ops[1].type == ARM64_OP_REG
                  and ops[2].type == ARM64_OP_IMM):
                bn = ins.reg_name(ops[1].reg)
                if bn in regs:
                    addr = regs[bn] + ops[2].imm
                    if ops[0].type == ARM64_OP_REG:
                        regs[ins.reg_name(ops[0].reg)] = addr
                    ann = "  ; =0x%X" % addr
                    if addr not in imports:
                        data_refs.append((ins.address, addr))
        elif m == "ldr" and len(ops) == 2 and ops[1].type == ARM64_OP_IMM:
            if ops[0].type == ARM64_OP_REG:
                regs[ins.reg_name(ops[0].reg)] = ops[1].imm
        lines.append("0x%08X  %-8s %-34s%s" % (ins.address, m, ins.op_str, ann))
    return hits, data_refs, lines

if len(sys.argv) > 2 and sys.argv[2] == "--scan":
    out = open(sys.argv[3], "w", encoding="utf-8")
    for begin, unwind in funcs:
        end = func_end(begin)
        hits, drefs, _ = analyse(begin, end)
        guidrefs = []
        for a, t in drefs:
            b = read_rva(t, 16)
            if not b or len(b) < 16:
                continue
            d1 = struct.unpack("<I", b[:4])[0]
            if d1 in (0, 0xFFFFFFFF):
                continue
            ver = (b[7] >> 4) & 0xF
            var = (b[8] >> 6) & 0x3
            if 1 <= ver <= 8 and var == 2:
                guidrefs.append("{%s} @0x%X" % (str(uuid.UUID(bytes_le=bytes(b))).upper(), t))
        if hits or guidrefs:
            out.write("FUNC 0x%X-0x%X\n" % (begin, end))
            seen = set()
            for a, n in hits:
                if n in seen:
                    continue
                seen.add(n)
                out.write("    %s\n" % n)
            for g in sorted(set(guidrefs)):
                out.write("    GUID %s\n" % g)
            out.write("\n")
    out.close()
    print("functions:", len(funcs), "-> written")
else:
    # print one function, annotated, from address (hex) with optional length
    begin = int(sys.argv[2], 16)
    end = func_end(begin)
    hits, drefs, lines = analyse(begin, end)
    print("\n".join(lines))
    print("\n--- imports used ---")
    for a, n in hits:
        print("  0x%X  %s" % (a, n))
    # decode GUID-ish data refs
    print("\n--- data refs (16-byte GUID candidates) ---")
    for a, t in drefs:
        b = read_rva(t, 16)
        if not b or len(b) < 16:
            continue
        d1 = struct.unpack("<I", b[:4])[0]
        if d1 in (0, 0xFFFFFFFF):
            continue
        ver = (b[7] >> 4) & 0xF
        var = (b[8] >> 6) & 0x3
        if 1 <= ver <= 8 and var == 2:
            print("  0x%X -> 0x%X  {%s}" % (a, t, str(uuid.UUID(bytes_le=bytes(b))).upper()))
