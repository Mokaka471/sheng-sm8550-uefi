"""Builder / round-trip tool for Qualcomm "AeoB" object blobs.

Companion of analysis_aeob.py. Use it to regenerate a PEP SystemLibResources
blob (LVDD / LPDC / LPCU / LDCV) or a BSRC_*.bin after editing.

Node forms:
    ("s", "text")            -> tag 0x01 string (NUL terminated)
    ("i", 1234)              -> tag 0x00 8-byte integer (LE, as seen in LDCV/LPDC)
    ("p", [node, node, ...]) -> tag 0x03 package
    ("t", tag, b"raw")       -> explicit tag + raw payload

Usage:
    python aeob_build.py <decoded.py> <out.bin>     # decoded.py defines NODES
    python aeob_build.py --selftest <file.bin>      # parse -> rebuild -> compare
"""
import struct
import sys

MAGIC = b"AeoB"


def pack_node(node):
    kind = node[0]
    if kind == "s":
        payload = node[1].encode("latin1") + b"\x00"
        return struct.pack("<HH", 0x01, len(payload)) + payload
    if kind == "i":
        payload = struct.pack("<Q", node[1])
        return struct.pack("<HH", 0x00, len(payload)) + payload
    if kind == "t":
        return struct.pack("<HH", node[1], len(node[2])) + node[2]
    if kind == "p":
        inner = b"".join(pack_node(n) for n in node[1])
        return struct.pack("<HH", 0x03, len(inner)) + inner
    raise ValueError("bad node %r" % (node,))


def build(nodes):
    body = b"".join(pack_node(n) for n in nodes)
    total = len(body) + 12
    return MAGIC + struct.pack("<II", total, len(nodes)) + body


def unpack_all(buf, start, end):
    out = []
    pos = start
    while pos + 4 <= end:
        tag, ln = struct.unpack_from("<HH", buf, pos)
        pos += 4
        payload = buf[pos:pos + ln]
        pos += ln
        if tag == 0x03:
            out.append(("p", unpack_all(payload, 0, len(payload))))
        elif tag == 0x01:
            out.append(("s", payload.rstrip(b"\x00").decode("latin1")))
        elif tag == 0x00 and ln == 8:
            out.append(("i", struct.unpack("<Q", payload)[0]))
        else:
            out.append(("t", tag, payload))
    return out


def selftest(path):
    data = open(path, "rb").read()
    assert data[:4] == MAGIC, "no magic"
    total, count = struct.unpack_from("<II", data, 4)
    nodes = unpack_all(data, 12, 12 + total - 12)
    rebuilt = build(nodes)
    print("%s: %d nodes, %d -> %d bytes, round-trip %s"
          % (path, len(nodes), len(data), len(rebuilt),
             "OK" if rebuilt == data else "MISMATCH"))
    return rebuilt == data


if __name__ == "__main__":
    if sys.argv[1] == "--selftest":
        sys.exit(0 if selftest(sys.argv[2]) else 1)
    ns = {}
    exec(open(sys.argv[1], encoding="utf-8").read(), ns)
    open(sys.argv[2], "wb").write(build(ns["NODES"]))
    print("wrote", sys.argv[2])
