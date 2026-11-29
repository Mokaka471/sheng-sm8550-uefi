# UEFI 固件编译与开发指南

本目录包含基于 `edk2-porting/edk2-msm` 仓库 `e195262` 提交的小米平板 6S Pro 12.4（`sheng` / SM8550）UEFI 引导移植完整源码、平台内存映射、ACPI ASL/DSL 表及核心补丁。

- **预编译镜像**：[GitHub Releases `v0.1.0`](https://github.com/Mokaka471/sheng-sm8550-uefi/releases/tag/v0.1.0)
- **测试范围**：本固件与内存映射仅在 `12GB + 256GB` 机型上实机验证，其他内存或存储配置需用户自行测试。不同内存容量可能需要依据实机内存分布调整 `PlatformMemoryMapLib.c`。

---

## 1. 目录结构

```
src/uefi/
├── configs/devices/sheng.conf                          # 设备构建参数
├── Platform/
│   ├── Xiaomi/sm8550/
│   │   ├── sheng.dsc                                   # 平台 DSC，含 N81A 显示与内存重定位配置
│   │   ├── sheng.fdf.inc                               # 设备 ACPI 表 FV 描述
│   │   ├── Library/sheng/PlatformMemoryMapLib/         # 内存映射表，含 TLMM 与 ADSP/SLPI 避让
│   │   └── AcpiTables/
│   │       ├── DSDT.dsl                                # 精简 DSDT，含 USB xHCI / SPI4 / TSC1
│   │       ├── SSDT-PEP0.asl                           # SM8550 最小 PEP0，带 _CID PNP0D80
│   │       └── SSDT-PEP0-stage1.asl                    # SM8550 最小 PEP0，无 _CID 阶段验证表
│   └── RenegadePkg/Drivers/KernelErrataPatcher/
│       └── ShellCode.h                                 # NT 内核 Errata 绕过 ShellCode
├── Silicon/Qualcomm/sm8550/AcpiTables/                 # SM8550 核心 ACPI 表源码
│   ├── APIC.dsl
│   ├── FACP.dsl
│   ├── GTDT.dsl
│   └── PPTT.dsl
└── patches/
    ├── PlatformBm.patch                                # SPMI 按键、IsOsLoader 修复、USB PHY 与 TLMM 配置
    ├── KernelErrataPatcher.patch                       # Winload / NTOSKRNL Errata 修补
    └── sm8550-platform.patch                           # sm8550.fdf / Apriori.fdf.inc / QcomCommonDsc.inc 改动
```

---

## 2. 完整编译流程

### 2.1 安装构建依赖

适用于 Ubuntu 22.04 / 24.04 或 WSL2 环境：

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

受版权限制，以下两项需自行从设备或上游 `edk2-msm-binary` 提供：

- `Platform/EFI_Binaries/`：SM8550 / `sheng` 所需的闭源 UEFI DXE 二进制模块
- `Platform/Xiaomi/sm8550/FdtBlob_compat/sheng.dtb`：设备对应的 DTB 文件

### 2.5 编译 ACPI 表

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

若暂不验证 PEP0 设备，可在 `Platform/Xiaomi/sm8550/sheng.fdf.inc` 中注释掉 `SSDT-PEP0.aml` 一行。

### 2.6 构建输出镜像

```bash
./build.sh --device sheng --toolchain GCC5 --skip-rootfs-gen
```

构建完成后将在根目录输出 `boot-sheng.img`。修改 ACPI 表重新编译后，建议确认新表已打包进镜像：

```bash
ls -lh workspace/Build/sheng/RELEASE_GCC5/FV/FVMAIN.Fv
```

### 2.7 上机验证

推荐优先使用 `fastboot boot` 临时引导测试，确认正常后再决定是否刷入分区：

```bash
fastboot boot boot-sheng.img
```

---

## 3. 核心改动说明

1. **平台内存映射**（`PlatformMemoryMapLib.c`）：避开 ADSP/SLPI 与子系统保留区 `0x80000000 - 0xA3080000`，将 UEFI 核心区域重定位至连续可用内存，并将 TLMM 映射为 `0x0F100000` 起的 4 MB 空间以覆盖全部 214 个引脚。
2. **引导管理与硬件初始化**（`PlatformBm.patch`）：通过 `IsOsLoader()` 按 DevicePath 区分 OS Loader 与固件内部菜单，解决进入图形 Boot Menu 后 SPMI 按键失效问题；集成 DWC3 xHCI、GCC 时钟、QSCRATCH、PS5169 关断及 eUSB2 PHY `0x088E3000` 唤醒序列；配置触控 SPI 引脚 GPIO44 至 GPIO47 为 `0x84`，并拉高 GPIO24 释放复位。
3. **内核兼容补丁**（`KernelErrataPatcher.patch` 与 `ShellCode.h`）：支持新版 Windows 11 ARM64 `OslArm64TransferToKernel` 偏移与异构核心 `0x3E` BugCheck 绕过。
4. **DSDT 修正**（`DSDT.dsl`）：修正 `\_SB.TSC1` 中 `SpiSerialBus` 描述符的 `RevisionId` 为 `1`，以匹配 Windows SPB 框架解析要求。

---

## 4. 编译与调试注意事项

- **检查产物字符串**：`FD` 固件卷经过 LZMA 压缩，直接对镜像使用 `grep` 无法匹配内部字符串，请检查未压缩的 EFI 模块 `workspace/Build/sheng/RELEASE_GCC5/AARCH64/BdsDxe.efi`。
- **`-Werror` 编译约束**：构建脚本默认开启 `-Werror`，注释掉函数调用点后若触发 `unused-function` 错误，需添加 `__attribute__((unused))` 或移除未使用的函数。
