#pragma once
#include <ntddk.h>
#include <hidport.h>

#include "hid.h"
#include "geni_spi.h"
#include "novatek.h"

#define DRIVER_TAG                  'TneS' // ShengTouch

typedef struct _DEVICE_EXTENSION {
    PDEVICE_OBJECT  DeviceObject;           // FDO created by HIDCLASS
    PDEVICE_OBJECT  NextDeviceObject;       // Lower device object
    PDEVICE_OBJECT  PhysicalDeviceObject;   // ACPI PDO

    KSPIN_LOCK      Lock;
    LIST_ENTRY      PendingIrpList;

    // Passive-level background worker thread
    PKTHREAD        ThreadObject;
    KEVENT          StopEvent;

    PVOID           GeniBase;
    ULONG           GeniSize;

    BOOLEAN         DeviceStarted;
    BOOLEAN         PreviouslyHadFingers;
    ULONG           ScanTimeCounter;
    UCHAR           TxBuffer[1024];
    UCHAR           PointBuffer[1024];

    // Hardware diagnostics
    ULONG           GeniFwRev;
    ULONG           GccCbcr;
    ULONG           GeniOutputCtrl;
    ULONG           OrigClkSel;
    ULONG           OrigMClkCfg;
    ULONG           Gpio24Cfg;
    ULONG           Gpio24InOut;
    ULONG           Gpio44Cfg;
    ULONG           Gpio45Cfg;
    ULONG           Gpio46Cfg;
    ULONG           Gpio47Cfg;
    UCHAR           ChipId[8];
    UCHAR           FwInfo[24];
    NTSTATUS        LastSpiStatus;
    ULONG           PollCount;
} DEVICE_EXTENSION, *PDEVICE_EXTENSION;

// Driver Callbacks
DRIVER_INITIALIZE DriverEntry;
DRIVER_ADD_DEVICE ShengTouchAddDevice;
DRIVER_UNLOAD ShengTouchUnload;

__drv_dispatchType(IRP_MJ_INTERNAL_DEVICE_CONTROL)
DRIVER_DISPATCH ShengTouchInternalDeviceControl;

__drv_dispatchType(IRP_MJ_PNP)
DRIVER_DISPATCH ShengTouchPnp;

__drv_dispatchType(IRP_MJ_POWER)
DRIVER_DISPATCH ShengTouchPower;

__drv_dispatchType(IRP_MJ_SYSTEM_CONTROL)
DRIVER_DISPATCH ShengTouchSystemControl;

IO_COMPLETION_ROUTINE ShengTouchPnpCompletion;
DRIVER_CANCEL ShengTouchCancelRoutine;
KSTART_ROUTINE ShengTouchWorkerThread;
VOID ShengTouchDoPollCycle(_In_ PDEVICE_EXTENSION devExt);
VOID ShengTouchSaveDiagnostics(_In_ PDEVICE_EXTENSION devExt);
