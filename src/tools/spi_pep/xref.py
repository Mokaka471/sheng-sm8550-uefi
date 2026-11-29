import pefile, sys, struct, uuid
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
from capstone.arm64 import ARM64_OP_REG, ARM64_OP_IMM, ARM64_OP_MEM

path = sys.argv[1]
targets = set(int(x, 16) for x in sys.argv[2:])
pe = pefile.PE(path, fast_load=True)
pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_IMPORT']])
IB = pe.OPTIONAL_HEADER.ImageBase

def sect(n):
    for s in pe.sections:
        if s.Name.rstrip(b"\x00") == n.encode():
            return s

pdata = sect(".pdata").get_data()
text = sect(".text")
tb, tb0 = text.get_data(), text.VirtualAddress
funcs = sorted({struct.unpack("<II", pdata[o:o+8])[0] for o in range(0, len(pdata)-7, 8)
               if struct.unpack("<II", pdata[o:o+8])[0]})
def fend(b):
    i = funcs.index(b)
    return funcs[i+1] if i+1 < len(funcs) else tb0 + len(tb)

md = Cs(CS_ARCH_ARM64, CS_MODE_ARM); md.detail = True
for b in funcs:
    e = fend(b)
    regs = {}
    for ins in md.disasm(tb[b-tb0:e-tb0], b):
        m, ops = ins.mnemonic, ins.operands
        if m == "adrp" and len(ops) == 2 and ops[1].type == ARM64_OP_IMM:
            regs[ins.reg_name(ops[0].reg)] = ops[1].imm
        elif m in ("add", "ldr") and len(ops) >= 2 and ops[1].type == ARM64_OP_MEM and ops[1].mem.base:
            bn = ins.reg_name(ops[1].mem.base)
            if bn in regs and not ops[1].mem.index:
                a = regs[bn] + ops[1].mem.disp
                if m == "add" and ops[0].type == ARM64_OP_REG:
                    regs[ins.reg_name(ops[0].reg)] = a
                if a in targets:
                    print("0x%08X  in func 0x%X-0x%X   -> 0x%X" % (ins.address, b, e, a))
        elif m == "add" and len(ops) == 3 and ops[1].type == ARM64_OP_REG and ops[2].type == ARM64_OP_IMM:
            bn = ins.reg_name(ops[1].reg)
            if bn in regs:
                a = regs[bn] + ops[2].imm
                if ops[0].type == ARM64_OP_REG:
                    regs[ins.reg_name(ops[0].reg)] = a
                if a in targets:
                    print("0x%08X  in func 0x%X-0x%X   -> 0x%X" % (ins.address, b, e, a))
