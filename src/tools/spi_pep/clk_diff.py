"""Compare GCC clock/GDSC register offsets between two Qualcomm SoC clock drivers.

Answers the question that decides whether a PEP (or any SoC-specific binary
clock table) built for SoC A can be reused on SoC B:

    "for clocks that share a *name*, does the register offset also match?"

Usage:
    python clk_diff.py <gcc-socA.c> <gcc-socB.c> [--list-diff]

Data sources: drivers/clk/qcom/gcc-*.c from the Linux tree (fetched via the
GitHub blob API in this project; see acpi_x13s/gcc-*.c).
"""
import collections
import re
import sys


def parse_branches(path):
    """name -> (enable_reg, enable_mask) for clk_branch-style entries."""
    src = open(path, encoding="utf-8", errors="replace").read()
    out = {}
    for block in re.split(r"\nstatic (?:const )?struct ", src):
        m = re.search(r'\.name\s*=\s*"([a-z0-9_]+)"', block)
        er = re.search(r"\.enable_reg\s*=\s*(0x[0-9a-fA-F]+)", block)
        if not (m and er):
            continue
        em = re.search(r"\.enable_mask\s*=\s*(?:BIT\((\d+)\)|(0x[0-9a-fA-F]+))", block)
        mask = None
        if em:
            mask = (1 << int(em.group(1))) if em.group(1) else int(em.group(2), 16)
        out[m.group(1)] = (int(er.group(1), 16), mask)
    return out


def parse_gdsc(path):
    """name -> (reg, en_bit, en_rest_wait_val, en_few_wait_val)."""
    src = open(path, encoding="utf-8", errors="replace").read()
    out = {}
    for m in re.finditer(r"static struct gdsc ([a-z0-9_]+) = \{(.*?)\n\};", src, re.S):
        body = m.group(2)
        nm = re.search(r'\.name\s*=\s*"([a-z0-9_]+)"', body)
        rg = re.search(r"\.reg\s*=\s*(0x[0-9a-fA-F]+)", body)
        bit = re.search(r"\.en_bit\s*=\s*(\d+)", body)
        rw = re.search(r"\.en_rest_wait_val\s*=\s*(0x[0-9a-fA-F]+)", body)
        fw = re.search(r"\.en_few_wait_val\s*=\s*(0x[0-9a-fA-F]+)", body)
        out[nm.group(1) if nm else m.group(1)] = (
            int(rg.group(1), 16) if rg else None,
            int(bit.group(1)) if bit else None,
            rw.group(1) if rw else None,
            fw.group(1) if fw else None,
        )
    return out


def main():
    a_path, b_path = sys.argv[1], sys.argv[2]
    verbose = "--list-diff" in sys.argv
    a, b = parse_branches(a_path), parse_branches(b_path)
    common = set(a) & set(b)
    same = [n for n in common if a[n] == b[n]]
    diff = sorted(n for n in common if a[n] != b[n])

    print("A = %s  branches=%d" % (a_path, len(a)))
    print("B = %s  branches=%d" % (b_path, len(b)))
    print("同名 %d，偏移+位号一致 %d (%.0f%%)"
          % (len(common), len(same), 100.0 * len(same) / max(1, len(common))))

    pref = collections.defaultdict(lambda: [0, 0])
    for n in common:
        k = "_".join(n.split("_")[:2])
        pref[k][1] += 1
        if a[n] == b[n]:
            pref[k][0] += 1
    print("\n按子系统（一致/同名，仅列 >=3）：")
    for k, (s, t) in sorted(pref.items(), key=lambda x: -x[1][1]):
        if t >= 3:
            print("  %-16s %2d/%2d" % (k, s, t))

    if verbose:
        print("\n不一致明细：")
        for n in diff:
            ra, ma = a[n]
            rb, mb = b[n]
            print("  %-36s A reg=0x%05x mask=%-6s | B reg=0x%05x mask=%s"
                  % (n, ra, hex(ma) if ma else "-", rb, hex(mb) if mb else "-"))

    ga, gb = parse_gdsc(a_path), parse_gdsc(b_path)
    gc = set(ga) & set(gb)
    print("\nGDSC: A=%d B=%d 同名=%d 一致=%d"
          % (len(ga), len(gb), len(gc),
             len([n for n in gc if ga[n][0] == gb[n][0]])))
    print("  仅 B 有:", sorted(set(gb) - set(ga))[:16])


if __name__ == "__main__":
    main()
