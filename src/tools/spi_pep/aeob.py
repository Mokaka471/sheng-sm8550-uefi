"""Parser for Qualcomm "AeoB" object blobs (AcpiObject serialized form).

Found in: PEP INF registry values (SystemLibResources\\LVDD / LPDC / LDCV),
          BSRC_SPI.bin / BSRC_QSPI.bin / BSRC_I2CR.bin (SE config images).

Layout (little endian):
    u32 magic 'AeoB'
    u32 total_size
    u32 count
    record[count]

record:
    u16 tag
    u16 len        payload length, excluding this 4-byte header
    u8  payload[len]

Observed tags: 1 = string (NUL terminated), 3 = container (records inside),
               0x37/0x38/0x39/0x3a seen inside containers.

Usage: python aeob.py <file> [--hex]
"""
import sys
import struct

MAGIC = b"AeoB"

TAG_NAMES = {
    0x01: "STR",
    0x02: "INT",
    0x03: "PKG",
}


def parse_records(buf, start, end, depth, out):
    pos = start
    while pos + 4 <= end:
        tag, ln = struct.unpack_from("<HH", buf, pos)
        pos += 4
        if ln > end - pos:
            out.append("  " * depth + "<bad len %d at 0x%x>" % (ln, pos))
            return
        payload = buf[pos:pos + ln]
        pos += ln
        name = TAG_NAMES.get(tag, "0x%02x" % tag)
        if tag == 0x01:
            try:
                s = payload.rstrip(b"\x00").decode("latin1")
                out.append("  " * depth + "[%s] %r" % (name, s))
            except Exception:
                out.append("  " * depth + "[%s] <%d bytes>" % (name, len(payload)))
        elif tag == 0x03:
            out.append("  " * depth + "[%s len=%d]" % (name, len(payload)))
            parse_records(payload, 0, len(payload), depth + 1, out)
        else:
            hexs = payload[:16].hex()
            out.append("  " * depth + "[%s len=%d] %s" % (name, len(payload), hexs))
    return out


def main():
    path = sys.argv[1]
    data = open(path, "rb").read()
    idx = data.find(MAGIC)
    if idx < 0:
        print("no AeoB magic")
        return
    total, count = struct.unpack_from("<II", data, idx + 4)
    print("magic@0x%x total=%d count=%d file=%d" % (idx, total, count, len(data)))
    body = data[idx + 12: idx + 12 + total - 12]
    out = []
    parse_records(body, 0, len(body), 0, out)
    print("\n".join(out))


if __name__ == "__main__":
    main()
