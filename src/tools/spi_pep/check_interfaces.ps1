# 设备接口存在性检查（实机运行）
#
# 用途：确认 qcspi8380.sys 需要的两个私有设备接口在当前 Windows 上是否存在。
#    {8574A19C-C3C0-4818-9C71-175657A5A9BC}  SPB/QUP 服务接口（缺失 -> 启动返回 C0000001）
#    {55BECA03-BA2C-4FBC-9EFC-EE8ECA56F0C7}  PEP 电源管理接口（缺失 -> 无时钟/电源投票）
#
# 用法（管理员 PowerShell）：
#   powershell -ExecutionPolicy Bypass -File check_interfaces.ps1
#
# 说明：只读枚举，不改系统任何状态。

$ErrorActionPreference = 'Stop'

Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
using System.Text;

public static class DevIface
{
    [StructLayout(LayoutKind.Sequential)]
    public struct SP_DEVICE_INTERFACE_DATA
    {
        public int cbSize;
        public Guid InterfaceClassGuid;
        public int Flags;
        public IntPtr Reserved;
    }

    [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern IntPtr SetupDiGetClassDevs(ref Guid ClassGuid, IntPtr Enumerator,
        IntPtr hwndParent, int Flags);

    [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern bool SetupDiEnumDeviceInterfaces(IntPtr DeviceInfoSet, IntPtr DeviceInfoData,
        ref Guid InterfaceClassGuid, int MemberIndex, ref SP_DEVICE_INTERFACE_DATA DeviceInterfaceData);

    [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern bool SetupDiGetDeviceInterfaceDetail(IntPtr DeviceInfoSet,
        ref SP_DEVICE_INTERFACE_DATA DeviceInterfaceData, IntPtr DeviceInterfaceDetailData,
        int DeviceInterfaceDetailDataSize, out int RequiredSize, IntPtr DeviceInfoData);

    [DllImport("setupapi.dll", SetLastError = true)]
    public static extern bool SetupDiDestroyDeviceInfoList(IntPtr DeviceInfoSet);

    public static void Dump(Guid guid)
    {
        IntPtr set = SetupDiGetClassDevs(ref guid, IntPtr.Zero, IntPtr.Zero, 0x12 /* PRESENT|DEVICEINTERFACE */);
        if (set == new IntPtr(-1)) { Console.WriteLine("  SetupDiGetClassDevs 失败"); return; }

        int idx = 0, total = 0;
        var did = new SP_DEVICE_INTERFACE_DATA();
        did.cbSize = Marshal.SizeOf(did);

        while (SetupDiEnumDeviceInterfaces(set, IntPtr.Zero, ref guid, idx, ref did))
        {
            idx++;
            int need;
            SetupDiGetDeviceInterfaceDetail(set, ref did, IntPtr.Zero, 0, out need, IntPtr.Zero);
            IntPtr buf = Marshal.AllocHGlobal(need);
            try
            {
                Marshal.WriteInt32(buf, 8); // cbSize (x64)
                if (SetupDiGetDeviceInterfaceDetail(set, ref did, buf, need, out need, IntPtr.Zero))
                {
                    string path = Marshal.PtrToStringUni(new IntPtr(buf.ToInt64() + 4));
                    Console.WriteLine("   [" + total + "] " + path);
                    total++;
                }
            }
            finally { Marshal.FreeHGlobal(buf); }
        }

        if (total == 0) Console.WriteLine("   (无实例)");
        SetupDiDestroyDeviceInfoList(set);
    }
}
"@

Write-Host "=== 1) SPB/QUP 服务接口 {8574A19C-...} ===" -ForegroundColor Cyan
[DevIface]::Dump([Guid]'8574A19C-C3C0-4818-9C71-175657A5A9BC')

Write-Host "`n=== 2) PEP 电源接口 {55BECA03-...} ===" -ForegroundColor Cyan
[DevIface]::Dump([Guid]'55BECA03-BA2C-4FBC-9EFC-EE8ECA56F0C7')

Write-Host "`n=== 3) SPI 总线设备状态 ===" -ForegroundColor Cyan
Get-PnpDevice -Class System -ErrorAction SilentlyContinue |
    Where-Object { $_.FriendlyName -match 'SPI' } |
    Select-Object Status, Problem, ProblemDescription, FriendlyName, InstanceId |
    Format-List

Write-Host "=== 4) 相关服务状态 ===" -ForegroundColor Cyan
foreach ($s in 'qcspi','qcpep','qcsmmu','SpbCx','Wdf01000') {
    $svc = Get-Service -Name $s -ErrorAction SilentlyContinue
    if ($svc) { "{0,-10} {1}" -f $s, $svc.Status } else { "{0,-10} (未安装)" -f $s }
}

Write-Host "`n判读：" -ForegroundColor Yellow
Write-Host "  · 1) 为空        -> 就是 C0000001 的直接原因（报告 §4.2）"
Write-Host "  · 1) 有 2) 为空  -> 卡在 PEP，需要假 PEP 或改走自研驱动（报告 §9-B）"
Write-Host "  · 两者都有       -> 继续查 ACPI 资源/属性与 ACPI HID 是否匹配（报告 §10-2）"
