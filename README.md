# 小米平板 6S Pro（sheng / SM8550）WoA 移植记录

**Windows 11 ARM64 能跑起来，但板级 IO 全灭。本文档记录原因、证据，以及六条已经排掉的路。**

<p align="center">
  <b>结论：触屏 / 键盘 / 触控板 / 手写笔 / WiFi / 蓝牙 —— 全部不可用</b><br>
  根因：整块 TLMM（引脚控制器）在 hypervisor 层被移出本 VM 的地址映射
</p>

---

## 目录

- [现状](#现状)
- [核心结论：为什么一切都卡在同一处](#核心结论为什么一切都卡在同一处)
- [给其它机型的一句话判据](#给其它机型的一句话判据)
- [仓库内容](#仓库内容)
- [参考数据](#参考数据)
- [不包含的内容](#不包含的内容)
- [致谢](#致谢)

---

## 现状

设备：小米平板 6S Pro 12.4，代号 `sheng`，SoC `SM8550`（骁龙 8 Gen 2），
通过 `edk2-msm` 编译的 UEFI 引导 Windows 11 24H2 ARM64。

### ✅ 可用

| 功能 | 说明 |
| :--- | :--- |
| 8 核 SMP | 全部在线 |
| UFS | 正常，可作系统盘 |
| USB | XHCI 正常，外接键鼠/扩展坞可用（扩展坞需独立 PD 供电） |
| 显示 | 可用，但来自 XBL 点亮的 splash framebuffer，无 DSI 驱动 → 亮度固定、无加速 |
| ACPI / 中断 / 定时器 | 正常 |

### ❌ 不可用（已定论）

| 功能 | 阻塞点 |
| :--- | :--- |
| **触屏** | 6 个引脚被划给安全 VM，TLMM 不可访问 |
| **原厂键盘 + 触控板** | Nanosic NS803 走 I2C，四道门全部卡死 |
| **手写笔** | 与触屏共用 SPI |
| **霍尔（吸附/合盖）** | GPIO171/172 需 mux |
| **WiFi / 蓝牙** | WCN6855 需 `wl-reset`/`bt-en` 拉高才能上电 |

### ⚠️ 未完成（不是判死，是没做）

音频、GPU 加速、摄像头、睡眠（Modern Standby）、充电/电量。

这些的共同点是**缺高通专有驱动或签名固件**，不是缺权限。详见
[`docs/00-项目现状与结论.md`](docs/00-项目现状与结论.md)。

---

## 核心结论：为什么一切都卡在同一处

SM8550 的 TLMM 是**一整块 16MB 的扁平地址空间**（`0x0F000000`），
所有引脚的复用、上下拉、驱动强度、输入输出，都在这块里。

而在本机上，这块地址**不在 HLOS VM 的 stage-2 页表里**。任何访问：

| 上下文 | 表现 |
| :--- | :--- |
| UEFI（`MmioRead32`） | 静默重启，无异常转储 |
| UEFI（走 TZ `SCM_IO`） | 返回 `0x80000001`，被拒 |
| Windows 内核驱动 | `WHEA_UNCORRECTABLE_ERROR (0x124)` |

三种上下文、同一种死法。**这不是权限判定，没有可绕过的开关**——那几页压根不在映射里。

机制上，TLMM 被登记成了 Gunyah 的 **mem-access 资源**：Android 启动时通过
`gh_rm_mem_share` 把这些页映射进自己地址空间（它是 `qcom,master` 服务端），
非属主访问直接触发 SError。

而这套登记的源头，写在**出厂 dtbo 的板级设备树里**：

```dts
goodix-berlin@5d {
    qts,trusted-touch-mode         = "vm-gpio";
    qts,trusted-touch-vm-gpio-list = <(-1) 44 0>,<45 0>,<46 0>,<47 0>,<24 0>,<25 0x2008>;
};
```

那是 Xiaomi 为**支付级安全输入**（可信 UI：安全键盘、屏下指纹）做的产品设计。
不是 bug，不是没配好。

👉 完整证据链：[`docs/01-TLMM封锁机制与证据链.md`](docs/01-TLMM封锁机制与证据链.md)

---

## 给其它机型的一句话判据

**动手之前，先 dump 目标机型的 `dtbo.img`，grep 这两个字符串：**

```bash
python src/tools/dtbo_parse.py grep dtbo.img qts,trusted-touch tlmm-vm-mem-access
```

| 结果 | 含义 |
| :--- | :--- |
| **命中** | 引脚已被划给安全 VM，**这块板别碰**，投入不会有回报 |
| **不命中** | TLMM 在 HLOS 手里，正常移植流程可行 |

同一颗 SoC、不同单板，WoA 的难度可以是"改个地址就通"和"三条路全堵死"的区别。
社区里那些"触控好用"的演示，多半只是因为它那块板子没上这道锁。

> 另外可以查 `qts,trusted-touch` 之外的两个旁证：
> `/proc/device-tree/soc/` 下有没有 `tlmm-vm-mem-access` 节点、
> 以及 Android 里 `lsmod | grep gh_tlmm` 有没有加载。

---

## 仓库内容

```
docs/                逆向结论与记录（建议按编号顺序读）
 ├ 00-项目现状与结论.md
 ├ 01-TLMM封锁机制与证据链.md      ★ 核心
 ├ 02-尝试记录与失败清单.md        ★ 六条路各自死在哪
 ├ 03-Gunyah协议逆向.md            ★ hypercall / msgq / RM 消息号
 ├ 04-键盘触控板与dtbo.md          ★ dtbo 结构 + 键盘四道门
 ├ 05-UEFI与驱动改动说明.md        ★ 三个通用 bug 的修法
 └ 06-排错手册.md                  ★ 症状 → 原因

src/uefi/            PlatformBm.patch（UEFI 本地改动全集）+ 应用说明
src/driver/          两个自研驱动源码（源码only，不含签名二进制）
 ├ TlmmProbe/        legacy 驱动，探测 TLMM/SPI 可达性
 └ ShengTouchDirect/ 触控 HID minidriver 全栈（GENI SPI + Novatek 协议）

src/tools/           解析脚本
 ├ dtbo_parse.py     dtbo 条目列表 / 关键字检索 / 单棵 DT 导出
 ├ hvc_scan.py       扫 .ko 里的 Gunyah hypercall 编号
 ├ elf_scan.py       ELF 段/字符串扫描
 ├ gpio_users.py     从 DTS 反查某引脚被谁使用
 ├ regwalk.py        离线解析 Windows SYSTEM hive
 └ pe_str.py         PE 文件字符串提取

evidence/            证据摘录（纯文本，体积很小）
 ├ tlmm-lock-list.txt      17 个被封锁引脚及用途
 ├ hypercall-table.txt     hypercall 编号与返回码
 └ dtbo-keyword-scan.txt   57 个 dtbo 条目的关键字检索结果
```

---

## 参考数据

反正在这台机器上用不到了，留给别人省点功夫。

### 触控（Novatek NT36532，无 flash 架构）

| 项 | 值 |
| :--- | :--- |
| SPI 控制器 | `qupv3_1_se4` @ `0x00A90000`，19.2 MHz，mode 0，CS0 |
| 引脚 | CLK=46(MUX1) MOSI=45 MISO=44 CS=47 RST=24 INT=25 |
| 读协议 | tx=`n+1`, rx=`n+2`, payload 从 `rx[2]` 起 |
| 写协议 | `tx[0] = (addr & 0x7F) \| 0x80` |
| 触摸帧 | 页 `0x117700` + `0x40`，长度 **760**，槽步长 **0x4C** |
| X/Y | `+8/+9`、`+10/+11`，单位 1/10 像素 |
| 芯片 ID | 页 `0x1FB104` offset `0x04` → `0E 00 04 32 65 03` |
| 软复位 | `0x1FB43E`（走 SPI，**不需要 GPIO**） |
| 面板 | 60 × 40 通道 + 4 键 |
| 固件下载 | cascade 头 `partition=16` / `ilm_dlm_num=2`，自动拷贝模式约 97ms |

### 键盘（Nanosic NS803）

| 项 | 值 |
| :--- | :--- |
| 总线 | `i2c@884000`（`qupv3_2_geni_se@8c0000`），地址 `0x4C`，1 MHz |
| 引脚 | SDA=60 SCL=61，INT=62，STATUS=56，SLEEP=57，RESET=58 |
| 供电 | PMIC LDOB6 / LDOB12 / LDOB13（需 RPMH 投票） |
| pogo 三触点 | **仅充电**（`xiaomi,pogocharge`），无数据 |

### WiFi / 蓝牙（WCN6855，PCIe）

```
wlan-en / wl-reset = GPIO80
bt-en              = GPIO81
bt-sw-ctrl         = GPIO82
wlan-sw-ctrl       = GPIO83
```

四个脚都不在封锁名单里，但**上电需要写 GPIO 输出 → 仍是 TLMM 操作 → 被拦**。

### 关键寄存器

| 名称 | 地址 / 位置 |
| :--- | :--- |
| TLMM 基址 | `0x0F000000`（16MB，每脚 4KB 一页） |
| GCC QUPV3_WRAP1_S4_CBCR | `0x00152008`（bit26=S4, 19=core, 18=core2x, 20=m_ahb, 21=s_ahb） |
| GENI `SE_HW_PARAM_0` | SE base + `0xE24`（FIFO 深度 bits[21:16]） |
| GENI `FW_REVISION_RO` | SE base + `0x68` |

---

## 不包含的内容

因涉及厂商固件或第三方专有软件，以下**不在本仓库**：

- 设备固件镜像（`xbl_a.img` / `boot.img` / `dtbo.img` / UEFI FD）
- 整棵 `dump.dts`（922 KB 设备树）、Windows `SYSTEM` hive
- 从其它机型提取的驱动包（Mi Pad 5 / Surface 等）
- Novatek / Goodix 厂商 `.sys` 与 `.bin` 固件
- 已签名的自研驱动（源码在 `src/driver/`，请自行编译并签名）

文档中的 DT 片段均为**小段引用**，用于说明机制。

---

## 致谢

- [**map220v/sm8550-mainline**](https://github.com/map220v/sm8550-mainline) —— sheng 的 mainline 驱动，
  本文档里 Novatek 的传输协议与帧格式全部来自它的 `nt36532e/`
- [**edk2-msm / Renegade Project**](https://github.com/edk2-msm) —— UEFI 基础工程
- 酷安 / 哔哩哔哩上所有公开过骁龙 8 系 WoA 移植经验的人

---

## License

代码（`src/`）MIT；文档（`docs/`、`README.md`）CC BY-SA 4.0。

---

<p align="center"><sub>如果你正在做同类移植，先跑一遍那条 dtbo 判据，能省你两周。</sub></p>
