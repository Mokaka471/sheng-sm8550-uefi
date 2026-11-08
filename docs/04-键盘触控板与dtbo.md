# 键盘、触控板与 dtbo 逆向

> [!IMPORTANT]
> **纠错（2026-11-08）**：本文曾写「键盘/触控板的引脚被封锁，所以做不了」。
> **这是错的。** 在 Linux 分支上这套磁吸键盘和触控板工作正常，
> 说明那 6 个引脚在 HLOS 侧一直可配置。
> dtbo 与协议参数部分仍然有效，结论部分请按 [`01-TLMM基址与引脚复用.md`](01-TLMM基址与引脚复用.md) 理解。


> 这份文档回答两个问题：原厂键盘走什么协议、以及从 `dtbo.img` 里能挖出什么。

---

## 1. dtbo.img 的结构（值得单独说）

```
magic            0xD7B7AB1E
总长             25,165,824 字节（分区大小）
条目数           57
每个条目         32 字节
内容总计         0xE0B4CB（约 14MB）
```

`dt_table_entry`：`dt_size, dt_offset, id, rev`（全大端）。

**重要发现：每个条目都是一棵完整的板级 DT**（带 `qcom,board-id`、`xiaomi,miboard-id`），
不是 overlay 片段。也就是说这台机器的 dtbo 是"多套完整 DT 各配一个 board-id"，
由 ABL 按板型挑一棵，而不是"基础树 + 48 个 fragment 叠加"。

选中哪一棵由 cmdline 决定：

```
androidboot.dtbo_idx=48
```

本机 entry[48] = 491,746 字节。

解析脚本：`src/tools/dtbo_parse.py`

```bash
python dtbo_parse.py list   dtbo.img
python dtbo_parse.py grep   dtbo.img qts,trusted-touch tlmm-vm-mem-access hypervisor
python dtbo_parse.py dump   dtbo.img 48 | grep -i novatek
python dtbo_parse.py extract dtbo.img 48 entry48.dtb
```

### 检索结果（57 个条目全部扫过）

| 关键字 | 命中条目数 |
| :--- | ---: |
| `hypervisor` | **0** |
| `resource-manager-rpc` | **0** |
| `gunyah-vm` | **0** |
| `tlmm-vm-mem-access` | **0** |
| `tlmm-vm-gpio-list` | **0** |
| `qts,trusted-touch` | 56 |
| `novatek` | 3（entry 47/48/49） |
| `goodix` | 56 |

**这组数字很关键**：`/hypervisor` 相关的节点在任何可刷写镜像里都不存在 →
它们是 Gunyah/QHEE 在启动 VM 时**动态注入**的。
所以"把带 `/hypervisor` 的 DT 塞进 boot.img 让 UEFI 读到 capid"这条路不存在。

---

## 2. 原厂键盘：I2C，Nanosic NS803

### 2.1 pogo 三触点只充电

```dts
xm_main_charge {
    compatible = "xiaomi,pogocharge";
    xm,charge-current = <0x1f4>;   # 500mA
    xm,term-current   = <0xc8>;    # 200mA
};
```

没有任何数据通道。所以键盘数据不走 pogo。

### 2.2 真实拓扑

```
i2c@884000                     (qcom,qupv3_2_geni_se@8c0000)
  qcom,clk-freq-out = 1000000
  pinctrl-0 = gpio60(SDA) / gpio61(SCL)
  └── nanosic@4c               compatible = "nanosic,803"
        irq_pin    = <&tlmm 62 0x6001>
        status_pin = <&tlmm 56>
        sleep_pin  = <&tlmm 57>
        reset_pin  = <&tlmm 58>
        vdd / dvdd / dvdd-another  → PMIC LDOB6 / LDOB12 / LDOB13
        touchpad,edge-area-* / one-swipe-dis-limit / two-pinch-dis-limit ...
        panel = <...>
```

TWRP 里验证：

```
/sys/bus/i2c/devices/i2c-5/of_node -> .../qupv3_2_geni_se@8c0000/i2c@884000
/sys/bus/i2c/devices/5-004c/name   -> "803"
/sys/bus/i2c/devices/5-004c/       -> waiting_for_supplier (LDOB 未就绪)
```

**键盘和触控板由同一颗 MCU 聚合**——触摸板的手势参数就在这个节点里，
不是两个独立 HID 设备。这一点决定了"键盘能用但触控板不能用"这种情况不会出现。

### 2.3 为什么在 Windows 里也做不到

| 门 | 内容 | 能否绕过 |
| :--- | :--- | :--- |
| ① I2C 引脚 | GPIO60/61 → `qupv3_2_se9_l0/l1`，要写 TLMM | **不能**（TLMM 被锁） |
| ② 控制脚 | `status/sleep/reset` = GPIO56/57/58 | **可以**（Linux 分支实测键盘/触控板工作正常） |
| ③ 供电 | MCU 由 PMIC LDOB6/B12/B13 供电，要 RPMH 投票 | 需要另写 RPMH/SPMI 整套 |
| ④ 驱动 | Windows 无 NS803 驱动 | 需从 Android 内置驱动反推协议自行实现 |

四道门里，前两道在 Linux 分支上已证明可以走通（键盘实测可用），
真正剩下的是 MCU 供电和 Windows 侧驱动。

**所以"键盘能驱动就只剩触控"这个假设不成立**——内建输入是整体归零的。

---

## 3. 触控的真实参数（从 dtbo 拿到，可作为驱动验收标准）

```dts
novatek@0 {
    compatible        = "novatek,NVT-ts-spi";
    status            = "ok";
    spi-max-frequency = <0x124F800>;        # 19.2 MHz
    novatek,irq-gpio  = <(-1) 0x19 0x2001>; # GPIO25，低有效+上拉
    novatek,pen-support;
    novatek,stylus-resol-double;
    port  / novatek-mp-criteria-5981@0 {
        IC_X_CFG_SIZE = 0x3C;   # 60
        IC_Y_CFG_SIZE = 0x28;   # 40
        IC_KEY_CFG_SIZE = 4;
    };
};
```

- **没有 `reset-gpio`** —— 再次印证无 flash 架构的软复位走 SPI（写 `0x1FB43E`）
- 60 × 40 通道 + 4 个按键 → 解释小米私有 HTC 帧为什么是 5160 字节（`60*40*2 = 4800` + 头）

### 3.1 Xiaomi 自己的 pinmux（可作为 UEFI 写法的对照）

```dts
mi_ts_spi_clk_active {
    mux    { pins = "gpio46"; function = "qup1_se4_l2"; }
    config { drive-strength = <8>; bias-pull-down; }
};
mi_ts_cs_active {
    mux    { pins = "gpio47"; function = "qup1_se4_l3"; }
    config { drive-strength = <6>; bias-disable; }
};
/* gpio44 / gpio45 只有 suspend 组：function=gpio, 6mA, bias-disable
   （MISO 额外 input-enable），active 态由 SoC 基线提供 */
```

对应到 TLMM 寄存器值：

| 引脚 | 期望值 | 本项目 UEFI 写的 |
| :--- | :--- | :--- |
| GPIO46 CLK | mux=1, 8mA, pull-down → `0x00C5` | `0x00C5` ✓ |
| GPIO47 CS | mux=1, 6mA, no-pull → `0x0084` | `0x0085`（多一个 pull-down，无害） |
| GPIO44/45 | mux=1, 6mA | `0x0085` ✓ |
| GPIO24 RST | GPIO 输出高 | `0x02C3` + OUT=`0x2` ✓ |
| GPIO25 INT | GPIO 输入 + 上拉 | `0x00C3` ✓ |

**引脚配置这一层是对的**，问题从来不在配置值上。

---

## 4. 双供应商

同一个 DT 里既有：

- `goodix-berlin@5d`（GT9916），带完整的 `qts,trusted-touch-*` 属性
- `novatek@0`（NT36532），`status = "ok"`，**没有** QTS 属性

这是本机型**触控 IC 双供应商**（不同批次换料）。QTS 的可信引脚列表是给 Goodix 那套声明的，
但**保留动作对所有批次生效**——这也解释了为什么我们的 Novatek 机器同样被锁。

附加信息：`xiaomi_hall` 的两个霍尔脚为 GPIO171 / 172（`lid_hall` / `table_hall`），
用于检测键盘吸附和合盖，同样需要 TLMM。
