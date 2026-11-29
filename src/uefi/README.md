# UEFI 固件编译与开发指南（`sheng` / SM8550）

本目录包含基于 [`edk2-porting/edk2-msm`](https://github.com/edk2-porting/edk2-msm)（基准 commit `e195262`）的小米平板 6S Pro 12.4（`sheng` / SM8550）UEFI 引导移植完整源码、平台内存映射、ACPI ASL/DSL 表及核心补丁。

> 预编译可用镜像可在 [GitHub Releases (`v0.1.0`)](https://github.com/Mokaka471/sheng-sm8550-uefi/releases/tag/v0.1.0) 直接下载。
>
> **兼容性提示**：本 UEFI 固件与内存映射目前**仅在 `12GB + 256GB` 机型上实机测试通过**；其他配置（如 8+256 / 12+512 / 16+1T）未测试，请务必先使用 `fastboot boot` 临时引导测试，不同内存容量可能需要根据实机内存分布调整 `PlatformMemoryMapLib.c`。

---

## 1. 目录结构

```
src/uefi/
├── configs/devices/sheng.conf                          # 设备构建参数（SM8550 / Xiaomi / sheng）
├── Platform/
│   ├── Xiaomi/sm8550/
│   │   ├── sheng.dsc                                   # 平台 DSC（N81A 3048x2032 显示与内存重定位）
│   │   ├── sheng.fdf.inc                               # 设备 ACPI 表 FV 描述
│   │   ├── Library/sheng/PlatformMemoryMapLib/         # 内存映射表（TLMM 0x0F100000 与 ADSP/SLPI 避让）
│   │   └── AcpiTables/
│   │       ├── DSDT.dsl                                # 精简 DSDT（USB xHCI / SPI4 RevisionId=1 / TSC1）
│   │       ├── SSDT-PEP0.asl                           # SM8550 最小 PEP0（带 _CID PNP0D80）
│   │       └── SSDT-PEP0-stage1.asl                    # SM8550 最小 PEP0（无 _CID，阶段 1 验证）
│   └── RenegadePkg/Drivers/KernelErrataPatcher/
│       └── ShellCode.h                                 # NT 内核 Errata 绕过 ShellCode（含大小核 0x3E 等）
├── Silicon/Qualcomm/sm8550/AcpiTables/                 # SM8550 核心 ACPI 表源码
│   ├── APIC.dsl
│   ├── FACP.dsl
│   ├── GTDT.dsl
│   └── PPTT.dsl
└── patches/
    ├── PlatformBm.patch                                # SPMI 按键 hook、IsOsLoader() 修复、DWC3/eUSB2 PHY、TLMM mux
    ├── KernelErrataPatcher.patch                       # Winload / NTOSKRNL Errata 修补
    └── sm8550-platform.patch                           # sm8550.fdf / Apriori.fdf.inc / QcomCommonDsc.inc 改动
```

---

## 2. 环境准备与完整编译流程

### 2.1 安装依赖（Ubuntu 22.04 / 24.04 / WSL2）

```bash
sudo apt update
sudo apt install -y \
  build-essential uuid-dev iasl git nasm python3 python3-distutils \
  gcc-aarch64-linux-gnu clang llvm lld device-tree-compiler \
  abootimg mkbootimg curl unzip
```

### 2.2 拉取基准仓库与子模块

```bash
git clone https://github.com/edk2-porting/edk2-msm.git
cd edk2-msm
git checkout e195262
git submodule update --init --recursive
```

### 2.3 合入平台文件与补丁

```bash
SHENG_REPO=/path/to/sheng-sm8550-uefi

cp -r "$SHENG_REPO/src/uefi/configs/"* configs/
cp -r "$SHENG_REPO/src/uefi/Platform/"* Platform/
cp -r "$SHENG_REPO/src/uefi/Silicon/"* Silicon/

git apply "$SHENG_REPO/src/uefi/patches/PlatformBm.patch"
git apply "$SHENG_REPO/src/uefi/patches/KernelErrataPatcher.patch"
git apply "$SHENG_REPO/src/uefi/patches/sm8550-platform.patch"
```

### 2.4 准备设备闭源依赖

由于版权原因，以下文件需自行从设备或上游 `edk2-msm-binary` 提供：
- `Platform/EFI_Binaries/`：放置 SM8550 / `sheng` 所需的闭源 UEFI DXE 二进制模块。
- `Platform/Xiaomi/sm8550/FdtBlob_compat/sheng.dtb`：放置设备对应的 DTB 文件。

### 2.5 编译 ACPI 表（`.dsl` / `.asl` → `.aml`）

`sheng.fdf.inc` 引用编译后的 `.aml` 文件，构建固件前需先用 `iasl` 编译所有 ACPI 源码：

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

> 若暂不测试 PEP0 设备，可在 `Platform/Xiaomi/sm8550/sheng.fdf.inc` 中注释掉 `SSDT-PEP0.aml` 一行。

### 2.6 构建 UEFI `boot-sheng.img`

```bash
./build.sh --device sheng --toolchain GCC5 --skip-rootfs-gen
```

构建完成后会在当前目录输出 `boot-sheng.img`（约 6.4 MB）。如遇重新编译 ACPI 后的增量构建，建议同步检查：

```bash
ls -lh workspace/Build/sheng/RELEASE_GCC5/FV/FVMAIN.Fv
```

### 2.7 上机启动测试

```bash
# 推荐先使用 fastboot boot 临时启动测试（不写 Flash）
fastboot boot boot-sheng.img
```

---

## 3. 核心改动摘要

1. **平台内存映射（`PlatformMemoryMapLib.c`）**
   - 避开 ADSP/SLPI 与各子系统保留区（`0x80000000 - 0xA3080000`），重定位 UEFI 区域至连续可用内存。
   - SM8550 TLMM 映射为 `0x0F100000`（`0x00400000`，4 MB 覆盖全部 214 脚）。
2. **`PlatformBm.patch`（`PlatformBootManagerLib`）**
   - **Boot Menu 按键修复**：通过 `IsOsLoader()` 按 DevicePath 区分 OS Loader 与固件内部菜单，避免进入图形 Boot Menu 后提前取消 SPMI 按键轮询。
   - **USB 控制器与 eUSB2 PHY 初始化**：包含 DWC3 xHCI、GCC 时钟、QSCRATCH、PS5169 关断以及 SoC 内部 eUSB2 PHY（`0x088E3000`）唤醒序列。
   - **触控引脚配置**：GPIO44..47 设为 `0x84`（`mux=1` → `qup1_se4`），GPIO24 复位脉冲拉高释放（`CFG=0x243`, `IO=0x2`）。
3. **`KernelErrataPatcher.patch` + `ShellCode.h`**
   - 增加新版 Windows 11 ARM64 `OslArm64TransferToKernel` 偏移支持与 Cortex-A715/A710/X3 异构核 `0x3E` BugCheck 绕过。
4. **DSDT 关键修正（`DSDT.dsl`）**
   - 修复 `\_SB.TSC1` 中 `SpiSerialBus` 描述符的 `RevisionId` 为 `1`（确保 Windows SPB 框架正确解析）。

---

## 4. 开发排错提示

- **检查编译产物中的字符串**：`FD` 经过 LZMA 压缩，直接 `grep` 镜像找不到字符串，请改为检查未压缩模块：
  `workspace/Build/sheng/RELEASE_GCC5/AARCH64/BdsDxe.efi`
- **`-Werror` 编译失败**：项目开启了 `-Werror`，若注释掉某函数调用点导致 `unused-function` 报错，请为其加上 `__attribute__((unused))` 或移除死代码。
