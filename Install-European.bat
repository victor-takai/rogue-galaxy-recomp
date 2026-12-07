@echo off
rem Rogue Galaxy Recompiled: the texts in French, German, Spanish and Italian
rem from your own European disc image. Run Install.bat first. Double-click this,
rem or drop the European .iso onto it. The work is done by
rem tools\install\install-european.ps1.
setlocal
rem Before the game is installed, this installs it (as Install.bat does):
rem the game started at the end closes this window when it closes.
set "RG_CLOSE_WITH_GAME=1"
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\install\install-european.ps1" %*
if %ERRORLEVEL% equ 10 exit /b 0
echo.
pause
