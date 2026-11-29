"""Parse PEP0 data packages out of a disassembled DSDT (.dsl).

The Qualcomm PEP device carries its whole power/resource graph in ACPI as
nested Packages of the form

    Package (0x04) { "DEVICE", 0x82, "\\_SB.GPU0",
        Package (0x0C) { "COMPONENT", 0, Package (0x03) { "FSTATE", 0,
            Package (0x20) {
                "EXIT", Package (0x02) { "NPARESOURCE", Package (0x03) { 1, "/arc/client/rail_mmcx", 0x40 } },
                Package (0x02) { "CLOCK", Package (0x02) { "gcc_disp_xo_clk", 1 } },
                Package (0x02) { "BUSARB", Package (0x05) { 3, "ICBID_MASTER_MDP0", "ICBID_SLAVE_EBI1", 0x2FAF0800, 0 } },
                ...
            } } } }

This tool recovers those trees and emits JSON plus a flat resource inventory.

Usage:
    python acpi_pep_extract.py <dsdt.dsl> [out_prefix]
"""
import json
import re
import sys

TOKEN_RE = re.compile(
    r'"(?:[^"\\]|\\.)*"'          # string
    r"|0x[0-9A-Fa-f]+"            # hex integer
    r"|-?\b\d+\b"                 # decimal integer
    r"|\bPackage\b|\bBuffer\b"    # keywords we care about
    r"|[{}()]"                    # structure
    r"|[,;]"                      # separators (kept so indexes stay aligned)
    r"|[^\s{}(),;]+"              # bare identifiers
)


def tokenize(text):
    return TOKEN_RE.findall(text)


def parse_value(tokens, i):
    """Parse one ASL value starting at tokens[i]. Returns (value, next_i)."""
    t = tokens[i]
    if t == "Package":
        i += 1
        if i < len(tokens) and tokens[i] == "(":
            depth = 0
            while i < len(tokens):
                if tokens[i] == "(":
                    depth += 1
                elif tokens[i] == ")":
                    depth -= 1
                    if depth == 0:
                        i += 1
                        break
                i += 1
        if i < len(tokens) and tokens[i] == "{":
            return parse_block(tokens, i)
        return [], i
    if t == "Buffer":
        # skip Buffer (N) { bytes } -> keep size only
        i += 1
        if i < len(tokens) and tokens[i] == "(":
            depth = 0
            while i < len(tokens):
                if tokens[i] == "(":
                    depth += 1
                elif tokens[i] == ")":
                    depth -= 1
                    if depth == 0:
                        i += 1
                        break
                i += 1
        if i < len(tokens) and tokens[i] == "{":
            depth = 0
            while i < len(tokens):
                if tokens[i] == "{":
                    depth += 1
                elif tokens[i] == "}":
                    depth -= 1
                    if depth == 0:
                        return {"__buffer__": True}, i + 1
                i += 1
        return {"__buffer__": True}, i
    if t.startswith('"'):
        return t[1:-1], i + 1
    if t.startswith("0x"):
        return int(t, 16), i + 1
    if re.fullmatch(r"-?\d+", t):
        return int(t), i + 1
    return t, i + 1


def parse_block(tokens, i):
    """tokens[i] == '{' ; parse comma-separated values until matching '}'."""
    assert tokens[i] == "{"
    i += 1
    out = []
    while i < len(tokens):
        if tokens[i] == "}":
            return out, i + 1
        if tokens[i] == ",":
            i += 1
            continue
        try:
            val, i = parse_value(tokens, i)
        except Exception:
            i += 1
            continue
        out.append(val)
    return out, i


def pep_blocks(dsl):
    """Return the text of Device(PEP0) and every Scope(\\_SB.PEP0) block."""
    lines = dsl.splitlines()
    starts = [i for i, ln in enumerate(lines)
              if re.match(r'\s*(Device \(PEP0\)|Scope \(\\_SB\.PEP0\))', ln)]
    blocks = []
    for s in starts:
        depth = 0
        started = False
        end = s
        for j in range(s, len(lines)):
            depth += lines[j].count("{") - lines[j].count("}")
            if lines[j].count("{"):
                started = True
            if started and depth <= 0:
                end = j
                break
        blocks.append((s + 1, end + 1, "\n".join(lines[s:end + 1])))
    return blocks


def walk(node, out, path):
    """Collect keyed resources: (keyword, payload)."""
    if isinstance(node, list):
        if node and isinstance(node[0], str):
            head = node[0]
            if head in ("CLOCK", "BUSARB", "NPARESOURCE", "PARESOURCE", "FOOTSWITCH",
                        "GPIO", "PMICGPIO", "LDO", "SMPS", "LVS", "REGULATOR",
                        "DIVCLK", "RAIL", "RESOURCE", "RESOURCESET", "BANDWIDTH",
                        "CORNER", "VOLTAGE", "INTERCONNECT"):
                out.append((head, node[1:], path))
        for x in node:
            walk(x, out, path)
    elif isinstance(node, dict):
        pass


def main():
    dsl = open(sys.argv[1], encoding="utf-8", errors="replace").read()
    prefix = sys.argv[2] if len(sys.argv) > 2 else "pep0"
    blocks = pep_blocks(dsl)
    print("PEP0 blocks: %d  (lines %s ... %s)"
          % (len(blocks), blocks[0][0] if blocks else "-", blocks[-1][1] if blocks else "-"))

    resources = []
    packages = []
    for s, e, text in blocks:
        toks = tokenize(text)
        # find every `Name (ID, Package ...)`
        i = 0
        while i < len(toks):
            if toks[i] == "Name" and i + 3 < len(toks) and toks[i + 1] == "(":
                ident = toks[i + 2]
                j = i + 3
                while j < len(toks) and toks[j] != ",":
                    j += 1
                if j + 1 < len(toks):
                    try:
                        val, nxt = parse_value(toks, j + 1)
                    except Exception:
                        i += 1
                        continue
                    if isinstance(val, list):
                        packages.append({"name": ident, "line": s, "tree": val})
                        walk(val, resources, ident)
                    i = nxt
                    continue
            i += 1

    print("packages parsed: %d   resource entries: %d" % (len(packages), len(resources)))

    kinds = {}
    for k, _, _ in resources:
        kinds[k] = kinds.get(k, 0) + 1
    print("resource kinds:", dict(sorted(kinds.items(), key=lambda x: -x[1])))

    json.dump(packages, open(prefix + "_packages.json", "w", encoding="utf-8"),
              indent=1, ensure_ascii=False)

    names = []
    for k, payload, path in resources:
        flat = []

        def fl(x):
            if isinstance(x, list):
                for y in x:
                    fl(y)
            elif isinstance(x, str):
                flat.append(x)

        fl(payload)
        for x in flat:
            if k == "CLOCK" and "clk" in x:
                names.append((k, x, path))
                break
            if k == "BUSARB" and x.startswith("ICBID"):
                names.append((k, x, path))
                break
            if k == "FOOTSWITCH" and "gdsc" in x:
                names.append((k, x, path))
                break
            if k in ("NPARESOURCE", "PARESOURCE") and x.startswith("/arc"):
                names.append((k, x, path))
                break
    with open(prefix + "_resources.txt", "w", encoding="utf-8") as f:
        for k, n, p in sorted(set(names), key=lambda x: (x[0], x[1])):
            f.write("%-14s %-42s %s\n" % (k, n, p))
    print("wrote %s_packages.json / %s_resources.txt (%d unique names)"
          % (prefix, prefix, len(set(n for _, n, _ in names))))


if __name__ == "__main__":
    main()
