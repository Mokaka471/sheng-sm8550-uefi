import pefile, sys, re, json, os

path = sys.argv[1]
pe = pefile.PE(path, fast_load=True)
pe.parse_data_directories(directories=[
    pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_IMPORT'],
    pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT'],
    pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_EXPORT'],
])

print("=" * 78)
print("FILE:", os.path.basename(path), os.path.getsize(path), "bytes")
print("Machine: 0x%04X  %s" % (pe.FILE_HEADER.Machine,
      {0xAA64: 'ARM64', 0x8664: 'AMD64', 0x14C: 'I386'}.get(pe.FILE_HEADER.Machine, '?')))
print("Characteristics: 0x%04X" % pe.FILE_HEADER.Characteristics)
print("Subsystem: %d  DllCharacteristics: 0x%04X" % (
    pe.OPTIONAL_HEADER.Subsystem, pe.OPTIONAL_HEADER.DllCharacteristics))
print("ImageBase: 0x%X  EntryPoint RVA: 0x%X" % (
    pe.OPTIONAL_HEADER.ImageBase, pe.OPTIONAL_HEADER.AddressOfEntryPoint))
print("TimeDateStamp: %s" % pe.FILE_HEADER.dump_dict()['TimeDateStamp']['Value'])

# Rich header / linker version
print("LinkerVersion: %d.%d" % (pe.OPTIONAL_HEADER.MajorLinkerVersion,
                                pe.OPTIONAL_HEADER.MinorLinkerVersion))

print("\n--- SECTIONS ---")
for s in pe.sections:
    name = s.Name.rstrip(b"\x00").decode("latin1")
    print("%-10s VA=0x%08X VSize=0x%-7X RawSize=0x%-7X Char=0x%08X" % (
        name, s.VirtualAddress, s.Misc_VirtualSize, s.SizeOfRawData, s.Characteristics))

print("\n--- IMPORTS ---")
if hasattr(pe, "DIRECTORY_ENTRY_IMPORT"):
    for e in pe.DIRECTORY_ENTRY_IMPORT:
        dll = e.dll.decode("latin1")
        print("[%s]  (%d functions)" % (dll, len(e.imports)))
        for imp in e.imports:
            nm = imp.name.decode("latin1") if imp.name else ("ord_%d" % imp.ordinal)
            print("    %s" % nm)
else:
    print("(none)")

if hasattr(pe, "DIRECTORY_ENTRY_DELAY_IMPORT"):
    print("\n--- DELAY IMPORTS ---")
    for e in pe.DIRECTORY_ENTRY_DELAY_IMPORT:
        print("[%s]" % e.dll.decode("latin1"))
        for imp in e.imports:
            nm = imp.name.decode("latin1") if imp.name else ("ord_%d" % imp.ordinal)
            print("    %s" % nm)

print("\n--- EXPORTS ---")
if hasattr(pe, "DIRECTORY_ENTRY_EXPORT"):
    for sym in pe.DIRECTORY_ENTRY_EXPORT.symbols:
        print("  ord=%-4d RVA=0x%08X  %s" % (sym.ordinal, sym.address,
              sym.name.decode("latin1") if sym.name else "(noname)"))
else:
    print("(none)")
