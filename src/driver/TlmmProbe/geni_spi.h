#pragma once
#include <ntddk.h>

// ============================================================================
// Qualcomm QUPv3 GENI Serial Engine registers (SM8550 / kailua)
// Verified against drivers/spi/spi-geni-qcom.c, drivers/soc/qcom/qcom-geni-se.c
// and include/linux/soc/qcom/geni-se.h
// ============================================================================

#define GENI_GENERAL_CFG            0x010
#define GENI_FORCE_DEFAULT_REG      0x020
#define GENI_OUTPUT_CTRL            0x024
#define SE_GENI_CGC_CTRL            0x028
#define SE_GENI_STATUS              0x040
#define GENI_SER_M_CLK_CFG          0x048
#define GENI_SER_S_CLK_CFG          0x04C
#define GENI_CLK_CTRL_RO            0x060
#define GENI_IF_DISABLE_RO          0x064
#define GENI_FW_REVISION_RO         0x068
#define SE_GENI_CLK_SEL             0x07C

#define SE_GENI_BYTE_GRAN           0x254
#define SE_GENI_DMA_MODE_EN         0x258
#define SE_GENI_TX_PACKING_CFG0     0x260
#define SE_GENI_TX_PACKING_CFG1     0x264
#define SE_GENI_RX_PACKING_CFG0     0x284
#define SE_GENI_RX_PACKING_CFG1     0x288

#define SE_GENI_M_CMD0              0x600
#define SE_GENI_M_CMD_CTRL_REG      0x604
#define SE_GENI_M_IRQ_STATUS        0x610
#define SE_GENI_M_IRQ_EN            0x614
#define SE_GENI_M_IRQ_CLEAR         0x618

#define SE_GENI_TX_FIFOn            0x700
#define SE_GENI_RX_FIFOn            0x780
#define SE_GENI_TX_FIFO_STATUS      0x800
#define SE_GENI_RX_FIFO_STATUS      0x804
#define SE_GENI_TX_WATERMARK_REG    0x80C
#define SE_GENI_RX_WATERMARK_REG    0x810
#define SE_GENI_RX_RFR_WATERMARK_REG 0x814

#define SE_GSI_EVENT_EN             0xE18
#define SE_IRQ_EN                   0xE1C
#define SE_HW_PARAM_0               0xE24
#define SE_HW_PARAM_1               0xE28

#define SE_GENI_CLK_CTRL            0x2000
#define SER_CLK_SEL                 (1 << 0)
#define SE_DMA_IF_EN                0x2004
#define SE_FIFO_IF_DISABLE          0x2008
#define FIFO_IF_DISABLE             (1 << 0)

// SPI protocol registers
#define SE_SPI_CPHA                 0x224
#define SE_SPI_LOOPBACK             0x22C
#define SE_SPI_CPOL                 0x230
#define SE_SPI_DEMUX_OUTPUT_INV     0x24C
#define SE_SPI_DEMUX_SEL            0x250
#define SE_SPI_TRANS_CFG            0x25C
#define SE_SPI_WORD_LEN             0x268
#define SE_SPI_TX_TRANS_LEN         0x26C
#define SE_SPI_RX_TRANS_LEN         0x270

// Hardware bit masks
#define DEFAULT_CGC_EN              0x7F
#define DEFAULT_IO_OUTPUT_CTRL_MSK  0x7F
#define FORCE_DEFAULT               (1 << 0)

// FIFO word-count fields (geni-se.h)
#define TX_FIFO_WC_MSK              0x0FFFFFFF  // GENMASK(27, 0)
#define RX_FIFO_WC_MSK              0x01FFFFFF  // GENMASK(24, 0)
#define TX_FIFO_WIDTH_SHFT          24
#define TX_FIFO_WIDTH_MSK           0x3F
#define FW_REV_PROTOCOL_MSK         0x0000FF00
#define FW_REV_PROTOCOL_SHFT        8

// Packing (geni_se_config_packing)
#define PACKING_START_SHIFT         5
#define PACKING_DIR_SHIFT           4
#define PACKING_LEN_SHIFT           1
#define PACKING_STOP_BIT            (1 << 0)
#define PACKING_VECTOR_SHIFT        10

// M command opcodes for SPI
#define SPI_CMD_TX_ONLY             1
#define SPI_CMD_RX_ONLY             2
#define SPI_CMD_FULL_DUPLEX         3   // TX_ONLY | RX_ONLY
#define M_OPCODE_SHFT               27

// M_IRQ_STATUS bits
#define M_CMD_DONE_BIT              (1 << 0)
#define M_CMD_OVERRUN_BIT           (1 << 1)
#define M_ILLEGAL_CMD_BIT           (1 << 2)
#define M_CMD_FAILURE_BIT           (1 << 3)
#define M_CMD_CANCEL_BIT            (1 << 4)
#define M_CMD_ABORT_BIT             (1 << 5)

#define M_ERR_BITS  (M_CMD_OVERRUN_BIT | M_ILLEGAL_CMD_BIT | M_CMD_FAILURE_BIT | \
                     M_CMD_CANCEL_BIT | M_CMD_ABORT_BIT)

// M_CMD_CTRL_REG commands
#define M_GENI_CMD_CANCEL           (1 << 2)
#define M_GENI_CMD_ABORT            (1 << 1)

// SE_GENI_STATUS
#define M_GENI_CMD_ACTIVE           (1 << 0)

// ============================================================================
// Diagnostics snapshot (dumped to registry so we can debug without a debugger)
// ============================================================================
typedef struct _GENI_SPI_DIAG {
    ULONG FwRev;            // 0x068 : protocol in [15:8], 0x01 = SPI
    ULONG HwParam0;         // 0xE24 : TX FIFO width/depth
    ULONG HwParam1;         // 0xE28 : RX FIFO width/depth
    ULONG IfDisable;        // 0x064 : bit0 = FIFO interface disabled by HW
    ULONG TxDepth;
    ULONG RxDepth;
    ULONG FifoWidth;
    ULONG TxFifoWc;         // 0x800 at failure time
    ULONG RxFifoWc;         // 0x804 at failure time
    ULONG IrqStatus;        // 0x610 at failure time
    ULONG SeStatus;         // 0x040 at failure time
    ULONG ClkSel;
    ULONG MClkCfg;
    ULONG OutputCtrl;
    ULONG LoopbackStatus;   // 0 = pass, otherwise NTSTATUS
    ULONG LoopbackByte;     // byte read back in loopback test
} GENI_SPI_DIAG, *PGENI_SPI_DIAG;

extern GENI_SPI_DIAG g_GeniDiag;

// Function prototypes
VOID
GeniSpiInit(
    _In_ PVOID BaseAddress,
    _Out_opt_ PULONG pOrigClkSel,
    _Out_opt_ PULONG pOrigMClkCfg
);

NTSTATUS
GeniSpiTransfer(
    _In_ PVOID BaseAddress,
    _In_reads_bytes_opt_(TxLength) const UCHAR *TxBuffer,
    _In_ ULONG TxLength,
    _Out_writes_bytes_opt_(RxLength) UCHAR *RxBuffer,
    _In_ ULONG RxLength
);

// Internal loopback self-test: proves the SE/FIFO/PIO path independent of pins.
NTSTATUS
GeniSpiLoopbackTest(
    _In_ PVOID BaseAddress
);

VOID
GeniSpiConfigPacking(
    _In_ PVOID BaseAddress,
    _In_ ULONG BitsPerWord,
    _In_ ULONG PackWords,
    _In_ BOOLEAN MsbFirst
);
