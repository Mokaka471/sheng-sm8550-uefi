# UEFI 改动补丁

`PlatformBm.patch` 是 `Platform/RenegadePkg/Library/PlatformBootManagerLib/` 下
`PlatformBm.c` 与 `PlatformBootManagerLib.inf` 的本地改动全集（约 3900 行）。

**2026-11-08 重新导出**，已包含触控引脚的正确配置。

## 应用

```bash
git clone <edk2-msm 分支>
cd edk2-msm
git apply /path/to/PlatformBm.patch
```

---

## 补丁里真正有用的部分

### 1. 触控引脚 mux（核心，已实机验证）

```c
#define TLMM_BASE         0x0F100000          /* 注意：不是 0x0F000000 */
#define GPIO_CFG(pin)     (TLMM_BASE + (pin) * 0x1000)
#define GPIO_INOUT(pin)   (TLMM_BASE + (pin) * 0x1000 + 0x04)

/* GPIO44..47 -> qup1_se4 : mux=1, drv=2, 无上下拉 */
MmioWrite32 (GPIO_CFG (44), 0x00000084);   /* MISO */
MmioWrite32 (GPIO_CFG (45), 0x00000084);   /* MOSI */
MmioWrite32 (GPIO_CFG (46), 0x00000084);   /* CLK  */
MmioWrite32 (GPIO_CFG (47), 0x00000084);   /* CS   */

/* GPIO24 复位：输出，先拉低再拉高 */
MmioWrite32 (GPIO_CFG (24),   0x00000243); /* gpio, pull-up, 2mA, OE */
MmioWrite32 (GPIO_INOUT (24), 0x00000000);
/* 15 ms */
MmioWrite32 (GPIO_INOUT (24), 0x00000002); /* 输出高 = 出复位 */
```

实机输出（v98）：

```
[TCH] T3: readback 44=0x84 45=0x84 46=0x84 47=0x84
[TCH] T4: GPIO24 CFG=0x243 IO=0x3
```

### 2. 按键修复（与触控无关，通用）

`HookedStartImage` 原来对**任何** `StartImage` 都拆掉 SPMI 按键定时器并还原 ConIn，
导致一进图形 Boot Menu 音量键/电源键全失效。改为用 `IsOsLoader()` 按 DevicePath 判断，
只对真正的 OS loader 做清理。

### 3. 内存映射修正（**不在补丁里**）

`Platform/Xiaomi/sm8550/Library/` 在仓库里是未跟踪目录，无法生成 diff，需要手工改：

```c
/* SM8550 TLMM 在 0x0F100000，4 MB 覆盖全部 214 个引脚 */
{"TLMM", 0x0F100000, 0x00400000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
```

> 原来的三分块写法（`TLMM_WEST 0x0F100000` / `SOUTH 0x0F500000` / `NORTH 0x0F900000`）
> 是从 SM8250 抄的。WEST 那块地址恰好是对的，但**不要**把它改成 `0x0F000000`——
> 那个地址在硬件上不存在，访问即总线中止。

---

## 补丁里**不要用**的部分

这些是排错过程中留下的实验代码，已经证伪：

| 代码 | 问题 |
| :--- | :--- |
| `TouchSpiSelfTest()` 里对 `0x2004 / 0x2008` 的写 | `0xA92000` 页不存在 → `Data abort` |
| `TouchSpiSelfTest()` 里的时钟强制使能 | 只开分支不配源频 → QUP 总线挂死 → 看门狗复位 |
| `GunyahProbe()` / `TouchScmRead/Write()` | 基于错误地址的探测，结论已作废 |

如果只想要一个稳定的「配好引脚就交给 Windows」的 UEFI，
把 `TouchDiagAll()` 里 SPI 段和 Gunyah 段删掉即可（v98 就是这样）。

---

## 编译

```bash
./build.sh --device sheng --toolchain GCC5 --skip-rootfs-gen
```

产物校验技巧：**FD 是压缩的，`grep` 字符串搜不到**，要查
`workspace/Build/sheng/RELEASE_GCC5/AARCH64/BdsDxe.efi`。

另外，`-Werror` 下如果删掉了某函数的调用点，记得给它加
`__attribute__ ((unused))`，否则会因 `unused-function` 编译失败。
