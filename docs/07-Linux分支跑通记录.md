# Linux 分支跑通记录（Ubuntu 24.04 + GNOME）

> 本来只是为了给 WoA 找一个「硬件是好的」参照，结果顺手把这台机器跑成了一台可用的平板。
> 记录在这里，方便复现，也方便别人对照判断哪些硬件本身没问题。

---

## 1. 为什么会有这条线

Windows 那边卡在触控上很久。为了确认「是驱动问题还是硬件根本不能访问」，
用社区内核（`sai10cean/Xiaomipad-6s-pro-Linux` / `map220v/sm8550-mainline` sheng 分支）
跑了一次 Linux —— 结果是触控、键盘、触控板、WiFi、蓝牙全通。

**这一步直接证伪了「TLMM 被 hypervisor 封锁」的错误结论**，是整个项目的转折点。

---

## 2. 分区与引导

原机 `super`（Android）与 `userdata` 保留，删掉原来的 `esp` + `win`，新建一个 ext4：

| 分区 | 用途 |
| :--- | :--- |
| `boot_a` | 原厂 Android boot.img（`fastboot --set-active=a` 可回 Android） |
| `boot_b` | Linux 内核（自建 boot.img） |
| `sda30`，卷标 `linux` | 根文件系统，ext4，约 104 GB |

```bash
fastboot flash boot_b boot-sheng-linux.img
fastboot --set-active=b
```

`boot.img` 是手写的 v0 头，cmdline：

```
root=PARTLABEL=linux rw rootwait console=tty0
```

内核来自社区 deb 包里的 `Image.gz-dtb_sheng`（内核 + DTB 已拼接），882 个模块（`.ko.zst`）。

---

## 3. 固件：最容易漏的一步

社区固件包把文件装在 `/usr/lib/{qcom,ath12k,novatek,nanosic,cirrus,qca}/`，
而内核去 `/lib/firmware/<subdir>/` 找。需要让两边对上（软链或复制皆可）：

```bash
cd /usr/lib/firmware
for d in qcom ath12k novatek nanosic cirrus qca; do ln -sfn ../$d $d; done
```

**最容易漏的是 `nanosic` 和 `qca`**（键盘 MCU 与蓝牙），漏了的表现是：

```
nanosic_wn8030 2-004c: Direct firmware load for nanosic/MCU_Upgrade.bin failed with error -2
bluetooth hci0: Direct firmware load for qca/hmtbtfw20.tlv failed with error -2
```

另外 Ubuntu 24.04 自带的 `linux-firmware` 只到 Adreno a702，**没有 a740**，
需要从上游单独取两个文件放进 `qcom/`：

| 文件 | 大小 | 来源 |
| :--- | ---: | :--- |
| `a740_sqe.fw` | 76,724 | linux-firmware 上游 `qcom/` |
| `gmu_gen70200.bin` | 66,844 | 同上（文件名不带 a740，别找错） |

缺这两个的表现：

```
adreno 3d00000.gpu: Direct firmware load for qcom/a740_sqe.fw failed with error -2
→ 没有 /dev/dri/renderD128 → GNOME 黑屏但有背光
```

补上之后：

```
[drm] Loaded GMU firmware v4.1.9
```

---

## 4. 结果

| 功能 | 状态 |
| :--- | :--- |
| 触控（Novatek NT36532） | ✅ `/dev/input/event*` 正常 |
| 磁吸键盘 + 触控板 | ✅ |
| 显示 + GPU 加速 | ✅ `card0` + `renderD128` |
| WiFi（ath12k / WCN7850） | ✅ |
| 蓝牙 | ✅ `QCA setup on UART is completed` |
| 开机进桌面 | ✅ 约 18 秒，GDM 自动登录 |
| 音频（WCD9385 / SoundWire） | ❌ 未解决 |

---

## 5. 音频为什么没通

```
platform sound: deferred probe pending: snd-sc8280xp: WCD Playback: codec dai not found
/proc/asound/cards → no soundcards
```

- `soundwire_qcom` 控制器能绑上（DT 是 `qcom,soundwire-v2.0.0`，驱动 alias 覆盖）
- 但 `/sys/bus/soundwire/devices/` 始终为空 → **WCD9385 没在总线上应答**
- 同时 `qcom-apm gprsvc: CMD timeout for [1001021]` → **ADSP 的 GPR 服务没就绪**

也就是说要同时解决「编解码器枚举（供电/复位）」和「ADSP 音频服务」两件事，
属于需要单独攻关的一块。它不影响其它功能。

---

## 6. 顺手做的两个调试通道（没有串口线也能救砖）

### 6.1 USB 复合 gadget（CDC-ACM 串口）

内核 `CONFIG_USB_CONFIGFS=y`，可以自己造一个 USB 串口，Windows 认作 COM 口：

```
/sys/kernel/config/usb_gadget/g1
  idVendor 0x1d6b, idProduct 0x0104
  functions/acm.usb0   → Windows: usbser.sys → COMx
```

配一个 `ttyGS0-getty.service` 自动登录 root，就得到一个随时可用的控制台。

> RNDIS 网卡那条路没成：Windows 只拿到 `USB\COMPAT_VID_1d6b&Class_02&SubClass_06`，
> 没有 `MS_COMP_RNDIS` 兼容 ID，驱动不匹配。串口够用就没继续折腾。

### 6.2 串口传文件（不进 recovery 也能推文件）

串口没有文件传输协议，但可以借 `head -c` 精确限长，让管道自己结束：

```bash
# 设备侧
head -c <base64长度> | base64 -d > /path/to/file
# 主机侧：按 76 字符换行写 base64 文本，写完管道即结束
```

66 KB 的固件约 0.8 秒传完，`sha256sum` 校验一致。

---

## 7. 回到 Android / Windows

```bash
fastboot --set-active=a     # 回 A 槽（原厂 Android boot）
fastboot --set-active=b     # 回 B 槽（Linux）
```
