import sys, struct, re

def parse_elf(path):
    d = open(path, 'rb').read()
    assert d[:4] == b'\x7fELF', 'not ELF'
    is64 = d[4] == 2
    print('file:', path, 'size:', len(d), 'class:', 'ELF64' if is64 else 'ELF32')
    if is64:
        e_phoff = struct.unpack_from('<Q', d, 0x20)[0]
        e_shoff = struct.unpack_from('<Q', d, 0x28)[0]
        e_phentsize = struct.unpack_from('<H', d, 0x36)[0]
        e_phnum = struct.unpack_from('<H', d, 0x38)[0]
        e_shentsize = struct.unpack_from('<H', d, 0x3A)[0]
        e_shnum = struct.unpack_from('<H', d, 0x3C)[0]
    else:
        e_phoff = struct.unpack_from('<I', d, 0x1C)[0]
        e_shoff = struct.unpack_from('<I', d, 0x20)[0]
        e_phentsize = struct.unpack_from('<H', d, 0x2A)[0]
        e_phnum = struct.unpack_from('<H', d, 0x2C)[0]
        e_shentsize = struct.unpack_from('<H', d, 0x2E)[0]
        e_shnum = struct.unpack_from('<H', d, 0x30)[0]

    print('phnum=%d shnum=%d' % (e_phnum, e_shnum))
    print('--- program headers (LOAD only) ---')
    loads = []
    for i in range(e_phnum):
        o = e_phoff + i * e_phentsize
        if is64:
            p_type, p_flags = struct.unpack_from('<II', d, o)
            p_offset, p_vaddr, p_paddr, p_filesz, p_memsz = struct.unpack_from('<QQQQQ', d, o + 8)
        else:
            p_type, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_flags = struct.unpack_from('<IIIIIII', d, o)
        if p_type == 1:
            loads.append((p_offset, p_vaddr, p_filesz))
            print('  LOAD off=0x%08X vaddr=0x%08X filesz=0x%08X memsz=0x%08X' % (p_offset, p_vaddr, p_filesz, p_memsz))
    print('--- sections ---')
    for i in range(e_shnum):
        o = e_shoff + i * e_shentsize
        if is64:
            sh_name = struct.unpack_from('<I', d, o)[0]
            sh_type = struct.unpack_from('<I', d, o + 4)[0]
            sh_offset, sh_size = struct.unpack_from('<QQ', d, o + 0x18)
        else:
            sh_name = struct.unpack_from('<I', d, o)[0]
            sh_type = struct.unpack_from('<I', d, o + 4)[0]
            sh_offset, sh_size = struct.unpack_from('<II', d, o + 0x10)
        # name string table usually shstrtab; skip name resolution for now
        print('  [%2d] type=%d off=0x%08X size=0x%08X' % (i, sh_type, sh_offset, sh_size))
    return d, loads, is64

if __name__ == '__main__':
    parse_elf(sys.argv[1])
