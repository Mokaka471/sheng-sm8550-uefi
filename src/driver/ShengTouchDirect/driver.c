#include "driver.h"

NTSTATUS
ShengTouchPnpCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_reads_opt_(_Inexpressible_("varies")) PVOID Context
)
{
    PKEVENT event = (PKEVENT)Context;
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);
    KeSetEvent(event, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

VOID
ShengTouchCancelRoutine(
    _Inout_ PDEVICE_OBJECT DeviceObject,
    _Inout_ _IRQL_uses_cancel_ PIRP Irp
)
{
    PHID_DEVICE_EXTENSION hidExt = (PHID_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    PDEVICE_EXTENSION devExt = (PDEVICE_EXTENSION)hidExt->MiniDeviceExtension;
    KIRQL oldIrql;

    IoReleaseCancelSpinLock(Irp->CancelIrql);

    KeAcquireSpinLock(&devExt->Lock, &oldIrql);
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    InitializeListHead(&Irp->Tail.Overlay.ListEntry);
    KeReleaseSpinLock(&devExt->Lock, oldIrql);

    Irp->IoStatus.Information = 0;
    Irp->IoStatus.Status = STATUS_CANCELLED;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

VOID
ShengTouchWorkerThread(
    _In_ PVOID Context
)
{
    PDEVICE_EXTENSION devExt = (PDEVICE_EXTENSION)Context;
    LARGE_INTEGER interval;
    // 10ms polling interval (100 Hz), relative negative time in 100ns units
    interval.QuadPart = -100000LL;

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
        "[ShengTouch] Worker thread started safely at PASSIVE_LEVEL\n"));

    while (devExt->DeviceStarted) {
        // Sleep for 10ms or wake immediately if StopEvent signaled
        NTSTATUS waitStatus = KeWaitForSingleObject(
            &devExt->StopEvent,
            Executive,
            KernelMode,
            FALSE,
            &interval
        );

        if (waitStatus == STATUS_SUCCESS) {
            // Stop requested by PnP
            break;
        }

        // Perform one touch poll cycle safely at PASSIVE_LEVEL
        ShengTouchDoPollCycle(devExt);
    }

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
        "[ShengTouch] Worker thread exiting gracefully\n"));

    PsTerminateSystemThread(STATUS_SUCCESS);
}

VOID
ShengTouchDoPollCycle(
    _In_ PDEVICE_EXTENSION devExt
)
{
    HID_TOUCH_REPORT report;
    ULONG activeContacts = 0;
    NTSTATUS status;

    if (!devExt || !devExt->DeviceStarted || !devExt->GeniBase) {
        return;
    }

    devExt->PollCount++;

    // Read hardware touch points via direct MMIO SPI
    status = NovatekReadTouchPoints(
        devExt->GeniBase,
        devExt->TxBuffer,
        devExt->PointBuffer,
        &report,
        &activeContacts
    );

    devExt->LastSpiStatus = status;

    // Periodically update registry diagnostics (first 20 polls, then every ~1 second at 100Hz)
    if (devExt->PollCount <= 20 || (devExt->PollCount % 100) == 0) {
        ShengTouchSaveDiagnostics(devExt);
    }

    if (!NT_SUCCESS(status)) {
        // Hardware not ready or timed out - exit cleanly without completing
        return;
    }

    devExt->ScanTimeCounter += 100; // 10ms = 100 units of 100us
    report.ScanTime = (USHORT)(devExt->ScanTimeCounter & 0xFFFF);

    BOOLEAN hasFingers = (activeContacts > 0);

    // Send report if fingers present or lift-off transition
    if (hasFingers || devExt->PreviouslyHadFingers) {
        KIRQL oldIrql;
        PIRP pendingIrp = NULL;

        KeAcquireSpinLock(&devExt->Lock, &oldIrql);
        while (!IsListEmpty(&devExt->PendingIrpList)) {
            PLIST_ENTRY entry = RemoveHeadList(&devExt->PendingIrpList);
            PIRP irp = CONTAINING_RECORD(entry, IRP, Tail.Overlay.ListEntry);
            InitializeListHead(&irp->Tail.Overlay.ListEntry);

            // Attempt to disarm the cancel routine
            if (IoSetCancelRoutine(irp, NULL) == NULL) {
                // Cancel routine has run or is about to run, skip this IRP
                continue;
            }

            pendingIrp = irp;
            break;
        }
        KeReleaseSpinLock(&devExt->Lock, oldIrql);

        if (pendingIrp != NULL) {
            PIO_STACK_LOCATION irpSp = IoGetCurrentIrpStackLocation(pendingIrp);
            ULONG bufLen = irpSp->Parameters.DeviceIoControl.OutputBufferLength;

            if (bufLen >= sizeof(HID_TOUCH_REPORT) && pendingIrp->UserBuffer != NULL) {
                RtlCopyMemory(pendingIrp->UserBuffer, &report, sizeof(HID_TOUCH_REPORT));
                pendingIrp->IoStatus.Information = sizeof(HID_TOUCH_REPORT);
                pendingIrp->IoStatus.Status = STATUS_SUCCESS;
            } else {
                pendingIrp->IoStatus.Information = 0;
                pendingIrp->IoStatus.Status = STATUS_BUFFER_TOO_SMALL;
            }

            IoCompleteRequest(pendingIrp, IO_NO_INCREMENT);
        }

        devExt->PreviouslyHadFingers = hasFingers;
    }
}

NTSTATUS
ShengTouchInternalDeviceControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp
)
{
    PIO_STACK_LOCATION irpSp = IoGetCurrentIrpStackLocation(Irp);
    PHID_DEVICE_EXTENSION hidExt = (PHID_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    PDEVICE_EXTENSION devExt = (PDEVICE_EXTENSION)hidExt->MiniDeviceExtension;
    ULONG ioctlCode = irpSp->Parameters.DeviceIoControl.IoControlCode;
    ULONG outLen = irpSp->Parameters.DeviceIoControl.OutputBufferLength;
    PVOID buffer = Irp->UserBuffer;
    NTSTATUS status = STATUS_SUCCESS;
    ULONG_PTR info = 0;

    switch (ioctlCode) {
    case IOCTL_HID_GET_DEVICE_DESCRIPTOR:
        if (outLen < sizeof(g_HidDescriptor)) {
            status = STATUS_BUFFER_TOO_SMALL;
        } else if (buffer == NULL) {
            status = STATUS_INVALID_PARAMETER;
        } else {
            RtlCopyMemory(buffer, &g_HidDescriptor, sizeof(g_HidDescriptor));
            info = sizeof(g_HidDescriptor);
            status = STATUS_SUCCESS;
        }
        break;

    case IOCTL_HID_GET_REPORT_DESCRIPTOR:
        if (outLen < sizeof(g_HidReportDescriptor)) {
            status = STATUS_BUFFER_TOO_SMALL;
        } else if (buffer == NULL) {
            status = STATUS_INVALID_PARAMETER;
        } else {
            RtlCopyMemory(buffer, g_HidReportDescriptor, sizeof(g_HidReportDescriptor));
            info = sizeof(g_HidReportDescriptor);
            status = STATUS_SUCCESS;
        }
        break;

    case IOCTL_HID_GET_DEVICE_ATTRIBUTES:
        if (outLen < sizeof(HID_DEVICE_ATTRIBUTES)) {
            status = STATUS_BUFFER_TOO_SMALL;
        } else if (buffer == NULL) {
            status = STATUS_INVALID_PARAMETER;
        } else {
            PHID_DEVICE_ATTRIBUTES attr = (PHID_DEVICE_ATTRIBUTES)buffer;
            attr->Size = sizeof(HID_DEVICE_ATTRIBUTES);
            attr->VendorID = 0x0603;   // Novatek VID
            attr->ProductID = 0x3652;  // NT36523 PID
            attr->VersionNumber = 0x0100;
            info = sizeof(HID_DEVICE_ATTRIBUTES);
            status = STATUS_SUCCESS;
        }
        break;

    case IOCTL_HID_GET_FEATURE:
    {
        PHID_XFER_PACKET packet = (PHID_XFER_PACKET)Irp->UserBuffer;
        if (packet == NULL || packet->reportBuffer == NULL || packet->reportBufferLen == 0) {
            status = STATUS_INVALID_PARAMETER;
        } else if (packet->reportId == 0x02 || packet->reportId == 0x00) {
            if (packet->reportBufferLen >= 2) {
                packet->reportBuffer[0] = 0x02;
                packet->reportBuffer[1] = TOUCH_MAX_CONTACTS;
                info = 2;
            } else {
                packet->reportBuffer[0] = TOUCH_MAX_CONTACTS;
                info = 1;
            }
            status = STATUS_SUCCESS;
        } else {
            // For any other unexpected feature report, fill with 0 and return SUCCESS
            RtlZeroMemory(packet->reportBuffer, packet->reportBufferLen);
            info = packet->reportBufferLen;
            status = STATUS_SUCCESS;
        }
        break;
    }

    case IOCTL_HID_SET_FEATURE:
    {
        PHID_XFER_PACKET packet = (PHID_XFER_PACKET)Irp->UserBuffer;
        if (packet == NULL || packet->reportBuffer == NULL) {
            status = STATUS_INVALID_PARAMETER;
        } else {
            // Windows sets latency mode or device mode, accept unconditionally
            status = STATUS_SUCCESS;
            info = packet->reportBufferLen;
        }
        break;
    }

    case IOCTL_HID_READ_REPORT:
    {
        KIRQL oldIrql;

        IoMarkIrpPending(Irp);

        KeAcquireSpinLock(&devExt->Lock, &oldIrql);

        IoSetCancelRoutine(Irp, ShengTouchCancelRoutine);
        if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL) != NULL) {
            KeReleaseSpinLock(&devExt->Lock, oldIrql);
            Irp->IoStatus.Status = STATUS_CANCELLED;
            Irp->IoStatus.Information = 0;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_CANCELLED;
        }

        InsertTailList(&devExt->PendingIrpList, &Irp->Tail.Overlay.ListEntry);
        KeReleaseSpinLock(&devExt->Lock, oldIrql);

        return STATUS_PENDING;
    }

    case IOCTL_HID_GET_STRING:
    {
        ULONG stringId = (ULONG)(ULONG_PTR)irpSp->Parameters.DeviceIoControl.Type3InputBuffer;
        PCWSTR strToReturn = NULL;
        switch (stringId) {
        case HID_STRING_ID_IMANUFACTURER:
            strToReturn = L"Novatek";
            break;
        case HID_STRING_ID_IPRODUCT:
            strToReturn = L"Novatek NT36523 Touchscreen (Pad 6S Pro)";
            break;
        case HID_STRING_ID_ISERIALNUMBER:
            strToReturn = L"00000001";
            break;
        default:
            strToReturn = L"";
            break;
        }
        ULONG strBytes = (ULONG)(wcslen(strToReturn) + 1) * sizeof(WCHAR);
        if (outLen < strBytes) {
            status = STATUS_BUFFER_TOO_SMALL;
        } else if (buffer == NULL) {
            status = STATUS_INVALID_PARAMETER;
        } else {
            RtlCopyMemory(buffer, strToReturn, strBytes);
            info = strBytes;
            status = STATUS_SUCCESS;
        }
        break;
    }

    case IOCTL_HID_GET_INPUT_REPORT:
    {
        PHID_XFER_PACKET packet = (PHID_XFER_PACKET)Irp->UserBuffer;
        if (packet == NULL || packet->reportBuffer == NULL) {
            status = STATUS_INVALID_PARAMETER;
        } else {
            HID_TOUCH_REPORT emptyReport;
            RtlZeroMemory(&emptyReport, sizeof(emptyReport));
            emptyReport.ReportId = 0x01;
            emptyReport.ScanTime = (USHORT)(devExt->ScanTimeCounter & 0xFFFF);
            ULONG copyLen = (packet->reportBufferLen < sizeof(emptyReport)) ? packet->reportBufferLen : sizeof(emptyReport);
            RtlCopyMemory(packet->reportBuffer, &emptyReport, copyLen);
            info = copyLen;
            status = STATUS_SUCCESS;
        }
        break;
    }

    case IOCTL_HID_SET_OUTPUT_REPORT:
    case IOCTL_HID_WRITE_REPORT:
        status = STATUS_SUCCESS;
        info = 0;
        break;

    case IOCTL_HID_ACTIVATE_DEVICE:
    case IOCTL_HID_DEACTIVATE_DEVICE:
        status = STATUS_SUCCESS;
        info = 0;
        break;

    default:
        // Pass unhandled internal IOCTLs down to next driver
        IoSkipCurrentIrpStackLocation(Irp);
        return IoCallDriver(hidExt->NextDeviceObject, Irp);
    }

    Irp->IoStatus.Status = status;
    Irp->IoStatus.Information = info;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}

VOID
ShengTouchSaveDiagnostics(
    _In_ PDEVICE_EXTENSION devExt
)
{
    RtlWriteRegistryValue(
        RTL_REGISTRY_SERVICES,
        L"ShengTouchDirect",
        L"Diag_GeniFwRev",
        REG_DWORD,
        &devExt->GeniFwRev,
        sizeof(ULONG)
    );

    RtlWriteRegistryValue(
        RTL_REGISTRY_SERVICES,
        L"ShengTouchDirect",
        L"Diag_GccCbcr",
        REG_DWORD,
        &devExt->GccCbcr,
        sizeof(ULONG)
    );

    RtlWriteRegistryValue(
        RTL_REGISTRY_SERVICES,
        L"ShengTouchDirect",
        L"Diag_GeniOutputCtrl",
        REG_DWORD,
        &devExt->GeniOutputCtrl,
        sizeof(ULONG)
    );

    RtlWriteRegistryValue(
        RTL_REGISTRY_SERVICES,
        L"ShengTouchDirect",
        L"Diag_OrigClkSel",
        REG_DWORD,
        &devExt->OrigClkSel,
        sizeof(ULONG)
    );

    RtlWriteRegistryValue(
        RTL_REGISTRY_SERVICES,
        L"ShengTouchDirect",
        L"Diag_OrigMClkCfg",
        REG_DWORD,
        &devExt->OrigMClkCfg,
        sizeof(ULONG)
    );

    RtlWriteRegistryValue(
        RTL_REGISTRY_SERVICES,
        L"ShengTouchDirect",
        L"Diag_Gpio24Cfg",
        REG_DWORD,
        &devExt->Gpio24Cfg,
        sizeof(ULONG)
    );

    RtlWriteRegistryValue(
        RTL_REGISTRY_SERVICES,
        L"ShengTouchDirect",
        L"Diag_Gpio24InOut",
        REG_DWORD,
        &devExt->Gpio24InOut,
        sizeof(ULONG)
    );

    RtlWriteRegistryValue(
        RTL_REGISTRY_SERVICES,
        L"ShengTouchDirect",
        L"Diag_Gpio44Cfg",
        REG_DWORD,
        &devExt->Gpio44Cfg,
        sizeof(ULONG)
    );

    RtlWriteRegistryValue(
        RTL_REGISTRY_SERVICES,
        L"ShengTouchDirect",
        L"Diag_Gpio46Cfg",
        REG_DWORD,
        &devExt->Gpio46Cfg,
        sizeof(ULONG)
    );

    RtlWriteRegistryValue(
        RTL_REGISTRY_SERVICES,
        L"ShengTouchDirect",
        L"Diag_ChipId",
        REG_BINARY,
        devExt->ChipId,
        6
    );

    RtlWriteRegistryValue(
        RTL_REGISTRY_SERVICES,
        L"ShengTouchDirect",
        L"Diag_FwInfo",
        REG_BINARY,
        devExt->FwInfo,
        24
    );

    RtlWriteRegistryValue(
        RTL_REGISTRY_SERVICES,
        L"ShengTouchDirect",
        L"Diag_PollCount",
        REG_DWORD,
        &devExt->PollCount,
        sizeof(ULONG)
    );

    RtlWriteRegistryValue(
        RTL_REGISTRY_SERVICES,
        L"ShengTouchDirect",
        L"Diag_LastSpiStatus",
        REG_DWORD,
        &devExt->LastSpiStatus,
        sizeof(NTSTATUS)
    );

    WCHAR statusStr[] = L"Hardware Initialized (v1.0.0.18)";
    RtlWriteRegistryValue(
        RTL_REGISTRY_SERVICES,
        L"ShengTouchDirect",
        L"Diag_Status",
        REG_SZ,
        statusStr,
        sizeof(statusStr)
    );

    // ---- GENI transport snapshot (the whole point of v17) ----
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
        L"Diag_GeniFwRev",   REG_DWORD, &g_GeniDiag.FwRev,   sizeof(ULONG));
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
        L"Diag_GeniHwParam0", REG_DWORD, &g_GeniDiag.HwParam0, sizeof(ULONG));
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
        L"Diag_GeniHwParam1", REG_DWORD, &g_GeniDiag.HwParam1, sizeof(ULONG));
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
        L"Diag_GeniIfDisable", REG_DWORD, &g_GeniDiag.IfDisable, sizeof(ULONG));
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
        L"Diag_GeniTxDepth",  REG_DWORD, &g_GeniDiag.TxDepth,  sizeof(ULONG));
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
        L"Diag_GeniRxDepth",  REG_DWORD, &g_GeniDiag.RxDepth,  sizeof(ULONG));
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
        L"Diag_GeniFifoWidth", REG_DWORD, &g_GeniDiag.FifoWidth, sizeof(ULONG));
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
        L"Diag_GeniLastTxWc", REG_DWORD, &g_GeniDiag.TxFifoWc, sizeof(ULONG));
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
        L"Diag_GeniLastRxWc", REG_DWORD, &g_GeniDiag.RxFifoWc, sizeof(ULONG));
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
        L"Diag_GeniIrqStatus", REG_DWORD, &g_GeniDiag.IrqStatus, sizeof(ULONG));
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
        L"Diag_GeniSeStatus", REG_DWORD, &g_GeniDiag.SeStatus, sizeof(ULONG));
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
        L"Diag_GeniClkSel",   REG_DWORD, &g_GeniDiag.ClkSel,   sizeof(ULONG));
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
        L"Diag_GeniMClkCfg",  REG_DWORD, &g_GeniDiag.MClkCfg,  sizeof(ULONG));
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
        L"Diag_LoopbackStatus", REG_DWORD, &g_GeniDiag.LoopbackStatus, sizeof(ULONG));
    RtlWriteRegistryValue(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
        L"Diag_LoopbackData", REG_DWORD, &g_GeniDiag.LoopbackByte, sizeof(ULONG));
}

// =====================================================================
// TLMM (pin controller) access probe, done from Windows.
//
// Why this exists: UEFI proved that a single `MmioRead32(0x0F018000)` on this
// box hangs the SoC (no dump, watchdog reset), and TrustZone refuses the
// SCM_IO_READ service (status 0x80000001 / 0x00000001). So the only remaining
// question is whether *Windows* (a different VM context) can reach TLMM.
// Windows is already known to reach QUP (FW_REV=0x102), so this is the last
// variable.
//
// Crash guard (a bad read here bugchecks the machine):
//   ProbeState = 0/absent -> not run yet
//              = 1        -> armed; flushed to disk BEFORE the first access
//              = 2        -> finished
// A boot that finds 1 knows the previous boot died inside the probe, records
// Diag_TlmmCrashed=1 and never retries, so there is no BSOD loop.
// =====================================================================
#define TLMM_PA_BASE    0x0F000000
#define TLMM_MAP_SIZE   0x00040000      /* covers GPIO 0..63 */

#define TLMM_OFF(pin)   ((pin) * 0x1000)
#define TLMM_IO_OFF     0x04

static NTSTATUS
TchRegSetULong(
    _In_ PCWSTR Name,
    _In_ ULONG Value
    )
{
    UNICODE_STRING keyName;
    UNICODE_STRING valueName;
    OBJECT_ATTRIBUTES oa;
    HANDLE key = NULL;
    NTSTATUS st;

    RtlInitUnicodeString(&keyName,
        L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\ShengTouchDirect");
    InitializeObjectAttributes(&oa, &keyName,
        OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    st = ZwOpenKey(&key, KEY_SET_VALUE, &oa);
    if (!NT_SUCCESS(st)) {
        return st;
    }

    RtlInitUnicodeString(&valueName, Name);
    st = ZwSetValueKey(key, &valueName, 0, REG_DWORD, &Value, sizeof(Value));
    if (NT_SUCCESS(st)) {
        ZwFlushKey(key);        /* survive a hard reset */
    }
    ZwClose(key);
    return st;
}

static NTSTATUS
NTAPI
TchQueryCallback(
    _In_ PWSTR ValueName,
    _In_ ULONG ValueType,
    _In_ PVOID ValueData,
    _In_ ULONG ValueLength,
    _In_ PVOID Context,
    _In_ PVOID EntryContext
    )
{
    UNREFERENCED_PARAMETER(ValueName);
    UNREFERENCED_PARAMETER(Context);

    if ((ValueType == REG_DWORD) && (ValueLength >= sizeof(ULONG)) &&
        (EntryContext != NULL)) {
        *(PULONG)EntryContext = *(PULONG)ValueData;
    }
    return STATUS_SUCCESS;
}

static ULONG
TchRegGetULong(
    _In_ PCWSTR Name,
    _In_ ULONG Default
    )
{
    ULONG value = Default;
    RTL_QUERY_REGISTRY_TABLE table[2];

    RtlZeroMemory(table, sizeof(table));
    table[0].QueryRoutine = TchQueryCallback;
    table[0].Flags         = 0;             /* value is optional */
    table[0].Name          = (PWSTR)Name;   /* table takes PWSTR */
    table[0].EntryContext  = &value;

    (VOID)RtlQueryRegistryValues(RTL_REGISTRY_SERVICES, L"ShengTouchDirect",
                                 table, NULL, NULL);
    return value;
}

static VOID
ShengTouchTlmmProbe(
    VOID
    )
{
    ULONG  state;
    ULONG  v24, v25, v46;
    ULONG  r25, r44, r47;
    ULONG  flags = 0;
    PHYSICAL_ADDRESS pa;
    PVOID  base;

    state = TchRegGetULong(L"ProbeState", 0);

    if (state == 1) {
        /* previous boot died inside the probe */
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
            "[ShengTouch] TLMM probe killed the previous boot - NOT retrying\n"));
        TchRegSetULong(L"Diag_TlmmCrashed", 1);
        TchRegSetULong(L"ProbeState", 2);
        return;
    }
    if (state == 2) {
        return;             /* already answered, nothing to do */
    }

    /* arm the guard and make sure it is on disk before touching hardware */
    TchRegSetULong(L"ProbeState", 1);

    pa.QuadPart = TLMM_PA_BASE;
    base = MmMapIoSpaceEx(pa, TLMM_MAP_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
    if (base == NULL) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
            "[ShengTouch] TLMM MmMapIoSpaceEx FAILED\n"));
        TchRegSetULong(L"Diag_TlmmMap", 0xFFFFFFFF);
        TchRegSetULong(L"ProbeState", 2);
        return;
    }
    TchRegSetULong(L"Diag_TlmmMap", 1);

    /* ---- 1. READ (the operation that hangs under UEFI) ---- */
    v24 = READ_REGISTER_ULONG((PULONG)((PUCHAR)base + TLMM_OFF(24)));
    TchRegSetULong(L"Diag_TlmmRead24", v24);    /* persisted before the next step */

    v25 = READ_REGISTER_ULONG((PULONG)((PUCHAR)base + TLMM_OFF(25)));
    v46 = READ_REGISTER_ULONG((PULONG)((PUCHAR)base + TLMM_OFF(46)));
    TchRegSetULong(L"Diag_TlmmRead25", v25);
    TchRegSetULong(L"Diag_TlmmRead46", v46);
    flags |= 1;                                 /* reads survived */

    /* ---- 2. WRITE on a harmless pin (GPIO25 / INT) ---- */
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)base + TLMM_OFF(25)), 0x00000043);
    r25 = READ_REGISTER_ULONG((PULONG)((PUCHAR)base + TLMM_OFF(25)));
    TchRegSetULong(L"Diag_TlmmWrite25", r25);

    if ((r25 & 0x1FF) == 0x00000043) {
        flags |= 2;                             /* writes work */

        /* ---- 3. the actual goal: mux GPIO44..47 -> qup1_se4 (mux = 1) ---- */
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)base + TLMM_OFF(44)), 0x00000085);
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)base + TLMM_OFF(45)), 0x00000085);
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)base + TLMM_OFF(46)), 0x000000C5);
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)base + TLMM_OFF(47)), 0x00000085);

        r44 = READ_REGISTER_ULONG((PULONG)((PUCHAR)base + TLMM_OFF(44)));
        r47 = READ_REGISTER_ULONG((PULONG)((PUCHAR)base + TLMM_OFF(47)));
        TchRegSetULong(L"Diag_TlmmMux44", r44);
        TchRegSetULong(L"Diag_TlmmMux47", r47);

        /* GPIO24 (RST) as output driving HIGH = out of reset */
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)base + TLMM_OFF(24) + TLMM_IO_OFF), 0x00000002);
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)base + TLMM_OFF(24)), 0x00000243);
        TchRegSetULong(L"Diag_TlmmRst",
            READ_REGISTER_ULONG((PULONG)((PUCHAR)base + TLMM_OFF(24))));

        if ((r44 & 0x3C) == 0x04) {             /* mux field == 1 (bit[5:2]) */
            flags |= 4;                         /* pinmux armed from Windows */
        }
    }

    MmUnmapIoSpace(base, TLMM_MAP_SIZE);

    TchRegSetULong(L"Diag_TlmmFlags", flags);
    TchRegSetULong(L"ProbeState", 2);

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
        "[ShengTouch] TLMM probe done: g24=0x%08X g25=0x%08X g46=0x%08X flags=%u\n",
        v24, v25, v46, flags));
}

NTSTATUS
ShengTouchPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp
)
{
    PIO_STACK_LOCATION irpSp = IoGetCurrentIrpStackLocation(Irp);
    PHID_DEVICE_EXTENSION hidExt = (PHID_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    PDEVICE_EXTENSION devExt = (PDEVICE_EXTENSION)hidExt->MiniDeviceExtension;
    NTSTATUS status;
    KEVENT event;

    switch (irpSp->MinorFunction) {
    case IRP_MN_START_DEVICE:
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
            "[ShengTouch] IRP_MN_START_DEVICE received\n"));

        // 1. Pass down synchronously first to let bus driver configure resources
        KeInitializeEvent(&event, NotificationEvent, FALSE);
        IoCopyCurrentIrpStackLocationToNext(Irp);
        IoSetCompletionRoutine(Irp, ShengTouchPnpCompletion, &event, TRUE, TRUE, TRUE);

        status = IoCallDriver(hidExt->NextDeviceObject, Irp);
        if (status == STATUS_PENDING) {
            KeWaitForSingleObject(&event, Executive, KernelMode, FALSE, NULL);
            status = Irp->IoStatus.Status;
        }

        if (NT_SUCCESS(status)) {
            // 2. Enable the whole QUPv3 WRAP1 clock group for SE4
            //    0x00152008 = GCC_QUPV3_WRAP1_S4_CBCR (shared CBCR register)
            //    bit26 = S4 branch, bit19 = core, bit18 = core_2x,
            //    bit20 = m_ahb, bit21 = s_ahb
            PHYSICAL_ADDRESS gccPhys;
            gccPhys.QuadPart = 0x00152000;
            PVOID gccBase = MmMapIoSpaceEx(gccPhys, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
            if (gccBase != NULL) {
                ULONG val = READ_REGISTER_ULONG((PULONG)((PUCHAR)gccBase + 0x08));
                ULONG want = val | (1 << 26) | (1 << 21) | (1 << 20) | (1 << 19) | (1 << 18);
                devExt->GccCbcr = val;
                KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
                    "[ShengTouch] GCC CBCR 0x00152008 before: 0x%08X\n", val));
                if (want != val) {
                    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)gccBase + 0x08), want);
                    val = READ_REGISTER_ULONG((PULONG)((PUCHAR)gccBase + 0x08));
                    devExt->GccCbcr = val;
                    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
                        "[ShengTouch] GCC CBCR 0x00152008 after: 0x%08X (clocks enabled)\n", val));
                }
                MmUnmapIoSpace(gccBase, 0x1000);
            }

            // 3. TLMM probe: can Windows itself reach the pin controller?
            //    UEFI cannot (single read hangs the SoC) and TrustZone refuses
            //    the SCM_IO service, so this is the deciding experiment.
            //    Guarded so a bugcheck cannot turn into a boot loop.
            ShengTouchTlmmProbe();


            // 4. Hardware initialization via Direct MMIO (Safe, non-secure accessible)
            PHYSICAL_ADDRESS geniPhys;
            geniPhys.QuadPart = 0x00A90000;
            devExt->GeniSize = 0x4000;
            devExt->GeniBase = MmMapIoSpaceEx(geniPhys, devExt->GeniSize, PAGE_READWRITE | PAGE_NOCACHE);

            if (devExt->GeniBase != NULL) {
                KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
                    "[ShengTouch] MMIO 0x00A90000 mapped to %p\n", devExt->GeniBase));

                devExt->GeniFwRev = READ_REGISTER_ULONG((PULONG)((PUCHAR)devExt->GeniBase + GENI_FW_REVISION_RO));
                GeniSpiInit(devExt->GeniBase, &devExt->OrigClkSel, &devExt->OrigMClkCfg);
                devExt->GeniOutputCtrl = READ_REGISTER_ULONG((PULONG)((PUCHAR)devExt->GeniBase + GENI_OUTPUT_CTRL));

                // Internal loopback: proves SE/FIFO/command path without any pin
                GeniSpiLoopbackTest(devExt->GeniBase);

                NovatekInit(devExt->GeniBase, devExt->ChipId, devExt->FwInfo);

                // Save initial hardware diagnostics to Registry
                ShengTouchSaveDiagnostics(devExt);

                devExt->DeviceStarted = TRUE;
                KeResetEvent(&devExt->StopEvent);

                // 5. Start passive-level background worker thread (zero CPU lag, zero 0x133 risk)
                HANDLE hThread = NULL;
                status = PsCreateSystemThread(
                    &hThread,
                    THREAD_ALL_ACCESS,
                    NULL,
                    NULL,
                    NULL,
                    ShengTouchWorkerThread,
                    devExt
                );

                if (NT_SUCCESS(status)) {
                    ObReferenceObjectByHandle(
                        hThread,
                        THREAD_ALL_ACCESS,
                        *PsThreadType,
                        KernelMode,
                        &devExt->ThreadObject,
                        NULL
                    );
                    ZwClose(hThread);
                    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
                        "[ShengTouch] Passive-level polling thread active\n"));
                } else {
                    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                        "[ShengTouch] PsCreateSystemThread failed: 0x%08X\n", status));
                }
            } else {
                KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                    "[ShengTouch] MmMapIoSpaceEx failed for MMIO 0x00A90000\n"));
                status = STATUS_INSUFFICIENT_RESOURCES;
                Irp->IoStatus.Status = status;
            }
        }

        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return status;

    case IRP_MN_STOP_DEVICE:
    case IRP_MN_SURPRISE_REMOVAL:
    case IRP_MN_REMOVE_DEVICE:
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
            "[ShengTouch] PnP teardown minor 0x%02X\n", irpSp->MinorFunction));

        if (devExt->DeviceStarted) {
            devExt->DeviceStarted = FALSE;

            // Signal worker thread to stop and wait for it to exit
            KeSetEvent(&devExt->StopEvent, IO_NO_INCREMENT, FALSE);
            if (devExt->ThreadObject != NULL) {
                KeWaitForSingleObject(devExt->ThreadObject, Executive, KernelMode, FALSE, NULL);
                ObDereferenceObject(devExt->ThreadObject);
                devExt->ThreadObject = NULL;
            }

            // Cancel all pending ReadReport IRPs immediately
            KIRQL oldIrql;
            KeAcquireSpinLock(&devExt->Lock, &oldIrql);
            while (!IsListEmpty(&devExt->PendingIrpList)) {
                PLIST_ENTRY entry = RemoveHeadList(&devExt->PendingIrpList);
                PIRP pendingIrp = CONTAINING_RECORD(entry, IRP, Tail.Overlay.ListEntry);
                InitializeListHead(&pendingIrp->Tail.Overlay.ListEntry);
                if (IoSetCancelRoutine(pendingIrp, NULL) != NULL) {
                    pendingIrp->IoStatus.Status = STATUS_CANCELLED;
                    pendingIrp->IoStatus.Information = 0;
                    IoCompleteRequest(pendingIrp, IO_NO_INCREMENT);
                }
            }
            KeReleaseSpinLock(&devExt->Lock, oldIrql);

            if (devExt->GeniBase) {
                MmUnmapIoSpace(devExt->GeniBase, devExt->GeniSize);
                devExt->GeniBase = NULL;
            }
        }

        IoSkipCurrentIrpStackLocation(Irp);
        return IoCallDriver(hidExt->NextDeviceObject, Irp);

    default:
        IoSkipCurrentIrpStackLocation(Irp);
        return IoCallDriver(hidExt->NextDeviceObject, Irp);
    }
}

NTSTATUS
ShengTouchPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp
)
{
    PHID_DEVICE_EXTENSION hidExt = (PHID_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(hidExt->NextDeviceObject, Irp);
}

NTSTATUS
ShengTouchSystemControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp
)
{
    PHID_DEVICE_EXTENSION hidExt = (PHID_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(hidExt->NextDeviceObject, Irp);
}

VOID
ShengTouchUnload(
    _In_ PDRIVER_OBJECT DriverObject
)
{
    UNREFERENCED_PARAMETER(DriverObject);
    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
        "[ShengTouch] Pure WDM HID Minidriver Unloaded\n"));
}

NTSTATUS
ShengTouchAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT FunctionalDeviceObject
)
{
    PHID_DEVICE_EXTENSION hidExt;
    PDEVICE_EXTENSION devExt;

    UNREFERENCED_PARAMETER(DriverObject);

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
        "[ShengTouch] ShengTouchAddDevice called, FDO: %p\n", FunctionalDeviceObject));

    hidExt = (PHID_DEVICE_EXTENSION)FunctionalDeviceObject->DeviceExtension;
    devExt = (PDEVICE_EXTENSION)hidExt->MiniDeviceExtension;

    RtlZeroMemory(devExt, sizeof(DEVICE_EXTENSION));
    devExt->DeviceObject = FunctionalDeviceObject;
    devExt->NextDeviceObject = hidExt->NextDeviceObject;
    devExt->PhysicalDeviceObject = hidExt->PhysicalDeviceObject;

    KeInitializeSpinLock(&devExt->Lock);
    InitializeListHead(&devExt->PendingIrpList);
    KeInitializeEvent(&devExt->StopEvent, NotificationEvent, FALSE);

    FunctionalDeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;

    return STATUS_SUCCESS;
}

NTSTATUS
DriverEntry(
    _In_ PDRIVER_OBJECT  DriverObject,
    _In_ PUNICODE_STRING RegistryPath
)
{
    HID_MINIDRIVER_REGISTRATION reg;
    NTSTATUS status;

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
        "[ShengTouch] Novatek Pure WDM HID Minidriver Initializing (v1.0.0.18)...\n"));

    DriverObject->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = ShengTouchInternalDeviceControl;
    DriverObject->MajorFunction[IRP_MJ_PNP]                     = ShengTouchPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER]                   = ShengTouchPower;
    DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL]          = ShengTouchSystemControl;
    DriverObject->DriverExtension->AddDevice                    = ShengTouchAddDevice;
    DriverObject->DriverUnload                                  = ShengTouchUnload;

    RtlZeroMemory(&reg, sizeof(HID_MINIDRIVER_REGISTRATION));
    reg.Revision            = HID_REVISION;
    reg.DriverObject        = DriverObject;
    reg.RegistryPath        = RegistryPath;
    reg.DeviceExtensionSize = sizeof(DEVICE_EXTENSION);
    reg.DevicesArePolled    = FALSE;

    status = HidRegisterMinidriver(&reg);
    if (!NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
            "[ShengTouch] HidRegisterMinidriver failed: 0x%08X\n", status));
    } else {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
            "[ShengTouch] HidRegisterMinidriver SUCCESS!\n"));
    }

    return status;
}
