/*
 * pep0_sm8550_min.asl -- SM8550 (sheng) 的最小 PEPD 设备，用于 E2 首次上机验证
 *
 * 载入方式（三选一）：
 *   1) 作为独立 SSDT 加进 UEFI 的 ACPI 表列表（推荐，不动 DSDT）
 *   2) 合并进 edk2-msm/Platform/Xiaomi/sm8550 的 DSDT
 *   3) 用 acpitabl / SSDT 注入工具（仅测试用）
 *
 * 目的：只验证 "qcpep8550.sys 能不能在这个平台上注册成 PEPD"，
 *       不含任何电源域/资源数据（那是 S1 之后的事）。
 *
 * _CRS 里的中断取自设备实测（interrupts.txt / dmesg）：
 *   37  = apps_rsc drv2  (GICv3 SPI)
 *   161 = disp_rsc drv0
 *   538/539/540 = tsens0/1/2
 * 如果 PEP 报中断相关失败，先只保留 37 再试。
 */
DefinitionBlock ("", "SSDT", 2, "QCOMM ", "PEP0SM", 0x00000001)
{
    Scope (\_SB)
    {
        Device (PEP0)
        {
            Name (_HID, "QCOM0617")                  // 与 qcpep8550.inf 绑定
            // Name (_CID, EisaId ("PNP0D80"))  // 阶段1：先不声明 PEPD，只验证驱动能加载          // Windows 靠这个把它当 PEPD
            Name (_UID, Zero)

            Method (_CRS, 0, NotSerialized)
            {
                Return (ResourceTemplate ()
                {
                    Interrupt (ResourceConsumer, Level, ActiveHigh, ExclusiveAndWake, ,, )
                    {
                        0x00000025,                       // 37  apps_rsc drv2
                    }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, ExclusiveAndWake, ,, )
                    {
                        0x000000A1,                       // 161 disp_rsc drv0
                    }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, ,, )
                    {
                        0x0000021A,                       // 538 tsens0
                    }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, ,, )
                    {
                        0x0000021B,                       // 539 tsens1
                    }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, ,, )
                    {
                        0x0000021C,                       // 540 tsens2
                    }
                })
            }

            /*
             * PEP 能力查询。UUID 与 X13s 上的一致：8d5ca34c-ae83-4a2a-9dd1-a74ffead548b
             *   func 0 -> 支持的功能位图（X13s 返回 0x7E）
             * 其余函数先返回 0，让 PEP 走"无数据"路径，便于观察失败点。
             */
            Method (_DSM, 4, NotSerialized)
            {
                If (Arg0 == ToUUID ("8d5ca34c-ae83-4a2a-9dd1-a74ffead548b"))
                {
                    If (Arg2 == Zero)
                    {
                        Return (0x7E)
                    }
                    Return (Zero)
                }
                Return (Zero)
            }
        }
    }
}
