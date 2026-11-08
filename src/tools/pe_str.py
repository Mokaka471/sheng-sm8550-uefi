import re, sys

p = sys.argv[1]
d = open(p, 'rb').read()
print('size', len(d))
txt = [x.decode('latin1') for x in re.findall(rb'[\x20-\x7e]{5,}', d)]
for k in ['WdfDriverCreate', 'SpbTarget', 'SpbCx', 'WdfIoTarget', 'MmMapIoSpace',
          'IoConnectInterrupt', 'WdfInterrupt', 'WdfDeviceCreate', 'PoFxRegister',
          'GpioClx', 'WdfFdoInitWdmGetPhysicalDevice', 'ACPI', 'NTMP']:
    print(k, sum(1 for t in txt if k in t))
print('--- interesting ---')
seen = set()
for t in txt:
    if re.search(r'(?i)xpu|iommu|smmu|0x0f0|0x0f1|0xa90|qup|geni|spb|scm|hyp|tlmm', t):
        if t in seen:
            continue
        seen.add(t)
        print(t[:140])
