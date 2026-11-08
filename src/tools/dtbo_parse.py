#!/usr/bin/env python3
"""
dtbo_parse.py - 解析 Android dtbo.img（dt_table 格式），列出条目并支持按关键字检索/导出。

用法:
    python dtbo_parse.py list   <dtbo.img>
    python dtbo_parse.py grep   <dtbo.img> <keyword> [keyword2 ...]
    python dtbo_parse.py dump   <dtbo.img> <entry_index>
    python dtbo_parse.py extract <dtbo.img> <entry_index> <out.dtb>

dt_table_header (all big-endian):
    magic            0xD7B7AB1E
    total_size       u32
    header_size      u32
    dt_entry_size    u32  (通常 32)
    dt_entry_count   u32
    dt_entries_offset u32
    page_size        u32  (可选)
    version          u32  (可选)

dt_table_entry (all big-endian, 32 bytes):
    dt_size u32, dt_offset u32, id u32, rev u32, custom[4] u32

注意: 部分机型的 dtbo 里每个条目是「完整的板级 DT」，不是 overlay 片段，
      所以条目之间会有大量重复属性。判断方法: 条目里是否含 qcom,board-id。
"""
import sys
import struct

DTBO_MAGIC = 0xD7B7AB1E
FDT_MAGIC = 0xD00DFEED


def read_header(data):
    if len(data) < 32:
        raise SystemExit("file too small")
    magic = struct.unpack_from(">I", data, 0)[0]
    if magic != DTBO_MAGIC:
        raise SystemExit("not a dtbo image (magic=0x%08X)" % magic)
    total, hsize, esize, ecount, eoff = struct.unpack_from(">IIIII", data, 4)
    return {"total": total, "hsize": hsize, "esize": esize,
            "ecount": ecount, "eoff": eoff}


def entries(data, h):
    out = []
    for i in range(h["ecount"]):
        o = h["eoff"] + i * h["esize"]
        dsz, doff, dtid, drev = struct.unpack_from(">IIII", data, o)
        out.append({"idx": i, "size": dsz, "off": doff, "id": dtid, "rev": drev})
    return out


def blob(data, e):
    return data[e["off"]:e["off"] + e["size"]]


def has_board_id(b):
    return b"qcom,board-id" in b or b"xiaomi,miboard-id" in b


def cmd_list(data, h):
    es = entries(data, h)
    print("entries: %d  entry_size: %d  content: 0x%X bytes"
          % (h["ecount"], h["esize"], h["total"]))
    print("%-5s %-10s %-10s %-6s %s" % ("idx", "size", "offset", "board", "note"))
    for e in es:
        b = blob(data, e)
        ok = b[:4] == struct.pack(">I", FDT_MAGIC)
        print("%-5d 0x%-8X 0x%-8X %-6s %s"
              % (e["idx"], e["size"], e["off"],
                 "yes" if has_board_id(b) else "no",
                 "fdt" if ok else "BAD MAGIC"))


def cmd_grep(data, h, keys):
    ks = [k.encode() for k in keys]
    es = entries(data, h)
    print("%-28s %s" % ("keyword", "entries containing it"))
    for k in ks:
        hit = [str(e["idx"]) for e in es if k in blob(data, e)]
        print("%-28s %d  %s" % (k.decode(), len(hit),
                                ",".join(hit[:12]) + ("..." if len(hit) > 12 else "")))


def _strtab(b, off_strings, size_strings):
    tab = b[off_strings:off_strings + size_strings]

    def get(o):
        end = tab.index(b"\x00", o)
        return tab[o:end].decode("latin-1")
    return get


def _fmt(val):
    try:
        t = val.split(b"\x00")[0].decode("utf-8")
        if t and all(32 <= ord(c) < 127 for c in t):
            return repr(t)
    except Exception:
        pass
    if len(val) % 4 == 0 and 0 < len(val) <= 64:
        nums = [struct.unpack_from(">I", val, k)[0] for k in range(0, len(val), 4)]
        return "<" + " ".join("0x%X" % n for n in nums) + ">"
    return val[:32].hex()


def cmd_dump(data, h, idx):
    es = entries(data, h)
    e = es[idx]
    b = blob(data, e)
    if b[:4] != struct.pack(">I", FDT_MAGIC):
        raise SystemExit("entry %d is not an FDT" % idx)
    total, off_struct, off_strings, off_rsv, ver, lastcomp, bootcpu, \
        size_strings, size_struct = struct.unpack_from(">9I", b, 4)
    print("# entry %d  size 0x%X  fdt ver %d  bootcpu %d"
          % (idx, e["size"], ver, bootcpu))
    st = _strtab(b, off_strings, size_strings)
    path = []
    i = off_struct
    while i < total:
        tok = struct.unpack_from(">I", b, i)[0]
        i += 4
        if tok == 1:                                  # FDT_BEGIN_NODE
            end = b.index(b"\x00", i)
            path.append(b[i:end].decode("latin-1"))
            i = (end + 4) & ~3
        elif tok == 2:                                # FDT_END_NODE
            path.pop()
        elif tok == 3:                                # FDT_PROP
            ln, no = struct.unpack_from(">II", b, i)
            i += 8
            name = st(no)
            val = b[i:i + ln]
            i = (i + ln + 3) & ~3
            if path:
                print("%-56s %-26s %s" % ("/".join(path)[-56:], name, _fmt(val)))
        elif tok == 4:                                # FDT_NOP
            continue
        elif tok == 9:                                # FDT_END
            break
        else:
            raise SystemExit("bad fdt token 0x%X at 0x%X" % (tok, i))


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    cmd, path = sys.argv[1], sys.argv[2]
    data = open(path, "rb").read()
    h = read_header(data)
    if cmd == "list":
        cmd_list(data, h)
    elif cmd == "grep":
        cmd_grep(data, h, sys.argv[3:])
    elif cmd == "dump":
        cmd_dump(data, h, int(sys.argv[3]))
    elif cmd == "extract":
        es = entries(data, h)
        out = sys.argv[4]
        b = blob(data, es[int(sys.argv[3])])
        open(out, "wb").write(b)
        print("wrote %s (%d bytes)" % (out, len(b)))
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main()
