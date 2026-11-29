# UEFI 与驱动改动说明

> 本文记录本项目对 UEFI 与自研驱动做的实质修改，适用于 SM8550 平台的 WoA 移植参考。

---

## 一、TLMM 基址与内存映射（重要，通用）

### 正确配置

SM8550 的 TLMM 基址为 **`0x0F100000`**（单一 4 MB 连续空间覆盖全部 214 个引脚），切勿沿用 SM8250 的三分块映射或误写成不存在的 `0x0F000000`（访问不存在的 MMIO 窗口会触发异步 SError 导致看门狗复位）。

在 `Platform/Xiaomi/sm8550/Library/sheng/PlatformMemoryMapLib/PlatformMemoryMapLib.c` 中配置：

```c
/* SM8550 TLMM 在 0x0F100000，4 MB 覆盖全部 214 个引脚 */
{"TLMM", 0x0F100000, 0x00400000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
```

同时确保所有引脚读写均基于 `0x0F100000 + pin * 0x1000`，触控 SPI 引脚（GPIO44..47）mux 值为 `0x84`（`mux=1` → `qup1_se4`）。

### 常见坑点

若只改代码里的物理地址而未同步更新 `PlatformMemoryMapLib.c` 的 MMU 映射，会直接触发 `Data abort: Translation Fault (FAR=0x47, ESR EC=0x25)`，**地址与内存映射必须同时保持一致**。

---

## 二、Boot Menu 按键失效（通用性很强）

### 现象

倒计时界面里电源键正常（长按能暂停、进 Boot Menu），**一进图形 Boot Menu，
音量键和电源键全部失效**，只能等超时自动启动。

### 根因

`HookedStartImage` 对**任何** `StartImage` 调用都做两件事：

```c
gBS->SetTimer(mButtonTimerEvent, TimerCancel, 0);   // 杀掉 SPMI 按键轮询
gBS->CloseEvent(mButtonTimerEvent);

gST->ConIn->ReadKeyStroke = mOrigConInReadKeyStroke; // 拆掉音量键→方向键的映射
```

图形 Boot Menu 也是通过 `StartImage` 启动的，所以一进菜单输入就永久失效。

这段逻辑本意是修 "bootmgfw.efi 启动时挂起"，但把菜单一起误伤了。

### 改法

用 DevicePath 区分"OS loader"和"固件内的 app"：

```c
STATIC BOOLEAN IsOsLoader (EFI_HANDLE ImageHandle)
{
  EFI_DEVICE_PATH_PROTOCOL *Dp;
  FILEPATH_DEVICE_PATH     *Fp;

  Dp = DevicePathFromHandle (ImageHandle);
  if (Dp == NULL) {
    return FALSE;                       // Boot Menu 的 app 没有 DevicePath
  }

  // 只有带 MEDIA_FILEPATH 节点、且以 .efi 结尾的才算 OS loader
  ...
}

if (IsOsLoader (ImageHandle)) {
    /* 清理定时器 + 恢复 ConIn + 恢复原 StartImage */
} else {
    /* 保留 hook，让菜单能正常按键 */
}
```

实测：Boot Menu 的 `StartImage` 调用带 `dp=0`（无 DevicePath），
所以这个判据足够区分。修好后音量键恢复正常。

> 顺带：调试时可以打印 `[BTN] StartImage h=%p dp=%p os=%d`，
> 一眼看出菜单是否经过这条路径。

---

## 三、GENI SPI 传输层（自研驱动里）

对照 Linux `spi-geni-qcom.c` 修正的四个错误，都是会导致 `0xC00000B5` 超时的：

| 项 | 错误写法 | 正确做法 |
| :--- | :--- | :--- |
| TX FIFO 已用字数 | `status & 0xFF` | `status & 0x0FFFFFFF`（`TX_FIFO_WC` 是 bits[27:0]） |
| FIFO 深度 | 写死 16 | 从 `SE_HW_PARAM_0 (0xE24)` 的 bits[21:16] 读 |
| packing 配置 | 写死 `0x000FFAFE` | 按 `geni_se_config_packing()` 现算，正确值含 stop bit：`0x000FFEFE` |
| 错误检测 | 只查 ILLEGAL/FAILURE | 还要查 **M_CMD_OVERRUN**、CANCEL、ABORT |

第二种错误最隐蔽：一次把 763 字节灌进 64 字节 FIFO 会触发 overrun，
而代码不检查它，就会死等 CMD_DONE → 超时。

---

## 四、Novatek 传输与帧解析

从 [map220v/sm8550-mainline](https://github.com/map220v/sm8550-mainline) 的
`drivers/input/touchscreen/nt36532e/` 提取，并与 dtbo 交叉核对：

```
SPI 读协议      tx = n+1, rx = n+2, payload 从 rx[2] 起
SPI 写协议      tx[0] = (addr & 0x7F) | 0x80
页选择          nvt_set_page()
触摸帧          页 0x117700，payload 从 +0x40，长度 760
手指槽          步长 0x4C（76），第 i 指起点 = 0x4C * i
X / Y           +8/+9、+10/+11，单位 1/10 像素
压力            +60/+61
触摸宽度        +24/+25
芯片 ID         页 0x1FB104，offset 0x04，6 字节 0E 00 04 32 65 03
软复位          0x1FB43E（SWRST_SIF），走 SPI，不需要 GPIO
FW 信息         0x11C478（EVENT_BUF 0x11C400 + 0x78）
事件缓冲        0x11C400
```

> 注意：Xiaomi 私有驱动用的是另一套 "Host Touch Polling"（frame_len=5160），
> 与 mainline 的 760 字节帧**不是一回事**。如果要用厂商驱动，得按 5160 解析。

---

## 五、应用补丁

完整编译教程请参见 [`src/uefi/README.md`](../src/uefi/README.md)，核心补丁位于 `src/uefi/patches/`：

```bash
git clone https://github.com/edk2-porting/edk2-msm.git
cd edk2-msm
git checkout e195262
git apply /path/to/src/uefi/patches/PlatformBm.patch
git apply /path/to/src/uefi/patches/KernelErrataPatcher.patch
git apply /path/to/src/uefi/patches/sm8550-platform.patch
```

---

## 六、自研驱动：`src/driver/ShengTouchDirect/`

触控 HID minidriver 全栈（HID report descriptor + GENI SPI + Novatek 固件下载 + 760 字节帧解析），其中 GENI SPI 传输层（见第三节）与 Novatek 协议实现可作为 SM8550 SPI 触控开发的独立参考。

> 工程需要 VS + WDK 编译，`.sys` 需自行在测试签名模式下签名；仓库不含已签名的二进制。
