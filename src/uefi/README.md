# UEFI 改动补丁

`PlatformBm.patch` 是 `Platform/RenegadePkg/Library/PlatformBootManagerLib/`
下 `PlatformBm.c` 与 `PlatformBootManagerLib.inf` 的本地改动全集
（约 2900 行，含诊断阶梯、Gunyah 探测、按键修复、FDT 解析）。

## 应用

```bash
git clone <edk2-msm 分支>
cd edk2-msm
git apply /path/to/PlatformBm.patch
```

## 注意

1. 补丁里**包含大量已失效的触控实验代码**（引脚配置、诊断阶梯、Gunyah 探测）。
   在这台机器上那些代码永远不会成功，而且每次启动都会触发 SError。
   **实际使用时建议整段删除**，只保留两处真正有价值的修复：

   - `IsOsLoader()` + `HookedStartImage` 的条件清理（修 Boot Menu 按键）
   - 与 `TouchDiagAll()` 相关的诊断框架（换机型后可复用）

2. 内存映射的改动**不在补丁中**——`Platform/Xiaomi/sm8550/Library/` 在整个仓库里是
   未跟踪状态，无法生成 diff。请手动修改：

   ```c
   /* 原：三块 SM8250 布局 TLMM_WEST/SOUTH/NORTH */
   {"TLMM", 0x0F000000, 0x01000000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
   ```

3. 编译（WSL/GCC5）：

   ```bash
   ./build.sh --device sheng --toolchain GCC5 --skip-rootfs-gen
   ```

   产物校验技巧：FD 是压缩的，`grep` 字符串搜不到，要查
   `workspace/Build/sheng/RELEASE_GCC5/AARCH64/BdsDxe.efi`。
