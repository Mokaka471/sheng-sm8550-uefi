import re, sys, collections

path = '02_ACPI表与设备树/dump.dts'
lines = open(path, encoding='utf-8', errors='replace').read().split('\n')

node_re = re.compile(r'^\s*([A-Za-z0-9_,\.\-]+(?:@[0-9A-Fa-f]+)?)\s*\{')
ph = '0x79'

# pins from tlmm-vm-gpio-list
pins = {0x56: 86, 0x57: 87, 0x85: 133, 0x89: 137, 0x2c: 44, 0x2d: 45, 0x2e: 46,
        0x2f: 47, 0x18: 24, 0x19: 25, 0x5b: 91, 0x38: 56, 0x39: 57, 0x3a: 58,
        0x3b: 59, 0x0d: 13, 0x30: 48}

cur_node = '?'
found = collections.defaultdict(list)

for i, ln in enumerate(lines):
    m = node_re.match(ln)
    if m:
        cur_node = m.group(1)
    for hexpin, num in pins.items():
        pat = r'<\s*%s\s+0x%02x\b' % (ph, hexpin)
        if re.search(pat, ln):
            prop = ln.strip().split('=')[0].strip()
            found[num].append((i + 1, cur_node, prop, ln.strip()[:110]))

for num in sorted(found):
    print('\nGPIO %d  (%d refs)' % (num, len(found[num])))
    seen = set()
    for line_no, node, prop, text in found[num]:
        key = (node, prop)
        if key in seen:
            continue
        seen.add(key)
        print('   L%-6d %-34s %s' % (line_no, node, text))

missing = [n for n in sorted(pins.values()) if n not in found]
print('\n未在 DTS 中被引用的: ', missing)
