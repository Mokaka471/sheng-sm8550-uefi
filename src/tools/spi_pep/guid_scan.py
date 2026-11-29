import pefile, sys, struct, uuid

path = sys.argv[1]
pe = pefile.PE(path, fast_load=True)

def sec_of(rva):
    for s in pe.sections:
        if s.VirtualAddress <= rva < s.VirtualAddress + max(s.Misc_VirtualSize, s.SizeOfRawData):
            return s
    return None

for s in pe.sections:
    name = s.Name.rstrip(b"\x00").decode("latin1")
    if name not in (".rdata", ".data", "PAGE", "INIT"):
        continue
    raw = s.get_data()
    print("=== %s (RVA 0x%X, %d bytes) ===" % (name, s.VirtualAddress, len(raw)))
    n = 0
    for off in range(0, len(raw) - 15, 4):
        chunk = raw[off:off+16]
        d1, d2, d3 = struct.unpack("<IHH", chunk[:8])
        if d1 == 0 or d1 == 0xFFFFFFFF:
            continue
        # GUID version bits (byte 7 high nibble) should be 1..8 typically, and clock seq high bits 10xx
        ver = (chunk[7] >> 4) & 0xF
        var = (chunk[8] >> 6) & 0x3
        if ver < 1 or ver > 8:
            continue
        if var != 2:
            continue
        g = uuid.UUID(bytes_le=bytes(chunk))
        print("  RVA 0x%08X  off 0x%04X  {%s}" % (
            s.VirtualAddress + off, off, str(g).upper()))
        n += 1
    if n == 0:
        print("  (no GUID-shaped data)")
    print()
