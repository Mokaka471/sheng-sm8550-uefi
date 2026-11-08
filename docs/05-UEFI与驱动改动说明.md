# UEFI 与驱动改动说明

> [!IMPORTANT]
> **纠错（2026-11-08）**：本文早期把 TLMM 基址从 `0x0F100000` 改成了 `0x0F000000`，
> 那是**错误的方向**——后者在硬件上不存在，所有访问都会总线中止。
> 正确做法是保留 `0x0F100000`，并把引脚值改成 `0x84`（mux=1）。
> 按键 hook 与 GENI SPI 两节的修复仍然有效。


> 这个文件记录本项目对代码做的实质修改。其中前三项**与触控无关**，
> 适用于任何 SM8550 的 WoA 移植，值得单独抄走。

---

## 一、TLMM 基址修正（重要，通用）

### 问题

平台文件里 TLMM 按 **SM8250（kona）的三分块布局**写：

```c
{"TLMM_WEST",  0x0F100000, 0x00300000, ...},
{"TLMM_SOUTH", 0x0F500000, 0x00300000, ...},
{"TLMM_NORTH", 0x0F900000, 0x00300000, ...},
```

而 SM8550 是**单一扁平块**：

```
pinctrl@f000000 { reg = <0xf000000 0x1000000> }     // dump.dts
pinctrl-sm8550.c: .ctl_reg = 0x1000 * id            // 没有 +1
```

后果：所有引脚写入都偏了 `0x100000`，全打在空洞上。**写空洞不报错，只有读才超时**，
所以表现成"配置看起来生效了，但 SPI 永远超时"。

### 改法

`Platform/Xiaomi/sm8550/Library/sheng/PlatformMemoryMapLib/PlatformMemoryMapLib.c`：

```c
/* SM8550 TLMM 是单一 16MB 扁平块，不是 SM8250 的三分块 */
{"TLMM", 0x0F000000, 0x01000000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
```

同时把代码里所有 `0x0F1xxxxx` 改成 `0x0F0xxxxx`（`GPIO_CFG(pin) = 0x0F000000 + pin * 0x1000`）。

### 一个容易踩的坑

改了地址但没改**内存映射**，后果不是"读到 0"，而是 **Data Abort（Translation Fault）**：

```
Data abort: Translation Fault
FAR=0x47  ESR: EC 0x25
CpuDxe.dll / BdsDxe.dll
```

因为那块地址在 MMU 里根本没映射。**地址和映射必须同时改。**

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

## 五、怎么应用补丁

```bash
git clone <你的 edk2-msm 分支>
cd edk2-msm
git apply /path/to/src/uefi/PlatformBm.patch
```

补丁内容为 `PlatformBm.c` + `PlatformBootManagerLib.inf` 的本地改动全集
（包含诊断阶梯、Gunyah 探测、按键修复等；**触控相关的引脚配置代码建议整段删掉**，
因为在这台机器上它永远不会生效，而且每次启动都会触发 SError）。

内存映射的改动**不在补丁里**（该文件在原始仓库中是未跟踪状态），
请按本文第一节手动修改。

---

## 六、驱动

### `src/driver/TlmmProbe/`

一个**不依赖 ACPI 设备**的 legacy 内核驱动，用 `sc start` 直接跑，
用来回答"这个上下文能不能访问 TLMM"。

设计要点：`ProbeState` 事前落盘（`ZwSetValueKey` + `ZwFlushKey`），
真的碰硬件之前先写标记，蓝屏后下次开机能看到死在哪一步，**不会蓝屏循环**。

实测结果：读 TLMM → `WHEA_UNCORRECTABLE_ERROR (0x124)`。

### `src/driver/ShengTouchDirect/`

触控 HID minidriver 全栈（HID report descriptor + GENI SPI + Novatek 固件下载 +
760 字节帧解析）。**能出设备节点，但在这台机器上设备始终 `Disconnected`，
`IRP_MN_START_DEVICE` 不触发，所以整条链路从未真正运行过。**

保留它的价值在于：GENI SPI 传输层（见第三节）和 Novatek 协议实现是可复用的，
换一台 TLMM 没被锁的机器就能直接用。

> 两个工程都需要 VS + WDK 编译，`.sys` 需要自行签名（测试签名模式）。
> 仓库里不含任何已签名的二进制。
