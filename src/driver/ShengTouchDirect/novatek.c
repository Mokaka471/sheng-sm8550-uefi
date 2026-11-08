#include "novatek.h"
#include "geni_spi.h"

// ============================================================================
// Novatek SPI framing (identical to mainline drivers/input/touchscreen/
// nt36532e/nt36xxx.c CTP_SPI_READ / CTP_SPI_WRITE):
//   read : tx = [addr&0x7F, 0x00 * n]   (n+1 bytes)
//          rx = n+2 bytes, payload starts at rx[2], length n
//   write: tx = [(addr&0x7F)|0x80, data * n]  (n+1 bytes)
// ============================================================================

NTSTATUS
NovatekSetPage(
    _In_ PVOID GeniBase,
    _In_ ULONG Address
)
{
    UCHAR cmd[3];
    cmd[0] = 0xFF;                              // set index/page command
    cmd[1] = (UCHAR)((Address >> 15) & 0xFF);
    cmd[2] = (UCHAR)((Address >> 7) & 0xFF);

    return GeniSpiTransfer(GeniBase, cmd, 3, NULL, 0);
}

NTSTATUS
NovatekWriteBytes(
    _In_ PVOID GeniBase,
    _In_ ULONG Address,
    _In_reads_bytes_(Bytes) const UCHAR *Data,
    _In_ ULONG Bytes
)
{
    UCHAR tx[NVT_MAX_XFER];
    NTSTATUS status;

    if (Bytes == 0 || Bytes > (sizeof(tx) - 1)) {
        return STATUS_INVALID_PARAMETER;
    }

    status = NovatekSetPage(GeniBase, Address);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    tx[0] = (UCHAR)((Address & 0x7F) | 0x80);   // MSB = 1 -> write
    RtlCopyMemory(tx + 1, Data, Bytes);

    return GeniSpiTransfer(GeniBase, tx, Bytes + 1, NULL, 0);
}

NTSTATUS
NovatekReadBytes(
    _In_ PVOID GeniBase,
    _In_ ULONG Address,
    _Out_writes_bytes_(Bytes) PUCHAR Out,
    _In_ ULONG Bytes
)
{
    UCHAR tx[NVT_MAX_XFER];
    UCHAR rx[NVT_MAX_XFER];
    NTSTATUS status;

    if (Bytes == 0 || Bytes > (sizeof(tx) - 2)) {
        return STATUS_INVALID_PARAMETER;
    }

    RtlZeroMemory(tx, sizeof(tx));
    RtlZeroMemory(rx, sizeof(rx));

    status = NovatekSetPage(GeniBase, Address);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    tx[0] = (UCHAR)(Address & 0x7F);            // MSB = 0 -> read

    // tx = Bytes+1 bytes, rx = Bytes+2 bytes, payload sits at rx[2..]
    status = GeniSpiTransfer(GeniBase, tx, Bytes + 1, rx, Bytes + 2);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    RtlCopyMemory(Out, rx + 2, Bytes);
    return STATUS_SUCCESS;
}

// ============================================================================
// Chip ID (ROM bootloader answers this even before firmware is downloaded)
//   page 0x1FB104, 6 id bytes at offset 0x04, expected 0E 00 04 32 65 03
// ============================================================================
NTSTATUS
NovatekInit(
    _In_ PVOID GeniBase,
    _Out_writes_bytes_(6) PUCHAR ChipId,
    _Out_writes_bytes_(24) PUCHAR FwInfo
)
{
    NTSTATUS status = STATUS_UNSUCCESSFUL;
    UCHAR    zero[6] = { 0 };
    ULONG    retry;

    RtlZeroMemory(ChipId, 6);
    RtlZeroMemory(FwInfo, 24);

    for (retry = 0; retry < 5; retry++) {

        // 1. Software bootloader reset over SPI (no GPIO needed)
        status = NovatekSetPage(GeniBase, 0x1FB43E);    // SWRST_SIF
        KeStallExecutionProcessor(5000);

        // 2. Clear the trim buffer, then read it (mainline does exactly this)
        NovatekWriteBytes(GeniBase, NVT_CHIP_ID_ADDR, zero, 6);
        status = NovatekReadBytes(GeniBase, NVT_CHIP_ID_ADDR, ChipId, 6);

        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
            "[ShengTouch] ChipID try %u st=0x%08X: %02X %02X %02X %02X %02X %02X\n",
            retry + 1, status, ChipId[0], ChipId[1], ChipId[2],
            ChipId[3], ChipId[4], ChipId[5]));

        if (NT_SUCCESS(status) && ChipId[3] == 0x32 && ChipId[4] == 0x65) {
            break;
        }
        KeStallExecutionProcessor(15000);
    }

    // 3. FW info block (only meaningful once firmware is running)
    NovatekReadBytes(GeniBase, NVT_FW_INFO_ADDR, FwInfo, 14);

    return status;
}

// ============================================================================
// Touch report
//   page 0x117700, first payload byte at offset 0x40, 760 bytes per frame
//   finger slot stride 0x4C, X/Y are reported in 1/10 pixel (super resolution)
// ============================================================================
NTSTATUS
NovatekReadTouchPoints(
    _In_ PVOID GeniBase,
    _Inout_updates_bytes_(1024) PUCHAR TxBuffer,
    _Inout_updates_bytes_(1024) PUCHAR PointData,
    _Out_ PHID_TOUCH_REPORT Report,
    _Out_ PULONG ActiveFingerCount
)
{
    NTSTATUS status;
    ULONG    readLen = NVT_POINT_DATA_LEN + 1;  // 761, mainline passes len+1
    PUCHAR   pkt;
    ULONG    fingerCnt = 0;
    ULONG    i;

    *ActiveFingerCount = 0;
    RtlZeroMemory(Report, sizeof(HID_TOUCH_REPORT));
    Report->ReportId = 0x01;

    RtlZeroMemory(TxBuffer, 1024);
    RtlZeroMemory(PointData, 1024);

    // Page for the touch frame, data starts at 0x117740
    status = NovatekSetPage(GeniBase, NVT_POINT_PAGE_ADDR);
    if (!NT_SUCCESS(status)) {
        return STATUS_IO_TIMEOUT;
    }

    TxBuffer[0] = (UCHAR)(NVT_POINT_DATA_ADDR & 0x7F);  // 0x40

    status = GeniSpiTransfer(GeniBase, TxBuffer, readLen, PointData, readLen + 1);
    if (!NT_SUCCESS(status)) {
        NovatekSetPage(GeniBase, NVT_EVENT_BUF_ADDR);
        return status;
    }

    // payload = rx[2..], so pkt[0] is the byte at 0x117740
    pkt = PointData + 2;

    for (i = 0; i < TOUCH_MAX_CONTACTS; i++) {
        ULONG base = NVT_POINT_SLOT_SIZE * i;
        UCHAR state = pkt[base] & 0x07;

        Report->Contacts[i].ContactId = (UCHAR)i;

        if (state != 0) {
            ULONG x = ((ULONG)pkt[base + 9] << 8) | pkt[base + 8];
            ULONG y = ((ULONG)pkt[base + 11] << 8) | pkt[base + 10];
            ULONG p = ((ULONG)pkt[base + 61] << 8) | pkt[base + 60];

            x /= NVT_SUPER_RESOLUTION_N;
            y /= NVT_SUPER_RESOLUTION_N;

            if (x > TOUCH_MAX_X || y > TOUCH_MAX_Y) {
                continue;
            }
            if (p == 0) {
                p = 1;
            }
            if (p > TOUCH_MAX_PRESSURE) {
                p = TOUCH_MAX_PRESSURE;
            }

            Report->Contacts[i].Status   = 0x03;    // Tip Switch | In Range
            Report->Contacts[i].X        = (USHORT)x;
            Report->Contacts[i].Y        = (USHORT)y;
            Report->Contacts[i].Pressure = (USHORT)p;
            fingerCnt++;
        } else {
            Report->Contacts[i].Status   = 0x00;
            Report->Contacts[i].X        = 0;
            Report->Contacts[i].Y        = 0;
            Report->Contacts[i].Pressure = 0;
        }
    }

    Report->ContactCount = (UCHAR)fingerCnt;
    *ActiveFingerCount   = fingerCnt;

    return STATUS_SUCCESS;
}
