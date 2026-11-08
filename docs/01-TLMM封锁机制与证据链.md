# TLMM 封锁机制与证据链

> 这是整个项目最核心的一篇。它解释了为什么这台机器上的触控"无论怎么写驱动都不行"。

---

## 1. TLMM 是什么

SoC 的引脚控制器（pin controller），SM8550 上是**一整块扁平地址空间**：

```
基址 0x0F000000，长度 0x1000000（16MB）
每个引脚占 0x1000（4KB）一页：
    CFG   = 0x0F000000 + pin * 0x1000        # mux / pull / drive / OE
    IO    = 0x0F000000 + pin * 0x1000 + 0x4  # bit0 = 输入电平, bit1 = 输出电平
寄存器位定义：
    mux  = bits[5:2]
    pull = bits[1:0]     (1 = pull-down, 3 = pull-up)
    drv  = bits[8:6]     (0~7 对应 2/4/6/8/10/12/14/16 mA)
    oe   = bit9
```

依据：`dump.dts` 里 `pinctrl@f000000 { reg = <0xf000000 0x1000000> }`，
以及 Linux `pinctrl-sm8550.c` 的 `ctl_reg = 0x1000 * id`（**没有 +1**）。

> ⚠️ 常见坑：SM8250（kona）时代是三块布局 `0x0F100000 / 0x0F500000 / 0x0F900000`。
> 本项目的 UEFI 平台文件最初就是从 SM8250 抄的，导致所有引脚写入偏了 0x100000，
> 全打在空洞上——这是最早期"SPI 永远超时"的真正原因，详见
> [`05-UEFI与驱动改动说明.md`](05-UEFI与驱动改动说明.md)。

---

## 2. 封锁的事实：三处独立证据

### 2.1 引脚清单（来自设备）

Android 运行时设备树里有：

```dts
tlmm-vm-mem-access {
    compatible = "qcom,tlmm-vm-mem-access";
    qcom,master;
    tlmm-vm-gpio-list = <0x79 0x56 0x00  0x79 0x57 0x00  0x79 0x85 0x00
                         0x79 0x89 0x00  0x79 0x2c 0x00  0x79 0x2d 0x00
                         0x79 0x2e 0x00  0x79 0x2f 0x00  0x79 0x18 0x00
                         0x79 0x19 0x00  0x79 0x5b 0x00  0x79 0x38 0x00
                         0x79 0x39 0x00  0x79 0x3a 0x00  0x79 0x3b 0x00
                         0x79 0x0d 0x00  0x79 0x30 0x00>;
};
```

三元组是 `<TLMM phandle(0x79) 引脚号 标志>`，换成十进制：

**13, 24, 25, 44, 45, 46, 47, 48, 56, 57, 58, 59, 86, 87, 91, 133, 137**（共 17 个）

| 引脚 | 用途 |
| ---: | :--- |
| 24, 25 | 触屏 复位 / 中断 |
| 44–47 | 触屏 SPI：MISO / MOSI / CLK / CS |
| 56, 57, 58 | 键盘 MCU：status / sleep / reset（59 待定） |
| 86, 87 | 主/副屏 DSI TE + ESD |
| 133, 137 | 面板复位 / ESD |
| 13, 48, 91 | 未在 DTS 中被引用，用途不明 |

### 2.2 出货镜像里的原始声明

这些脚**不是运行时偶然被划走的**，而是写在出厂 `dtbo.img` 的板级 DT 里：

```dts
goodix-berlin@5d {
    qts,trusted-touch-mode          = "vm-gpio";
    qts,trusted-touch-spi-irq       = <569>;
    qts,trusted-touch-vm-gpio-list  = <(-1) 44 0>, <45 0>, <46 0>, <47 0>, <24 0>, <25 0x2008>;
};
```

`-1` 是 phandle 占位（按索引引用 TLMM），括号里是 `引脚号 标志`。
六个脚与 2.1 完全对应。

`QTS` = Qualcomm 的 Trusted UI（可信界面）方案，用途是**支付级安全输入**：
安全键盘、屏下指纹那一下点击，必须由受保护的 VM 处理，主系统不能旁听。

同一台机器上 `vendor.qti.hardware.tui_comm@1.0-service-qti` 确实在跑（dmesg 9.98s）。

**结论：这是产品级设计决定，不是 bug，也不是"系统没配好"。**

### 2.3 三条独立的致命实验

| 实验 | 结果 |
| :--- | :--- |
| UEFI 直读 `0x0F018000`（GPIO24） | 亮 logo 后**静默重启**（无异常转储） |
| UEFI 走 TZ（`SCM_IO_READ`, fn `0x42000501`） | 返回 `0x80000001` / `0x00000001`，**被拒** |
| Windows 内核驱动读 TLMM | **WHEA_UNCORRECTABLE_ERROR (0x124)** |

三种上下文、同一种死法。`0x124` 尤其说明问题：Windows 把那次访问的 **SError（异步外部中止）**
捕获成了硬件错误；UEFI 里没人接 SError，所以表现为静默复位。

---

## 3. 关键细节：被锁的是整块窗口，不是那 17 个脚

我们做过一次对照实验：**GPIO60 (0x0F03C000) 不在名单里**，直读它照样重启。

**所以拦截粒度是整个 16MB 窗口**，名单描述的是"哪些脚需要走代理服务"，不是"只有这些脚不可访问"。

这一点极其重要，因为很多"绕过封锁"的思路（"避开这几个脚就行"）就死在这个误解上。

合理的解释：TLMM 的所有权在 XBL 建 VM 时是**整体授予或整体收回**的，
只要有一个脚被声明为需要代理，整块 aperture 就从 HLOS 的 stage-2 里摘走。

---

## 4. 机制：Gunyah 的 mem-access 资源

反汇编设备上的 `gh_tlmm_vm_mem_access.ko`（已从 TWRP 拉取）得到完整实现：

### 4.1 模块引用的 API

```
msm_gpio_get_pin_address     # 从 pinctrl 取"引脚寄存器页"的 (start, end)
gh_rm_get_vmid               # 取自身 VMID
gh_rm_mem_share              # 把内存共享给指定 VM
gh_rm_mem_release
gh_rm_mem_reclaim
gh_rm_mem_notify
gh_rm_register_notifier
gh_mem_notifier_register
```

### 4.2 probe 逻辑（反汇编 0x130–0x3d0）

```c
for (每个 gpio in tlmm-vm-gpio-list)
    msm_gpio_get_pin_address(gpio, &range);   // 每个 4KB

gh_rm_get_vmid(2, &vmid);                     // Android = VMID 3

if (DT 有 "qcom,owner-vmid")
    → client 路径：向 owner 申请
else if (DT 有 "qcom,master")
    → master 路径：注册 mem-notifier，当别的 VM 触发缺页时由我代做访问
```

本机 DT 只有 `qcom,master` → Android 是**服务端**。

### 4.3 共享是"按需触发"的

`gh_rm_mem_share` 不在 probe 里，而在 `gh_guest_memshare_nb_handler @0x7d8`：

```
w0=1  w1=0  w2=8  x3=vmid数组  x4=0xc  x6=&mem_handle
bl gh_rm_mem_share
```

在 TWRP 里给这个 handler 挂 kprobe，**稳态 4 秒零触发** → 共享一旦建立就持久有效，
不是每次访问都转发。

### 4.4 为什么"从 OS 里抢权限"这条路不存在

| 常见想法 | 为什么不成立 |
| :--- | :--- |
| 绕开封锁名单里的脚 | 整块窗口都不在映射里 |
| 用 SCM 让 TZ 代做 IO | `SCM_IO_READ/WRITE` 被拒（实测 `0x80000001`） |
| 在驱动里改 ACL / XPU 配置 | 没有"判定"这回事，是页表里没有 |
| 改 XBL/ABL 改资源分配表 | 在 PBL 签名链内，根密钥哈希烧在 QFPROM eFuse |

---

## 5. 一个重要的旁证：我们的 UEFI 和 Android 是同一个 VM

早期一直有个未解的疑点："万一 UEFI 跑在别的 VM 里，那封锁就是另一回事了"。

现在可以排除：**UFS、USB、显示在 UEFI 里都能用**，而这三者必然是 HLOS VM 的资源。
既然能直通它们，说明我们就在那个 VM 里。

于是结论唯一：同一个 VM、同一套资源，**唯独 TLMM 被单独搬走了**。
