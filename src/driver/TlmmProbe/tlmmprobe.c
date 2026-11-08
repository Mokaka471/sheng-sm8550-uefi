/*++

TouchProbe (project/binary name kept as TlmmProbe to reuse the installed
service) - minimal legacy, non-PnP kernel driver.

TLMM is settled and is NOT touched here:
  UEFI direct read  -> silent reset
  UEFI SCM_IO (TZ)  -> refused (0x80000001 / 0x00000001)
  Windows read      -> WHEA_UNCORRECTABLE_ERROR (0x124)
The whole 16 MB window is trapped for this VM, so nobody on the OS side can
mux GPIO44..47. The only remaining hope is to let Linux mux them and have the
state survive a warm reset into Windows; the SPI chip-ID read below is what
tells us whether that worked.

This build is instrumented with a STEP COUNTER instead of writing results
after the fact, because the previous build bugchecked (0x124) before writing
anything and we could not tell which access did it.

Diag_Step is written and flushed BEFORE each risky operation, so after a
bugcheck the highest value present is exactly the operation that killed the
machine:

   1  about to map GCC           (0x00152000)
   2  about to READ GCC CBCR     (0x00152008)
   3  about to WRITE GCC CBCR
   4  about to map SE4           (0x00A90000)
   5  about to READ SE4 status   (FW_REV / IF_DISABLE / STATUS)
   6  about to run GeniSpiInit
   7  about to run loopback test
   8  about to do the Novatek chip-ID transfer
   9  finished

  * dies at 2 or 3  -> the fault is on GCC, not QUP
  * dies at 5       -> QUP registers are not reachable from Windows
  * dies at 7 or 8  -> the GENI transfer itself faults

Results (service key):
  Diag_Step       see table above
  Diag_GccBefore / Diag_GccAfter   QUPv3 WRAP1 S4 CBCR around the enable
  Diag_Map        1 = SE4 mapped
  Diag_FwRev      expected 0x102
  Diag_Loopback   0 = SE + FIFO + command logic OK (needs no pins)
  Diag_ChipStatus last SPI transfer status (0 = OK)
  Diag_ChipLo     0x3265000E means the chip answered => pins ARE muxed
  Diag_Flags      bit0 loopback OK, bit1 chip ID OK, bit2 done

--*/

#include <ntddk.h>
#include "geni_spi.h"

#define TLP_GCC_PA          0x00152000
#define TLP_GCC_S4_CBCR     0x08
#define TLP_GCC_S4_BITS     ((1UL << 26) | (1UL << 21) | (1UL << 20) | \
                             (1UL << 19) | (1UL << 18))

#define TLP_SE4_PA          0x00A90000
#define TLP_SE4_SIZE        0x00004000

#define TLP_CHIP_ID_ADDR    0x1FB104

#define TLP_FLAG_LOOPBACK   0x1
#define TLP_FLAG_CHIPID     0x2
#define TLP_FLAG_DONE       0x4

static VOID
TlpRegSet(
    _In_ PCUNICODE_STRING KeyPath,
    _In_ PCWSTR Name,
    _In_ ULONG Value
    )
{
    UNICODE_STRING      valueName;
    OBJECT_ATTRIBUTES   oa;
    HANDLE              key = NULL;
    NTSTATUS            st;

    InitializeObjectAttributes(&oa, (PUNICODE_STRING)KeyPath,
        OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    st = ZwOpenKey(&key, KEY_SET_VALUE, &oa);
    if (!NT_SUCCESS(st)) {
        return;
    }

    RtlInitUnicodeString(&valueName, Name);
    st = ZwSetValueKey(key, &valueName, 0, REG_DWORD, &Value, sizeof(Value));
    if (NT_SUCCESS(st)) {
        ZwFlushKey(key);
    }
    ZwClose(key);
}

static ULONG
TlpRegGet(
    _In_ PCUNICODE_STRING KeyPath,
    _In_ PCWSTR Name,
    _In_ ULONG Default
    )
{
    UNICODE_STRING      valueName;
    OBJECT_ATTRIBUTES   oa;
    HANDLE              key = NULL;
    NTSTATUS            st;
    ULONG               out = Default;
    ULONG               len = 0;
    UCHAR               buf[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 16];
    PKEY_VALUE_PARTIAL_INFORMATION info;

    InitializeObjectAttributes(&oa, (PUNICODE_STRING)KeyPath,
        OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    st = ZwOpenKey(&key, KEY_QUERY_VALUE, &oa);
    if (!NT_SUCCESS(st)) {
        return Default;
    }

    RtlInitUnicodeString(&valueName, Name);
    st = ZwQueryValueKey(key, &valueName, KeyValuePartialInformation,
                         buf, sizeof(buf), &len);
    if (NT_SUCCESS(st)) {
        info = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
        if ((info->Type == REG_DWORD) && (info->DataLength >= sizeof(ULONG))) {
            out = *(PULONG)info->Data;
        }
    }

    ZwClose(key);
    return out;
}

/* ---- Novatek SPI framing, same as mainline nt36532e/nt36xxx.c ---- */

static NTSTATUS
TlpNvtSetPage(
    _In_ PVOID Base,
    _In_ ULONG Address
    )
{
    UCHAR cmd[3];

    cmd[0] = 0xFF;
    cmd[1] = (UCHAR)((Address >> 15) & 0xFF);
    cmd[2] = (UCHAR)((Address >> 7) & 0xFF);

    return GeniSpiTransfer(Base, cmd, 3, NULL, 0);
}

static NTSTATUS
TlpNvtRead(
    _In_ PVOID Base,
    _In_ ULONG Address,
    _Out_writes_bytes_(Bytes) PUCHAR Out,
    _In_ ULONG Bytes
    )
{
    UCHAR    tx[64];
    UCHAR    rx[64];
    NTSTATUS st;

    if ((Bytes == 0) || (Bytes > 32)) {
        return STATUS_INVALID_PARAMETER;
    }

    RtlZeroMemory(tx, sizeof(tx));
    RtlZeroMemory(rx, sizeof(rx));

    st = TlpNvtSetPage(Base, Address);
    if (!NT_SUCCESS(st)) {
        return st;
    }

    tx[0] = (UCHAR)(Address & 0x7F);            /* MSB 0 = read */
    st = GeniSpiTransfer(Base, tx, Bytes + 1, rx, Bytes + 2);
    if (!NT_SUCCESS(st)) {
        return st;
    }

    RtlCopyMemory(Out, rx + 2, Bytes);
    return STATUS_SUCCESS;
}

static NTSTATUS
TlpNvtWrite(
    _In_ PVOID Base,
    _In_ ULONG Address,
    _In_reads_bytes_(Bytes) const UCHAR *Data,
    _In_ ULONG Bytes
    )
{
    UCHAR    tx[64];
    NTSTATUS st;

    if ((Bytes == 0) || (Bytes > 32)) {
        return STATUS_INVALID_PARAMETER;
    }

    RtlZeroMemory(tx, sizeof(tx));

    st = TlpNvtSetPage(Base, Address);
    if (!NT_SUCCESS(st)) {
        return st;
    }

    tx[0] = (UCHAR)((Address & 0x7F) | 0x80);   /* MSB 1 = write */
    RtlCopyMemory(tx + 1, Data, Bytes);

    return GeniSpiTransfer(Base, tx, Bytes + 1, NULL, 0);
}

NTSTATUS
DriverEntry(
    _In_ PDRIVER_OBJECT  DriverObject,
    _In_ PUNICODE_STRING RegistryPath
    )
{
    NTSTATUS         st;
    ULONG            state;
    ULONG            flags = 0;
    ULONG            before = 0, after = 0;
    ULONG            fwRev = 0, ifDisable = 0, seStatus = 0;
    ULONG            loopback = 0xFFFFFFFF;
    ULONG            chipSt = 0xFFFFFFFF;
    ULONG            chipLo = 0, chipHi = 0;
    UCHAR            id[6];
    ULONG            tryIndex;
    PHYSICAL_ADDRESS pa;
    PVOID            gcc = NULL;
    PUCHAR           se4 = NULL;

    if (DriverObject != NULL) {
        DriverObject->DriverUnload = NULL;
    }

    state = TlpRegGet(RegistryPath, L"ProbeState", 0);
    if (state == 1) {
        TlpRegSet(RegistryPath, L"Diag_Crashed", 1);
        TlpRegSet(RegistryPath, L"ProbeState", 2);
        return STATUS_SUCCESS;
    }
    if (state == 2) {
        return STATUS_SUCCESS;
    }

    TlpRegSet(RegistryPath, L"ProbeState", 1);
    RtlZeroMemory(id, sizeof(id));

    /* ---- step 1: GCC ---- */
    TlpRegSet(RegistryPath, L"Diag_Step", 1);
    pa.QuadPart = TLP_GCC_PA;
    gcc = MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    if (gcc == NULL) {
        TlpRegSet(RegistryPath, L"Diag_GccBefore", 0xFFFFFFFF);
    } else {
        TlpRegSet(RegistryPath, L"Diag_Step", 2);
        before = READ_REGISTER_ULONG((PULONG)((PUCHAR)gcc + TLP_GCC_S4_CBCR));
        TlpRegSet(RegistryPath, L"Diag_GccBefore", before);

        TlpRegSet(RegistryPath, L"Diag_Step", 3);
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)gcc + TLP_GCC_S4_CBCR),
                             before | TLP_GCC_S4_BITS);
        after = READ_REGISTER_ULONG((PULONG)((PUCHAR)gcc + TLP_GCC_S4_CBCR));
        TlpRegSet(RegistryPath, L"Diag_GccAfter", after);
    }

    /* ---- step 4: SE4 ---- */
    TlpRegSet(RegistryPath, L"Diag_Step", 4);
    pa.QuadPart = TLP_SE4_PA;
    se4 = (PUCHAR)MmMapIoSpaceEx(pa, TLP_SE4_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
    if (se4 == NULL) {
        TlpRegSet(RegistryPath, L"Diag_Map", 0xFFFFFFFF);
        goto done;
    }
    TlpRegSet(RegistryPath, L"Diag_Map", 1);

    /* ---- step 5: SE4 status registers ---- */
    TlpRegSet(RegistryPath, L"Diag_Step", 5);
    fwRev     = READ_REGISTER_ULONG((PULONG)(se4 + GENI_FW_REVISION_RO));
    TlpRegSet(RegistryPath, L"Diag_FwRev", fwRev);
    ifDisable = READ_REGISTER_ULONG((PULONG)(se4 + GENI_IF_DISABLE_RO));
    TlpRegSet(RegistryPath, L"Diag_IfDisable", ifDisable);
    seStatus  = READ_REGISTER_ULONG((PULONG)(se4 + SE_GENI_STATUS));
    TlpRegSet(RegistryPath, L"Diag_SeStatus", seStatus);

    /* ---- step 6: SE init ---- */
    TlpRegSet(RegistryPath, L"Diag_Step", 6);
    GeniSpiInit(se4, NULL, NULL);

    /* ---- step 7: internal loopback (no pins needed) ---- */
    TlpRegSet(RegistryPath, L"Diag_Step", 7);
    st = GeniSpiLoopbackTest(se4);
    loopback = (ULONG)st;
    TlpRegSet(RegistryPath, L"Diag_Loopback", loopback);
    if (NT_SUCCESS(st)) {
        flags |= TLP_FLAG_LOOPBACK;
    }

    /* ---- step 8: Novatek chip ID over the real bus ---- */
    TlpRegSet(RegistryPath, L"Diag_Step", 8);
    TlpNvtSetPage(se4, 0x1FB43E);               /* SWRST_SIF, no GPIO needed */
    KeStallExecutionProcessor(5000);

    for (tryIndex = 0; tryIndex < 3; tryIndex++) {
        UCHAR zero[6] = { 0 };

        TlpNvtWrite(se4, TLP_CHIP_ID_ADDR, zero, 6);
        st = TlpNvtRead(se4, TLP_CHIP_ID_ADDR, id, 6);
        chipSt = (ULONG)st;

        if (NT_SUCCESS(st) && (id[3] == 0x32) && (id[4] == 0x65)) {
            flags |= TLP_FLAG_CHIPID;
            break;
        }
        KeStallExecutionProcessor(20000);
    }

    chipLo = (ULONG)id[0] | ((ULONG)id[1] << 8) |
             ((ULONG)id[2] << 16) | ((ULONG)id[3] << 24);
    chipHi = (ULONG)id[4] | ((ULONG)id[5] << 8);

    TlpRegSet(RegistryPath, L"Diag_ChipStatus", chipSt);
    TlpRegSet(RegistryPath, L"Diag_ChipLo", chipLo);
    TlpRegSet(RegistryPath, L"Diag_ChipHi", chipHi);

done:
    TlpRegSet(RegistryPath, L"Diag_Step", 9);

    if (se4 != NULL) {
        MmUnmapIoSpace(se4, TLP_SE4_SIZE);
    }
    if (gcc != NULL) {
        MmUnmapIoSpace(gcc, 0x1000);
    }

    flags |= TLP_FLAG_DONE;
    TlpRegSet(RegistryPath, L"Diag_Flags", flags);
    TlpRegSet(RegistryPath, L"ProbeState", 2);

    return STATUS_SUCCESS;
}
