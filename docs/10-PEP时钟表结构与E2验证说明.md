# PEP 时钟表结构逆向与 E2 最小验证说明

> 整理自 `12_PEP逆向分析/E1_PEP时钟表结构与补丁.md` 与 `13_PEP驱动构建/README_E2_首次上机.md`（仅保留技术分析与开源 ACPI 定义，不含专有二进制文件）。

---

## 一、PEP 时钟表结构（E1 逆向结论）

### 1. 表位置与结构体布局

在参考驱动（如 `qcpep8280.sys`）的 `.rdata`/`.data` 中，时钟表为一组步长 **`0x68` 字节**的结构体（GCC 去重后 218 条）：

```
偏移    内容
+0x00   union/类描述符指针（GCC 固定 0x1c69a8；cam/gpu/video/disp 各有自己的描述符）
+0x08   u32 name hash
+0x10   char* 时钟名                ← 可用于反查整张表
+0x18   ptr   父/子链表
+0x20   0
+0x28   u32 halt_reg 绝对地址       （GCC = 偏移 + 0x100000）
+0x30   u32 cfg_rcgr / base         （GCC 多数等于 halt & ~0xFFF；CAM 表中指向父 RCG cfg_rcgr）
+0x38   u32 enable_reg 绝对地址     （0 表示与 halt 同寄存器）
+0x40   u32 enable_mask             （0 表示 BIT(0)）
+0x48   ptr 共享描述符
+0x50   u32 索引
```

### 2. 多控制器时钟表统计

| 控制器 | 条目数（去重后） | 地址形态 |
|---|---|---|
| `GCC` | 218 | 偏移 + `0x100000`（GCC base） |
| `CAM_CC` | 88 | 绝对地址（camcc base `0xAD00000`） |
| `DISP_CC` | 51 | 绝对地址（dispcc base `0xAF00000`），带 `mdss_0_` 前缀 |
| `GPU_CC` | 22 | 绝对地址（gpucc base `0x3D90000`） |
| `VIDEO_CC` | 7 | 绝对地址（videocc base `0xAAF0000`） |

### 3. 语义验证与 SM8550 差异

用 Linux mainline `gcc-sc8280xp.c` 逐条对照 218 条 GCC 定义，195 条同名定义中：
- `+0x28` `halt_reg`：**195 / 195（100%）** 一致
- `+0x38` `enable_reg`：**195 / 195（100%）** 一致
- `+0x40` `enable_mask`（`0` ⇒ `BIT(0)`）：**191 / 195（97.9%）** 一致

对照 `gcc-sm8550.c`（111 个 branch）：
- 表内 218 条在 8550 上有定义 **67 条**：其中 **57 条**寄存器/掩码不同（分布：`qupv3 24`、`pcie 10`、`ufs 8`、`usb30 3`、`usb3 3`、`qmip 2`、`video 2`、`sdcc 1`、`gpu 1`、`disp 1`、`camera 1`），10 条本来就一致，151 条在 8550 上不存在。
- 另有 38 个 8550 时钟不在表内（如 `gcc_aggre_*_pcie_axi`、`gcc_pcie_0/1_phy_rchng`、`gcc_gp1..3`、`gcc_ufs_mem_phy_*` 等），短期需避免在 ACPI 中直接引用。

---

## 二、E2 最小 PEPD 固件与 ACPI 验证设计

为了让 Windows 识别最小化 PEP 设备而不一次性触发完整电源域校验失败，E2 分为两个阶段的 ACPI SSDT（源码位于 `src/uefi/Platform/Xiaomi/sm8550/AcpiTables/`）：

| 阶段 | ACPI 文件 | 定义特征 | 验证目标 |
|---|---|---|---|
| **E2a** | `SSDT-PEP0-stage1.asl` | `_HID "QCOM0617"`，**无 `_CID`** | 单独验证驱动与 INF/HID 能否在 SM8550 上加载 |
| **E2b** | `SSDT-PEP0.asl` | 增加 `_CID EisaId("PNP0D80")` | 验证 Windows PEPD（Power Engine Plugin）注册路径 |

### `_CRS` 中断来源

取自设备实测（`interrupts.txt` / `dmesg`）：
- `37` (`0x25`): `apps_rsc drv2` (GICv3 SPI)
- `161` (`0xA1`): `disp_rsc drv0`
- `538 / 539 / 540`: `tsens0 / 1 / 2`

> **已知风险**：若启动卡死或出现中断风暴，可在 `SSDT-PEP0.asl` 中把 `_CRS` 精简为仅保留 `37` 号中断后重新编译 `iasl -tc SSDT-PEP0.asl`。PEP 属于系统单例，建议优先使用 `fastboot boot` 临时引导测试，确认无 BugCheck 后再落盘。
