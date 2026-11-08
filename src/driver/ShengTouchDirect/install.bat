@echo off
cd /d "%~dp0"
echo ========================================================
echo [ShengTouchDirect v1.0.0.16 - Pure WDM HID Minidriver]
echo ========================================================

echo 1. Importing Certificate...
certutil -addstore -f "Root" ShengTouchDirectTestCert.cer >nul 2>&1
certutil -addstore -f "TrustedPublisher" ShengTouchDirectTestCert.cer >nul 2>&1

echo.
echo 2. Installing/Updating Driver Package via pnputil...
pnputil /add-driver ShengTouchDirect.inf /install

echo.
echo 3. Restarting Touch Device Node...
pnputil /restart-device "ACPI\NVTK3652\1" >nul 2>&1

echo.
echo 4. Checking Hardware Device Status...
timeout /t 2 >nul
pnputil /enum-devices /deviceid "ACPI\NVTK3652"

echo.
echo ========================================================
echo Hardware Diagnostics from Registry:
echo ========================================================
reg query HKLM\SYSTEM\CurrentControlSet\Services\ShengTouchDirect | findstr /i "Diag_"
echo.
pause
