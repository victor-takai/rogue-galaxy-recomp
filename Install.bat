@echo off
rem Rogue Galaxy Recompiled: builds the game on this PC from your own disc
rem image. Double-click it, or drop the .iso onto it. The work is done by
rem tools\install\install.ps1, which says more.
setlocal
rem The game started at the end closes this window when it closes: then
rem install.ps1 ends with 10, and there is nothing left to read. This file
rem ends with 0 then, as a terminal may keep the window open on other codes.
set "RG_CLOSE_WITH_GAME=1"
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\install\install.ps1" %*
if %ERRORLEVEL% equ 10 exit /b 0
echo.
pause
