# UEFI 引导移植源码与补丁（`sheng` / SM8550）

本目录包含基于 [`edk2-porting/edk2-msm`](https://github.com/edk2-porting/edk2-msm)（基准 commit `e195262`）的小米平板 6S Pro 12.4（`sheng` / SM8550）UEFI 引导移植完整源码、平台内存映射、ACPI ASL/DSL 表及核心补丁。

## 目录结构

```
src/uefi/
├── configs/devices/sheng.conf                          # 设备构建参数（SM8550 / Xiaomi / sheng）
├── Platform/
│   ├── Xiaomi/sm8550/
│   │   ├── sheng.dsc                                   # 平台 DSC（含 N81A 3048x2032 显示与内存重定位）
│   │   ├── sheng.fdf.inc                               # 设备 ACPI 表 FV 描述
│   │   ├── Library/sheng/PlatformMemoryMapLib/         # 内存映射表（含 TLMM 0x0F100000 与 ADSP/SLPI 避让）
│   │   └── AcpiTables/
│   │       ├── DSDT.dsl                                # 精简 DSDT 源码（含 USB xHCI / SPI4 / TSC1）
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

> **版权排除说明**：本目录仅包含纯文本源码、配置与补丁，**不包含**编译生成的 `.aml`、设备树 `.dtb`、UEFI `FD`/`boot.img` 以及高通闭源 `Platform/EFI_Binaries/*.efi` 二进制文件。

---

## 核心改动要点

### 1. 平台内存映射（`PlatformMemoryMapLib.c`）
- 避开 ADSP/SLPI 与各子系统保留区（`0x80000000 - 0xA3080000`），将 UEFI 堆与核心区域重定位至连续可用内存。
- **TLMM 基址修正**：SM8550 TLMM 基址为 `0x0F100000`（`0x00400000` 4 MB 覆盖全部 214 脚），切勿误改为不存在的 `0x0F000000`。

### 2. `PlatformBm.patch`（`PlatformBootManagerLib`）
- **Boot Menu 按键修复**：通过 `IsOsLoader()` 按 DevicePath 区分 OS Loader 与固件内部菜单，避免进入图形 Boot Menu 后 `HookedStartImage` 提前拆掉 SPMI 按键轮询。
- **USB 控制器与 eUSB2 PHY 初始化**：包含 DWC3 xHCI、GCC 时钟、QSCRATCH、PS5169 关断以及 SoC 内部 eUSB2 PHY（`0x088E3000`）唤醒序列，实测外接带独立 PD 供电的纯 USB 扩展坞可用。
- **触控引脚 mux（v98 已实机验证）**：将 GPIO44..47 配为 `0x84`（`mux=1` -> `qup1_se4`），GPIO24 复位引脚拉高（`CFG=0x243`, `IO=0x2`）。

> 注：`PlatformBm.patch` 同时保留了开发排错阶段的实验函数（如 `GunyahProbe` / `TouchSpiSelfTest` 中访问 `0xA92000` 页的部分）。若仅需稳定引导，请在编译前移除 `TouchDiagAll()` 中的实验性 SPI/Gunyah 探测调用。

### 3. `KernelErrataPatcher.patch` + `ShellCode.h`
- 新增对新版 Windows 11 ARM64（含 Germanium/Selenium 等）`OslArm64TransferToKernel` 偏移支持与 Cortex-A715/A710/X3 异构核 `0x3E` BugCheck 绕过。

---

## 构建复现步骤

1. **拉取基准仓库与子模块**：
   ```bash
   git clone https://github.com/edk2-porting/edk2-msm.git
   cd edk2-msm
   git checkout e195262
   git submodule update --init --recursive
   ```

2. **覆盖平台文件并打补丁**：
   ```bash
   cp -r /path/to/sheng-sm8550-uefi/src/uefi/configs/* configs/
   cp -r /path/to/sheng-sm8550-uefi/src/uefi/Platform/* Platform/
   cp -r /path/to/sheng-sm8550-uefi/src/uefi/Silicon/* Silicon/

   git apply /path/to/sheng-sm8550-uefi/src/uefi/patches/PlatformBm.patch
   git apply /path/to/sheng-sm8550-uefi/src/uefi/patches/KernelErrataPatcher.patch
   git apply /path/to/sheng-sm8550-uefi/src/uefi/patches/sm8550-platform.patch
   ```

3. **准备设备闭源依赖（需自行从设备或上游 `edk2-msm-binary` 获取）**：
   - 将 SM8550 / `sheng` 所需的闭源 UEFI DXE 放入 `Platform/EFI_Binaries/`。
   - 将设备 DTB 放入 `Platform/Xiaomi/sm8550/FdtBlob_compat/sheng.dtb`。

4. **编译 ACPI 表（`.dsl` / `.asl` -> `.aml`）**：
   ```bash
   cd Platform/Xiaomi/sm8550/AcpiTables
   iasl -tc DSDT.dsl
   iasl -tc SSDT-PEP0.asl
   cd ../../../../Silicon/Qualcomm/sm8550/AcpiTables
   for f in APIC.dsl FACP.dsl GTDT.dsl PPTT.dsl; do iasl -tc "$f"; done
   ```

5. **编译 UEFI `boot.img`**：
   ```bash
   cd /path/to/edk2-msm
   ./build.sh --device sheng --toolchain GCC5 --skip-rootfs-gen
   ```
   > 提示：`FD` 经过 LZMA 压缩，校验字符串请直接检查 `workspace/Build/sheng/RELEASE_GCC5/AARCH64/BdsDxe.efi`。
