#pragma once
#include <ntddk.h>
#include "hid.h"

// Novatek NT36532E memory map — from mainline nt36532e/nt36xxx_mem_map.h and
// nt36xxx.c (map220v/sm8550-mainline, sheng). Verified on this device.
#define NVT_EVENT_BUF_ADDR          0x11C400
#define NVT_CHIP_ID_ADDR            0x1FB104    // chip_ver_trim_addr
#define NVT_SWRST_SIF_ADDR          0x1FB43E
#define NVT_FW_INFO_ADDR            0x11C478    // EVENT_BUF_ADDR | 0x78

// Touch frame: page 0x117700, first payload byte at offset 0x40
#define NVT_POINT_PAGE_ADDR         0x117700
#define NVT_POINT_DATA_ADDR         0x117740

#define NVT_POINT_DATA_LEN          760         // payload bytes per frame
#define NVT_POINT_SLOT_SIZE         0x4C        // 76 bytes per finger slot
#define NVT_SUPER_RESOLUTION_N      10          // X/Y reported in 1/10 px

#define NVT_MAX_XFER                1024        // stack buffers in Read/WriteBytes

NTSTATUS NovatekInit(
    _In_ PVOID GeniBase,
    _Out_writes_bytes_(6) PUCHAR ChipId,
    _Out_writes_bytes_(24) PUCHAR FwInfo
);

NTSTATUS NovatekSetPage(
    _In_ PVOID GeniBase,
    _In_ ULONG Address
);

NTSTATUS NovatekReadBytes(
    _In_ PVOID GeniBase,
    _In_ ULONG Address,
    _Out_writes_bytes_(Bytes) PUCHAR Out,
    _In_ ULONG Bytes
);

NTSTATUS NovatekWriteBytes(
    _In_ PVOID GeniBase,
    _In_ ULONG Address,
    _In_reads_bytes_(Bytes) const UCHAR *Data,
    _In_ ULONG Bytes
);

NTSTATUS NovatekReadTouchPoints(
    _In_ PVOID GeniBase,
    _Inout_updates_bytes_(1024) PUCHAR TxBuffer,
    _Inout_updates_bytes_(1024) PUCHAR PointData,
    _Out_ PHID_TOUCH_REPORT Report,
    _Out_ PULONG ActiveFingerCount
);
