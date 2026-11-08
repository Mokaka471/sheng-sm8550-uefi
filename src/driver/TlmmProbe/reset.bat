@echo off
setlocal enabledelayedexpansion
echo Clearing probe state AND all stale Diag_* values
echo (the values you saw may be leftovers from an older build).
reg delete HKLM\SYSTEM\CurrentControlSet\Services\TlmmProbe /v ProbeState /f >nul 2>&1
sc stop TlmmProbe >nul 2>&1

for %%V in (Diag_Crashed Diag_Map Diag_GccBefore Diag_GccAfter Diag_FwRev Diag_IfDisable ^
            Diag_SeStatus Diag_Loopback Diag_ChipStatus Diag_ChipLo Diag_ChipHi Diag_Flags ^
            Diag_Read24 Diag_Read25 Diag_Read46 Diag_Write25 Diag_Mux44 Diag_Mux47 Diag_Rst) do (
    reg delete HKLM\SYSTEM\CurrentControlSet\Services\TlmmProbe /v %%V /f >nul 2>&1
)

echo Done. Values now:
reg query HKLM\SYSTEM\CurrentControlSet\Services\TlmmProbe 2>nul | findstr /i "Diag_ ProbeState"
echo.
echo Now run run.bat
pause
