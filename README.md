# 小米平板 6S Pro (`sheng` / SM8550) UEFI 引导与 WoA 移植

本项目整理了 Xiaomi Pad 6S Pro 12.4（代号 `sheng`，SoC 为高通骁龙 8 Gen 2 / SM8550）的 `edk2-msm` UEFI 引导移植源码、ACPI 表、核心补丁集、Windows 侧驱动及逆向分析文档，覆盖 Windows on ARM 与 Linux 主线双系统适配。

- **硬件测试范围**：当前 UEFI 固件与内存映射仅在 `12GB + 256GB` 机型上实机测试通过。其他内存或存储配置如 `8+256`、`12+512`、`16+1T` 未经验证，需用户自行测试，不同内存容量可能需要核对 `PlatformMemoryMapLib.c`。

---

## 预编译 UEFI 固件下载

可用且经实机验证的 UEFI 引导镜像已发布至 GitHub Releases：

- **发布版本**：[Release v0.1.0 (`boot-sheng-uefi-v0.1.0.img`)](https://github.com/Mokaka471/sheng-sm8550-uefi/releases/tag/v0.1.0)
- **SHA256**：`d41ca4ceee68184cbfab4f2d9a3afb90c868cea0c7bf3303942504656105afb2`
- **已验证特性**：
  - 8 核 SMP 上线，包含 `KernelErrataPatcher` 异构核心 `0x3E`、`ACTLR_EL1`、`AMCNTENSET0_EL0` 及 GICv3 IRM 补丁
  - Dual-DSI SimpleFB 显示输出 `3048×2032` 与 UFS 4.0 存储读写
  - SPMI 物理按键映射及 `IsOsLoader()` 图形 Boot Menu 按键修复
  - USB xHCI 与 SoC eUSB2 PHY 唤醒，需使用无 HDMI/DP 视频芯片且带独立 PD 供电的纯 USB 扩展坞
  - 触控引脚 TLMM 配置与修正后的 DSDT `SPI4` 节点

```bash
# 临时引导测试，不修改分区，重启后恢复原状
fastboot boot boot-sheng-uefi-v0.1.0.img

# 如需刷入分区，请先备份原厂 boot 镜像
fastboot flash boot_a boot-sheng-uefi-v0.1.0.img
```

---

## UEFI 固件编译教程

本项目的 UEFI 移植基于 `edk2-porting/edk2-msm` 仓库的 `e195262` 提交，完整源码与补丁位于 [`src/uefi/`](src/uefi/README.md)。

### 1. 准备编译环境

推荐在 Ubuntu 22.04/24.04 或 WSL2 环境下安装以下构建工具：

```bash
sudo apt update
sudo apt install -y \
  build-essential uuid-dev iasl git nasm python3 python3-distutils \
  gcc-aarch64-linux-gnu clang llvm lld device-tree-compiler \
  abootimg mkbootimg curl unzip
```

### 2. 拉取上游源码与子模块

```bash
git clone https://github.com/edk2-porting/edk2-msm.git
cd edk2-msm
git checkout e195262
git submodule update --init --recursive
```

### 3. 合入平台源码与补丁

```bash
SHENG_REPO=/path/to/sheng-sm8550-uefi

cp -r "$SHENG_REPO/src/uefi/configs/"* configs/
cp -r "$SHENG_REPO/src/uefi/Platform/"* Platform/
cp -r "$SHENG_REPO/src/uefi/Silicon/"* Silicon/

git apply "$SHENG_REPO/src/uefi/patches/PlatformBm.patch"
git apply "$SHENG_REPO/src/uefi/patches/KernelErrataPatcher.patch"
git apply "$SHENG_REPO/src/uefi/patches/sm8550-platform.patch"
```

### 4. 准备闭源二进制与设备树

受版权限制，以下文件未包含在本仓库中，需由开发者自行从设备或上游 `edk2-msm-binary` 获取并放置到对应路径：

- `Platform/EFI_Binaries/`：高通 SM8550 XBL DXE 驱动模块
- `Platform/Xiaomi/sm8550/FdtBlob_compat/sheng.dtb`：小米平板 6S Pro 设备树二进制

### 5. 编译 ACPI 表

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

### 6. 构建固件镜像

```bash
./build.sh --device sheng --toolchain GCC5 --skip-rootfs-gen
```

构建完成后将在仓库根目录生成 `boot-sheng.img`，更多构建细节与开发排错说明参见 [`src/uefi/README.md`](src/uefi/README.md)。

---

## 硬件适配状态

### Windows on ARM

| 模块 | 状态 | 说明 |
| :--- | :--- | :--- |
| UEFI 显示 | 可用 | SimpleFB 输出 `3048×2032` Dual-DSI 帧缓冲 |
| 多核 SMP | 可用 | 8 核全核上线，已集成 KernelErrataPatcher |
| UFS 4.0 存储 | 可用 | UEFI BlockIo 与 Windows 系统盘读写正常 |
| SPMI 物理按键 | 可用 | 音量键与电源键映射正常，图形菜单输入已修复 |
| USB 外设 | 可用 | xHCI 与 eUSB2 PHY 就绪，需搭配无视频芯片的 PD 供电扩展坞 |
| 触控引脚与 DSDT | 已配置 | GPIO44 至 GPIO47 复用为 `qup1_se4`，SPI4 `RevisionId` 为 1 |
| 触控 SPI 与 PEP | 待适配 | 已完成 `qcspi8380` 接口依赖分析与 `qcpep` 时钟表结构解析 |
| 键盘 / 无线 / 音频 / GPU | 待适配 | 缺少对应 Windows ARM64 专有驱动与 PEP 电源域配置 |

### Linux 主线分支

基于 `map220v/sm8550-mainline` 的 Ubuntu 24.04 + GNOME 适配状态如下，详见 [`docs/07-Linux分支跑通记录.md`](docs/07-Linux分支跑通记录.md)：

| 模块 | 状态 | 说明 |
| :--- | :--- | :--- |
| 触控 | 可用 | Novatek NT36532 SPI 触控正常 |
| 磁吸键盘与触控板 | 可用 | `nanosic_wn8030` 驱动正常 |
| 显示与 GPU 加速 | 可用 | Adreno 740 与 GMU v4.1.9 正常 |
| WiFi 与蓝牙 | 可用 | `ath12k` WCN7850 与 `hci0` 正常 |
| 音频 | 播放可用 | WCD9385 扬声器与耳机播放已打通，录音通路待完善 |

---

## 关键硬件参数速查

| 项目 | 参数 |
| :--- | :--- |
| TLMM 基址 | `0x0F100000`，每引脚步长 4 KB，共映射 4 MB 覆盖 214 脚 |
| 引脚位定义 | `mux=[5:2]`、`pull=[1:0]`、`drv=[8:6]`、`oe=bit9` |
| 触控 SPI 引脚 | GPIO44 至 GPIO47 配置为 `0x84`，对应 `qup1_se4` |
| 触控复位与中断 | GPIO24 配置为 `0x243` 并拉高输出；GPIO25 低有效上拉 |
| QUP SE4 与时钟 | 基址 `0x00A90000`，SPI 19.2 MHz，分支时钟位于 `GCC 0x00152008` |
| eUSB2 PHY 与 DWC3 | PHY 基址 `0x088E3000`，DWC3 `GUSB2PHYCFG0` 位于 `0x0A60C200` |
| Novatek NT36532 | 芯片 ID 页 `0x1FB104 + 0x04`，软复位 `0x1FB43E`，无内置 Flash |

---

## 仓库结构与文档索引

```
.
├── README.md
├── LICENSE
├── .gitignore
├── docs/                       # 项目进度、UEFI/驱动改动、逆向分析与排错手册
├── evidence/                   # 逆向过程纯文本摘录
└── src/
    ├── uefi/                   # UEFI 移植源码、配置、ACPI ASL/DSL 与补丁集
    ├── driver/                 # Windows 侧自研驱动源码 ShengTouchDirect
    └── tools/                  # 自研分析脚本
```

- [`src/uefi/README.md`](src/uefi/README.md)：UEFI 固件编译与开发详细指南
- [`docs/00-项目现状与开发进度.md`](docs/00-项目现状与开发进度.md)：项目整体进展与待办项
- [`docs/03-Gunyah协议逆向.md`](docs/03-Gunyah协议逆向.md)：Gunyah Hypercall / MsgQ / RM 协议逆向
- [`docs/04-键盘触控板与dtbo.md`](docs/04-键盘触控板与dtbo.md)：磁吸键盘、触控板与 dtbo 结构分析
- [`docs/05-UEFI与驱动改动说明.md`](docs/05-UEFI与驱动改动说明.md)：UEFI 与自研驱动代码改动说明
- [`docs/06-排错手册.md`](docs/06-排错手册.md)：常见启动、异常与驱动故障排查
- [`docs/07-Linux分支跑通记录.md`](docs/07-Linux分支跑通记录.md)：Linux 跑通记录与声卡修复方案
- [`docs/08-UEFI阶段USB输入适配笔记.md`](docs/08-UEFI阶段USB输入适配笔记.md)：UEFI 阶段 USB 与 eUSB2 PHY 适配说明
- [`docs/09-Windows_SPI驱动与PEP依赖分析.md`](docs/09-Windows_SPI驱动与PEP依赖分析.md)：Windows SPI 总线驱动与 PEP 依赖分析
- [`docs/10-PEP时钟表结构与E2验证说明.md`](docs/10-PEP时钟表结构与E2验证说明.md)：PEP 时钟表逆向结构与 E2 验证设计

---

## 版权声明

本仓库不包含任何专有或第三方受版权保护的二进制与转储文件，已排除 `Platform/EFI_Binaries/*.efi`、`boot*.img`、`uefi*.fd`、`*.aml`、`*.dtb`、`dump.dts`、`blobs/`、`samples/`、Windows 系统文件、注册表 Hive、崩溃转储以及已签名的驱动二进制。预编译固件仅作为构建产物发布于 GitHub Releases。
