@echo off
setlocal
cd /d "%~dp0"

echo ============================================================
echo  TouchProbe - is the Novatek touch reachable over SPI ?
echo ============================================================
echo.

if not exist "%~dp0TlmmProbe.sys" (
    echo [!] TlmmProbe.sys not found. Build it first.
    pause
    exit /b 1
)

echo 1. Creating / updating kernel service...
sc query TlmmProbe >nul 2>&1
if errorlevel 1 (
    sc create TlmmProbe type= kernel start= demand binPath= "%~dp0TlmmProbe.sys"
) else (
    sc config TlmmProbe binPath= "%~dp0TlmmProbe.sys" >nul
)

echo.
echo 2. Starting driver...
sc start TlmmProbe
echo    exit code = %errorlevel%  (1056 = already running, 577/1275 = signature rejected)

echo.
echo 3. Results:
echo ------------------------------------------------------------
reg query HKLM\SYSTEM\CurrentControlSet\Services\TlmmProbe 2>nul | findstr /i "Diag_ ProbeState"
echo ------------------------------------------------------------
echo.
echo   Diag_Flags    bit0 loopback OK   bit1 chip ID OK   bit2 done
echo   Diag_Loopback 0 = the SPI engine itself is fine
echo   Diag_FwRev    expected 0x102
echo   Diag_ChipLo   0x3265000E means the chip answered  => pins ARE muxed
echo   Diag_ChipStatus  the last transfer status (0 = OK)
echo.
echo   If ChipLo is 0 and ChipStatus is an error, the SE is fine but the
echo   pins are not muxed - boot Linux/TWRP first, then warm-reboot here.
echo.
pause
