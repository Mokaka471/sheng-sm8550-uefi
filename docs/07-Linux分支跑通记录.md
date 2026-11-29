# Linux 分支跑通记录（Ubuntu 24.04 + GNOME）

> 本来只是为了给 WoA 找一个「硬件是好的」参照，结果顺手把这台机器跑成了一台可用的平板。
> 记录在这里，方便复现，也方便别人对照判断哪些硬件本身没问题。

---

## 1. 为什么会有这条线

在推进 Windows 侧驱动的同时，使用社区内核（`sai10cean/Xiaomipad-6s-pro-Linux` / `map220v/sm8550-mainline` sheng 分支）跑通了一套完整的 Ubuntu 24.04 + GNOME 环境，作为评估本机硬件状态、寄存器配置与引脚复用的黄金对照。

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
| 音频（WCD9385 + 6× CS35L43） | ✅ **扬声器与耳机播放已打通**（录音通路待完善） |

---

## 5. 音频打通记录（扬声器 / 耳机播放已可用）

早期测试时曾出现 `snd-sc8280xp: WCD Playback: codec dai not found`、`/proc/asound/cards` 为空及 `q6apm-dai: DSP returned error[100100c] 1`（`Memory_map_regions failed` / `Buffer Allocation failed rc = -22`），导致播放失败或系统只显示 Dummy Output。

后续排查与修复要点如下：

1. **声卡模块加载顺序**（`/etc/modules-load.d/sheng-audio.conf`）：
   按序确保以下模块就位：`tx-macro` → `soundwire-qcom` → `wcd938x-sdw` → `wcd938x` → `sc8280xp`。
2. **`q6apm-dai` 与 DSP 共享内存映射**：
   基于内核 commit `ba63cef0d132` 本机编译 `sound/soc/qcom/qdsp6` 模块（固定 `CONFIG_LOCALVERSION=-sm8550-gba63cef0d132`），排查并解决首次探测时的 DSP 映射异常后，音频播放不再报 `rc = -22`。
3. **修复 Dummy Output（UCM `HiFi.conf` 配置冲突）**：
   - 原 `HiFi.conf` 声明了 `HDMI → hw:CardId,3`，但实际声卡仅存在 `pcm0p` / `pcm1p` / `pcm2c`（**没有 `pcm3`**）。
   - PulseAudio / PipeWire ACP 探测 profile 时，只要 UCM 中任意一个声明的 PCM 打开失败，就会把整个 `HiFi` profile 丢弃，退化成 Dummy Output。
   - 在 `HiFi.conf` 中注释掉不存在的 HDMI 段及暂未打通的录音段（`hw:CardId,2` 目前 `arecord` 打开正常但读取报 `EIO`）后，系统成功识别出 **`Speaker playback`** 与 **`Headphones playback`**，扬声器与耳机播放功能全部恢复正常。

> 待办：继续排查 `arecord -D hw:0,2` 读取报 `EIO` 的原因，修好录音通路后再恢复 `HiFi.conf` 中的麦克风配置段。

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
