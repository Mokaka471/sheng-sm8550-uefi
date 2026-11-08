import struct, sys, glob, os

MASK = 0xFFE0001F
BASE = 0xD4000002

def scan(path):
    d = open(path, 'rb').read()
    hits = {}
    for i in range(0, len(d) - 3, 4):
        insn = struct.unpack_from('<I', d, i)[0]
        if (insn & MASK) == BASE:
            imm = (insn >> 5) & 0xFFFF   # 注意: 实际 imm16 是 bit5..20
            hits.setdefault(imm, []).append(i)
    return hits

for p in sorted(glob.glob('scratch/ko/*.ko')):
    h = scan(p)
    if not h:
        continue
    print('==', os.path.basename(p))
    for imm in sorted(h):
        print('   hvc #0x%04X   x%d   at %s' % (imm, len(h[imm]), ', '.join('0x%X' % x for x in h[imm][:6])))
