# Windows「Qualcomm(R) SPI Bus Device」逆向分析 —— PEP 依赖与 C0000001 根因

> 分析对象：`qcspi8380.sys`（Surface / 高通参考 SPI 总线驱动，版本 1.0.0.5877）
> 目标平台：小米平板 6S Pro（sheng / SM8550 / kalama），Windows 11 ARM64
> 分析方式：**纯静态**（设备不在手边，无实机联调）
> 分析副本：`11_SPI驱动逆向分析/driver_copy/`（从 `drivers/` 复制，原目录未改动）
> 日期：2026-11-11

---

## 0. 结论先行（TL;DR）

1. **`C0000001`（STATUS_UNSUCCESSFUL）不是 PEP 检查失败，而是"准备硬件"阶段拿不到一颗设备接口。**
   驱动在 `EvtDevicePrepareHardware`（`0x9A50`）里枚举 GUID `{8574A19C-…}` 的设备接口，
   列表为空时**直接把返回值初始化成 `0xC0000001` 并原样返回**（`0x10F28`，指令级证据见 §4）。

2. **PEP 依赖不在导入表里，而是运行时按私有 GUID 找设备、再发 IOCTL。**
   导入表只有 `ntoskrnl/HAL/WPP/WDFLDR` 四家，**一个 PEP 符号都没有**——
   所以"在导入表里删掉 PEP 调用"这种改法从原理上就无从下手。

3. **上一轮所谓"剔除 PEP 检测"，实际只改了 8 个字节**：把 `RVA 0x12368`（性能状态投票函数）
   的头两条指令换成 `mov w0,#0; ret`。全文件其余代码**一个字节都没动**（字节级差分见 §6）。
   这条路走不通是必然的：它只砍掉了"投票"，没解决"时钟/电源/接口"从哪来。

4. **真正的三座山**：PEP 设备接口 `{55BECA03-…}`、SPB/QUP 服务接口 `{8574A19C-…}`、
   以及 `PoFx` 组件性能状态注册。三者都依赖同一套高通平台栈（`qcpep.sys` 等），
   在只装了半套驱动的 WoA 上不可能同时满足。

5. **对比 Linux**：`spi-geni-qcom` 的电源模型是 `clk + interconnect + pinctrl`（全部来自 DT），
   **没有 PEP 这个概念**。Windows 侧这三件事被 PEP/ACPI 收走了，所以"照 Linux 删检查"
  等于把电源与时钟一起删了——这就是为什么剔除检查后仍然起不来。

---

## 1. 分析环境与方法（可复现）

| 项 | 说明 |
|---|---|
| 工具 | Python 3.14 + `pefile` + `capstone`（均为 pip 安装） |
| 脚本 | `analysis/pe_info.py`、`strings_dump.py`、`guid_scan.py`、`disasm.py`、`callers.py`、`xref.py` |
| 函数边界 | 直接解析 `.pdata`（`RUNTIME_FUNCTION` 表），共 **331 个函数**，不依赖符号 |
| 导入解析 | 解析 IAT 槽位 RVA，反汇编里用 `adrp/ldr` 的地址推导把调用点还原成 `dll!函数` |
| 补丁对比 | 与 `drivers/…bak/qcspi8380.sys`（162 032 B，带 WHQL 签名）逐字节差分 |

常用命令：

```bash
PY="C:/Python314/python.exe"
$PY analysis/pe_info.py  driver_copy/qcspi8380.sys          # 头部/节/导入
$PY analysis/guid_scan.py driver_copy/qcspi8380.sys         # 内嵌 GUID
$PY analysis/disasm.py   driver_copy/qcspi8380.sys 0x9A50   # 单函数反汇编（带 IAT/GUID 注解）
$PY analysis/disasm.py   driver_copy/qcspi8380.sys --scan analysis/function_imports_8380.txt
$PY analysis/callers.py  driver_copy/qcspi8380.sys 0x10F28  # 找调用者
```

---

## 2. 驱动画像

```
FILE        qcspi8380.sys   143 240 B（当前，已重签）/ 162 032 B（原始，带 WHQL 证书）
Machine     ARM64 (0xAA64)         Subsystem  Native (1)
TimeStamp   2024-10-29 11:26:36 UTC  Linker 14.38 (VS2022)
Version     1.0.0.5877               PDB: Z:\b\WP\spi\rel\10.9\ARM64\Release\qcspi8380.pdb
Framework   KMDF 1.23（WDFLDR）+ SPBCx 客户端（INF: Dependencies = SpbCx）
```

节布局（`.text` 0x1EED8 字节，另有 `PAGE` / `INIT` 两个可分页节）：

| 节 | VA | VSize | 用途 |
|---|---|---|---|
| `.text` | 0x1000 | 0x1EED8 | 常驻代码 |
| `.rdata` | 0x20000 | 0xA8C | GUID、常量、WPP 控制块 |
| `.data` | 0x21000 | 0x550 | 全局/上下文 |
| `PAGE` | 0x23000 | 0xB5C | 可分页代码（初始化辅助） |
| `INIT` | 0x24000 | 0x86A | 可丢弃初始化 |

**导入表只有 43 个函数**，其中与电源/总线相关的是：

```
ntoskrnl: IoGetDeviceInterfaces / IoGetDeviceObjectPointer / IoGetDevicePropertyData
           PoFxRegisterComponentPerfStates / PoFxIssueComponentPerfStateChange
           PoFxQueryCurrentComponentPerfState
           MmMapIoSpaceEx / MmAllocateContiguousMemorySpecifyCache / MmGetPhysicalAddress
           MmMapLockedPagesSpecifyCache / ZwCreateFile / ZwReadFile / ZwQueryInformationFile
HAL:       KeStallExecutionProcessor / KeQueryPerformanceCounter
```

> **关键判断**：没有 `Pep*`、没有 `Gsi*`、没有 `Smmu*` 导入。
> 这说明它是**通过"设备接口 + IOCTL"间接**向平台要资源，这也是为什么单纯删代码删不掉依赖。

---

## 3. 私有接口 GUID（交叉比对结果）

驱动内嵌 8 个 GUID（另有若干是 WPP 控制块/WMI，不计）。用它们在**工作区其他高通驱动**里做字节匹配，
得到可信的归属推断：

| GUID | 出现于 | 用途推断 | 置信度 |
|---|---|---|---|
| `{55BECA03-BA2C-4FBC-9EFC-EE8ECA56F0C7}` | **qcpep8150.sys**、qcsmmu8150、qcsubsys8150、qcdxkm8150、qcqdss8150、qcspi8280/8380、qci2c8280 | **PEP 电源管理接口**（qcspi 打开它做电源/时钟投票） | 高 |
| `{8574A19C-C3C0-4818-9C71-175657A5A9BC}` | qcgpi8150、qci2c8150、qcspi8150、qci2c8280、qcspi8280/8380 | **SPB/GPIO 家族的公共资源服务接口**（SE/时钟/配置） | 中高 |
| `{78C34FC8-104A-4ACA-9EA4-524D52996E57}` | qcspi8150、qcadc8150、qcspi8280/8380、OpenCL.dll | **设备属性集 GUID**（`0x6050` 把它作为 `IoGetDevicePropertyData` 的 `PropertyGuid` 传入） | 中 |
| `{A473BA26-5F2E-4946-ACBC-863DB21B7D25}` | qcspi8150、qcgpi8150、qcspi8280/8380 | WMI/诊断（配合 `IoWMIRegistrationControl`） | 低 |
| `{CE0458F5-EE40-403A-AF35-A3E7FACC2BD0}` | qcspi8150/8280/8380 | WPP/ETW 控制 | 低 |
| `{91D83FC5-3D6F-4E6D-B69E-0EA26CD382E7}` | nt36xxx.sys、qcgpio、UsbNcmFn 等 | 无关（通用驱动常见 GUID） | — |

> 结论：**"PEP 依赖"在二进制里表现为 `{55BECA03-…}` 这个接口**；
> 而**"起不来"的第一现场是 `{8574A19C-…}` 接口枚举为空**。

---

## 4. 设备启动路径（逐函数，含指令级证据）

### 4.1 总览

```
DriverEntry (0x1DE20)
   └─ WdfVersionBind / EvtDriverDeviceAdd（注册 SPBCx 控制器）
        └─ EvtDevicePrepareHardware = 0x9A50   ← 3 个参数（Device, RawRes, TranslatedRes）
             0x6050  读设备属性（IoGetDevicePropertyData + {78C34FC8-…}）
             0x5C58  解析资源（Memory 0xA90000 / Interrupt）
             0x7318  MmMapIoSpaceEx(SE 寄存器窗口)
             0x5368  MmAllocateContiguousMemorySpecifyCache(0x10000) + MmGetPhysicalAddress  ← 64KB DMA 缓冲
             0x6650  控制器初始化（SE 配置）
             0x10F28 枚举 {8574A19C-…} 设备接口  ← ★ 失败即 0xC0000001
             0x9D64  …后续（PEP 打开 0x1D8C0、PoFx 注册 0x11F40）
```

> 标注：`0x9A50` 是准备硬件、`0x7318` 是 MMIO 映射、`0x5368` 是 64 KB DMA 缓冲、
> `0x10F28` 是接口枚举 —— 这四条有直接的导入/常量/返回值证据；
> `0x5C58`（资源解析）、`0x6650`（控制器初始化）的位置由调用顺序推断，语义未逐条验证。

### 4.2 `0x10F28`：`0xC0000001` 的字面来源

```
0x10F48   mov  w8, #-0x3fffffff     ; 0xC0000001 = STATUS_UNSUCCESSFUL
0x10F4C   str  w8, [sp, #0x10]      ; 返回值先默认成失败
...
0x10FDC   adrp x8, #0x20000
0x10FE0   add  x0, x8, #0x2d0       ; &GUID {8574A19C-…}
0x10FE8   ldr  x8, [x8, #0x78]      ; IoGetDeviceInterfaces
0x10FEC   blr  x8
0x10FF4   str  w8, [sp, #0x10]
0x11000   b.lt 0x11024              ; 枚举失败 → 保持 0xC0000001
0x11024   mov  w8, #-0x3fffffff     ; ← 空列表也走这里，再次写死 0xC0000001
0x111A4   ldr  w0, [sp, #0x10]
0x111B0   ret
```

**逐条对得上的三个特征**：默认值就是 `0xC0000001`；枚举失败/列表为空都返回它；
调用点 `0x9BEC` 在准备硬件函数里，返回值 `< 0` 直接跳错误出口（`0x9C0C` → `0x9D90`），
**不再继续初始化**——于是设备管理器显示"该设备无法启动 (代码 10) / 问题状态 C0000001"。

### 4.3 `0x1D2D0`：PEP 接口的打开方式

```
IoGetDeviceInterfaces(&{55BECA03-…}, NULL, 0, &list)
RtlInitUnicodeString(&us, list[0])
IoGetDeviceObjectPointer(&us, FILE_READ_DATA, &FileObject, &DeviceObject)
```

调用者 `0x1D8C0` 在打开失败时只做 WPP 记录（消息号 0x1b），随后继续/退出——
说明**PEP 缺失在旧版本里被容忍**，真正致命的是 4.2 那条。这也解释了一个现象：
"把 PEP 相关代码 patch 掉之后设备节点依然报错"，因为报错点根本不在 PEP 那一支。

### 4.4 `0x11F40` / `0x12368`：PoFx 组件性能状态

```
0x11F40: PoFxRegisterComponentPerfStates(...)   ← 注册组件（需要 PEP 提供 perf states）
0x12368: PoFxIssueComponentPerfStateChange(...) / PoFxQueryCurrentComponentPerfState(...)
```

---

## 5. 数据/固件来源

| 来源 | 位置（反汇编证据） | 说明 |
|---|---|---|
| SE 配置映像 | `0xFA70` 读注册表 `Resources\SPIBinaryPath`、`QSPIBinaryPath` | 指向 `C:\Windows\System32\drivers\BSRC_SPI.bin` |
| BSRC 文件本体 | `0x1CC00` 用 `\DosDevices\` + `ZwCreateFile/ZwReadFile` | 53 556 B，魔数 `41 65 6f 42`（"AeoB"），内含 `\_SB.SPI1`、`DEVICE`、`COMPONENT` 等字符串，是一张**按 ACPI 路径索引的寄存器配置表** |
| 设备名格式 | `0xF710` 引用宽字符串 `QUP_%d_SE_%d` | 用 QUP/SE 索引拼设备名 |
| DMA 缓冲 | `0x5368` 分配 `0x10000`(64 KB) 连续内存 | 与 Linux 侧 `63 KB/块` 的固件分块量级一致 |

---

## 6. 上一轮补丁到底改了什么（字节级证据）

把当前 `qcspi8380.sys` 与 `.bak`（原始、带 WHQL 证书）逐字节比对，**全部差异只有两类**：

| 文件偏移 | 内容 | 性质 |
|---|---|---|
| `0x148`、`0x19C`、`0x22A00+` | 校验和、安全目录、证书区 | 重签名必然产生 |
| **`0x11768`–`0x1176F`（8 字节）** | 见下 | **唯一的代码改动** |

```
原始 (bak):  7F 23 03 D5  FD 7B BF A9   →  pacibsp ; stp x29,x30,[sp,#-0x10]!
补丁 (now):  00 00 80 52  C0 03 5F D6   →  mov w0, #0 ; ret
```

文件偏移 `0x11768` 对应 **RVA `0x12368`**，正是 §4.4 那个"性能状态投票/查询"函数的入口。

> 也就是说：所谓"反编译剔除 PEP 检测"，**实际只把这个函数改成"永远返回成功"**。
> 它既没有删除 PEP 接口打开（`0x1D2D0`），也没有处理接口枚举（`0x10F28`），
> 更没有给 SE 提供时钟/电源。所以：
> - 设备节点可能"看起来更绿"，但传输一定失败；
> - 而现在连启动都过不了，是因为 `{8574A19C-…}` 接口不存在（§4.2）。

**顺带说明为什么这类 patch 很危险**：该驱动每个函数都以 `pacibsp` 开头（ARM64 指针认证），
改函数入口会破坏 PACIASP 与 `autibsp` 的配对语义。虽然本函数已整体 `ret` 掉不触发配对，
但同样的手法用在别的函数上（有多个返回点、异常展开表 `.pdata` 仍指向旧代码）会随机蓝屏。
这也是"改一处、崩另一处"的常见来源。

---

## 7. 为什么"剔除 PEP"注定失败：五个不可绕过的点

即使把 `{55BECA03-…}` 那段彻底 NOP 掉，qCSPI 仍然需要下列东西才能发出一笔 SPI：

| # | 依赖 | 谁提供 | 缺了会怎样 |
|---|---|---|---|
| 1 | **SE 分支时钟**（GCC `0x152008` bit0/bit21/bit20/bit19/bit18） | PEP/clock 投票 | 寄存器能读写，但一发包就超时 |
| 2 | **互连带宽投票**（RPMh/NOC） | PEP | DMA 访问 SRAM 卡死或极慢 |
| 3 | **SE 配置映像 BSRC_SPI.bin 的时序语义** | 与 SE 固件版本配套 | 配置错位 → `M_CMD_FAILURE` |
| 4 | **64 KB 连续内存的物理地址 → IOMMU 域** | SMMU（`qcsmmu` 也依赖 PEP） | DMA 地址无效 → `M_CMD_OVERRUN`/超时 |
| 5 | **PoFx 组件性能状态** | PEPD（ACPI `_DSD` + PEP 设备） | 注册失败/投票无效，电源态进不去 D0 |

所以这个驱动的正确理解是：**它不是"SPI 控制器驱动"，而是"高通平台栈的一个上层消费者"**。
在缺 `qcpep` / `qcsmmu` / QUP 服务驱动的 WoA 上，它天然起不来——这与触控芯片无关。

---

## 8. 与 Linux 侧对照（`spi-geni-qcom` / `geni-se`）

> 说明：本次未联网，以下按上游 v6.12 驱动结构描述，函数名与顺序为公开实现，
> 细节以实机源码为准（工作区里有 `spi-geni-qcom.ko.zst`，需要时可解压核对）。

### 8.1 Linux 的资源模型

```
spi_geni_probe()
 ├─ devm_platform_ioremap_resource()        → SE 寄存器窗口（0xA90000，0x4000）
 ├─ geni_se_probe(dev, base, &se)
 │    ├─ se->clk        = devm_clk_get(dev, "se")        ← GCC 直接给
 │    ├─ se->pinctrl    = devm_pinctrl_get(dev)          ← TLMM 直接给
 │    ├─ se->icc_paths[GENI_TO_CORE] = devm_icc_get(dev, "qup-core")   ← RPMh/NOC
 │    └─ se->icc_paths[CPU_TO_GENI] = devm_icc_get(dev, "qup-config")
 ├─ geni_se_init()                          → 复位 SE、清中断、配默认 packing
 └─ request_irq() / dma 通道

geni_se_resources_on()   ← 每次传输前
 ├─ icc_set_bw(qup-core, …)      // 带宽投票
 ├─ icc_set_bw(qup-config, …)
 ├─ clk_prepare_enable(se->clk)  // 开时钟
 └─ pinctrl_select_state(default) // 引脚

geni_se_resources_off()  ← 传输后反向
```

关键点：**Linux 里"电源/时钟/引脚"是三套独立、在内核里可直接调用的框架**，
DT 里写好 `clocks`、`interconnects`、`pinctrl-0` 就完事，**没有"特权 VM 投票"这一层**。

### 8.2 能力映射表

| 能力 | Linux | WoA（qcspi8380） | 差异后果 |
|---|---|---|---|
| SE 寄存器 | `ioremap` 直接访问 | `MmMapIoSpaceEx` 直接访问 | ✅ 一致（两者都证明 0xA90000 可访问） |
| 时钟 | `clk` 框架 → GCC | **PEP 投票** | WoA 缺 PEP = 无时钟 |
| 互连带宽 | `icc` 框架 → RPMh | **PEP 投票** | 同上 |
| 引脚 | `pinctrl` → TLMM | ACPI `GpioIo` + `pinctrl` 由固件预设 | 本机必须靠 UEFI 预设 |
| 复位 | SPI 软复位（`0x1FB43E`） | 同 | ✅ 一致 |
| 传输 | FIFO PIO / GSI DMA | FIFO PIO / SE DMA（64 KB 连续内存） | 需要 IOMMU |
| 电源态 | runtime PM | `PoFx` + PEPD 组件 | 缺 PEPD 注册失败 |
| 配置表 | DT 属性 | `BSRC_SPI.bin`（ACPI 路径索引） | 需要正确版本 |

> **一句话**：Linux 能通，不是因为它"绕过了 PEP"，而是因为**它的 PEP 就是 clk+icc+pinctrl**；
> Windows 侧这三者被收进 PEP/ACPI 后，删掉 PEP 调用等于同时删掉电源。

---

## 9. 四条路线评估

### 路线 A（推荐）：继续自研 SPB 直驱（`ShengTouchDirect`）

- **为什么可行**：已实测 SE 窗口 `0xA90000` 在 Windows 下可读写（`FW_REV=0x102`），
  `GCC 0x152008` 可写，UEFI v98 已把 GPIO44-47 mux 到 `qup1_se4` 并实机 readback 通过。
- **要补的**：把 §7 的 5 条依赖压到最小——时钟在驱动里直接写 GCC、引脚/复位交给 UEFI、
  DMA 改用「PIO + 小批量」避开 IOMMU，配置序列参考 BSRC/`SPI.efi` 而不是照抄。
- **代价**：性能不如 DMA（760 B/帧 @ ~100 Hz 用 PIO 完全够）；要自己维护。

### 路线 B：写一个「假 PEP」miniport

- 让 `qcspi` 的 `{55BECA03-…}` 有设备可开、IOCTL 有响应。
- **必须先逆出 IOCTL 码**：在 `0x1D620 / 0x1D378 / 0x1C630` 里找 `movz/movk` 拼出的
  控制码 dword（或临时把 IOCTL 码写进注册表/WPP 打印）。
- **风险**：`PoFxRegisterComponentPerfStates` 还需要真实 PEP 的 perf-state 表；
  只做 IOCTL 壳子可能仍卡在 §4.4。工作量 ≥ 路线 A，收益不确定。

### 路线 C：把 `SPI.efi` 当"标准答案"

`edk2-msm/Platform/EFI_Binaries/Drivers/sm8550/SPI/SPI.efi`（53 KB，无导入表）
是高通自家的 QUP SPI 实现，**不依赖 PEP**（UEFI 阶段时钟/引脚由固件管）。
用它反推 SE 初始化序列（时钟分频、packing、M 命令、FIFO 水位）比继续猜快得多。
但它只能在 UEFI 阶段跑，**不能替代 Windows 运行时驱动**——定位是"参考实现"。

### 路线 D：补齐完整高通平台栈（qcpep + qcsmmu + QUP 服务）

理论上最"正统"，实际需要完整的 PEPD ACPI 描述（几百行 `_DSD`/资源表）与配套驱动签名，
投入产出比最差，且与当前"只求触控可用"的目标不匹配。

---

## 10. 待验证清单（设备回来后 20 分钟内可完成）

1. **确认绑定的是哪份 INF**：`pnputil /enum-devices /connected /drivers`，
   看 `Qualcomm(R) SPI Bus Device` 的 `InfName` 与 `Problem Code`。
2. **确认 ACPI HID 是否对得上**（重要疑点）：
   工作区 `02_ACPI表与设备树/sheng_dsdt_v42.dsl` 里写的是 `_HID = "QCOM060E"`，
   而 INF 绑定的是 `ACPI\QCOM0C0E`——**两者不一致**。
   若固件里确实是 `QCOM060E`，那这台设备是靠"强制安装"绑上的，资源/属性可能没按预期下发，
   本身就能解释一部分启动失败。（先 `!acpikd` 或 `acpidump` 确认当前 DSDT 的 HID。）
3. **确认哪个接口缺失**：用 SetupAPI 按 GUID 枚举（PowerShell 脚本见
   `analysis/check_interfaces.ps1`），分别查 `{8574A19C-…}` 与 `{55BECA03-…}`：
   - 前者为空 → §4.2 成立，`C0000001` 就是它；
   - 前者在、后者不在 → 卡在 PEP，需走路线 B。
4. **确认时钟是否真开着**：读 GCC `0x152008`（本机已知 bit26/21/20/19/18 曾为 1），
   以及 SE `GENI_FW_REVISION_RO(0x68)` 是否 `0x102`。
5. **确认 DMA/IOMMU**：若后续走到传输，抓 `M_IRQ_STATUS` 的 overrun/failure 位。

---

## 11. 附：关键函数地址表

| RVA | 作用 | 证据 |
|---|---|---|
| `0x9A50` | `EvtDevicePrepareHardware`（推断，3 参数 + 资源/映射/错误返回模式） | 无 `bl` 调用者；在 `.rdata:0x20190` 的函数指针表首项被引用 |
| `0x6050` | 读设备属性（`IoGetDevicePropertyData` + `{78C34FC8-…}`） | 导入 + GUID 注解 |
| `0x5C58` | 资源解析（Memory/Interrupt） | 调用点 `0x9B3C` |
| `0x7318` | `MmMapIoSpaceEx` 映射 SE 窗口 | 导入注解 |
| `0x5368` | 分配 64 KB 连续内存 + 物理地址（DMA） | `mov x0,#0x10000` + 导入 |
| `0x6650` | 控制器初始化辅助 | 调用点 `0x9BC4` |
| **`0x10F28`** | **枚举 `{8574A19C-…}`；失败返回 `0xC0000001`** | **`mov w8,#-0x3fffffff`** |
| `0x10AB0` | 逐个接口探测（`ZwReadFile`） | 导入注解 |
| `0x1D2D0` | 打开 `{55BECA03-…}`（PEP）接口 | `IoGetDeviceInterfaces`+`IoGetDeviceObjectPointer` |
| `0x1D8C0` | PEP 初始化包装（失败仅 WPP 0x1b） | 调用点 `0x1D8E0` |
| `0x1D620` / `0x1D378` / `0x1C630` | 对 PEP 设备的 IOCTL 辅助 | 均以 DeviceObject 为参数 |
| `0x11F40` | `PoFxRegisterComponentPerfStates` | 导入注解 |
| **`0x12368`** | **性能状态投票/查询 —— 上一轮被 patch 成 `mov w0,#0; ret`** | 字节差分 `0x11768` |
| `0xF710` | 拼 `QUP_%d_SE_%d` 设备名 | 宽字符串 xref |
| `0xFA70` | 读注册表 `Resources\SPI/QSPIBinaryPath` | 宽字符串 xref |
| `0x1CC00` | `\DosDevices\` + `ZwCreateFile/ZwReadFile` 读 BSRC bin | 宽字符串 xref |

---

## 12. 资产清单

```
11_SPI驱动逆向分析/
├─ driver_copy/                     驱动副本（qcspi8380/8280 + inf + BSRC_SPI.bin）
├─ analysis/
│  ├─ pe_info.py  strings_dump.py  guid_scan.py
│  ├─ disasm.py   callers.py       xref.py
│  ├─ function_imports_8380.txt     331 个函数的导入/GUID 引用总表
│  ├─ strings_qcspi8380.txt         字符串全量
│  └─ check_interfaces.ps1          实机枚举设备接口（待用）
├─ 分析报告_Windows_SPI总线驱动与PEP依赖.md   ← 本文
└─ README.md
```

> 本目录为**独立分析副本**，未修改 `drivers/`、`10_驱动/`、`sheng-woa/` 等任何其他工作路径。

---

## 附录 A：供体链为什么在 SM8550 断掉

WoA 移植能否借用驱动的真实规律 —— **不是"找相近的手机"，而是"找一颗有 Windows 版本的同代硅"**：

| 手机 SoC | Windows 对应 | 结果 |
|---|---|---|
| SDM845 | Snapdragon 850 | 几乎同 die，仅频率不同 → 米 8 / 一加 6 是支持最好的机型 |
| SM8150 | 8cx Gen1（SC8180X）+ Surface Duo 项目 | 小米平板 5 的 8150 驱动包由此而来 |
| SM8250 / SM8350 | 无直接对应 | `qcspi8280/8380` 系靠 8cx 那套改出来，残缺较多 |
| **SM8550（8 Gen 2）** | **无** | **没有 Windows SKU → 没有 BSP → 没有 PEP** |
| SM8750（8 Elite） | X Elite（X1E80100，Oryon）同代 | 已有移植，属"同代 Oryon"内移植，距离近 |

时间线：高通 PC 产品线在 **8cx Gen3（SC8280XP，2022）之后直接跳到 Oryon（X Elite，2024）**，
中间正好是 8 Gen 2 / 8 Gen 3 的窗口 → 这两代移动 SoC 从未有 Windows 版本。

驱动命名可作探针：`qcspi8150 / qcspi8280 / qcspi8380` 对应 SM8150 / SM8250 / SM8350；
**出现 `qcpep8550.sys` 才说明有 SM8550 的 Windows SKU 存在过**。目前最高只到 8380。

## 附录 B：PEP 的真实架构 = 通用引擎 + ACPI 数据

对 `qcpep8150.sys`（2.29 MB）的静态检查结论：

```
内部路径：
  Framework/PEP/src/acpi/AcpiObject.c
  Framework/PEP/src/Pep_AcpiParser.c

报错文本：
  "Failed in AcpiObject, while parsing own data"
  "resources defined under Component scope in ACPI"
  "resources defined under Device scope in ACPI"

通用枚举：
  POWERDOMAIN_ENABLE / DISABLE / ENABLE_HW_CTL
  RAIL_VOLTAGE_LEVEL_OFF / RETENTION / SVS_MIN / SVS / SVS_HIGH ...
  ConvertLdoToRpmhResource / AggregateLdoResourceVotes / ProcessAggregatedLdoVotes
```

含义：**投票聚合是通用代码，SoC 拓扑（电源域树、LDO→RPMh 映射、corner 表）来自 ACPI 描述**。
扩展 INF（`qcpepextension8150.inf`）只有 24 行，仅注册 `VID_QCOM&PID_0519&SID_0001` 的 PPM 组件，不带 SoC 数据。

推论：

1. 移植 PEP 的工作性质是**写/翻译 ACPI 描述**，不是逆向 2.2 MB 驱动；
2. 真正值钱的资产是**一份能跑通的 DSDT/SSDT**，不是 `.sys`；
3. ACPI 里的 schema 是高通私有格式（`AcpiObject` 的 "own data"），只能靠样本反推；
4. 版本需对齐（`rel\10.5` / `10.9`），混用会报 `parsing own data` 失败；
5. **PEP 是系统单例**，CPU 的 PPM 也挂在上面 —— 不存在"只实现 QUP 需要的那几条"的半吊子做法。

SM8550 的数据源其实齐备：`02_ACPI表与设备树/dump.dts`（1.4 MB）中有
power-domain 36 处、clock-controller 16 个、interconnect 185 处、regulator 849 处、epss 2 处。

## 附录 C：抛掉 PEP 之后，"可用性"的天花板

前提：不实现 PEP，用自研驱动绕开 QUP 官方栈，靠 UEFI 预设引脚/时钟。

| 能力 | 无 PEP | 说明 / 绕法 |
|---|---|---|
| 开机进桌面 | ✅ | 现状 |
| UFS 存储 | ✅ | 走标准 UFS 协议 |
| USB 键鼠 / U 盘 | ✅ | XHCI over PCIe |
| 显示 | ✅（无加速） | UEFI framebuffer；GPU 加速需 Adreno 驱动 + 电源域，无解 |
| 触控 | ⚠️ 需自研 | 路线 A：直接操作 `0xA90000`，不需要 PEP |
| 内置 WiFi / 蓝牙（WCN7850） | ❌ | 需 PCIe 链路电源域 + 固件加载 |
| 内置音频（WCD9385 / SoundWire） | ❌ | 需 LPASS/ADSP 电源域 |
| 睡眠 / 现代待机（S0ix） | ❌ | S0ix 由 PEP 实现 → 必须禁用睡眠 |
| CPU 基础变频 / 空闲核休眠 | ✅ | **实测可用**：Windows 原生 PPM 能升降频，空闲核正常休眠 |
| CPU boost（越过 nominal） | ❌ | 越过 nominal 需要跨核/跨集群协调 + 电压电流投票，这部分是 PEP 的职责 |
| 热管理投票（thermal zone） | ❌ | 无 PEP 时没有主动降档通道，靠硬件自身保护 |
| 电池 / 充电 | ⚠️ | 取决于 PMIC 驱动，多数需 PEP |

> **更正（2026-11-11，实机反馈）**：早期版本把"无 PEP"写成"无 DVFS / 无 C-state"，这是错的。
> Windows 的处理器电源管理有 **PEP 无关的基础路径**（固件提供的性能控制 + PSCI 空闲），
> 因此降频、核休眠都正常；PEP 缺的是 **nominal 以上那一段**（boost/超频）以及跨域协调。
> 表现就是"大核上不去很高，但整机该省电的时候还是会省电"。

**结论**：无 PEP 的可用性天花板 = **一台必须插电的、能用 USB 键鼠、能上网（USB 网卡）、能触控的桌面终端**，
性能上限停在 nominal（无 boost），但日常负载体感接近正常。
做不到"平板形态"的可用（电池、睡眠、内置音频、内置无线）。

替代方案：网络用 USB 网卡 / 手机 USB 共享；音频用 USB 声卡；键鼠用 USB。
全部绕开需要电源域的外设，是这个方案能成立的关键。
