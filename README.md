# 小米平板 6S Pro（`sheng` / SM8550）UEFI 引导与 WoA 移植

> **项目状态：🚧 持续开发中（Active WIP — 本项目未归档、仍在持续推进！）**
>
> 设备：**Xiaomi Pad 6S Pro 12.4**（代号 `sheng`，高通骁龙 8 Gen 2 / `SM8550`）
> 已验证规格：**仅在 `12GB + 256GB` 版本上实机测试**，其他内存/存储配置（如 8+256 / 12+512 / 16+1T）未经测试，需自行验证（不同内存容量可能需核对 `PlatformMemoryMapLib.c`）。
> 目标：构建稳定可复现的 `edk2-msm` UEFI 引导固件，推进 Windows 11 ARM64（WoA）与 Linux 主线双线适配。

---

## 📦 预编译 UEFI 固件下载（Release `v0.1.0`）

最新可用且实机验证通过的 UEFI 引导镜像已发布在 GitHub Releases：

- **下载页面**：[Release v0.1.0 (`boot-sheng-uefi-v0.1.0.img`)](https://github.com/Mokaka471/sheng-sm8550-uefi/releases/tag/v0.1.0)
- **SHA256**：`d41ca4ceee68184cbfab4f2d9a3afb90c868cea0c7bf3303942504656105afb2`
- **已验证特性**：
  - 8 核 SMP（含 `KernelErrataPatcher` 异构核心 `0x3E` / `ACTLR_EL1` / `AMCNTENSET0_EL0` / GICv3 IRM 补丁）
  - Dual-DSI SimpleFB 显示（`3048×2032`）与 UFS 4.0 存储读写
  - SPMI 物理按键映射 + `IsOsLoader()` 图形 Boot Menu 按键修复
  - USB xHCI + SoC eUSB2 PHY 唤醒（需使用无 HDMI/DP 芯片且带独立 PD 供电的纯 USB 扩展坞）
  - 触控引脚 TLMM 配置（`0x0F100000`，GPIO44..47 = `0x84`，GPIO24 复位释放）及修正后的 DSDT `SPI4` (`RevisionId == 1`)

```bash
# 临时引导测试（不覆盖分区，重启即恢复）
fastboot boot boot-sheng-uefi-v0.1.0.img

# 如需刷入 boot_a / boot_b 分区（请先备份原厂 boot）
fastboot flash boot_a boot-sheng-uefi-v0.1.0.img
```

---

## 🛠️ UEFI 固件完整编译教程

本仓库的 UEFI 移植基于 [`edk2-porting/edk2-msm`](https://github.com/edk2-porting/edk2-msm)（基准 commit `e195262`），完整源码与补丁位于 [`src/uefi/`](src/uefi/README.md)。

### 1. 准备编译环境（Ubuntu 22.04/24.04 或 WSL2）

```bash
sudo apt update
sudo apt install -y \
  build-essential uuid-dev iasl git nasm python3 python3-distutils \
  gcc-aarch64-linux-gnu clang llvm lld device-tree-compiler \
  abootimg mkbootimg curl unzip
```

### 2. 拉取上游 `edk2-msm` 源码并初始化子模块

```bash
git clone https://github.com/edk2-porting/edk2-msm.git
cd edk2-msm
git checkout e195262
git submodule update --init --recursive
```

### 3. 应用 `sheng` 平台源码与补丁集

```bash
SHENG_REPO=/path/to/sheng-sm8550-uefi

# 1) 覆盖设备配置、平台 DSC/FDF、MemoryMap 与纯文本 ACPI 表
cp -r "$SHENG_REPO/src/uefi/configs/"* configs/
cp -r "$SHENG_REPO/src/uefi/Platform/"* Platform/
cp -r "$SHENG_REPO/src/uefi/Silicon/"* Silicon/

# 2) 应用核心代码补丁
git apply "$SHENG_REPO/src/uefi/patches/PlatformBm.patch"
git apply "$SHENG_REPO/src/uefi/patches/KernelErrataPatcher.patch"
git apply "$SHENG_REPO/src/uefi/patches/sm8550-platform.patch"
```

### 4. 准备设备闭源二进制与 DTB（版权隔离项）

由于版权原因，以下文件未随仓库分发，需自行从设备或上游 `edk2-msm-binary` 获取：
- `Platform/EFI_Binaries/`：高通 SM8550 XBL DXE 驱动模块
- `Platform/Xiaomi/sm8550/FdtBlob_compat/sheng.dtb`：小米平板 6S Pro 设备树二进制

### 5. 编译 ACPI 表（`.dsl` / `.asl` → `.aml`）

```bash
cd Platform/Xiaomi/sm8550/AcpiTables
iasl -tc DSDT.dsl
iasl -tc SSDT-PEP0.asl
iasl -tc SSDT-PEP0-stage1.asl

cd ../../../../Silicon/Qualcomm/sm8550/AcpiTables
for f in APIC.dsl FACP.dsl GTDT.dsl PPTT.dsl; do
  iasl -tc "$f"
done
cd ../../../..
```

### 6. 编译输出 `boot-sheng.img`

```bash
./build.sh --device sheng --toolchain GCC5 --skip-rootfs-gen
```

编译产物 `boot-sheng.img` 将生成在仓库根目录，可直接通过 `fastboot boot boot-sheng.img` 上机验证。更多细节与常见编译排错见 [`src/uefi/README.md`](src/uefi/README.md)。

---

## 📊 整体硬件适配进度

### A. Windows on ARM（`edk2-msm` UEFI → Windows 11 ARM64）

| 模块 / 功能 | 状态 | 说明 |
| :--- | :---: | :--- |
| **UEFI 显示（SimpleFB）** | ✅ | 3048×2032 Dual-DSI Framebuffer（`0xB8000000`）正常输出 |
| **8 核 SMP** | ✅ | 通过 PPTT/MADT/KernelErrataPatcher 全核上线 |
| **UFS 4.0 存储** | ✅ | UEFI BlockIo 与 Windows 系统盘读写稳定 |
| **SPMI 物理按键** | ✅ | 音量键/电源键映射正常，图形 Boot Menu 按键已修复 |
| **USB（xHCI + eUSB2 PHY）** | ✅ | 外接键鼠/扩展坞可用（需无 HDMI 芯片且带独立 PD 供电） |
| **触控引脚 mux & DSDT** | ✅ | UEFI 阶段配置 GPIO44..47 (`0x84`) / GPIO24 (`0x243`) 与 SPI4 `RevisionId=1` |
| **触控 SPI / PEP 驱动** | 🚧 | 进行中：已完成 `qcspi8380` 依赖分析与 `qcpep` 时钟表结构解析，持续推进 |
| **音频 / GPU 加速 / 睡眠** | 🚧 | 待适配高通 SM8550 Windows 驱动与 PEP 电源域 |

### B. Linux 对照线（Ubuntu 24.04 + `sm8550-mainline`）

同一台机器通过 `map220v/sm8550-mainline` 跑通 Ubuntu 24.04 + GNOME，当前状态：

| 模块 / 功能 | 状态 | 说明 |
| :--- | :---: | :--- |
| **触控（Novatek NT36532）** | ✅ | SPI 触控完全正常 |
| **磁吸键盘 + 触控板** | ✅ | `nanosic_wn8030` 正常 |
| **显示 + GPU 加速** | ✅ | Adreno 740 + GMU v4.1.9 正常 |
| **WiFi / 蓝牙** | ✅ | `ath12k` (WCN7850) / `hci0` 正常 |
| **音频（WCD9385 + 6× CS35L43）** | ✅ | **扬声器与耳机播放已打通**（`q6apm-dai` + UCM `HiFi.conf` 修正）；录音通路待完善 |

---

## 🔑 关键硬件数据速查

| 项 | 值 |
| :--- | :--- |
| **TLMM 基址** | `0x0F100000`（每脚 4 KB，映射 4 MB 覆盖 214 脚） |
| **引脚位段** | `mux=[5:2]`、`pull=[1:0]`、`drv=[8:6]`、`oe=bit9` |
| **触控 SPI 引脚（`qup1_se4`）** | GPIO44..47 = `0x84`（`mux=1`, `drv=2`, 无上下拉） |
| **触控复位 / 中断** | GPIO24（`CFG=0x243`, `IO=0x2` 出复位）、GPIO25（低有效 + 上拉） |
| **QUP SE4 / 时钟** | `0x00A90000`（SPI 19.2 MHz, mode 0, CS0）；`GCC 0x00152008` |
| **eUSB2 PHY / DWC3** | `0x088E3000`（唤醒实测 `0x1F1F1F1F`）；`0x0A60C200`（`GUSB2PHYCFG0`） |
| **Novatek NT36532** | 页 `0x1FB104 + 0x04` → `0E 00 04 32 65 03`，软复位 `0x1FB43E`，无 flash 架构 |

---

## 📁 仓库结构与文档导航

```
.
├── README.md
├── LICENSE
├── .gitignore
├── docs/                       # 项目进度、UEFI/驱动改动、逆向结论与排错手册
├── evidence/                   # 逆向过程纯文本证据摘录
└── src/
    ├── uefi/                   # UEFI 移植源码、配置、ACPI ASL/DSL 与补丁集
    │   ├── configs/devices/    # sheng.conf
    │   ├── Platform/           # sheng.dsc, sheng.fdf.inc, PlatformMemoryMapLib, DSDT/SSDT, ShellCode.h
    │   ├── Silicon/            # APIC/FACP/GTDT/PPTT (.dsl)
    │   └── patches/            # PlatformBm.patch, KernelErrataPatcher.patch, sm8550-platform.patch
    ├── driver/                 # Windows 侧自研驱动源码（ShengTouchDirect）
    └── tools/                  # 自研分析脚本（dtbo/elf/hvc/PE/SPI/PEP 解析工具）
```

- [`src/uefi/README.md`](src/uefi/README.md) — **UEFI 固件编译与开发详细指南**
- [`docs/00-项目现状与开发进度.md`](docs/00-项目现状与开发进度.md) — 项目现状与后续研发路线
- [`docs/03-Gunyah协议逆向.md`](docs/03-Gunyah协议逆向.md) — Gunyah Hypercall / MsgQ / RM 协议逆向
- [`docs/04-键盘触控板与dtbo.md`](docs/04-键盘触控板与dtbo.md) — 磁吸键盘、触控板与 dtbo 分析
- [`docs/05-UEFI与驱动改动说明.md`](docs/05-UEFI与驱动改动说明.md) — UEFI 与自研驱动改动说明
- [`docs/06-排错手册.md`](docs/06-排错手册.md) — 常见启动/蓝屏/总线故障排错手册
- [`docs/07-Linux分支跑通记录.md`](docs/07-Linux分支跑通记录.md) — Linux 跑通记录与声卡修复方案
- [`docs/08-UEFI阶段USB输入适配笔记.md`](docs/08-UEFI阶段USB输入适配笔记.md) — UEFI 阶段 USB / eUSB2 PHY 适配记录
- [`docs/09-Windows_SPI驱动与PEP依赖分析.md`](docs/09-Windows_SPI驱动与PEP依赖分析.md) — Windows SPI 总线驱动与 PEP 依赖静态分析
- [`docs/10-PEP时钟表结构与E2验证说明.md`](docs/10-PEP时钟表结构与E2验证说明.md) — PEP 时钟表逆向结构与 E2 最小验证设计

---

## ⚖️ 版权与排除清单

本仓库严格遵守开源规范，**已剔除**所有专有或受第三方版权保护的二进制与数据文件（包含但不限于 `Platform/EFI_Binaries/*.efi`、`boot*.img`、`uefi*.fd`、`*.aml`、`*.dtb`、`dump.dts`、`blobs/`、`samples/`、Windows 系统镜像/DLL/注册表 Hive/Dump、第三方闭源驱动及已签名的 `.sys`/`.cat`/`.cer`）。预编译 UEFI 固件仅作为二进制产物挂载于 GitHub Releases。
