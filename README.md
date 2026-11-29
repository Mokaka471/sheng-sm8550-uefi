# 小米平板 6S Pro（`sheng` / SM8550）UEFI 引导与 WoA 移植归档

本仓库整理归档了 **Xiaomi Pad 6S Pro 12.4（代号 `sheng`，SoC `SM8550` / 骁龙 8 Gen 2）** 到目前为止的 **UEFI 引导移植源码、ACPI 表、核心补丁集、Windows 侧自研驱动/分析工具以及踩坑与逆向技术文档**。

> [!IMPORTANT]
> **核心技术更正（2026-11-08）**
> 早期测试曾误判「整块 TLMM 被 hypervisor 封锁」。后续核实：SM8550 的真实 TLMM 基址为 **`0x0F100000`**（而非 `0x0F000000`），HLOS 侧一直可自由读写；此前 SPI 超时是因为 MOSI/CS 的 mux 值误配为 13。修正为 `0x0F100000` + `0x84`（`mux=1` → `qup1_se4`）后，UEFI v98 已在真机完成引脚配置与回读验证：
> ```
> [TCH] T3: readback 44=0x84 45=0x84 46=0x84 47=0x84
> [TCH] T4: GPIO24 CFG=0x243 IO=0x3
> ```

---

## 目录

- [UEFI 引导成果（核心）](#uefi-引导成果核心)
- [整体硬件适配现状](#整体硬件适配现状)
- [关键硬件速查](#关键硬件速查)
- [仓库结构](#仓库结构)
- [文档导航](#文档导航)
- [版权与排除清单](#版权与排除清单)

---

## UEFI 引导成果（核心）

基于 [`edk2-porting/edk2-msm`](https://github.com/edk2-porting/edk2-msm)（基准 commit `e195262`），完整移植源码与构建说明位于 [`src/uefi/`](src/uefi/README.md)：

- **平台定义与内存映射**（[`src/uefi/Platform/Xiaomi/sm8550/`](src/uefi/Platform/Xiaomi/sm8550/)）：
  - `sheng.dsc` / `sheng.fdf.inc` / `configs/devices/sheng.conf`
  - `PlatformMemoryMapLib`：避让 ADSP/SLPI 保留区（`0x80000000 - 0xA3080000`），重定位 UEFI 区域并配置正确的 SM8550 TLMM 地址空间。
- **纯文本 ACPI 表源码**（仅含 `.dsl`/`.asl`，不含二进制 `.aml`）：
  - 精简 `DSDT.dsl`（含 xHCI `PNP0D10`、QUP `SPI4`、触控节点 `TSC1` 等）
  - `SSDT-PEP0.asl` / `SSDT-PEP0-stage1.asl`（用于 SM8550 PEPD 两阶段验证）
  - `APIC.dsl`、`FACP.dsl`、`GTDT.dsl`、`PPTT.dsl`
- **UEFI 核心补丁集**（[`src/uefi/patches/`](src/uefi/patches/)）：
  - `PlatformBm.patch`：SPMI 物理按键映射、`IsOsLoader()` 解决图形 Boot Menu 按键失效、DWC3/eUSB2 PHY 唤醒序列、TLMM 触控引脚配置。
  - `KernelErrataPatcher.patch` + `ShellCode.h`：适配新版 Windows 11 ARM64 与异构核心 `0x3E` Errata 绕过。
  - `sm8550-platform.patch`：启用 `NonDiscoverablePciDeviceDxe` / `XhciDxe` 与 `KernelErrataPatcher` Apriori 调度。

---

## 整体硬件适配现状

### A. Windows on ARM（`edk2-msm` UEFI 引导 Windows 11 ARM64）

| 模块 / 功能 | 状态 | 说明 |
| :--- | :--- | :--- |
| **UEFI 显示（SimpleFB）** | ✅ | 3048×2032 Dual-DSI Framebuffer（`0xB8000000`）正常输出 |
| **8 核 SMP** | ✅ | 通过 PPTT/MADT/KernelErrataPatcher 全核上线 |
| **UFS 4.0 存储** | ✅ | UEFI BlockIo 与 Windows 系统盘读写稳定 |
| **SPMI 物理按键** | ✅ | 音量键/电源键映射正常，Boot Menu 不再失灵 |
| **USB（xHCI + eUSB2 PHY）** | ✅ | 外接键鼠/扩展坞可用（需使用**无 HDMI/DP 芯片且带独立 PD 供电**的扩展坞） |
| **触控引脚 mux** | ✅ | UEFI v98 已实机读写回读一致（GPIO44..47 = `0x84`, GPIO24 = `0x243`） |
| **触控 SPI / PEP** | ⏳ | 已完成 `qcspi8380.sys` 依赖逆向与 `qcpep` 时钟表结构解析，待继续验证 |
| **音频 / GPU 加速 / 睡眠** | ⚠️ | 缺乏高通 SM8550 Windows 专有签名驱动与固件 |

### B. Linux 对照线（Ubuntu 24.04 + `sm8550-mainline`）

同一台机器通过 `map220v/sm8550-mainline` 跑通 Ubuntu 24.04（触控、磁吸键盘、GPU Adreno 740、WiFi、蓝牙全部可用），作为硬件权限与寄存器状态的黄金对照（详见 [`docs/07-Linux分支跑通记录.md`](docs/07-Linux分支跑通记录.md)）。

---

## 关键硬件速查

| 项 | 值 |
| :--- | :--- |
| **TLMM 基址** | `0x0F100000`（每脚 4 KB，映射 4 MB 覆盖 214 脚；**切勿**使用 `0x0F000000`） |
| **引脚位段** | `mux=[5:2]`、`pull=[1:0]`、`drv=[8:6]`、`oe=bit9` |
| **触控 SPI 引脚（`qup1_se4`）** | GPIO44..47 = `0x84`（`mux=1`, `drv=2`, 无上下拉） |
| **触控复位 / 中断** | GPIO24（`CFG=0x243`, `IO=0x2` 出复位）、GPIO25（低有效 + 上拉） |
| **QUP SE4 / 时钟** | `0x00A90000`（SPI 19.2 MHz, mode 0, CS0）；`GCC 0x00152008` |
| **eUSB2 PHY / DWC3** | `0x088E3000`（唤醒实测 `0x1F1F1F1F`）；`0x0A60C200`（`GUSB2PHYCFG0`） |
| **Novatek NT36532** | 页 `0x1FB104 + 0x04` → `0E 00 04 32 65 03`，软复位 `0x1FB43E`，无 flash 架构 |

---

## 仓库结构

```
.
├── README.md
├── LICENSE
├── .gitignore
├── docs/                       # 移植总结、误判复盘、逆向结论与排错手册
├── evidence/                   # 逆向过程纯文本证据摘录
└── src/
    ├── uefi/                   # UEFI 移植源码、配置、ACPI ASL/DSL 与补丁集
    │   ├── configs/devices/    # sheng.conf
    │   ├── Platform/           # sheng.dsc, sheng.fdf.inc, PlatformMemoryMapLib, DSDT/SSDT, ShellCode.h
    │   ├── Silicon/            # APIC/FACP/GTDT/PPTT (.dsl)
    │   └── patches/            # PlatformBm.patch, KernelErrataPatcher.patch, sm8550-platform.patch
    ├── driver/                 # Windows 侧自研驱动源码（ShengTouchDirect / TlmmProbe）
    └── tools/                  # 自研分析脚本（dtbo/elf/hvc/PE/SPI/PEP 解析工具）
```

---

## 文档导航

- [`src/uefi/README.md`](src/uefi/README.md) — **UEFI 源码结构、改动说明与编译复现步骤**
- [`docs/00-项目现状与结论.md`](docs/00-项目现状与结论.md) — 项目现状、核心结论与数据速查
- [`docs/01-TLMM基址与引脚复用.md`](docs/01-TLMM基址与引脚复用.md) — TLMM 基址误判完整复盘
- [`docs/02-尝试记录与失败清单.md`](docs/02-尝试记录与失败清单.md) — 各阶段尝试记录与失败返回码
- [`docs/03-Gunyah协议逆向.md`](docs/03-Gunyah协议逆向.md) — Gunyah Hypercall / MsgQ / RM 协议逆向
- [`docs/04-键盘触控板与dtbo.md`](docs/04-键盘触控板与dtbo.md) — 磁吸键盘、触控板与 dtbo 分析
- [`docs/05-UEFI与驱动改动说明.md`](docs/05-UEFI与驱动改动说明.md) — UEFI 与自研驱动改动说明
- [`docs/06-排错手册.md`](docs/06-排错手册.md) — 常见启动/蓝屏/总线故障排错手册
- [`docs/07-Linux分支跑通记录.md`](docs/07-Linux分支跑通记录.md) — Linux 对照线跑通记录
- [`docs/08-UEFI阶段USB输入适配封存记录.md`](docs/08-UEFI阶段USB输入适配封存记录.md) — UEFI 阶段 USB / eUSB2 PHY 适配与物理瓶颈总结
- [`docs/09-Windows_SPI驱动与PEP依赖分析.md`](docs/09-Windows_SPI驱动与PEP依赖分析.md) — Windows SPI 总线驱动与 PEP 依赖静态分析
- [`docs/10-PEP时钟表结构与E2验证说明.md`](docs/10-PEP时钟表结构与E2验证说明.md) — PEP 时钟表逆向结构与 E2 最小验证设计

---

## 版权与排除清单

为严格遵守开源规范并避免版权纠纷，本仓库**已剔除**以下所有专有或第三方受版权保护的内容，请勿向本仓库提交此类文件：

- 厂商固件与镜像：`xbl_a.img`、`boot*.img`、`uefi*.fd`、`dtbo.img`、`a740_zap.mbn`、`sheng.dtb`、`Platform/EFI_Binaries/*.efi`
- 完整设备树与二进制 dump：`dump.dts`、`blobs/`、`samples/`、`CSRT`/`IORT`/`TPMDev.dat`
- 微软系统文件与镜像：Windows ISO/WIM/PE、`bootmgfw.efi`、系统 DLL/EXE、注册表 Hive、`*.dmp` 崩溃转储
- 第三方专有驱动包与闭源固件：他机提取驱动（Mi Pad 5 / Surface 等）、`qcspi*.sys`、`qcpep*.sys`、Novatek/Goodix `.bin` 固件、已签名的 `.sys`/`.cat`/`.cer`/`.pfx`
