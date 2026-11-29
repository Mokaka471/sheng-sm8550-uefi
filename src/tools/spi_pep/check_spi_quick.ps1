# check_spi_quick.ps1
# 纯原生 cmdlet，不编译、不写系统、不联网。
# 用途：一次性回答三个问题
#   1) qcspi 需要的两个私有设备接口，注册表里有没有
#   2) SPI 设备到底绑在哪个 ACPI 实例上（HID 是 QCOM0C0E 还是 QCOM060E）
#   3) 相关服务/驱动状态
#
# 用法（管理员或普通用户均可）：
#   在 PowerShell 里直接粘贴本文件内容，或者
#   powershell -ExecutionPolicy Bypass -File check_spi_quick.ps1

$ErrorActionPreference = 'SilentlyContinue'

$SB  = '{8574A19C-C3C0-4818-9C71-175657A5A9BC}'   # SPB/QUP 服务接口（缺失 -> C0000001）
$PEP = '{55BECA03-BA2C-4FBC-9EFC-EE8ECA56F0C7}'   # PEP 电源接口

Write-Host "===== 1) 设备接口注册表 =====" -ForegroundColor Cyan
foreach ($g in @($SB, $PEP)) {
    $k = "HKLM:\SYSTEM\CurrentControlSet\Control\DeviceClasses\$g"
    if (Test-Path $k) {
        $n = (Get-ChildItem $k -ErrorAction SilentlyContinue | Measure-Object).Count
        Write-Host ("  {0}  已注册实例数 = {1}" -f $g, $n) -ForegroundColor Green
        Get-ChildItem $k -ErrorAction SilentlyContinue |
            Select-Object -First 5 |
            ForEach-Object { Write-Host ("      {0}" -f $_.PSChildName) }
    } else {
        Write-Host ("  {0}  ** 未注册 **" -f $g) -ForegroundColor Yellow
    }
}

Write-Host "`n===== 2) ACPI 上的 QCOM/SPI 设备 =====" -ForegroundColor Cyan
Get-PnpDevice -ErrorAction SilentlyContinue |
    Where-Object { $_.InstanceId -like 'ACPI\QCOM*' -or $_.FriendlyName -match 'SPI|Qualcomm' } |
    Select-Object Status, Class, FriendlyName, InstanceId |
    Format-Table -AutoSize | Out-String -Width 200 | Write-Host

Write-Host "===== 3) 设备问题码 =====" -ForegroundColor Cyan
Get-PnpDevice -ErrorAction SilentlyContinue |
    Where-Object { $_.Problem -and $_.Problem -ne 0 } |
    Select-Object Problem, Status, FriendlyName, InstanceId |
    Format-Table -AutoSize | Out-String -Width 200 | Write-Host

Write-Host "===== 4) 相关服务 =====" -ForegroundColor Cyan
foreach ($s in 'qcspi', 'qcpep', 'qcsmmu', 'SpbCx', 'Wdf01000') {
    $svc = Get-Service -Name $s -ErrorAction SilentlyContinue
    if ($svc) { Write-Host ("  {0,-10} {1}" -f $s, $svc.Status) }
    else      { Write-Host ("  {0,-10} (未安装)" -f $s) }
}

Write-Host "`n===== 判读 =====" -ForegroundColor Yellow
Write-Host "  · SPB 接口未注册        -> 就是 C0000001 的直接原因（报告 §4.2）"
Write-Host "  · SPB 有、PEP 未注册    -> 卡在 PEP，需假 PEP 或改走自研（报告 §9-B）"
Write-Host "  · 两者都注册了          -> 看第 2 节：HID 是 QCOM0C0E 还是 QCOM060E（报告 §10-2）"
