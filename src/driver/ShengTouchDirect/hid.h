#pragma once
#include <ntddk.h>
#include <hidport.h>

#define TOUCH_MAX_CONTACTS      10
#define TOUCH_MAX_X             3048
#define TOUCH_MAX_Y             2032
#define TOUCH_MAX_PRESSURE      1024

#pragma pack(push, 1)

typedef struct _HID_CONTACT {
    UCHAR   Status;             // Bit 0: Tip Switch, Bit 1: In Range
    UCHAR   ContactId;          // Contact ID (0..9)
    USHORT  X;                  // 0..3048
    USHORT  Y;                  // 0..2032
    USHORT  Pressure;           // 0..1024
} HID_CONTACT, *PHID_CONTACT;

typedef struct _HID_TOUCH_REPORT {
    UCHAR       ReportId;       // 0x01
    HID_CONTACT Contacts[TOUCH_MAX_CONTACTS];
    USHORT      ScanTime;       // 100us units
    UCHAR       ContactCount;   // Actual active contact count
} HID_TOUCH_REPORT, *PHID_TOUCH_REPORT;

typedef struct _HID_DEVICE_ATTRIBUTES_REPORT {
    UCHAR   ReportId;           // 0x02 (Device Configuration / Max Contacts)
    UCHAR   MaxContacts;        // 10
} HID_DEVICE_ATTRIBUTES_REPORT, *PHID_DEVICE_ATTRIBUTES_REPORT;

#pragma pack(pop)

// Multi-Touch Digitizer Report Descriptor for Windows
static const UCHAR g_HidReportDescriptor[] = {
    0x05, 0x0D,                         // USAGE_PAGE (Digitizer)
    0x09, 0x04,                         // USAGE (Touch Screen)
    0xA1, 0x01,                         // COLLECTION (Application)
    0x85, 0x01,                         //   REPORT_ID (1)

    // Repeat for 10 contacts
#define CONTACT_DESC(id) \
    0x05, 0x0D,                         /*   USAGE_PAGE (Digitizer) */ \
    0x09, 0x22,                         /*   USAGE (Finger) */ \
    0xA1, 0x02,                         /*   COLLECTION (Logical) */ \
    0x09, 0x42,                         /*     USAGE (Tip Switch) */ \
    0x09, 0x32,                         /*     USAGE (In Range) */ \
    0x15, 0x00,                         /*     LOGICAL_MINIMUM (0) */ \
    0x25, 0x01,                         /*     LOGICAL_MAXIMUM (1) */ \
    0x75, 0x01,                         /*     REPORT_SIZE (1) */ \
    0x95, 0x02,                         /*     REPORT_COUNT (2) */ \
    0x81, 0x02,                         /*     INPUT (Data,Var,Abs) */ \
    0x95, 0x06,                         /*     REPORT_COUNT (6) - padding */ \
    0x81, 0x03,                         /*     INPUT (Cnst,Var,Abs) */ \
    0x09, 0x51,                         /*     USAGE (Contact Identifier) */ \
    0x75, 0x08,                         /*     REPORT_SIZE (8) */ \
    0x95, 0x01,                         /*     REPORT_COUNT (1) */ \
    0x81, 0x02,                         /*     INPUT (Data,Var,Abs) */ \
    0x05, 0x01,                         /*     USAGE_PAGE (Generic Desktop) */ \
    0x26, 0xE8, 0x0B,                   /*     LOGICAL_MAXIMUM (3048) */ \
    0x75, 0x10,                         /*     REPORT_SIZE (16) */ \
    0x55, 0x0E,                         /*     UNIT_EXPONENT (-2) */ \
    0x65, 0x11,                         /*     UNIT (Centimeter) */ \
    0x09, 0x30,                         /*     USAGE (X) */ \
    0x81, 0x02,                         /*     INPUT (Data,Var,Abs) */ \
    0x26, 0xF0, 0x07,                   /*     LOGICAL_MAXIMUM (2032) */ \
    0x09, 0x31,                         /*     USAGE (Y) */ \
    0x81, 0x02,                         /*     INPUT (Data,Var,Abs) */ \
    0x05, 0x0D,                         /*     USAGE_PAGE (Digitizer) */ \
    0x26, 0x00, 0x04,                   /*     LOGICAL_MAXIMUM (1024) */ \
    0x09, 0x30,                         /*     USAGE (Tip Pressure) */ \
    0x81, 0x02,                         /*     INPUT (Data,Var,Abs) */ \
    0xC0,                               /*   END_COLLECTION */

    CONTACT_DESC(0)
    CONTACT_DESC(1)
    CONTACT_DESC(2)
    CONTACT_DESC(3)
    CONTACT_DESC(4)
    CONTACT_DESC(5)
    CONTACT_DESC(6)
    CONTACT_DESC(7)
    CONTACT_DESC(8)
    CONTACT_DESC(9)

#undef CONTACT_DESC

    // Scan Time
    0x05, 0x0D,                         // USAGE_PAGE (Digitizer)
    0x09, 0x56,                         // USAGE (Scan Time)
    0x27, 0xFF, 0xFF, 0x00, 0x00,       // LOGICAL_MAXIMUM (65535)
    0x75, 0x10,                         // REPORT_SIZE (16)
    0x95, 0x01,                         // REPORT_COUNT (1)
    0x81, 0x02,                         // INPUT (Data,Var,Abs)

    // Contact Count
    0x09, 0x54,                         // USAGE (Contact Count)
    0x25, 0x0A,                         // LOGICAL_MAXIMUM (10)
    0x75, 0x08,                         // REPORT_SIZE (8)
    0x95, 0x01,                         // REPORT_COUNT (1)
    0x81, 0x02,                         // INPUT (Data,Var,Abs)

    // Device Configuration Feature Report (Max Contacts Supported)
    0x85, 0x02,                         // REPORT_ID (2)
    0x09, 0x55,                         // USAGE (Contact Count Maximum)
    0x25, 0x0A,                         // LOGICAL_MAXIMUM (10)
    0x75, 0x08,                         // REPORT_SIZE (8)
    0x95, 0x01,                         // REPORT_COUNT (1)
    0xB1, 0x02,                         // FEATURE (Data,Var,Abs)

    0xC0                                // END_COLLECTION
};

static const HID_DESCRIPTOR g_HidDescriptor = {
    sizeof(HID_DESCRIPTOR),             // bLength
    HID_HID_DESCRIPTOR_TYPE,            // bDescriptorType
    HID_REVISION,                       // bcdHID
    0,                                  // bCountryCode
    1,                                  // bNumDescriptors
    {
        {
            HID_REPORT_DESCRIPTOR_TYPE,     // bReportDescriptorType
            sizeof(g_HidReportDescriptor)   // wReportLength
        }
    }
};
