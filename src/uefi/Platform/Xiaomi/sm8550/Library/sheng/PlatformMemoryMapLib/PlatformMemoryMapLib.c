#include <Library/BaseLib.h>
#include <Library/PlatformMemoryMapLib.h>

static ARM_MEMORY_REGION_DESCRIPTOR_EX gDeviceMemoryDescriptorEx[] = {
    /* Name               Address     Length      HobOption  ResourceType  ResourceAttribute  MemoryType ArmAttributes */

    /* ---------------- Lower 4GB DDR Regions ---------------- */
    /* 0x80000000 - 0x80E00000 : Gunyah Hypervisor + CPU-sys VM */
    {"Hypervisor",        0x80000000, 0x00A00000, AddMem,    SYS_MEM,      SYS_MEM_CAP,       Reserv,    NS_DEVICE},
    {"CPUSys VM",         0x80A00000, 0x00400000, AddMem,    SYS_MEM,      SYS_MEM_CAP,       Reserv,    NS_DEVICE},
    {"XBL Carveout",      0x80E00000, 0x003D0000, AddMem,    SYS_MEM,      SYS_MEM_CAP,       Reserv,    UNCACHED_UNBUFFERED_XN},

    /* XBL / AOP / SMEM regions (0x811D0000 - 0x82800000 reserved) */
    {"XBL DT Log",        0x81A00000, 0x00040000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    UNCACHED_UNBUFFERED_XN},
    {"AOP Image",         0x81C00000, 0x00060000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    UNCACHED_UNBUFFERED_XN},
    {"AOP CMD DB",        0x81C60000, 0x00020000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    UNCACHED_UNBUFFERED_XN},
    {"AOP Config Merged", 0x81C80000, 0x00074000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    UNCACHED_UNBUFFERED_XN},
    {"SMEM",              0x81D00000, 0x00200000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    UNCACHED_UNBUFFERED_XN},
    {"ADSP MHI",          0x81F00000, 0x00020000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    UNCACHED_UNBUFFERED_XN},
    {"Global Sync",       0x82600000, 0x00100000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    UNCACHED_UNBUFFERED_XN},
    {"TZ Stat",           0x82700000, 0x00100000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    UNCACHED_UNBUFFERED_XN},

    /* Usable DDR block 1: 0x82800000 - 0x8A800000 (128MB) */
    {"RAM Partition 3",   0x82800000, 0x08000000, AddMem,    SYS_MEM,      SYS_MEM_CAP,       Conv,      WRITE_BACK_XN},

    /* Subsystem Carveouts: 0x8A800000 - 0xA3080000 (~392MB) */
    {"MPSS Region",       0x8A800000, 0x10800000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    NS_DEVICE},
    {"DSP Microcode",     0x9B000000, 0x00300000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    NS_DEVICE},
    {"Camera Region",     0x9B300000, 0x00800000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    NS_DEVICE},
    {"Video Region",      0x9BB00000, 0x00700000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    NS_DEVICE},
    {"CVP Region",        0x9C200000, 0x00700000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    NS_DEVICE},
    {"CDSP Region",       0x9C900000, 0x02000000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    NS_DEVICE},
    {"Q6 DTB Regions",    0x9E900000, 0x00100000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    NS_DEVICE},
    {"ADSP/SLPI Region",  0x9EA00000, 0x04680000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    NS_DEVICE},

    /* Ramoops & Display Dump: 0xA4A80000 - 0xA7400000 */
    {"Dump Display",      0xA4A80000, 0x00010000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    UNCACHED_UNBUFFERED_XN},
    {"Ramoops",           0xA7000000, 0x00400000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    UNCACHED_UNBUFFERED_XN},

    /* Usable DDR block 2 (UEFI Core Area): 0xA7400000 - 0xB8000000 (268MB) */
    {"CPU Vectors",       0xA7400000, 0x00010000, AddMem,    SYS_MEM,      SYS_MEM_CAP,       BsData,    WRITE_BACK},
    {"UEFI Stack",        0xA7410000, 0x00040000, AddMem,    SYS_MEM,      SYS_MEM_CAP,       BsData,    WRITE_BACK_XN},
    {"UEFI FD2/PrePi",    0xA7450000, 0x000B0000, AddMem,    SYS_MEM,      SYS_MEM_CAP,       BsData,    WRITE_BACK_XN},
    {"DXE Heap",          0xA7500000, 0x0A000000, AddMem,    SYS_MEM,      SYS_MEM_CAP,       Conv,      WRITE_BACK_XN},
    {"RAM Partition 5",   0xB1500000, 0x06B00000, AddMem,    SYS_MEM,      SYS_MEM_CAP,       Conv,      WRITE_BACK_XN},

    /* Framebuffer / cont_splash: 0xB8000000 - 0xBAB00000 (43MB) */
    {"Display Reserved",  0xB8000000, 0x02B00000, AddMem,    MEM_RES,      SYS_MEM_CAP,       Reserv,    WRITE_THROUGH_XN},

    /* Usable DDR block 3: 0xBAB00000 - 0xD4D00000 (418MB) */
    {"RAM Partition 6A",  0xBAB00000, 0x13500000, AddMem,    SYS_MEM,      SYS_MEM_CAP,       Conv,      WRITE_BACK_XN},
    {"UEFI FD",           0xCE000000, 0x02000000, AddMem,    SYS_MEM,      SYS_MEM_CAP,       BsData,    WRITE_BACK},
    {"RAM Partition 6B",  0xD0000000, 0x04D00000, AddMem,    SYS_MEM,      SYS_MEM_CAP,       Conv,      WRITE_BACK_XN},

    /* Modem & Security Carveouts: 0xD4D00000 - 0xD8800000 (~59MB) */
    {"MPSS DSM",          0xD4D00000, 0x03300000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    NS_DEVICE},
    {"XBL SC",            0xD8100000, 0x00040000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    NS_DEVICE},
    {"CPUCP FW",          0xD8140000, 0x001C0000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    NS_DEVICE},
    {"QTEE",              0xD8300000, 0x00500000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    NS_DEVICE},

    /* hwfence-shmem & Secure VMs: 0xE6440000 - 0x100000000 */
    {"hwfence-shmem",     0xE6440000, 0x002DD000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    UNCACHED_UNBUFFERED_XN},
    {"Secure VMs",        0xF3800000, 0x0C000000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    NS_DEVICE},
    {"LLCC LPI",          0xFF800000, 0x00800000, AddMem,    MEM_RES,      UNCACHEABLE,       Reserv,    NS_DEVICE},

    /* ---------------- Upper DDR Banks (>4GB) ---------------- */
    /* Exact physical memory bank ranges from Device Tree (eliminating 128KB and 67MB holes) */
    {"Upper DDR Bank 1A", 0x880000000, 0x039D00000, AddMem,  SYS_MEM,      SYS_MEM_CAP,       Conv,      WRITE_BACK_XN},
    {"Upper DDR Bank 1B", 0x8B9F00000, 0x001E00000, AddMem,  SYS_MEM,      SYS_MEM_CAP,       Conv,      WRITE_BACK_XN},
    {"Upper DDR Bank 1C", 0x8C0000000, 0x0C0000000, AddMem,  SYS_MEM,      SYS_MEM_CAP,       Conv,      WRITE_BACK_XN},
    {"Upper DDR Bank 2",  0x980000000, 0x180000000, AddMem,  SYS_MEM,      SYS_MEM_CAP,       Conv,      WRITE_BACK_XN},

    /* ---------------- Peripheral / MMIO Regions ---------------- */
    {"GCC",               0x00100000, 0x00200000, AddDev,    MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"IPC_ROUTER_TOP",    0x00400000, 0x00100000, AddDev,    MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"SECURITY CONTROL",  0x00780000, 0x00007000, AddDev,    MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"QUP",               0x00800000, 0x00300000, AddDev,    MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"PRNG_CFG_PRNG",     0x010D0000, 0x00010000, AddDev,    MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"CRYPTO0 CRYPTO",    0x01DC0000, 0x00040000, AddDev,    MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"TCSR_TCSR_REGS",    0x01F00000, 0x00100000, AddDev,    MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"PERIPH_SS",         0x08800000, 0x00200000, AddDev,    MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"USB",               0x0A400000, 0x00C00000, AddDev,    MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"AOSS",              0x0B000000, 0x04000000, AddDev,    MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    /* SM8550 TLMM sits at 0x0F100000 (pinctrl@f100000); 4 MB covers all 214 pins. */
    {"TLMM",            0x0F100000, 0x00400000, AddDev,    MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"SMMU",              0x15000000, 0x000D0000, AddDev,    MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"USB4",              0x15600000, 0x00200000, AddDev,    MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"APSS_HM",           0x17000000, 0x02000000, AddDev,    MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},

    /* IMEM / UFS / Storage Memory Regions */
    {"IMEM Base",         0x14680000, 0x00040000, NoHob,     MMAP_IO,      INITIALIZED,       MmIO,      NS_DEVICE},
    {"IMEM Cookie Base",  0x146BF000, 0x00001000, NoHob,     MMAP_IO,      INITIALIZED,       MmIO,      NS_DEVICE},
    {"UFS_MEM",           0x01D80000, 0x00020000, AddDev,    MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},

    /* PCIe Regions (NoHob to prevent exposing unpowered controller registers to OS) */
    {"PCIE_0_AXI",        0x60000000, 0x02000000, NoHob,     MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"PCIE_1_AXI",        0x40000000, 0x02000000, NoHob,     MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"PCIE_2A_AXI",       0x3C000000, 0x02000000, NoHob,     MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"PCIE_2B_AXI",       0x38000000, 0x02000000, NoHob,     MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"PCIE_3A_AXI",       0x34000000, 0x02000000, NoHob,     MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"PCIE_3B_AXI",       0x32000000, 0x02000000, NoHob,     MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"PCIE_4_AXI",        0x30000000, 0x02000000, NoHob,     MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"PCIE_0_AHB",        0x01C30000, 0x00008000, NoHob,     MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"PCIE_1_AHB",        0x01C28000, 0x00008000, NoHob,     MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"PCIE_2A_AHB",       0x01C20000, 0x00008000, NoHob,     MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"PCIE_2B_AHB",       0x01C18000, 0x00008000, NoHob,     MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"PCIE_3A_AHB",       0x01C10000, 0x00008000, NoHob,     MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"PCIE_3B_AHB",       0x01C08000, 0x00008000, NoHob,     MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},
    {"PCIE_4_AHB",        0x01C00000, 0x00008000, NoHob,     MMAP_IO,      UNCACHEABLE,       MmIO,      NS_DEVICE},

    /* Terminator */
    {"Terminator", 0, 0, 0, 0, 0, 0, 0}
};

ARM_MEMORY_REGION_DESCRIPTOR_EX *GetPlatformMemoryMap()
{
  return gDeviceMemoryDescriptorEx;
}
