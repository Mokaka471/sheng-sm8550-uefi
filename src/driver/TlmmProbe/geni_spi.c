#include "geni_spi.h"

#define REG_READ(base, off)         READ_REGISTER_ULONG((PULONG)((PUCHAR)(base) + (off)))
#define REG_WRITE(base, off, val)   WRITE_REGISTER_ULONG((PULONG)((PUCHAR)(base) + (off)), (val))

GENI_SPI_DIAG g_GeniDiag;
static ULONG g_TxFifoDepth = 16;
static ULONG g_RxFifoDepth = 16;
static ULONG g_BytesPerFifoWord = 4;

// ============================================================================
// geni_se_config_packing()  — 逐行对齐 Linux drivers/soc/qcom/qcom-geni-se.c
// 8bit word + 32bit FIFO  =>  cfg0=0x0007F8FE, cfg1=0x000FFEFE
// ============================================================================
VOID
GeniSpiConfigPacking(
    _In_ PVOID BaseAddress,
    _In_ ULONG BitsPerWord,
    _In_ ULONG PackWords,
    _In_ BOOLEAN MsbFirst
)
{
    ULONG cfg[4] = { 0, 0, 0, 0 };
    ULONG ceilBpw, iter, i, len, tempBpw, idx, idxStart;
    INT   idxDelta;
    ULONG cfg0, cfg1;

    ceilBpw = (BitsPerWord + 7) & ~7UL;
    iter    = (ceilBpw * PackWords) / 8;
    if (iter == 0 || iter > 4) {
        return;
    }

    idxStart = MsbFirst ? (BitsPerWord - 1) : 0;
    idx      = idxStart;
    idxDelta = MsbFirst ? -8 : 8;
    tempBpw  = (INT)BitsPerWord;

    for (i = 0; i < iter; i++) {
        len = ((ULONG)tempBpw < 8UL) ? ((ULONG)tempBpw - 1) : 7UL;
        cfg[i]  = (idx << PACKING_START_SHIFT);
        cfg[i] |= (MsbFirst ? 1UL : 0UL) << PACKING_DIR_SHIFT;
        cfg[i] |= (len << PACKING_LEN_SHIFT);

        if (tempBpw <= 8) {
            idx     = ((i + 1) * 8) + idxStart;
            tempBpw = (INT)BitsPerWord;
        } else {
            idx     = (ULONG)((INT)idx + idxDelta);
            tempBpw = tempBpw - 8;
        }
    }
    cfg[iter - 1] |= PACKING_STOP_BIT;

    cfg0 = cfg[0] | (cfg[1] << PACKING_VECTOR_SHIFT);
    cfg1 = cfg[2] | (cfg[3] << PACKING_VECTOR_SHIFT);

    REG_WRITE(BaseAddress, SE_GENI_TX_PACKING_CFG0, cfg0);
    REG_WRITE(BaseAddress, SE_GENI_TX_PACKING_CFG1, cfg1);
    REG_WRITE(BaseAddress, SE_GENI_RX_PACKING_CFG0, cfg0);
    REG_WRITE(BaseAddress, SE_GENI_RX_PACKING_CFG1, cfg1);

    if (PackWords || BitsPerWord == 32) {
        REG_WRITE(BaseAddress, SE_GENI_BYTE_GRAN, BitsPerWord / 16);
    }
}

// ============================================================================
// Init: clocks are already enabled by UEFI/XBL, we only configure the SE.
// ============================================================================
VOID
GeniSpiInit(
    _In_ PVOID BaseAddress,
    _Out_opt_ PULONG pOrigClkSel,
    _Out_opt_ PULONG pOrigMClkCfg
)
{
    ULONG hwParam0, hwParam1, width, depth;
    ULONG clkSel, mClkCfg, clkCtrl;

    RtlZeroMemory(&g_GeniDiag, sizeof(g_GeniDiag));

    g_GeniDiag.FwRev     = REG_READ(BaseAddress, GENI_FW_REVISION_RO);
    hwParam0             = REG_READ(BaseAddress, SE_HW_PARAM_0);
    hwParam1             = REG_READ(BaseAddress, SE_HW_PARAM_1);
    g_GeniDiag.HwParam0  = hwParam0;
    g_GeniDiag.HwParam1  = hwParam1;
    g_GeniDiag.IfDisable = REG_READ(BaseAddress, GENI_IF_DISABLE_RO);

    // FIFO depth/width live in SE_HW_PARAM, not in FW_REVISION
    width = (hwParam0 >> TX_FIFO_WIDTH_SHFT) & TX_FIFO_WIDTH_MSK;
    if (width == 0 || width > 32) {
        width = 32;
    }
    g_GeniDiag.FifoWidth = width;
    g_BytesPerFifoWord   = width / 8;
    if (g_BytesPerFifoWord == 0) {
        g_BytesPerFifoWord = 4;
    }

    depth = (hwParam0 >> 16) & 0xFF;    // TX_FIFO_DEPTH (6 or 8 bit field)
    if (depth == 0 || depth > 64) {
        depth = 16;
    }
    g_TxFifoDepth = depth;
    g_GeniDiag.TxDepth = depth;

    depth = (hwParam1 >> 16) & 0xFF;
    if (depth == 0 || depth > 64) {
        depth = g_TxFifoDepth;
    }
    g_RxFifoDepth = depth;
    g_GeniDiag.RxDepth = depth;

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
        "[ShengTouch] GENI fwrev=0x%X proto=%u ifdis=0x%X depth=%u/%u width=%u\n",
        g_GeniDiag.FwRev, (g_GeniDiag.FwRev & FW_REV_PROTOCOL_MSK) >> FW_REV_PROTOCOL_SHFT,
        g_GeniDiag.IfDisable, g_TxFifoDepth, g_RxFifoDepth, width));

    // 1. Activate SE clock gating + IO outputs
    REG_WRITE(BaseAddress, SE_GENI_CGC_CTRL, DEFAULT_CGC_EN);
    REG_WRITE(BaseAddress, GENI_OUTPUT_CTRL, DEFAULT_IO_OUTPUT_CTRL_MSK);
    REG_WRITE(BaseAddress, GENI_FORCE_DEFAULT_REG, FORCE_DEFAULT);

    // 2. SE clock selection (keep whatever the boot firmware programmed)
    clkSel  = REG_READ(BaseAddress, SE_GENI_CLK_SEL);
    mClkCfg = REG_READ(BaseAddress, GENI_SER_M_CLK_CFG);
    if (pOrigClkSel) *pOrigClkSel = clkSel;
    if (pOrigMClkCfg) *pOrigMClkCfg = mClkCfg;
    g_GeniDiag.ClkSel  = clkSel;
    g_GeniDiag.MClkCfg = mClkCfg;

    if ((mClkCfg & 0x1) == 0) {
        // No divider enabled -> program 19.2MHz source with div 2, enable it
        mClkCfg = (2 << 4) | 0x1;
        REG_WRITE(BaseAddress, GENI_SER_M_CLK_CFG, mClkCfg);
        REG_WRITE(BaseAddress, SE_GENI_CLK_SEL, 0);
        g_GeniDiag.ClkSel  = 0;
        g_GeniDiag.MClkCfg = mClkCfg;
    }
    clkCtrl = REG_READ(BaseAddress, SE_GENI_CLK_CTRL);
    REG_WRITE(BaseAddress, SE_GENI_CLK_CTRL, clkCtrl | SER_CLK_SEL);

    // 3. FIFO (PIO) mode — no DMA, no GSI (keeps us away from SMMU/XPU paths)
    REG_WRITE(BaseAddress, SE_GENI_DMA_MODE_EN, 0);
    REG_WRITE(BaseAddress, SE_DMA_IF_EN, 0);
    REG_WRITE(BaseAddress, SE_FIFO_IF_DISABLE, 0);
    REG_WRITE(BaseAddress, SE_GSI_EVENT_EN, 0);
    REG_WRITE(BaseAddress, SE_IRQ_EN, 0xFFFFFFFF);
    REG_WRITE(BaseAddress, SE_GENI_M_IRQ_EN, 0xFFFFFFFF);
    REG_WRITE(BaseAddress, SE_GENI_M_IRQ_CLEAR, 0xFFFFFFFF);

    // 4. Watermarks (same values Linux uses in geni_se_init)
    REG_WRITE(BaseAddress, SE_GENI_TX_WATERMARK_REG, (g_TxFifoDepth - 3) & 0x3F);
    REG_WRITE(BaseAddress, SE_GENI_RX_WATERMARK_REG, (g_RxFifoDepth - 3) & 0x3F);
    REG_WRITE(BaseAddress, SE_GENI_RX_RFR_WATERMARK_REG, (g_RxFifoDepth - 2) & 0x3F);

    // 5. Word length 8 bit
    REG_WRITE(BaseAddress, SE_SPI_WORD_LEN, (8 - 4) & 0x3FF);

    // 6. Packing: 8bit words, 4 per 32bit FIFO entry, MSB first
    GeniSpiConfigPacking(BaseAddress, 8, g_BytesPerFifoWord, TRUE);

    // 7. Mode 0, CS0, hardware CS
    REG_WRITE(BaseAddress, SE_SPI_TRANS_CFG, 0);
    REG_WRITE(BaseAddress, SE_SPI_CPOL, 0);
    REG_WRITE(BaseAddress, SE_SPI_CPHA, 0);
    REG_WRITE(BaseAddress, SE_SPI_DEMUX_SEL, 0);
    REG_WRITE(BaseAddress, SE_SPI_DEMUX_OUTPUT_INV, 0);
    REG_WRITE(BaseAddress, SE_SPI_LOOPBACK, 0);

    g_GeniDiag.OutputCtrl = REG_READ(BaseAddress, GENI_OUTPUT_CTRL);
}

// ============================================================================
// Transfer (PIO / FIFO, interrupt-free polling)
//   - TX FIFO occupancy uses TX_FIFO_WC bits[27:0]  (was wrongly &0xFF)
//   - error bits (overrun/failure/illegal/cancel/abort) are detected now
// ============================================================================
NTSTATUS
GeniSpiTransfer(
    _In_ PVOID BaseAddress,
    _In_reads_bytes_opt_(TxLength) const UCHAR *TxBuffer,
    _In_ ULONG TxLength,
    _Out_writes_bytes_opt_(RxLength) UCHAR *RxBuffer,
    _In_ ULONG RxLength
)
{
    ULONG total, mCmd, spin, txPushed, rxGot;
    ULONG irqStatus, txWc, rxWc, word;
    NTSTATUS status = STATUS_SUCCESS;

    if (TxLength == 0 && RxLength == 0) {
        return STATUS_SUCCESS;
    }

    if (TxLength > 0 && RxLength > 0) {
        mCmd  = SPI_CMD_FULL_DUPLEX;
        total = (TxLength >= RxLength) ? TxLength : RxLength;
    } else if (TxLength > 0) {
        mCmd  = SPI_CMD_TX_ONLY;
        total = TxLength;
    } else {
        mCmd  = SPI_CMD_RX_ONLY;
        total = RxLength;
    }

    // Abort a stuck command from a previous attempt
    if (REG_READ(BaseAddress, SE_GENI_M_CMD0) & (0x1F << M_OPCODE_SHFT)) {
        REG_WRITE(BaseAddress, SE_GENI_M_CMD_CTRL_REG, M_GENI_CMD_ABORT);
        for (spin = 0; spin < 200; spin++) {
            if (!(REG_READ(BaseAddress, SE_GENI_M_CMD0) & (0x1F << M_OPCODE_SHFT))) {
                break;
            }
            KeStallExecutionProcessor(2);
        }
    }

    REG_WRITE(BaseAddress, SE_GENI_M_IRQ_CLEAR, 0xFFFFFFFF);

    REG_WRITE(BaseAddress, SE_SPI_TX_TRANS_LEN, TxLength);
    REG_WRITE(BaseAddress, SE_SPI_RX_TRANS_LEN, RxLength);

    REG_WRITE(BaseAddress, SE_GENI_M_CMD0, (mCmd << M_OPCODE_SHFT));

    txPushed = 0;
    rxGot    = 0;

    for (spin = 0; spin < 400000; spin++) {

        irqStatus = REG_READ(BaseAddress, SE_GENI_M_IRQ_STATUS);
        if (irqStatus & (M_CMD_DONE_BIT | M_ERR_BITS)) {
            break;
        }

        // ---- feed TX FIFO ----
        while (txPushed < total) {
            txWc = REG_READ(BaseAddress, SE_GENI_TX_FIFO_STATUS) & TX_FIFO_WC_MSK;
            if ((txWc + g_BytesPerFifoWord) > g_TxFifoDepth) {
                break;
            }

            word = 0;
            {
                PUCHAR p = (PUCHAR)&word;
                ULONG  b;
                for (b = 0; b < g_BytesPerFifoWord; b++) {
                    if (txPushed < TxLength && TxBuffer != NULL) {
                        p[b] = TxBuffer[txPushed];
                    } else {
                        p[b] = 0x00;    // padding clock-out byte
                    }
                    txPushed++;
                }
            }
            REG_WRITE(BaseAddress, SE_GENI_TX_FIFOn, word);
        }

        // ---- drain RX FIFO ----
        while (rxGot < total) {
            rxWc = REG_READ(BaseAddress, SE_GENI_RX_FIFO_STATUS) & RX_FIFO_WC_MSK;
            if (rxWc == 0) {
                break;
            }
            word = REG_READ(BaseAddress, SE_GENI_RX_FIFOn);
            {
                PUCHAR p = (PUCHAR)&word;
                ULONG  b;
                for (b = 0; b < g_BytesPerFifoWord; b++) {
                    if (rxGot < RxLength && RxBuffer != NULL) {
                        RxBuffer[rxGot] = p[b];
                    }
                    rxGot++;
                }
            }
        }

        KeStallExecutionProcessor(1);
    }

    // Final drain of whatever is left
    while (rxGot < total) {
        rxWc = REG_READ(BaseAddress, SE_GENI_RX_FIFO_STATUS) & RX_FIFO_WC_MSK;
        if (rxWc == 0) {
            break;
        }
        word = REG_READ(BaseAddress, SE_GENI_RX_FIFOn);
        {
            PUCHAR p = (PUCHAR)&word;
            ULONG  b;
            for (b = 0; b < g_BytesPerFifoWord; b++) {
                if (rxGot < RxLength && RxBuffer != NULL) {
                    RxBuffer[rxGot] = p[b];
                }
                rxGot++;
            }
        }
    }

    g_GeniDiag.IrqStatus = irqStatus;
    g_GeniDiag.SeStatus  = REG_READ(BaseAddress, SE_GENI_STATUS);
    g_GeniDiag.TxFifoWc  = REG_READ(BaseAddress, SE_GENI_TX_FIFO_STATUS) & TX_FIFO_WC_MSK;
    g_GeniDiag.RxFifoWc  = REG_READ(BaseAddress, SE_GENI_RX_FIFO_STATUS) & RX_FIFO_WC_MSK;

    if (irqStatus & M_ERR_BITS) {
        status = STATUS_DEVICE_DATA_ERROR;
    } else if (!(irqStatus & M_CMD_DONE_BIT)) {
        REG_WRITE(BaseAddress, SE_GENI_M_CMD_CTRL_REG, M_GENI_CMD_CANCEL);
        status = STATUS_IO_TIMEOUT;
    }

    REG_WRITE(BaseAddress, SE_GENI_M_IRQ_CLEAR, 0xFFFFFFFF);
    return status;
}

// ============================================================================
// Loopback self test: SE TX is internally wired back to RX, so this proves the
// command/FIFO/packing path without touching MISO/MOSI or the touch chip.
// ============================================================================
NTSTATUS
GeniSpiLoopbackTest(
    _In_ PVOID BaseAddress
)
{
    UCHAR tx[8];
    UCHAR rx[8];
    NTSTATUS status;

    tx[0] = 0xA5;
    tx[1] = 0x5A;
    tx[2] = 0x3C;
    tx[3] = 0xC3;
    RtlZeroMemory(rx, sizeof(rx));

    REG_WRITE(BaseAddress, SE_SPI_LOOPBACK, 1);
    status = GeniSpiTransfer(BaseAddress, tx, sizeof(tx), rx, sizeof(rx));
    REG_WRITE(BaseAddress, SE_SPI_LOOPBACK, 0);

    g_GeniDiag.LoopbackStatus = (ULONG)status;
    g_GeniDiag.LoopbackByte   = ((ULONG)rx[0] << 24) | ((ULONG)rx[1] << 16) |
                                ((ULONG)rx[2] << 8)  |  (ULONG)rx[3];

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
        "[ShengTouch] loopback status=0x%08X tx=A55A3CC3 rx=%02X%02X%02X%02X\n",
        status, rx[0], rx[1], rx[2], rx[3]));

    return status;
}
