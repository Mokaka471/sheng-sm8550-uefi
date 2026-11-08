import sys, struct

path = sys.argv[1] if len(sys.argv) > 1 else 'scratch/winreg/SYSTEM'
d = open(path, 'rb').read()
print('hive size', len(d))

BASE = 0x1000  # cell offsets are relative to the start of the first hbin


def cell(off):
    """return (cell_len, payload_start) for a cell offset"""
    fo = BASE + off
    if fo + 4 > len(d):
        return None
    size = struct.unpack_from('<i', d, fo)[0]
    return abs(size), fo + 4


def find_nk(name):
    needle = name.encode('latin1')
    out = []
    i = 0
    while True:
        i = d.find(b'nk', i + 1)
        if i < 0:
            break
        # nk name length at +0x48, name at +0x4C
        if i + 0x4C + len(needle) > len(d):
            continue
        nlen = struct.unpack_from('<H', d, i + 0x48)[0]
        if nlen != len(needle):
            continue
        if d[i + 0x4C:i + 0x4C + nlen] == needle:
            out.append(i)
    return out


for nk in find_nk('TlmmProbe'):
    print('\n=== nk "TlmmProbe" at file 0x%X ===' % nk)
    vcount = struct.unpack_from('<I', d, nk + 0x24)[0]
    vlist = struct.unpack_from('<I', d, nk + 0x28)[0]
    print('value count =', vcount, ' value list cell = 0x%X' % vlist)
    if vcount == 0 or vlist == 0xFFFFFFFF:
        continue
    c = cell(vlist)
    if c is None:
        continue
    clen, p = c
    for k in range(vcount):
        v = struct.unpack_from('<I', d, p + 4 * k)[0]
        fo = BASE + v + 4          # cell length DWORD precedes the payload
        if d[fo:fo + 2] != b'vk':
            print('  [%d] not a vk at 0x%X (got %s)' % (k, fo, d[fo:fo + 4].hex()))
            continue
        nlen = struct.unpack_from('<H', d, fo + 2)[0]
        dsize = struct.unpack_from('<I', d, fo + 4)[0]
        doff = struct.unpack_from('<I', d, fo + 8)[0]
        vtype = struct.unpack_from('<I', d, fo + 0x0C)[0]
        name = d[fo + 0x14:fo + 0x14 + nlen].decode('latin1')
        if dsize & 0x80000000:
            size = dsize & 0x7FFFFFFF
            # inline data follows the name, aligned to 4
            p2 = fo + 0x14 + nlen
            p2 = (p2 + 3) & ~3
            data = d[p2:p2 + size]
            how = 'inline'
        else:
            cc = cell(doff)
            data = d[cc[1]:cc[1] + dsize] if cc else b''
            how = 'cell@0x%X' % doff
        if vtype == 4 and len(data) >= 4:
            val = struct.unpack_from('<I', data)[0]
            print('  %-18s type=4 (%s) = 0x%08X (%u)' % (name, how, val, val))
        else:
            print('  %-18s type=%u (%s) size=%d raw=%s' % (name, vtype, how, len(data), data.hex()))
