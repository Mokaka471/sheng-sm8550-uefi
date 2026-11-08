# Gunyah hypercall 协议逆向

> [!IMPORTANT]
> **纠错（2026-11-08）**：本文的 hypercall / msgq / RM 协议细节是反汇编实测，**仍然有效**。
> 但当时由它推出的结论「TLMM 被 Gunyah 划走、HLOS 无法访问」是**错的**——
> 真实原因是基址写错（`0x0F000000` 不存在，应为 `0x0F100000`）。
> 同一台机器上能跑通的 Linux 内核里连 Gunyah 都没有，TLMM 照样可读写。
> 详见 [`01-TLMM基址与引脚复用.md`](01-TLMM基址与引脚复用.md)。


> 全部内容来自对设备上 `gh_dbl.ko` / `gh_msgq.ko` / `gh_rm_drv.ko` / `gunyah.ko` 的反汇编，
> 公开资料里基本查不到这些编号。对做 Gunyah 相关工作的其他人应该有用。

---

## 1. 怎么扫出来的

`hvc` 指令编码 `0xD4000002 | (imm16 << 5)`。只搜 `hvc #0` 会**全部漏掉**（立即数不为 0 时字节不同）。

```python
# 扫描模块里所有 hvc 指令
for insn in range(len(code) - 3):
    insn32 = struct.unpack_from('<I', data, insn)[0]
    if (insn32 & 0xFFE0001F) == 0xD4000002:
        imm = (insn32 >> 5) & 0xFFFF
        print(hex(imm))
```

脚本：`src/tools/hvc_scan.py`

---

## 2. hypercall 编号表

| 模块 | hypercall | 用途 |
| :--- | :--- | :--- |
| `gh_dbl.ko` | `#0x6012` | doorbell send |
| | `#0x6013` | doorbell read-and-clean（只读，最安全） |
| | `#0x6014` | doorbell set mask |
| | `#0x6015` | doorbell reset |
| `gh_msgq.ko` | `#0x601B` | msgq send |
| | `#0x601C` | msgq recv |
| `gh_rm_drv.ko` | — | **无 hvc**，RM 完全走 msgq |
| `gunyah.ko` | `#0x6045`, `#0x604E`–`#0x6054`, `#0x6063`, `#0x6065` | object / VM / memory 类 |

---

## 3. 参数约定（这是最容易搞错的地方）

### 3.1 msgq send —— 长度在前，缓冲区在后

反汇编 `gh_msgq_send`（0x920–0x930）：

```asm
ldr x0, [x27, #16]   ; x0 = capid
mov x1, x20          ; x1 = size      <-- 注意
mov x2, x21          ; x2 = buf       <-- 注意
mov x3, w24          ; x3 = flags
hvc #0x601b
```

```
send(capid, size, buf, flags) -> x0 = status
```

**写成 `(capid, buf, size, flags)` 会返回 1（EINVAL）**，因为 hyp 把 `8` 当地址、把指针当长度。
本项目在这里浪费了两轮刷机。

### 3.2 msgq recv —— 顺序相反，且 x3 必须非空

```asm
; x3 是输出参数（收到多少字节），cbz x3 -> EINVAL
hvc #0x601c
```

```
recv(capid, buf, size, &actual_len) -> x0 = status, x3 = 实际长度
```

### 3.3 其他坑

- **`x18` 必须手动保存/恢复**：Gunyah 不遵守常规 ABI，Linux 里每条 hypercall 都写成
  `mov x9, x18 → hvc → mov x18, x9`。
- **`DAIF` 也要保存/恢复**：hvc 返回后中断屏蔽位可能不恢复，表现为"两路中断输入同时失效"。
- 在 EDK2 里建议的写法：

```c
__asm__ __volatile__ ("mov x9, x18\n\t"
                      "mrs x10, daif\n\t"
                      "hvc #0x601b\n\t"
                      "msr daif, x10\n\t"
                      "mov x18, x9"
                      : "+r" (X0)
                      : "r" (X1), "r" (X2), "r" (X3)
                      : "x9", "x10", "memory");
```

---

## 4. RM 消息格式

### 4.1 RPC 头（8 字节）

| 偏移 | 值 | 含义 |
| ---: | :--- | :--- |
| 0 | `0x21` | type-class（REQ/RES/NOTIF 的类别字节，反汇编确认） |
| 1 | `0x00` | 0 = REQ |
| 2–3 | seq | 序号（16 位） |
| 4–7 | msg_id | 见下表 |

### 4.2 消息号

基址 **`0x51000010`**，mem_share = **`0x51000013`**，`0x51000012` 是它的 LEND 变体
（代码里用 `msg_id & ~1` 判断这一对）。

### 4.3 mem_share payload

```
[0]    u8   mem_type
[2]    u8   ?
[4]    u32  flags / extent 数量
之后    extent 数组：每项 16 字节 = u64 ipa + u64 size
```

extent 追加函数里可以看到：头部 12 字节，每项 16 字节。

---

## 5. 返回码

`gh_msgq_send` 用**跳转表**分派返回值（`.rodata + 0xf8`，以 `0x9a0` 为基准）：

| ret | 映射 |
| ---: | :--- |
| 0 | 成功 |
| 1–9, 11 | `-22` **EINVAL**（参数无效） |
| 10 | `-12` ENOMEM |
| 60 | `-1` EPERM |

```
1 != "通用失败"，而是"参数非法"。这个区分是后面定位参数顺序错误的关键。
```

---

## 6. capid 从哪来

DT 节点（由 hyp 在 VM 启动时注入）：

```
/hypervisor/qcom,resource-manager-rpc@<随机后缀>
    reg = <capid_tx(2x u32)> <capid_rx(2x u32)>
    interrupts, qcom,tx-message-size, qcom,tx-queue-depth ...
```

**两个关键事实**：

1. **capid 每次启动都变**。同一个设备两次启动的节点名不同：
   ```
   第一次  @a24286c1ab9b8021   reg = 71f3d40 f2800c44 | 71f3d40 f2806ed5
   第二次  @6cce123ae209a897   reg = 6cce123a e209a897 | 6cce123a e209b414
   ```
   所以**不能硬编码**。
2. 它只存在于**引导 Android kernel 时**生成的那棵 DT 里。UEFI 启动路径拿不到 → 本项目在此终止。

---

## 7. VMID

```bash
cat /proc/device-tree/hypervisor/qcom,gunyah-vm/qcom,vmid | od -A x -t x1
# 00 00 00 03
```

Android = **VMID 3**。

---

## 8. 有没有 hypercall 能直接查 capid

**没有。**

`gunyah.ko` 里剩余的 hypercall 是 object / VM / memory 类操作，它们**接受** capid 作参数，
不会**返回**一个任意 capid。capid 在设计上只能由 RM 通过 DT 下发。

这一条否证了"爆破 hypercall 编号"的思路。
